# AGENTS.md

Project notes for coding agents. The full notes (in Traditional Chinese) are in [CLAUDE.md](CLAUDE.md);
the shared rules for every project here are in the parent folder's `CLAUDE.md`.

- A C++ Win32 + WebView2 app: `build.ps1` -> `out\batch-rename.exe`; `build.ps1 -Test` runs `tests/core_test.cpp`.
- `src/ui.html` is the whole window and works out every new name; its pure section is tested by `node tests/core.test.js`.
- `src/main.cpp` reads files (dialogs, drops via `postMessageWithAdditionalObjects`, the command line) and renames
  them in two steps (temporary name, then the new one), never overwriting; `undo.txt` keeps the last rename.
- `nameProblem` (page) and `core::NameProblem` (C++) must agree; their tests share the same cases.
- Real-exe tests: `--data <temp folder> <paths>`, then drive the page over CDP; pass JSON to node as base64 from PowerShell 5.1.
- Every word is in `WORDS.en` and `WORDS['zh-TW']` (page) and `kEnglish` / `kChinese` (main.cpp).
- UI language: English and Traditional Chinese, following Windows, switchable.
- Features, rules, files and the page <-> app messages: [docs/PLAN.md](docs/PLAN.md).
