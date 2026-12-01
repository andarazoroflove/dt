# dtTask — Native OSF/Motif Always-On-Top Task & Hung Program Manager for CDE

Instant-launch (`<30 ms`) C11 and OSF/Motif 2.3 `Ctrl+Alt+Delete` Task Manager for the Common Desktop Environment (`dtwm`).

## Highlights
- **Genuine X11 Root-Stack Always-On-Top** — Raises above borderless/override-redirect fullscreen Wine games and auto-clamps geometry even inside `640×480` / `800×600` XRandR modes.
- **Window-to-PID Correlation** — Maps live X11 windows (`_NET_WM_PID`, `WM_NAME`, `WM_CLASS`, and Wine `.exe` titles) to `/proc` CPU% and RSS memory with sticky selection across live refreshes.
- **Hung Game & Display Recovery** — Includes **End Task** (`WM_DELETE_WINDOW` + `SIGTERM`), **Force Kill (`-9`)**, **Click Window to Kill** (`XKillClient` crosshair picker), and **Reset Wine & Screen** (`wineserver -k` + native XRandR mode restoration).

## Installation

```bash
./install.sh
```
