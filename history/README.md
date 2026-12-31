# Arcanum CE: Community Fixes — source history

This is a **modified version**. See [NOTICE](../NOTICE) and [Sustainable Use License 1.0](../LICENSE.md). This independent Git fork retains Alexander Batalov's history and imports the engine changes from zsogg's separately rooted Combat history. The contributors and notices of both upstreams apply. No game data or optional mod packs come with it. The [current instructions](../README.md) supersede the historical READMEs.

## Import manifest

| Source | Revision | Local result |
| --- | --- | --- |
| Alexander Batalov and contributors, [Arcanum Community Edition](https://github.com/alexbatalov/arcanum-ce) | `a7ff41b300ef712f0e7d088183a3d08957110cdd` | Actual parent and history, including the original README. |
| zsogg, [Arcanum CE Combat](https://github.com/zsogg/arcanum-ce.combat) | `37dddcb67b2719643639859add77f925f5321fd8` through `1c8c5d985e8eb4af7b506bd24f1aee80bb705228` | `f608c7b2ea80e28ee8e909298be061057565c317`. One source import; [Combat's README and credits](Combat.md) are the original, **not** installation instructions for this tree. |
| Max Chernyak and credited donors, [borrowed/series](https://github.com/maxim/miyoo-flip-arcanum/blob/b4a7ad798d1aaf3201637ff3d6cba85db9f40f1a/borrowed/series) | `b4a7ad798d1aaf3201637ff3d6cba85db9f40f1a` | 40 commits in file order through `5b970f5895f257a5f095512feb1ccf601dea191d`. |
| Max Chernyak, [fixes/series](https://github.com/maxim/miyoo-flip-arcanum/blob/b4a7ad798d1aaf3201637ff3d6cba85db9f40f1a/fixes/series) | same pin | 17 commits in file order through `f079803b54b9421ace400936180da80e525d2b7a`. |

The two histories start separately. In `CMakeLists.txt`, `cmake`, `src`, `first_party`, `third_party` and `tests` the Combat root's names and blobs exactly equal CE's at the parent. The executable bits don't match. Import just those six paths at the Combat tip (549 files, 417 changes), normalize all to 100644, and verify every blob against Combat. Preserve CE's own platform files as inherited, not tested targets. Exclude Combat packaging, CI, tools, media and rule packs. The upstream README stored in Combat equals the parent's. All three license files have Git blob `2b66da9e6ee6b7f85abf2fcd1b2ea07a1a4da9bb`.

Combat `f3417a30e0c474615af3fffb5b45ee6c97c726b3` is r6 source; `fcbec00e00100a313e628730b59b0252571c55c3` adds packages. [Max Chernyak's refund fix](https://github.com/zsogg/arcanum-ce.combat/commit/736eef09cb23e25fd585afb363c7179c5b11fc71) is in the tip once. To trace a line attributed to the aggregate import, use `git -C COMBAT blame 1c8c5d98 -- PATH` and read that original commit, including co-author trailers. To trace a later change, `git log --reverse --format=fuller f608c7b2..f079803b` maps one-to-one to the two series, with their authors, rationale, reporter and donor addresses. Mail patches have zeroed From hashes; the pinned series, not those hashes, are the source of record.

The borrowed work includes contributions by Artem Sylchuk (lu4nik), Christophe Domergue, ginkokun, adraenor, Vsevolod Lahutin (xojltoh) and annechay. See the [donor inventory](https://github.com/maxim/miyoo-flip-arcanum/blob/b4a7ad79/THIRD-PARTY.md), including the [licensed Renaissance source](https://github.com/adraenor/arcanum-modern/blob/9e370473/source/LICENSE.md). Preserve each credit when separating a patch. The `// Flip` comments in some portable fixes describe their origin, not a device dependency.

## Reproduce the imported baseline

With Bash, Git, Perl, tar, a configured Git identity and the three source repositories available locally (bare is fine):

```sh
history/replay /path/to/ce /path/to/combat.git /path/to/patches /new/empty-name
```

The destination **must not exist**. The script uses pinned objects, not working files or branches. It creates no remote. The expected final Git **tree** is `0a54e768421c04c4ff2391280341069aec9d7d97`. Commit IDs vary with committer and time. Local desktop work starts *after* that tree. Compare later Combat updates against the imported tip, not Alex's history. Never run both portable series again on an updated desktop revision.

Desktop dependencies are pinned in `third_party/*/CMakeLists.txt`: SDL 3.4.8 and SDL_mixer 3.2.2 (Sam Lantinga and contributors), zlib 1.3.2 (Jean-loup Gailly and Mark Adler), and fpattern 1.9.1 (David R. Tribble, packaged by Alexander Batalov). See the respective license files in [third_party](../third_party/). These use the zlib license (SDL, SDL_mixer and zlib) and MIT license (fpattern). The engine license covers neither the game nor any mod data. This project provides source only. Before distributing binaries review the actual linked dependencies, including bundled codecs, platform code and runtime libraries, and provide all required notices.
