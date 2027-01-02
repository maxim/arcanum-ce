#!/usr/bin/env python3
"""Run under Xvfb with read-only game data. Use --stock-only for an original installation."""
import argparse
import fcntl
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory

LAUNCH = Path(__file__).resolve().parents[1] / 'tools/campaign'
MODULE = Path('modules/Arcanum')
SAVES = MODULE / 'SaveDesktop'
STOCK = {'log file', 'save scratch in memory', 'body spell turn end'}
UAP = STOCK | {'uap fixes'}
CAMPAIGN = UAP | {'harm limit', 'follower healing', 'follower casting', 'uap level cap 100',
                  'uap race mod', 'simultaneous npc turns', 'combat music shuffle'}
RESTORATIONS = {'grenade-caution': 'grenade caution', 'throwing-daggers': 'thrown weapon target',
                'spell-effects': 'spell effect owner', 'single-turn-start': 'single turn start',
                'thorvald-spectacles': 'thorvald spectacles', 'interrupted-casts': 'interrupted casts end',
                'launcher-blast': 'grenade launcher blast', 'mcpherson-reply': 'mcpherson reply',
                'thorvald-question': 'thorvald question', 'panarii-greeting': 'panarii greeting',
                'willoughsby-reward': 'willoughsby reward', 'loghaire-resurrection': 'loghaire resurrection',
                'vollinger-resurrection': 'vollinger resurrection', 'shrouded-hills-ending': 'shrouded hills ending',
                'willoughsby-fee': 'willoughsby fee', 'quest-handovers': 'quest handovers',
                'agreed-prices': 'agreed prices', 'armor-class-once': 'armor class once'}


def check(value, message):
    if not value:
        raise AssertionError(message)


def archive(slot, offsets=None):
    # Inspect the actual saved flags, not the values requested in the cfg.
    # TIG's index: file/enter/leave/end; payloads are consecutive in .tfaf.
    files = {}
    with slot.with_suffix('.tfai').open('rb') as index, slot.with_suffix('.tfaf').open('rb') as data:
        def word():
            return struct.unpack('<I', index.read(4))[0]

        folders = []
        while True:
            tag = word()
            if tag == 3:
                check(not folders and not data.read(1) and not index.read(1), 'Incomplete archive')
                return files
            if tag == 2:
                folders.pop()
                continue
            check(tag in (0, 1), 'Invalid archive tag')
            name = index.read(word()).decode('latin1').lower()
            if tag == 1:
                folders.append(name)
            else:
                size = word()
                payload = data.read(size)
                check(len(payload) == size, 'Truncated save')
                path = '/'.join([*folders, name])
                files[path] = payload
                if offsets is not None:
                    offsets[path] = index.tell() - 4, data.tell()


def run(command, *, refusal=None, cwd=None):
    result = subprocess.run(command, cwd=cwd, timeout=60, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding='latin1')
    if refusal:
        check(result.returncode != 0 and refusal in result.stdout, result.stdout[-1500:])
    else:
        check(result.returncode == 0, result.stdout[-1500:])
    return result.stdout


def round_trip(root, profile, engine, expected, slot=None):
    saves = root / SAVES
    command = [LAUNCH, profile, root, 'play', engine, '-nosound', '-runframes=120']
    for action in (('-autoload' if slot else '-newgame:3'), '-autoload:SlotAuto'):
        output = run([*command, action])
        started = 'newgame' if action.startswith('-newgame') else 'autoload'
        # The harness prints 'saved, exiting' even if the commit failed.
        for marker in (f'Harness: {started} ok', 'Harness: frames run=120', 'gamelib_save(): Save Complete.'):
            check(marker in output, f'{marker} missing: {output[-900:]}')
        check(len(list(saves.glob('SlotAuto*'))) == 4, 'Incomplete quicksave')
        saved = archive(saves / 'SlotAuto')
        flags = json.loads(saved['ce-provenance.json'])['features']
        active = {key for key, value in flags.items() if value}
        check(active == expected, f'{profile} feature mismatch: {active ^ expected}')
        record = json.loads(saved['ce-mods.json'])
        check(record['desktop_profile'] == profile and record == json.loads((saves / 'profile.json').read_text()),
              'Wrong saved profile or rules')
        if slot:
            original = archive(slot)
            previous = json.loads(original['ce-provenance.json'])['features']
            rules = {k for k, v in previous.items() if v} - {'log file', 'ce save folder'}
            check(rules == active - {'log file'}, 'Backup rules differ from campaign profile')
            check(saved.get('flip-quick.bin') == original['flip-quick.bin'], 'Quick actions changed')
    print(profile, 'copied slot' if slot else 'new game', '-> save -> cold load -> save OK', flush=True)


