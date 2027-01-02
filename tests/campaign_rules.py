"""Launcher checks with empty archive stand-ins; no engine, display or game required."""
import json
from pathlib import Path
import re
import runpy
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
LAUNCH = ROOT / 'tools/campaign'
SAVES = Path('modules/Arcanum/SaveDesktop')
CONFIG = 'arcanum-desktop.cfg'
STOCK = {'log file', 'save scratch in memory', 'body spell turn end'}
UAP = STOCK | {'uap fixes'}
OPTIONS = {
    'harm-limit': 'harm limit',
    'follower-healing': 'follower healing',
    'follower-casting': 'follower casting',
    'simultaneous-turns': 'simultaneous npc turns',
    'music-shuffle': 'combat music shuffle',
}
RESTORATIONS = {
    'grenade-caution': 'grenade caution',
    'throwing-daggers': 'thrown weapon target',
    'spell-effects': 'spell effect owner',
    'single-turn-start': 'single turn start',
    'thorvald-spectacles': 'thorvald spectacles',
    'interrupted-casts': 'interrupted casts end',
    'launcher-blast': 'grenade launcher blast',
    'mcpherson-reply': 'mcpherson reply',
    'thorvald-question': 'thorvald question',
    'panarii-greeting': 'panarii greeting',
    'willoughsby-reward': 'willoughsby reward',
    'loghaire-resurrection': 'loghaire resurrection',
    'vollinger-resurrection': 'vollinger resurrection',
    'shrouded-hills-ending': 'shrouded hills ending',
    'willoughsby-fee': 'willoughsby fee',
    'quest-handovers': 'quest handovers',
    'agreed-prices': 'agreed prices',
    'armor-class-once': 'armor class once',
}
PATCH_ONLY = {'thorvald-spectacles', 'mcpherson-reply'}
CAMPAIGN = UAP | (set(OPTIONS.values()) - {'simultaneous npc turns'}) | {
    'uap level cap 100', 'uap race mod', 'mod main-line-fixes', 'mod simultaneous-turns'}


