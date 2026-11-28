# TypeLens

Enhanced keystroke visualizer for Windows. Lets you easily display your
keystrokes while recording screencasts, with statistics, shortcut tracking,
keycaps and an ANSI 104 heatmap.

Based on KeyCastOW by Brook Hong.

* small footprint, portable, only depends on Windows system DLLs
* plenty of settings for keystroke display
* hotkey to show or hide the on-screen display (sounds and statistics keep running)
* statistics: per-key counts, shortcuts, hourly chart, per-app totals, CSV export
* optional keyboard and mouse sound themes

## build

  msbuild /p:platform=win32 /p:Configuration=Release

The executable is written to `Release\typelens.exe`.

## License

MIT License

Based on KeyCastOW, Copyright (c) 2014 Brook Hong.