# ZH 2.0 fork: keeping upstream merges painless

This fork tracks **TheSuperHackers/GeneralsGameCode** (`origin/main`). We pull in their fixes all the time, so every change here is written to cause as few merge conflicts as possible. These rules apply to every ZH 2.0 change: Spec Ops, AI, campaign hub, movement and so on.

## 1. Branches

- `origin/main`: upstream, never committed to.
- `zero-hour-2.0`: our **integration branch**, the ZH 2.0 trunk. Feature branches come off it and merge back into it.
- Feature branches (`movement-smoothing`, the campaign hub, AI phases, …) live in their own worktrees or clones (for example `<dev>\GGC-movement`), never in a shared checkout.
- **Upstream comes in by merge, not rebase.** Several feature branches are based on `zero-hour-2.0`, so rewriting it would orphan them:
  ```
  git fetch origin
  git merge-tree --write-tree --name-only origin/main zero-hour-2.0   # dry run: lists conflicting files, if any
  git merge origin/main                                                 # on zero-hour-2.0, clean working tree
  ```
  Merge upstream often, ideally weekly. Small merges are easy; a hundred-commit gap is not.
- Commits stay local; nothing is pushed unless the user asks.

## 2. Keep upstream files' diffs tiny

Conflicts only happen in files that both sides change, so:

- **Put the logic in new files.** Upstream can't conflict with files it doesn't have. Examples: `ChallengeTour.cpp`/`.h`, or a future `AIMapAnalysis.cpp`, `CampaignHub.cpp`.
- **Touch upstream files only with short hooks.** Ideally one call, `if (zh2Something()) return;`, or one guarded block.
- **Tag every hook** with a searchable comment: `// ZH2: <why>` (older code uses `// ChallengeOps:`; both are fine). `git grep -n "ZH2:\|ChallengeOps:"` then lists every place we touched upstream code.
- **Never reformat, re-indent, rename, reorder or "clean up" upstream code**, not even a typo fix next to a hook. Real upstream bugs go upstream as a PR, or get a separate tiny commit.
- **Add at the edges.** New members go at the end of a class, new functions at the end of a file or right after the function they hook, and new CMake sources in their own commented block. Don't insert between lines that upstream is busy changing.
- **Don't edit code upstream is refactoring right now** (check `git log origin/main -- <file>`). Hook from a caller instead.
- **Headers:** avoid adding members to widely-included or precompiled headers (`GlobalData.h`, `FramePacer.h`, …). They conflict more and force full rebuilds. Prefer file-static state, a side table, or a small new header.
- **Generals vs Zero Hour:** change `GeneralsMD/` and `Core/` only. Touch `Generals/` only when a shared Core change won't compile without it.

## 3. Switches, not replacements

- **No off switches for our improvements.** Installing ZH 2.0 means wanting its improvements, so never add a setting that only turns a ZH 2.0 feature off or brings back the old behaviour. Examples of what not to add: `AINoCheats = no`, `NativeRefreshRender = no`, `CampaignHub = no`.
- **Settings are only for real preferences**, such as the game speed, camera heights or a target refresh rate. Those are values a player would pick differently (`ChallengeGameSpeedFPS`, `CameraMaxHeight`, `CameraDefaultHeight`).
- A **technical fallback** is fine when required data is missing, for example the hub falling back to the old menu when its `.wnd` isn't installed. Such a fallback is not a user setting.
- For A/B testing or finding which change caused a bug, compare against the user's untouched `generalszh.exe` or an older build. Don't ship toggles for it.
- **Prefer data to code:** INI, WND, CSF and maps belong in the mod archives (built by `ChallengeOps_mod\build.py` in the game folder), not in engine code.
- Compatibility with vanilla (retail multiplayer, replays, saves, the retail exe) is not a goal of this fork; see `DEVELOPMENT.md` section 0. Where it costs nothing, don't break it, and try to keep third-party mods working.

## 3a. Removing and modernising code

ZH 2.0 may remove dead or deprecated code and replace old parts with modern ones (C++20, the standard library, modern Windows/Direct3D APIs, GameNetworkingSockets for multiplayer). That pulls against rule 2, so:

- **Remove only what is really dead or truly replaced.** Show it: no callers (`git grep`), no INI/script/map reference, nothing a mod is known to use.
- **Check upstream first.** If TheSuperHackers are removing or modernising the same code (`git log origin/main -- <path>`, their open PRs), wait for theirs or send ours upstream as a PR.
- **Big replacements go behind a new seam,** not as edits sprinkled across upstream files. Example: the GameNetworkingSockets transport is a new module (`ZH2Net*` or similar) that the old transport interface calls into. Delete the old code in a separate commit once nothing uses it.
- **One removal per commit** (`refactor:` or `chore:`), never mixed with feature work, so a merge conflict can be resolved by redoing or dropping just that commit.
- Weigh the gain against the merge cost: a dead file nobody touches costs nothing to keep.

## 4. Commits

- One feature or fix per commit, conventional prefix (`feat:`, `fix:`, `refactor:`). Never mix hook changes with unrelated upstream-file edits.
- Keep CRLF line endings and the repo style. The build is modern MSVC (C++20, `win32` preset) since 2026-12-04; the VC6 build no longer has to work, so ZH2 code may use modern C++.
- If you ever build with VC6 again (`<dev>\build_zh_vc6.ps1`): after editing a precompiled header, delete `build\vc6-weekly\**\cmake_pch.cxx.pch` before building.
- **The VC6 ninja build has no header dependency tracking** (`build.ninja` has no `deps = msvc`). Changing a class layout in any header (adding or removing a member) does not recompile the files that include it, which leaves stale objects that read fields at the wrong offsets. On 2026-11-29 this hid every health bar, because `ScriptEngine::m_fade` moved.
  - Don't add members to upstream classes; that's rule 2 anyway.
  - If you must change a header layout, delete the `*.obj` files under `build\vc6-weekly\GeneralsMD\Code\GameEngine*\CMakeFiles\` and rebuild everything. (The win32 build tracks headers.)

## 5. Current footprint (2026-11-29)

21 files, about 1,500 added lines. Most of it is in new files (`ChallengeTour.*`) and in `ChallengeMenu.cpp`, which upstream rarely touches. The rest are hooks of a few lines each. Upstream `main` was 18 commits ahead, and the test merge was **clean**.

Possible clean-up: move the Nation Tour UI code out of `ChallengeMenu.cpp` (+770 lines) into its own `ChallengeTourMenu.cpp`, leaving only hooks in the upstream file.

## Related

- AI roadmap: `ZH2_AI_Roadmap.md` in the game folder (`<game>`).