class CampaignRules(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name)
        self.kit = self.work / 'game'
        (self.kit / 'Modules').mkdir(parents=True)
        for name in ('TIG.DAT', 'Arcanum1.dat', 'ARCANUM2.DAT', 'arcanum3.dat', 'Arcanum4.dat',
                     'Modules/ARCANUM.DAT', 'Modules/Arcanum.patch0'):
            (self.kit / name).touch()
        # Stub only the two engine diagnostics. Exercise the real CLI, lock,
        # marker checks and exec path, not an independent Python simulation.
        registry = (ROOT / 'src/game/feature_list.h').read_text()
        features = re.findall(r'^FEATURE\(\w+, "([^"]+)", (\w+)\)', registry, re.M)
        self.assertEqual({default for _, default in features}, {'false'})
        report = '\n'.join(f'{key}\tdefault-off' for key, _ in features)
        self.engine = self.work / 'engine'
        self.engine.write_text(f'''#!/bin/sh
case "$1" in
-features) echo '{report}'
    if [ "$2" = -capabilities ]; then echo 'capability pending-cast-ownership'; fi ;;
-check-install) echo '{CONFIG} present
{SAVES} present' ;;
*) echo launched ;;
esac
''')
        self.engine.chmod(0o700)

    def add_kit(self):
        # Reuse only the manifest of required file names, not the presets.
        launcher = runpy.run_path(str(LAUNCH))
        for name in (*launcher['UAP'], *launcher['loose_files']('campaign', launcher['BUNDLES']),
                     'ArcanumXRaces.dat'):
            path = self.kit / str(name).replace('modules/', 'Modules/')
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        (self.kit / 'ce-mods/simultaneous-turns/features.cfg').write_text('simultaneous npc turns=1\n')

    def cli(self, *args, refusal=None):
        result = subprocess.run([LAUNCH, *args], text=True, capture_output=True, timeout=10)
        if refusal:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(refusal, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def create(self, profile, folder, keys, *args):
        root = self.work / folder
        self.cli(profile, root, 'create', self.kit, *args)
        rules = dict.fromkeys(keys, 1)
        record = {'desktop_profile': profile, 'rules': rules}
        for marker in (root / 'ce-mods.json', root / SAVES / 'profile.json'):
            self.assertEqual(json.loads(marker.read_text()), record)
        expected = dict(rules)
        if profile == 'campaign':
            expected.update({'turn-based': 1, 'difficulty': 2, 'combat taunts': 1})
        self.assertCountEqual((root / CONFIG).read_text().splitlines(), [f'{k}={v}' for k, v in expected.items()])
        self.assertIn('launched', self.cli(profile, root, 'play', self.engine))
        return root

    def test_presets_and_pre_choice_markers(self):
        self.add_kit()
        for profile, keys in [('stock', STOCK), ('uap', UAP), ('campaign', CAMPAIGN)]:
            root = self.create(profile, profile, keys)
            (root / 'desktop-choices.json').unlink()
            self.cli(profile, root, 'play', self.engine)
            self.cli(profile, root, 'create', self.kit, '--enable', 'harm-limit', refusal='Use a new')
            (root / 'modules/Arcanum.PATCH0').unlink()
            self.cli(profile, root, 'play', self.engine, refusal='Archive list changed')

    def test_layers_do_not_choose_data_or_extras(self):
        self.add_kit()
        for profile, base in [('stock', STOCK), ('uap', UAP)]:
            restored = set(RESTORATIONS.values())
            if profile == 'stock':
                restored.difference_update(RESTORATIONS[name] for name in PATCH_ONLY)
            enhanced = restored | {'harm limit', 'follower healing', 'follower casting', 'simultaneous npc turns'}
            if profile == 'uap':
                enhanced.add('uap level cap 100')
            for preset, extra in [('original', set()), ('restored', restored), ('enhanced', enhanced)]:
                root = self.create(profile, f'{profile}-{preset}', base | extra, '--preset', preset)
                self.assertFalse((root / 'ArcanumXRaces.dat').exists())
                self.assertFalse((root / 'ce-mods').exists())
            self.create(profile, f'{profile}-custom', base | {'harm limit'},
                        '--preset', 'custom', '--enable', 'harm-limit')
            self.create(profile, f'{profile}-no-ai', base | (enhanced - {'grenade caution'}),
                        '--preset', 'enhanced', '--disable', 'grenade-caution')
        self.create('campaign', 'plus', CAMPAIGN | {'grenade caution'}, '--enable', 'grenade-caution')

    def test_restorations_are_independent(self):
        self.add_kit()
        for name, key in RESTORATIONS.items():
            self.create('uap', name, UAP | {key}, '--preset', 'custom', '--enable', name)
            others = set(RESTORATIONS.values()) - {key}
            self.create('uap', 'without-' + name, UAP | others, '--preset', 'restored', '--disable', name)

    def test_previous_restored_campaign_stays_grenade_only(self):
        # This is exactly the selection written by the first Restored preset.
        root = self.create('stock', 'earlier', STOCK | {'grenade caution'}, '--enable', 'grenade-caution')
        launcher = runpy.run_path(str(LAUNCH))
        self.assertEqual(launcher['Campaign'].load('stock', root).choices,
                         {'enable': ['grenade-caution'], 'disable': []})

    def test_earlier_restorations_are_still_exact_selections(self):
        self.add_kit()
        launcher = runpy.run_path(str(LAUNCH))
        second = ['grenade-caution', 'throwing-daggers', 'spell-effects', 'single-turn-start', 'thorvald-spectacles']
        third = second + ['interrupted-casts', 'launcher-blast', 'mcpherson-reply', 'thorvald-question',
                          'panarii-greeting', 'willoughsby-reward', 'loghaire-resurrection',
                          'vollinger-resurrection', 'shrouded-hills-ending']
        fourth = third + ['willoughsby-fee']
        fifth = fourth + ['quest-handovers', 'agreed-prices']
        for count, preset in ((5, second), (14, third), (15, fourth), (17, fifth)):
            self.assertEqual(launcher['RESTORED'][:count], tuple(preset))
            for profile, base in (('stock', STOCK), ('uap', UAP)):
                names = [name for name in preset if profile == 'uap' or name not in PATCH_ONLY]
                keys = {RESTORATIONS[name] for name in names}
                args = [arg for name in names for arg in ('--enable', name)]
                root = self.create(profile, f'{profile}-{count}', base | keys, *args)
                self.assertEqual(launcher['Campaign'].load(profile, root).choices, {'enable': names, 'disable': []})

    def test_preset_is_frozen_at_creation(self):
        names = [name for name in RESTORATIONS if name not in PATCH_ONLY]
        keys = {RESTORATIONS[name] for name in names}
        root = self.create('stock', 'frozen', STOCK | keys | {'combat music shuffle'},
                           '--preset', 'restored', '--enable', 'music-shuffle')
        self.assertEqual(json.loads((root / 'desktop-choices.json').read_text()),
                         {'enable': names + ['music-shuffle'], 'disable': []})
        launcher = runpy.run_path(str(LAUNCH))
        launcher['PRESETS']['restored'] += ('harm-limit',)
        loaded = launcher['Campaign'].load('stock', root)
        self.assertNotIn('harm limit', loaded.rules)
        self.assertIn('grenade caution', loaded.rules)
        command = ['stock', root, 'play', self.engine]
        self.cli(*command, '--preset', 'original', refusal='Unsupported campaign argument')
        before = self.engine.read_text()
        self.engine.write_text(before.replace('grenade caution', 'another feature'))
        self.cli(*command, refusal='Engine missing required profile features')
        self.engine.write_text(before)
        config = root / CONFIG
        config.write_text(config.read_text().replace('grenade caution=1', 'grenade caution=0'))
        self.cli(*command, refusal='Profile setting changed')

    def test_invalid_presets(self):
        root = self.work / 'invalid'
        for options, error in [('--preset foo', 'invalid choice'),
                               ('--preset original --preset enhanced', 'one preset'),
                               ('--preset restored --enable grenade-caution', 'Repeated'),
                               ('--preset enhanced --disable harm-limit --enable harm-limit', 'conflicting'),
                               ('--preset enhanced --disable harm-limit --disable harm-limit', 'Repeated'),
                               ('--preset restored --disable harm-limit', 'not enabled'),
                               ('--preset original --enable thorvald-spectacles', 'requires uap'),
                               ('--preset restored --enable mcpherson-reply', 'requires uap'),
                               ('--preset enhanced --enable level-cap-100', 'requires uap')]:
            self.cli('stock', root, 'create', self.kit, *options.split(), refusal=error)
            self.assertFalse(root.exists())
        self.cli('campaign', root, 'create', self.kit, '--preset', 'restored', refusal='legacy rules')
        self.assertFalse(root.exists())

    def test_original_files_only(self):
        for name, key in OPTIONS.items():
            root = self.create('stock', name, STOCK | {key}, '--enable', name)
            self.assertFalse((root / 'ce-mods').exists())
        self.create('stock', 'combined', STOCK | set(OPTIONS.values()),
                    *(arg for name in OPTIONS for arg in ('--enable', name)))
        (self.kit / 'Modules/Arcanum.patch0').unlink()
        self.cli('stock', self.work / 'new', 'create', self.kit, refusal='Missing data: modules/Arcanum.PATCH0')

    def test_media_case(self):
        (self.kit / 'DATA/Sound').mkdir(parents=True)
        (self.kit / 'Modules/Arcanum/MOVIES').mkdir(parents=True)
        root = self.create('stock', 'media', STOCK)
        self.assertTrue((root / 'data/sound').is_dir())
        self.assertTrue((root / 'modules/Arcanum/movies').is_dir())

    def test_ambiguous_case(self):
        duplicate = self.kit / 'tig.dat'
        if duplicate.exists():
            self.skipTest('case-insensitive filesystem')
        duplicate.touch()
        self.cli('stock', self.work / 'new', 'create', self.kit, refusal='Ambiguous data')

    def test_kit_contains_destination(self):
        for name in ('game', 'GAME'):
            alias = self.work / name
            if alias.exists():
                self.cli('stock', alias / 'sub' / 'new', 'create', self.kit, refusal='outside the data kit')
                self.assertFalse((self.kit / 'sub').exists())

    def test_relaunch_with_media_cache_and_finder_metadata(self):
        root = self.create('stock', 'restart', STOCK)
        command = ['stock', root, 'play', self.engine]
        module = root / 'modules/Arcanum'
        (module / '.DS_Store').touch()
        cache = module / 'TIGCache'
        cache.mkdir()
        (cache / 'extracted').touch()
        self.cli(*command)
        cache.rename(root / 'other')
        cache.symlink_to(root / 'other', target_is_directory=True)
        self.cli(*command, refusal='Unexpected loose override')
        cache.unlink()
        (module / '.DS_Store').unlink()
        (module / '.DS_Store').mkdir()
        self.cli(*command, refusal='Unexpected loose override')

    def test_extra_modules(self):
        root = self.create('stock', 'modules-test', STOCK)
        for name in ('Alternate', 'arcanum'):
            extra = root / 'modules' / name
            if not extra.exists():
                extra.mkdir()
                self.cli('stock', root, 'play', self.engine, refusal='Unexpected module')
                extra.rmdir()

    def test_settings_follow_engine_line_boundaries(self):
        root = self.create('stock', 'lines', STOCK | {'harm limit'}, '--enable', 'harm-limit')
        command = ['stock', root, 'play', self.engine]
        config = root / CONFIG
        text = config.read_bytes()
        config.write_bytes(text.replace(b'\n', b'\r\n'))
        self.cli(*command)
        config.write_bytes(text.replace(b'\nharm limit', b'\rharm limit'))
        self.cli(*command, refusal='Invalid setting')
        self.add_kit()
        (self.kit / 'ce-mods/simultaneous-turns/features.cfg').write_bytes(b'# note\rsimultaneous npc turns=1\n')
        self.cli('campaign', self.work / 'invalid', 'create', self.kit, refusal='Invalid setting')

    def test_invalid_choices(self):
        root = self.work / 'invalid'
        for choices, message in [('--enable debug-character-points', 'Unknown rule'),
                                 ('--enable uap-fixes', 'Unknown rule'),
                                 ('--enable level-cap-100', 'requires uap'),
                                 ('--enable extra-races', 'requires uap'),
                                 ('--enable main-line-fixes', 'requires uap'),
                                 ('--disable harm-limit', 'already off'),
                                 ('--enable harm-limit --disable harm-limit', 'conflicting'),
                                 ('--enable harm-limit --enable harm-limit', 'Repeated')]:
            self.cli('stock', root, 'create', self.kit, *choices.split(), refusal=message)
            self.assertFalse(root.exists())

    def test_mixed_rules_and_drift(self):
        self.add_kit()
        root = self.create('uap', 'mixed', UAP | {'follower casting', 'simultaneous npc turns'},
                           '--enable', 'follower-casting', '--enable', 'simultaneous-turns')
        self.assertFalse((root / 'ce-mods').exists())
        command = ['uap', root, 'play', self.engine]
        self.cli(*command, '--disable', 'follower-casting', refusal='Unsupported campaign argument')
        config = root / CONFIG
        before = config.read_text() + 'difficulty=2\n'
        config.write_text(before)
        self.cli(*command)
        for changed in (before.replace('follower casting=1', 'follower casting=0'), before + 'harm limit=1\n',
                        before + 'mod simultaneous-turns=1\n', before + 'debug character points=1\n'):
            config.write_text(changed)
            self.cli(*command, refusal='Profile setting changed')
        config.write_text(before)
        for path in (root / SAVES / 'profile.json', root / 'ce-mods.json', root / 'desktop-choices.json'):
            saved = path.read_text()
            path.write_text(saved.replace('follower casting', 'harm limit').replace('follower-casting', 'harm-limit'))
            self.cli(*command, refusal='Wrong or missing profile')
            path.write_text(saved)
        (root / 'desktop-choices.json').unlink()
        self.cli(*command, refusal='Wrong or missing profile')

    def test_uap_only_choices(self):
        self.add_kit()
        self.create('uap', 'levels', UAP | {'uap level cap 100'}, '--enable', 'level-cap-100')
        self.create('campaign', 'no-levels', CAMPAIGN - {'uap level cap 100'}, '--disable', 'level-cap-100')
        self.create('uap', 'race', UAP | {'uap race mod'}, '--enable', 'extra-races')
        self.create('uap', 'dialogue', UAP | {'mod main-line-fixes'}, '--enable', 'main-line-fixes')

    def test_opt_out_removes_overrides(self):
        self.add_kit()
        (self.kit / 'ArcanumXRaces.dat').unlink()
        bundle = self.kit / 'ce-mods/simultaneous-turns/features.cfg'
        bundle.write_text('simultaneous npc turns=1\nharm limit=1\n')
        self.cli('campaign', self.work / 'bad', 'create', self.kit, '--disable', 'extra-races',
                 refusal='Unexpected overrides')
        keys = CAMPAIGN - {'harm limit', 'mod simultaneous-turns', 'uap race mod'}
        root = self.create('campaign', 'reduced', keys, '--disable', 'harm-limit',
                           '--disable', 'simultaneous-turns', '--disable', 'extra-races')
        self.assertFalse((root / 'ce-mods/simultaneous-turns').exists())
        (root / 'ce-mods/main-line-fixes/proto').mkdir()
        self.cli('campaign', root, 'play', self.engine)
        (root / 'ce-mods/main-line-fixes/features.cfg').write_text('harm limit=1\n')
        self.cli('campaign', root, 'play', self.engine, refusal='changed its overrides')

    def test_interruptions_require_the_repaired_engine(self):
        root = self.create('stock', 'interrupt', STOCK | {'interrupted casts end'}, '--enable', 'interrupted-casts')
        self.engine.write_text(self.engine.read_text().replace('pending-cast-ownership', 'older'))
        self.cli('stock', root, 'play', self.engine, refusal='Engine missing required profile features')
        self.create('stock', 'original', STOCK)

    def test_engine_drift(self):
        self.add_kit()
        root = self.create('campaign', 'original', CAMPAIGN)
        command = ['campaign', root, 'play', self.engine]
        stub = self.engine.read_text()
        self.engine.write_text(stub.replace('simultaneous npc turns', 'other feature'))
        self.cli(*command, refusal='Engine missing required profile features')
        self.engine.write_text(stub.replace('default-off', 'default-on', 1))
        self.cli(*command, refusal='Review new engine defaults')


if __name__ == '__main__':
    unittest.main()
