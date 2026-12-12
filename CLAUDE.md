# ZH 2.0 fork of GeneralsGameCode

This checkout is a personal fork ("Zero Hour 2.0") that keeps merging upstream TheSuperHackers/GeneralsGameCode.
Start with `ZH2/DEVELOPMENT.md`: project layout, the user's preferences, build/install/debug steps, known engine gotchas and the feature list.
Before changing code, read and follow `ZH2/FORK_GUIDELINES.md`. In short:
- logic goes in new files; upstream files only get short hooks tagged `// ZH2:`
- never reformat upstream code
- no settings that turn our improvements off; Options.ini keys only for real preferences such as speed, camera or refresh rate
- upstream comes in by merge, never rebase

Upstream's general agent notes are in `.github/copilot-instructions.md`.

Build: modern MSVC, 32-bit, via `ZH2\tools\build_zh.ps1`. Never overwrite the user's `generalszh.exe`; the test exe is `generalszh_test.exe`, and it's installed only after the user approves, with the game closed. Commit only when asked; push only when the user says so.