def interrupted_item(root, command):
    # Keep the archive valid, but end the active map partway through one
    # more object. A failed read must not look like a clean end of file.
    slot = root / SAVES / 'SlotAuto'
    offsets = {}
    files = archive(slot, offsets)
    path = 'maps/arcanum1-024-fixed/mobile.mdy'
    item = files[path]
    size_pos, end = offsets[path]
    index = slot.with_suffix('.tfai')
    data = slot.with_suffix('.tfaf')
    original = index.read_bytes(), data.read_bytes()
    changed = bytearray(original[0])
    struct.pack_into('<I', changed, size_pos, len(item) + 1)
    try:
        index.write_bytes(changed)
        data.write_bytes(original[1][:end] + item[:1] + original[1][end:])
        check(archive(slot)[path] == item + item[:1], 'Wrong test archive')
        before = {p: p.read_bytes() for p in slot.parent.glob('SlotAuto*')}
        output = run([*command, '-nosound', '-autoload:SlotAuto', '-runframes=12'],
                     refusal='Harness: autoload FAILED to load', cwd=root)
        check('Error reading mobile dynamic objects' in output, 'Wrong reason for refusing save')
        check('!VS' not in output, 'Invalid objects left behind on return to menu')
        check(before == {p: p.read_bytes() for p in slot.parent.glob('SlotAuto*')}, 'Damaged slot overwritten')
    finally:
        index.write_bytes(original[0])
        data.write_bytes(original[1])
    print('partial item refused without replacing save OK', flush=True)


def lost_map(root, engine):
    # Travel to a map whose objects can't be read. The player has left the old
    # map by then. This used to go on with no world and offer to save it.
    def cache_name(name):
        # map_obfuscate_name: not quite ROT13, then reversed.
        def shift(c):
            if not c.isascii() or not c.isalpha():
                return c
            n = ord(c) + 13
            return chr(n - 24 if n > ord('Z' if c.isupper() else 'z') else n)
        return ''.join(map(shift, name))[::-1]

    saves = root / SAVES
    command = [engine, '-nosound', '-autoload:SlotAuto', '-runframes=60']
    script = root / 'travel.txt'
    script.write_text('0 now teleport 5011 104 92\n')
    # TIG ignores case on Linux too.
    cache, = [p for p in (root / MODULE / 'maps').iterdir() if p.name.lower() == cache_name('Bates Mansion Lev 1').lower()]
    good = cache.read_bytes()
    before = {p: p.read_bytes() for p in saves.glob('SlotAuto*')}
    try:
        cache.write_bytes(good[:16] + b'\xff' * 64)  # the module's ID, then no object
        result = subprocess.run([*command, f'-replay={script}'], cwd=root, timeout=60, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding='latin1')
        check('Error reading mobile objects' in result.stdout, 'The map opened anyway: ' + result.stdout[-900:])
        check('when the map is not valid' not in result.stdout, 'The game went on without a map')
        check(result.returncode == 4 and 'Harness: no next map' in result.stdout, result.stdout[-900:])
        check(before == {p: p.read_bytes() for p in saves.glob('SlotAuto*')}, 'Saved without a player')
    finally:
        cache.write_bytes(good)
    # Cut off before the ID, the file is made again. The game didn't even start with that.
    for data in good, good[:7]:
        for path, old in before.items():
            path.write_bytes(old)  # the run before ended in the mansion
        cache.write_bytes(data)
        output = run([*command, f'-replay={script}'], cwd=root)
        check('Loading Map: maps\\Bates Mansion Lev 1' in output, output[-900:])
        check('gamelib_save(): Save Complete.' in output, output[-900:])
        check(len(cache.read_bytes()) == len(good), 'The map cache was not made again')
    script.unlink()
    print('unreadable next map ends the game without a save OK', flush=True)


