# batch-rename

A small Windows app that renames many files at once and shows every new name before anything
changes. Find and replace (with regular expressions), number files, name photos by the date they
were taken, change the case, and undo the last rename. The interface is in English or Traditional
Chinese (批次改檔名), following Windows.

- **One exe, nothing installed.** About 310 KB, using the WebView2 that ships with Windows 11.
- **See it first.** Each file's new name is in the list as you type the rules; names that would
  clash with each other or with a file already in the folder, and names Windows refuses, are
  marked and left alone.
- **Rules that combine.** Find and replace (plain text or a regular expression, with or without
  the extension), then a name template with `{name}`, `{n}` (a number), `{date}`, `{modified}` and
  `{folder}`, then the case of the name and of the extension.
- **Photos by date.** `{date}` is when a JPEG or TIFF photo was taken (from its EXIF), or else when
  the file was last changed; number files in that order.
- **Safe.** Nothing is ever overwritten, names can be swapped or change only in case, and **Undo**
  takes the last rename back, even after the app was closed.

## Use

1. Download `batch-rename.exe` from [Releases](../../releases) and run it.
2. Drop files or folders on the window (or use **Add files** / **Add folders**).
3. Type the rules on the left and watch the new names on the right. Untick files to leave them
   out; the × on a row removes it from the list.
4. Press **Rename**. If something isn't right, **Undo**.

Examples: find `IMG_` and replace with `Holiday ` turns `IMG_0042.jpg` into `Holiday 0042.jpg`; the
template `{date} {n}` with the order "By photo date" gives `2025-06-07 001.jpg`,
`2025-06-07 002.jpg`...; a regular expression `^(\w+)-(\w+)$` replaced with `$2-$1` swaps two parts
of a name.

The settings (the gear) have the language and whether adding a folder adds its subfolders' files
too. To send files from File Explorer, put a shortcut to the exe in the Send to folder
(`shell:sendto`); starting it with paths while it's open adds them to the open window.

Windows SmartScreen may warn about an unknown publisher the first time, because the exe isn't
signed. Click "More info", then "Run anyway".

The settings, the last rules and what Undo needs are in `%LOCALAPPDATA%\BatchRename`. To uninstall,
delete the exe and that folder.

**Requirements:** Windows 10 or 11 (x64) with the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
Windows 11 already has it.

## How it works

The page works out the new names; the app reads the files (sizes, dates, the EXIF date from the
first 256 KB of a photo, the other names in each folder) and renames them in two steps: each file
first gets a temporary name, then its new one, so swaps work and a file that appeared in the
meantime is never replaced (that file keeps its old name instead). More in
[docs/PLAN.md](docs/PLAN.md).

## Build

You need Visual Studio 2022 or later, or just the Build Tools, with the
**Desktop development with C++** workload. Then run:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # out\batch-rename.exe
powershell -ExecutionPolicy Bypass -File build.ps1 -Test  # tests of src\core.h
node tests/core.test.js                                   # tests of the page's logic
```

The script downloads the WebView2 SDK from nuget.org into `third_party\` the first time. The icon
is drawn by `tools\make-icon.ps1`.
