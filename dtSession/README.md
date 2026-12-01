# dtSession — Native X11 / `LD_PRELOAD` CDE Session & Window Manager Integration Pack

Low-level C11 / Xlib / `libDtSvc` session enhancements for daily-driving CDE (`dtsession` & `dtwm`) on modern Linux workstations:
- **`libdtterm_smartclip.so`** — `LD_PRELOAD` shim adding smart `Ctrl+C` (copies when text is selected, sends `SIGINT` otherwise) and `Ctrl+V` X11 `CLIPBOARD` paste to stock `/usr/dt/bin/dtterm`.
- **`libdtsession_lockwake.so`** — `LD_PRELOAD` shim for `dtsession` that automatically wakes DPMS-powered-off displays on input while locked.
- **`cde-restart-wm` & `cde-apply-layout`** — Debounced zero-dialog `_DtWmRestartNoConfirm()` helper and ToolTalk `DtWsm` workspace configurator.
- **`vscode-cde` + `vscode-cde-wm`** — Event-driven `_MOTIF_WM_HINTS` frame enforcer giving Visual Studio Code native 3D beveled Motif resize borders and titlebars under `dtwm`.
- **`dtwmrc.sample` & `sessionetc.sample`** — Reference CDE root menu, `Ctrl+Alt+Delete` keybinding, and session startup configuration.

## Installation

```bash
./install.sh
```
