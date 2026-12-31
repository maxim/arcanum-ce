# Arcanum desktop prototype

**Modified version** of [Arcanum Community Edition](UPSTREAM-README.md) by Alexander Batalov and [Arcanum CE Combat](history/Combat.md) by zsogg. See [NOTICE](NOTICE), [license](LICENSE.md) and [source history](history/README.md). Those upstream READMEs describe other builds. This local prototype requires your own game. It is not a release or an installer.

The engine runs without handheld code. Fixes come first; deliberate balance changes are opt-in. A classic-data run still has engine and quest fixes, so it isn't a retail reference. Combat's save format is **not** readable by plain CE. Use a fresh profile and copies of saves, never a live game folder. Don't point a game launcher or a handheld at this repository.

## Linux ARM64

Tested with GCC 12, CMake 3.25, Ninja, X11 and SDL 3.4.8. Point `deps` at unpacked dependency sources (`sdl3`, `sdl3_mixer`, `fpattern`, `zlib`); see [versions](history/README.md). Use actual SDL source, not a directory of library binaries. `build` must be outside this tree. From this directory:

```sh
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS='-fsigned-char -fno-strict-aliasing' -DCMAKE_C_STANDARD_LIBRARIES=-lm \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DSDL_X11_XTEST=OFF -DSDL_WAYLAND=OFF \
  -DFETCHCONTENT_SOURCE_DIR_SDL3="$deps/sdl3" \
  -DFETCHCONTENT_SOURCE_DIR_SDL3_MIXER="$deps/sdl3_mixer" \
  -DFETCHCONTENT_SOURCE_DIR_FPATTERN="$deps/fpattern" \
  -DFETCHCONTENT_SOURCE_DIR_ZLIB="$deps/zlib"
cmake --build "$build" --parallel 4
```

The original expects signed `char`. For the C tests configure another build with `-DARCANUM_BUILD_TESTS=ON` and add `-fkeep-static-functions -fno-ipa-reference-addressable` to the GCC flags. Run `tests/arcanum-tests` and `tests/arcanum-script-tests` from that build by absolute path in separate temporary working directories with `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. Release skips debug allocator checks. Native macOS and Windows aren't verified. Linux skips Bink movies.

## Separate campaigns

`tools/campaign` needs Python 3.10+ on a Unix filesystem. Use a **read-only**, unpacked local kit. Each campaign gets its own new directory, generated maps and prototypes, `arcanum-desktop.cfg` and `modules/Arcanum/SaveDesktop`. Archives and optional sound/movie directories link back to the kit, so keep it mounted and unchanged. The tool never imports saves. It refuses to create over an existing directory.

```sh
tools/campaign stock /new/campaign create /path/to/kit
tools/campaign stock /new/campaign play "$build/arcanum-ce"
```

Use the same profile name each time. Start a different directory to change rules:

| Profile | Inputs and rules |
| --- | --- |
| `stock` | `tig.dat`, `arcanum1.dat`–`arcanum4.dat`, `modules/Arcanum.dat` and `modules/Arcanum.PATCH0`. No UAP or bundles. Body-spell turn-end fix, logging and in-memory scratch enabled. |
| `uap` | Also the assembled UAP 2.0.2 archives, hotfix patches and six loose corrections named in `tools/campaign`. UAP compatibility changes some rules. No race pack or optional rebalance. |
| `campaign` | Also the race pack, main-line fixes and simultaneous turns bundles, music shuffle, follower healing and casting, level cap 100 and Harm's initial damage ceiling of 30. Starts on Hard in turns with combat taunts. No Combat Rebalance. |

`play` locks the folder for one writer and checks the build's paths, switches, bundle overrides, file layout and campaign markers. Changes to difficulty and other ordinary options persist. The launcher isn't a content verifier: it trusts the kit and generated caches. It doesn't validate the history of a save copied in by hand. The engine records flags and the profile in new saves. Run through the launcher: starting the executable directly bypasses profile checks and locking. Don't move private resume tickets, caches or settings between builds.

## Integration test

On a disposable Linux machine with Xvfb and the read-only assembled kit, set `TMPDIR` to scratch space and run:

```sh
SDL_AUDIODRIVER=dummy xvfb-run -a -s '-screen 0 1024x768x24 -nolisten tcp' \
  python3 tests/campaign.py "$build/arcanum-ce" /path/to/kit
```

Optional `--backup /read-only/backup` tests a four-slot backup from the `campaign` ruleset, one group at a time. `--other-layout /path/to/other/engine` checks refusal of a build with the same feature table but different paths. The test starts separate processes for saving and loading, reads the resulting save archives and checks the original inputs. It's a short compatibility check, not a playthrough.
