# dtSaver — Native `libDtSvc` 3D Wireframe Terrain HUD & ESPHamClock Screensaver Suite for CDE

Integrates directly with CDE's `dtsession` / `DtSaverGetWindows()` screensaver and screen-lock architecture:
- **`cde-saver-hud` (`dtSaver`)** — Retro 60 FPS Xlib 3D wireframe terrain flyover with live pitch/roll, compass, and thermal HUD (runs inside **Style Manager -> Screen** preview panes, full-screen lock, or `--window` mode).
- **`cde-hamclock-saver` + `cde-hamclock-mgr`** — Streams a boot-persistent headless `ESPHamClock` (`1600×960` `/dev/shm` framebuffer + interactive Unix socket input) as a zero-flicker CDE screensaver with staged `15m` saver / `20m` backlight dim / `30m` DPMS-off + `LockDisplay` power management.

## Installation

```bash
./install.sh
```