def controls(root, engine):
    # No desktop config, and both older engines have files here. The raw
    # executable must not fall back to retail settings or import any slots.
    cfg = root / 'arcanum-desktop.cfg'
    cfg.unlink()
    shutil.rmtree(root / SAVES)
    sentinels = [root / 'arcanum.cfg', root / 'arcanum-ce.cfg']
    for folder in ('Save', 'SaveCE'):
        path = root / MODULE / folder
        path.mkdir()
        sentinels.append(path / 'Slot0000.bmp')
    for path in sentinels:
        path.write_bytes(b'ce save folder=0\n')
    # Raw startup uses disk scratch. Simulate a stop after leaving a map,
    # before a save wrote anything beside Current/maps.
    old_map = root / SAVES / 'Current/maps/PreviousTrip'
    old_map.mkdir(parents=True)
    (old_map / 'mobile.md').write_bytes(b'previous campaign')
    os.environ['ARCANUM_CE_GAME_DIR'] = str(root)
    output = run([engine, '-nosound', '-newgame:3', '-runframes=12'], cwd=root)
    check('Harness: saved, exiting' in output and cfg.is_file(), 'No desktop save/config')
    check(not list((root / SAVES).glob('Slot0000*')), 'Unrequested import')
    check(len(list((root / SAVES).glob('SlotAuto*'))) == 4, 'Wrong save path')
    saved = archive(root / SAVES / 'SlotAuto')
    check('maps/previoustrip/mobile.md' not in saved, 'New game inherited an old map')
    interrupted_item(root, [engine])
    for path in sentinels:
        check(path.read_bytes() == b'ce save folder=0\n', 'Legacy file changed')
    for folder in ('Save', 'SaveCE'):
        check(len(list((root / MODULE / folder).iterdir())) == 1, 'Legacy folder changed')
    print('raw startup isolation OK', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('engine', type=Path)
    parser.add_argument('kit', type=Path)
    data = parser.add_mutually_exclusive_group()
    data.add_argument('--stock-only', action='store_true', help='only original game files; no UAP kit needed')
    data.add_argument('--backup', type=Path, help='backup with four ordinary slots, not live saves')
    parser.add_argument('--other-layout', type=Path, help='same features but different compiled config and saves')
    args = parser.parse_args()
    engine = args.engine.resolve(strict=True)
    # main() changes directory itself when this variable is set. Even a
    # direct raw launch in the control must stay in its disposable folder.
    os.environ.pop('ARCANUM_CE_GAME_DIR', None)
    with TemporaryDirectory() as work:
        profiles = [('stock', STOCK)]
        if not args.stock_only:
            profiles.extend([('uap', UAP), ('campaign', CAMPAIGN)])
        for profile, expected in profiles:
            root = Path(work) / profile
            create = [LAUNCH, profile, root, 'create', args.kit]
            run(create)
            run(create, refusal='Use a new')
            round_trip(root, profile, engine, expected)
            if profile == 'stock':
                run([LAUNCH, 'uap', root, 'play', engine], refusal='Wrong or missing profile')
                (root / 'Arcanum5.dat').touch()
                run([LAUNCH, profile, root, 'play', engine], refusal='Archive list changed')
                (root / 'Arcanum5.dat').unlink()
                command = [LAUNCH, profile, root, 'play', engine]
                run([*command, '-mod:Other'], refusal='Unsupported campaign argument')
                run([*command, '-EDITOR'], refusal='Unsupported campaign argument')
                for folder in ('ce-data', 'data/Rules', 'modules/Arcanum/dlg'):
                    path = root / folder
                    path.mkdir()
                    run(command, refusal='Unexpected')
                    path.rmdir()
                if args.other_layout:
                    run([*command[:-1], args.other_layout], refusal='different settings or saves')
                lock = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
                fcntl.flock(lock, fcntl.LOCK_EX)
                run(command, refusal='already open')
                os.close(lock)
                interrupted_item(root, command)
                lost_map(root, engine)
                controls(root, engine)
            if profile == 'campaign':
                command = [LAUNCH, profile, root, 'play', engine]
                with (root / 'arcanum-desktop.cfg').open('a') as f:
                    f.write('HARM LIMIT=0\n')
                run(command, refusal='Duplicate')
                (root / 'ce-mods/simultaneous-turns/features.cfg').write_text('harm limit=0\n')
                run(command, refusal='changed its overrides')
                print('profile and override refusals OK', flush=True)

        # Inspect the rules actually written into saves on both data sets.
        for profile, base in profiles:
            if profile == 'campaign':
                continue  # Legacy combination, not a data choice.
            restored = base | set(RESTORATIONS.values())
            if profile == 'stock':
                restored -= {'thorvald spectacles', 'mcpherson reply'}
            enhanced = restored | {'harm limit', 'follower healing', 'follower casting', 'simultaneous npc turns'}
            if profile == 'uap':
                enhanced.add('uap level cap 100')
            for preset, expected in [('restored', restored), ('enhanced', enhanced)]:
                root = Path(work) / f'{profile}-{preset}'
                run([LAUNCH, profile, root, 'create', args.kit, '--preset', preset])
                round_trip(root, profile, engine, expected)

        # Exercise both paths to the simultaneous-turns feature: the switch
        # alone, and opting out of the bundle that normally overrides it.
        cases = [('stock', ['--preset', 'custom', '--enable', 'harm-limit', '--enable', 'simultaneous-turns',
                            '--enable', 'follower-casting', '--enable', 'follower-healing',
                            '--enable', 'music-shuffle'],
                  STOCK | {'harm limit', 'simultaneous npc turns', 'follower casting',
                           'follower healing', 'combat music shuffle'})]
        if not args.stock_only:
            cases.extend([
                ('uap', ['--enable', 'follower-healing', '--enable', 'level-cap-100'],
                 UAP | {'follower healing', 'uap level cap 100'}),
                ('campaign', ['--disable', 'simultaneous-turns', '--disable', 'follower-casting'],
                 CAMPAIGN - {'simultaneous npc turns', 'follower casting'}),
            ])
        for profile, choices, expected in cases:
            root = Path(work) / f'{profile}-custom'
            run([LAUNCH, profile, root, 'create', args.kit, *choices])
            round_trip(root, profile, engine, expected)
            command = [LAUNCH, profile, root, 'play', engine]
            run([*command, '--enable', 'harm-limit'], refusal='Unsupported campaign argument')
            # Change an existing setting, not just a duplicate key.
            config = root / 'arcanum-desktop.cfg'
            key = 'follower healing' if profile == 'uap' else 'harm limit'
            before = config.read_text()
            check(f'{key}=1' in before, f'Missing {key} in saved config')
            config.write_text(before.replace(f'{key}=1', f'{key}=0'))
            run(command, refusal='Profile setting changed')

        if args.backup:
            slots = sorted(args.backup.glob('Slot*.tfai'))
            check(len(slots) == 4, 'Expected four backup slots')
            for number, slot in enumerate(slots):
                # Lettered hero slots need bare -autoload with one eligible save.
                root = Path(work) / f'copy-{number}'
                # Slots in one backup can predate individual restorations.
                # Recreate the exact opt-ins rather than today's preset. The
                # round trip still rejects every other profile difference.
                previous = json.loads(archive(slot)['ce-provenance.json'])['features']
                extras = {name: key for name, key in RESTORATIONS.items() if previous.get(key)}
                flags = [arg for name in extras for arg in ('--enable', name)]
                run([LAUNCH, 'campaign', root, 'create', args.kit, *flags])
                group = list(args.backup.glob(slot.stem + '*'))
                check(len(group) == 4 and {p.suffix for p in group} == {'.tfai', '.tfaf', '.bmp', '.gsi'},
                      'Incomplete or ambiguous slot')
                for path in group:
                    shutil.copyfile(path, root / SAVES / path.name)
                round_trip(root, 'campaign', engine, CAMPAIGN | set(extras.values()), slot)
                for path in group:
                    check(path.read_bytes() == (root / SAVES / path.name).read_bytes(), 'Input changed')


if __name__ == '__main__':
    main()
