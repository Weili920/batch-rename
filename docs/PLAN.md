# batch-rename — plan

Batch Rename renames many files at once. Files come from drops, the Add dialogs or the command
line; rules (find and replace, a name template, numbers, dates, case) give each one a new name,
shown next to the old one before anything happens; Rename does it, without ever overwriting a
file, and Undo takes the last rename back.

## v0.1 (2026-12-17)

### Window
- Opens centered at 1100×700 CSS px the first time (shrunk to fit the work area), then where it
  was last closed (maximized too). Minimum 720×480; under 900 px the header buttons show only
  their icons.
- One copy at a time: starting it again (with paths or without) brings the open window forward and
  adds the paths there.
- Browser behavior is off: no F5, Ctrl+F/P/R/G/U or zoom, no DevTools, links never navigate the
  window, only text fields get a context menu. Files dropped on the window are added, not opened.

### Adding files
- **Add files** (the Open dialog, many at once), **Add folders** (the folder picker, many at once),
  dropping files and folders anywhere on the window, or paths on the command line (Send to).
- A folder adds the files in it; with the setting on, the files of its subfolders too (not through
  links or junctions). Files already in the list aren't added again. At most 20000 files an add.
- For each file the app reads its size, when it was last changed and, for `.jpg .jpeg .jpe .jfif
  .tif .tiff`, when it was taken: the EXIF DateTimeOriginal, else DateTimeDigitized, else
  DateTime, from the first 256 KB. It also reads every name in each folder, to see clashes.

### Rules (applied in this order)
1. **Find and replace**: every match of the text, ignoring case unless **Match case**; with
   **Regular expression** it's a JavaScript regular expression (with `$1`, `$&`... in the
   replacement). It works on the name without its extension, unless **Include the extension**. A
   regular expression with a mistake is shown in red and nothing can be renamed.
2. **New name**: a template; `{name}` is the name after step 1, `{n}` a number (**Start at**,
   **Step**, **Digits**, padded with zeros), `{date}` when a photo was taken or else last changed,
   `{modified}` when the file was last changed, `{folder}` the name of its folder. **Date format**:
   `2026-12-17`, `20261217`, `2026-12-17 14.30.05`, `20261217_143005` or `2026-12`. The chips under
   it put a token where the cursor is.
3. **Case**: the name as it is, lowercase, UPPERCASE or Title Case; the extension as it is,
   lowercase or uppercase.
- **Order**: as added, by name (numbers in names count as numbers), by photo date, by date changed
  or by size. It decides the numbers and the order of the list.
- **Reset all rules**. The rules are kept for next time.

### The list
- Each file: a checkbox (unticked files keep their name and get no number), the current name with
  its folder, the new name, and a × to remove it from the list. The header checkbox ticks or
  unticks all. **Clear list** empties it.
- The new name is blue when it changes; gray "Unchanged" or "Left out"; red with the reason when it
  can't be done:
  - another file in the same folder would get the same name (names compared without case);
  - a file with that name is already in the folder (and isn't one of the list giving it up);
  - Windows refuses the name: empty, a character from `\ / : * ? " < > |` or a control character,
    a space or dot at the end, CON PRN AUX NUL COM1–9 LPT1–9 (with or without an extension), or
    over 255 characters.
  A file that can't be renamed keeps its name, which may stop another file from taking it: the
  list settles that before showing.
- The summary counts the files, those to rename and the problems. Only the first 1000 rows are
  drawn; all files are renamed.

### Rename and undo
- **Rename N files** renames the files marked blue. Each first gets a temporary name in its folder
  (`~rename-<n>-<i>.tmp`), then its new name, so names can be swapped or change only in case. Nothing
  is overwritten: if a file with the new name appeared since, the file goes back to its old name
  and the row says why (also "the file is gone", "access denied", "another app is using the file").
- The list follows the new names; a note says how many were renamed.
- **Undo** (after a confirmation) renames the files of the last rename back the same way. It is
  kept in `undo.txt`, so it works after the app was closed; what couldn't be taken back stays there
  for another try.

### Settings (the gear)
- **Language**: same as Windows (the first of the preferred languages: Traditional Chinese for
  zh-Hant/TW/HK/MO, else English), English or 繁體中文.
- **Adding a folder adds the files in its subfolders too** (off).
- A tip about Send to; the version and the license.

### Files
- `%LOCALAPPDATA%\BatchRename`: `settings.txt` (`lang`, `subfolders`), `state.json` (the rules, as
  the page writes them), `undo.txt` (a line a file: `new path<TAB>old path`), `window.bin` (the
  window's place) and WebView2's cache. Nothing is written next to the exe.

### Test switches
- `--data <folder>`: everything is kept there, and it runs alongside a normal copy.

### Page ↔ app messages
- Page to app (strings): `ready`, `lang:<auto|en|zh-TW>`, `subfolders:<0|1>`, `addFiles`,
  `addFolders`, `addPaths:<JSON array of paths>`, `refresh:<JSON array of folders>`,
  `rename:<JSON array of [path, new name]>`, `undo`, `save:<state.json>`, `quit`; and `drop` sent
  with `postMessageWithAdditionalObjects`, the dropped files attached.
- App to page (JSON, field `t`): `boot` (`lang`, `ui`, `version`, `subfolders`, `test`, `undo`: how
  many files Undo would rename, `state`), `added` (`files`: `path`, `folder`, `name`, `size`,
  `modified`, `taken`; `siblings`: folder -> names; `capped`), `renamed` and `undone` (`results`:
  `from`, `to`, `error`; `undo`; `siblings`), `siblings` (`siblings`).
