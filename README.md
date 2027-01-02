# Arcanum CE: Community Fixes

A desktop engine for *Arcanum: Of Steamworks and Magick Obscura*. This is a **modified version** of [Alexander Batalov's Arcanum Community Edition](https://github.com/alexbatalov/arcanum-ce) with [zsogg's Combat engine and tests](https://github.com/zsogg/arcanum-ce.combat) and fixes from several other forks. [Source history and credits](history/README.md) · [Build checks](https://github.com/maxim/arcanum-ce/actions/workflows/ci-build.yml)

**Experimental, source only.** You need your own game. Start a new campaign in a separate folder. No game files, unofficial patches, mod packs or binaries are included. The [Miyoo Flip port](https://github.com/maxim/miyoo-flip-arcanum) uses this engine; you don't need the port to play on a computer.

## What changes

- Recover an interrupted save as a complete slot. Don't overwrite another slot just because there's a gap in the numbering. Return to the list after a damaged save.
- Let a fight finish when a door is waiting to close. Walk into range before using a salve. Keep ingredients when crafting fails. Don't duplicate a stack when the inventory changes during a quantity prompt.
- Stop missed shots at cover. They used to check a projectile handle instead of its map location, so a stray arrow could hit someone behind a closed door.
- Fix mistakes in the reimplementation and bugs in the original game. For example, visiting a shop no longer postpones its restock. **Stock means original data with engine fixes**, not a bug-for-bug replica.
- Choose [inferred fixes and gameplay changes](#optional-rules) separately when starting a campaign. Both are off by default on original data. This fork does not include the separate Combat Rebalance mod pack.

## Build

The best-tested path is Linux with GCC, X11 and Python 3.10 or newer. On Debian or Ubuntu, install the build tools and SDL development headers:

```sh
sudo apt-get install git cmake ninja-build build-essential pkg-config python3 \
  libasound2-dev libpulse-dev libx11-dev libxcursor-dev libxext-dev \
  libxi-dev libxrandr-dev libxss-dev libxtst-dev
git clone https://github.com/maxim/arcanum-ce.git
cd arcanum-ce
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_WAYLAND=OFF
cmake --build build --parallel 4 --target arcanum-ce
./build/arcanum-ce -features
```

CMake fetches SDL, SDL_mixer, fpattern and zlib on the first build. `-features` lists compiled switches and their defaults without opening the game. If XTEST headers aren't available, add `-DSDL_X11_XTEST=OFF` to the configure command. For offline builds, set `FETCHCONTENT_FULLY_DISCONNECTED=ON` and `FETCHCONTENT_SOURCE_DIR_` overrides for `SDL3`, `SDL3_MIXER`, `FPATTERN` and `ZLIB` to their unpacked sources.

- **macOS:** With Xcode command line tools, CMake and Ninja, use the same build commands without `-DSDL_WAYLAND=OFF`. This builds a plain executable, not an app bundle. Use the campaign launcher below.
- **Windows:** The build checks target MinGW-w64 GCC and Ninja, not MSVC. Use `-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++` instead of the SDL Wayland option. The Unix launcher below needs `fcntl`; a native Windows build check isn't a gameplay or save-safety test.
- **Limitations:** Don't count on Bink movies, full audio or the same power-loss protection on every platform. There is no installer. The inherited mobile project files and the two upstream READMEs are not supported setup instructions for this fork.

## Start playing on Linux or macOS

Use an unpacked, unmodified installation of the game, not the installer `.exe`. The tested English GOG 1.0.7.4 layout has `tig.dat`, `arcanum1.dat` through `arcanum4.dat`, `modules/Arcanum.dat` and `modules/Arcanum.PATCH0`. Capitalization can vary. Keep the installation available and unchanged: the launcher links to the large files rather than copying them. Treat it as read-only.

```sh
# Change this to the directory containing tig.dat.
game="$HOME/Games/Arcanum"
play="$HOME/Games/Arcanum-first-run"

# Run create once, using a new directory outside the installation and source tree.
tools/campaign stock "$play" create "$game"
# Run play each time, including the first time.
tools/campaign stock "$play" play "$PWD/build/arcanum-ce"
```

For a second campaign with a weaker Harm and more selective follower healing:

```sh
tools/campaign stock "$HOME/Games/Arcanum-second-run" create "$game" \
  --enable harm-limit --enable follower-healing
tools/campaign stock "$HOME/Games/Arcanum-second-run" play "$PWD/build/arcanum-ce"
```

### Optional rules

Choose your **data** first (`stock` or `uap`), then your **rules**. These are three layers: engine fixes consistent with the shipped game, fixes based on what the developers likely intended, and deliberate changes to how the game plays. The last two are independent opt-ins.

| `--preset` | What you get on top of your data |
|---|---|
| `original` (default) | Engine fixes only. |
| `restored` | Original plus the combat, dialogue, resurrection and ending repairs below. Thorvald's handover and McPherson's reply require the UAP kit. |
| `enhanced` | Restored plus a weaker Harm, more selective follower healing and casting, simultaneous NPC turns and, **only with UAP**, a level cap of 100. |
| `custom` | Start with Original and choose individual rules. |

```sh
# Use the inferred fixes without the rebalances.
tools/campaign stock "$HOME/Games/Arcanum-restored" create "$game" --preset restored
# Take the recommended gameplay changes but keep the original grenade decisions.
tools/campaign stock "$HOME/Games/Arcanum-enhanced" create "$game" \
  --preset enhanced --disable grenade-caution
```

Repeat `--enable NAME` or `--disable NAME` to adjust a preset at **creation**. Music, extra races and the dialogue bundle are separate choices. The launcher saves the exact selection, not a reference to future versions of a preset. Use the same data profile and directory to `play` without repeating the flags. Pick new rules in a new directory, not halfway through a save. `tools/campaign --help` lists the choices.

**Already playing?** Your saved choices stay as they were. That includes the first Restored preset (grenade caution alone) and the later ones without `willoughsby-fee`, `quest-handovers`, `agreed-prices` or `armor-class-once`. For a new game with an earlier selection, use `--preset custom` and `--enable` each name in the old campaign's `desktop-choices.json`.

**Why are these restorations optional?** These are inferences about intent, not claims that the original already worked this way.

- A wielded Throwing Dagger loses the intended victim and flies at a tile. Keeping the target lets the attack hit, like a directly aimed throw. This applies to enemies too.
- The search for an existing spell effect can accept another character's animation, hiding the effect or removing the wrong one. Check the owner even on the first slot. This affects visuals, not spell strength.
- If everyone left in the round must skip, the first actor in the new round can start twice. That's not two playable turns, but it can repeat AI decisions and overwrite a one-turn penalty. Let the round change start that actor just once.
- On a low-Intelligence path, Thorvald surrenders without handing over the spectacles. Use his existing handover action, not a new item or quest. The UAP kit's hotfixes make the strength check on this path work. This option doesn't change the check.

**Grenade caution.** The original game checks whether the thrower or a friend is too close, but gets a radius of zero for real grenades. We think the check was meant to use the spell's blast radius. With [this correction](https://github.com/javicacheiro/arcanum-ce/commit/fd42e59938f212b394ad00dd69c1fd5bfad9d48d) adapted from javicacheiro, an enemy may attack normally rather than hit an ally with a grenade. It changes neither damage nor friendly fire. A follower can also pass up a harmless throw near another follower. This is an inference, not a claim about how the game shipped.

| Choice | Effect |
|---|---|
| `grenade-caution` | Use the grenade's actual radius in the NPC safety check. |
| `throwing-daggers` | Keep the victim targeted when throwing a wielded dagger. |
| `spell-effects` | Display and remove spell effects on the right character. |
| `single-turn-start` | Start the first actor once after skipped turns. |
| `thorvald-spectacles` | Hand over the spectacles on surrender (UAP kit only). |
| `interrupted-casts` | Let a healer try again after an interruption. Keep a canceled cast from starting a later spell a second time and charging twice. |
| `launcher-blast` | In turns, include the Grenade Launcher's explosion in the shot. The two effects it triggers used to cost another 4 AP each and could fail at low AP. Other weapons keep their costs. |
| `mcpherson-reply` | Restore a rude reply in the UAP hotfixes. Four simultaneous race requirements made it impossible. It still costs 10 reaction. |
| `thorvald-question` | Ask Thorvald how to reach the Wheel Clan once it's marked, until he's explained it. The same flag used to have to be both set and clear. |
| `panarii-greeting` | Follow the low-Intelligence introduction to the Panarii acolyte's existing reply instead of a missing script line. |
| `willoughsby-reward` | If an Intelligence potion wears off mid-report, finish training on return without collecting the negotiation reward twice. |
| `loghaire-resurrection` | A successful resurrection clears the king's death flag for the ending. A failed attempt or reanimation doesn't. |
| `vollinger-resurrection` | Let Vollinger's existing post-resurrection dialogue run after he's raised, instead of vetoing the attempt while he's dead. |
| `shrouded-hills-ending` | If the bridge dispute is unresolved, use the game's unused narration and the town's ruins picture in the ending instead of a page of credits. |
| `willoughsby-fee` | If Willoughsby's criticism of a poor treaty offends you, his 3,000 gold still completes the quest, as it does for a polite diplomat. Otherwise you lose the experience and the ending leaves Caladon out. |
| `quest-handovers` | People take what you hand over and close the quest. Radcliffe keeps his ring, Randver rewards you for bringing Thorvald home, and D'ak Taan accepts a statue or poison you already have. Winde and Thrayne close the quest as failed once you tell them their man is dead. |
| `agreed-prices` | Hold both sides to an agreed price. **This makes a few things dearer.** Thorvald, Bens, Bingham, Almstead and Hallaway collect what you promised, and won't deal if you can't pay. Parnell no longer pays you to take his pelt, but does sell Gar at the price you settled on. Farad buys the same news once. |
| `armor-class-once` | Magic that changes armor class counts once, not twice. **Protection gets weaker, yours and your enemies'.** The Sword of Defense gives the 15 it promises instead of 30, Shield of Protection 10 instead of 20, and Blur Sight 30 instead of 60. Curses that take points off armor class are half as bad. |
| `harm-limit` | Limit Harm's initial damage roll to 30 instead of 40, before modifiers. |
| `simultaneous-turns` | Allow NPCs outside your party to act together in turn-based combat. |
| `follower-healing` | Prioritize injured allies and avoid ineffective heals. |
| `follower-casting` | Change spell choices and keep some fatigue in reserve. |
| `music-shuffle` | Shuffle area music during combat. |
| `level-cap-100` | Raise the cap from 50 to 100. Requires the extended UAP experience table. |
| `extra-races` | Enable the UAP race pack: Dark Elf, Ogre and Orc. |
| `main-line-fixes` | Mount the main quest dialogue corrections from Combat. |

### Optional patched data

`stock` needs only the original game. The other two profiles are for an **already assembled** Unofficial Arcanum Patch (UAP) 2.0.2 kit. Point `create` at that kit instead of the original installation. A UAP installer by itself isn't a kit. See the [archive, hotfix and bundle lists](tools/campaign). Missing files stop setup before the game starts.

- `uap` adds UAP compatibility, the patch archives and hotfixes, but no optional choices by default. UAP itself changes some rules, including throwing costs and unspent character points.
- `campaign` keeps the earlier eight choices: Harm limit, follower healing and casting, simultaneous turns, level 100, shuffled music, extra races and main-line fixes. It uses two Combat bundles and **no restorations by default**. It starts on Hard in turn-based mode with combat taunts. Use individual switches, not `--preset`, with this legacy profile. For example, `tools/campaign campaign "$HOME/Games/Arcanum-third-run" create "$kit" --disable harm-limit --disable simultaneous-turns` omits both changes even though the preset normally loads the simultaneous-turns bundle.

## Saves and compatibility

Each directory has its own `arcanum-desktop.cfg`, generated caches and `modules/Arcanum/SaveDesktop`. The launcher checks the game files selected, profile markers, feature overrides and executable layout. It prevents two launched games from writing the same campaign. It trusts your installation and generated caches; it doesn't authenticate the contents of archives. Running the executable directly bypasses these checks.

Keep backups. The engine **doesn't automatically import saves**. Plain CE cannot read the extra Area header used by Combat and this fork. Never test on your only copy. Don't mix generated data, old configs or handheld shutdown checkpoints between versions. Short save and cold-load tests aren't a guarantee that every campaign will work.

## Tests and reports

[CI](.github/workflows/ci-build.yml) builds from source without game data. `python3 tests/campaign_rules.py` exercises the launcher with empty stand-ins. For the engine tests, configure with `-DARCANUM_BUILD_TESTS=ON`, build the test targets and run each in an empty temporary directory as in CI. Some tests require GNU binutils and some allocator checks require a debug build.

For a real save and restart test on Linux with Xvfb and a read-only installation:

```sh
SDL_AUDIODRIVER=dummy xvfb-run -a -s '-screen 0 1024x768x24 -nolisten tcp' \
  python3 tests/campaign.py "$PWD/build/arcanum-ce" "$game" --stock-only
```

On Linux with GNU ld you can also build the `arcanum-cast-test` target. From a **disposable** stock or UAP campaign directory, run `PATH_TO_BUILD/tests/arcanum-cast-test -newgame:3 -deterministic=123 -nosound` with a display. It forces the interrupted-cast option for that run and drives spell interruptions in the game. Look for `Cast test passed`.

[Report problems here](https://github.com/maxim/arcanum-ce/issues), not to the upstream projects. Include your revision, operating system, game edition, profile, rule choices, steps, and what happened instead of what you expected. Don't upload game data, personal saves or unreviewed logs. A fix should include a regression test and credit the source of any borrowed code or idea.

## License

[Modified version notice](NOTICE) · [Sustainable Use License 1.0](LICENSE.md) · [Attribution and dependencies](history/README.md). Distribute only free of charge for non-commercial purposes, preserving notices and license terms. The engine license grants no rights to the game or third-party mods. This project is independent of the game's creators and the upstream projects.
