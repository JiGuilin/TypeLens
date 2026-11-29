# Reddit 稿件（r/software、r/opensource、r/Windows 等）

**Posting notes**: many subs restrict self-promotion. Read the rules first, disclose that
you are the author, and post in one sub first instead of cross-posting everywhere on the
same day.

---

**Title**: TypeLens – open-source keystroke visualizer for Windows with local usage stats

**Body**:

I record screencasts and tutorials, and viewers can never see which shortcuts I press.
I used KeyCastOW for a while, but it felt dated, so I rewrote and extended it as
**TypeLens** (MIT licensed, based on KeyCastOW by Brook Hong).

What it does:

- Draws your keystrokes on screen with keycap styling, fonts, colors, position and fade
  timings; also shows Ctrl/Alt/Shift/Win combos, mouse clicks and wheel
- `Ctrl + Alt + B` (or the tray menu) hides the on-screen display while sounds and
  statistics keep running, which is handy for quiet recordings
- Usage statistics: today / this week / this month / all time, key counts, shortcut
  ranking, mouse clicks and wheel, active time, WPM, hourly chart, ANSI 104 heatmap,
  per-app totals (process name only), CSV export and retention settings

Privacy: statistics stay local. The optional update check only contacts GitHub; no telemetry. Statistics are stored locally next to the exe
(`typelens.stats`) and never include typed text, key order, or window titles. Injected
input (automation, remote sessions) and auto-repeat are ignored.

Other details:

- Portable, single exe, no .NET or VC++ runtime required
- Windows 7 SP1 and later, 32/64-bit
- Installer (per-user, no admin rights) or portable zip

Source: https://github.com/JiGuilin/TypeLens
Download: https://github.com/JiGuilin/TypeLens/releases/latest

The binary is not code signed yet, so SmartScreen may show "unknown publisher" on first
run. Feedback and feature requests are welcome in the issue tracker.

(I'm the author. Happy to answer questions about the statistics format or the build.)