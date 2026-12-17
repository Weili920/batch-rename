A fix for files at the top of a drive.

- Files right in a drive's root (such as `E:\photo.JPG` on a USB stick) can now be renamed when only the case changes, or when they take a name another file in the list gives up (swaps, renumbering). Before, Rename refused them with "A file with this name appeared in the folder".

**To run:** download `batch-rename.exe` and open it; nothing to install. To update, close the app and replace the old exe: the settings, the last rules and Undo are kept in `%LOCALAPPDATA%\BatchRename`. Windows SmartScreen may warn about an unknown publisher because the exe isn't signed: click "More info", then "Run anyway".
