<div align="center">

# `dt` — Modern Workstation Application Suite for CDE

**Forty-seven cohesive, native-feeling desktop applications crafted for the Common Desktop Environment (CDE) on Linux & UNIX. Built to spite the do-nothing wanker asshats in #CDE on libera.chat.**

<p>
  <img src="assets/screenshots/hero-collage.png" alt="dt CDE Application Suite Showcase" width="100%" />
</p>

<p>
  <a href="#quick-start--installation"><b>Quick Install</b></a> •
  <a href="#application-directory"><b>All 47 Apps</b></a> •
  <a href="#cde-palette--front-panel-architecture"><b>Palette Architecture</b></a> •
  <a href="./LICENSE"><b>MIT License</b></a>
</p>

</div>

---

## Overview

The **`dt` suite** brings essential modern capabilities — **20+ native C11 / OSF Motif 2.3 / Xlib workstation applications and daemons** (`dtMail`, `dtCalendar`, `dtTerm`, `dtCalc`, `dtTask` `Ctrl+Alt+Del` manager, embedded Front Panel `dtTray`, `dtAudio` PipeWire/ALSA mixer, `dtWifi`, `dtBluetooth`, `dtVPN` WireGuard oscilloscope, `dtPower`, `dtDrives` + Netlink automounter, `dtShot`, `dtNotify` D-Bus daemon, `dtOSK` focus-safe keyboard, `dtPen`, `dtRotate` + IIO auto-rotate daemon, `dtSensors` artificial horizon HUD, `dtWWAN` 4G LTE/GPS deck, `dtPerf` SGI/Sun perfmeter, `dtSaver` 3D terrain & ESPHamClock savers, plus `dtwine-frame`/`dtwine-scale` and `dtSession`/`dtSubpanel` `LD_PRELOAD` companions), a complete in-process LibreOfficeKit 25.2 office suite (`dtWrite`, `dtSheets`, `dtSlides`), a Wacom XInput2 stylus legal pad (`dtPad`), atomic Bing backdrops (`dtWallpaper`), Apple Podcasts, MS Paint & GStreamer studios, TLS IRC, fillable PDFs, BitTorrent transfers, and a full HF/SDR/NOAA radio & DSP test bench (`dtRadio`, `dtScope`, `dtDecoder`, `dtRadar`, `dtSat`, `dtLog`, `dtMaps`, `dtDeck`, `dtSys`, `dtNet`) — straight to the **Common Desktop Environment (`dtwm`)** without sacrificing the crisp 3D beveled ergonomics, spatial speed, or warm ivory reading wells of 1990s UNIX workstations.

Every application lives in **its own self-contained directory** with its source code, multi-size CDE XPM icon set (`.pm`, `.l.pm`, `.m.pm`, `.s.pm`, `.t.pm`), CDE `DtDts` action/datatype definitions, Front Panel subpanel control (`.fp`), and standalone `install.sh`.

---

## Application Directory

| Icon | Folder | Purpose | CDE Panel Location |
| :---: | :--- | :--- | :--- |
| <img src="assets/icons/dtmail.png" width="32" height="32" alt="dtMail" /> | **[`dtMail/`](./dtMail/)** | **Native OSF/Motif 2.3 Microsoft 365 & Mail Client** | `Front Panel / Mail` |
| <img src="assets/icons/dtcalendar.png" width="32" height="32" alt="dtCalendar (`dtcm`)" /> | **[`dtCalendar/`](./dtCalendar/)** | **Native OSF/Motif 2.3 Calendar & Microsoft 365 Companion** | `Front Panel Date / Calendar (`Dtcm`)` |
| <img src="assets/icons/dtterm.png" width="32" height="32" alt="dtTerm" /> | **[`dtTerm/`](./dtTerm/)** | **Multi-Tab Native OSF/Motif 2.3 & `libDtTerm` Terminal Emulator** | `Utilities Subpanel` |
| <img src="assets/icons/dtpod.png" width="32" height="32" alt="dtPod" /> | **[`dtPod/`](./dtPod/)** | **Apple Podcasts Directory Browser, Subscriber & Streaming Player** | `Utilities Subpanel` |
| <img src="assets/icons/dtpaint.png" width="32" height="32" alt="dtPaint" /> | **[`dtPaint/`](./dtPaint/)** | **Classic MS Paint Ribbon Studio with Universal Image Format Support** | `Utilities Subpanel` |
| <img src="assets/icons/dtplay.png" width="32" height="32" alt="dtPlay" /> | **[`dtPlay/`](./dtPlay/)** | **VLC-Style Music & Movie Player with 60-Second Clip Studio** | `Utilities Subpanel` |
| <img src="assets/icons/dtirc.png" width="32" height="32" alt="dtIRC" /> | **[`dtIRC/`](./dtIRC/)** | **Full-Featured Libera.Chat TLS IRC Client with Cream mIRC Palette** | `Utilities Subpanel` |
| <img src="assets/icons/dtpics.png" width="32" height="32" alt="dtPics" /> | **[`dtPics/`](./dtPics/)** | **Universal Image Viewer, 1-Click Magic Color & Photo Markup Studio** | `Utilities Subpanel` |
| <img src="assets/icons/dtnotes.png" width="32" height="32" alt="dtNotes" /> | **[`dtNotes/`](./dtNotes/)** | **Multi-Tab Rich Text (`.rtf`), Markdown (`.md`) & Code Editor** | `Utilities Subpanel` |
| <img src="assets/icons/dtreader.png" width="32" height="32" alt="dtReader" /> | **[`dtReader/`](./dtReader/)** | **CDE PDF Document Viewer & Interactive AcroForm Editor** | `Utilities Subpanel` |
| <img src="assets/icons/dtzip.png" width="32" height="32" alt="dtZip" /> | **[`dtZip/`](./dtZip/)** | **Drag-and-Drop Archive Manager for CDE** | `Utilities Subpanel` |
| <img src="assets/icons/dtwine.png" width="32" height="32" alt="dtWine" /> | **[`dtWine/`](./dtWine/)** | **Classic Windows Game & Application Prefix Manager for CDE** | `Utilities Subpanel` |
| <img src="assets/icons/dtupdate.png" width="32" height="32" alt="dtUpdate" /> | **[`dtUpdate/`](./dtUpdate/)** | **All-in-One Debian (`apt-get`) & CDE Application Rebuild Manager** | `Utilities Subpanel` |
| <img src="assets/icons/dtradio.png" width="32" height="32" alt="dtRadio" /> | **[`dtRadio/`](./dtRadio/)** | **Vintage HF/Shortwave (`0–30 MHz`), Ham Repeater, NOAA, Emergency & Space Receiver** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtscope.png" width="32" height="32" alt="dtScope" /> | **[`dtScope/`](./dtScope/)** | **Hybrid Vintage Tektronix CRT + Digital Storage Oscilloscope, FFT & Tone Generator** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtdecoder.png" width="32" height="32" alt="dtDecoder" /> | **[`dtDecoder/`](./dtDecoder/)** | **Live CW/Morse, RTTY, SAME/EAS, SSTV & HF Weather-Fax (`WEFAX`) Audio Decoder** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtradar.png" width="32" height="32" alt="dtRadar" /> | **[`dtRadar/`](./dtRadar/)** | **NWS NEXRAD Doppler, GOES-18/16 Satellite & NOAA Solar/HF Propagation Console** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtsat.png" width="32" height="32" alt="dtSat" /> | **[`dtSat/`](./dtSat/)** | **NORAD / ISS / Amateur Radio Satellite Pass, Sky-Dome & Live Doppler Tracker** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtlog.png" width="32" height="32" alt="dtLog" /> | **[`dtLog/`](./dtLog/)** | **Ham QSO & SWL Station Logbook (`ADIF`) with Great-Circle Rotor Beam Compass** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtmaps.png" width="32" height="32" alt="dtMaps" /> | **[`dtMaps/`](./dtMaps/)** | **GridTracker-Style PSKReporter & Live Multi-Mode FT8 Propagation Atlas** | `Utilities Subpanel` |
| <img src="assets/icons/dtdeck.png" width="32" height="32" alt="dtDeck" /> | **[`dtDeck/`](./dtDeck/)** | **Vintage 4-Track Simul-Sync Reel/Cassette Studio with Ballistic VU Meters & 10-Band EQ** | `Utilities Subpanel` |
| <img src="assets/icons/dtsys.png" width="32" height="32" alt="dtSys" /> | **[`dtSys/`](./dtSys/)** | **Vintage Analog Needle Gauge & SGI/Sun Strip-Chart Hardware Telemetry Console** | `Utilities Subpanel` |
| <img src="assets/icons/dtnet.png" width="32" height="32" alt="dtNet" /> | **[`dtNet/`](./dtNet/)** | **SunNet/SGI-Style Analog Network Throughput Gauges & Visual World Traceroute Radar** | `Utilities Subpanel` |
| <img src="assets/icons/dtcalc.png" width="32" height="32" alt="dtCalc" /> | **[`dtCalc/`](./dtCalc/)** | **Native OSF/Motif RPN, Algebraic, Scientific, RF & 64-Bit LED Programmer Calculator** | `Utilities Subpanel` |
| <img src="assets/icons/dtdeluge.png" width="32" height="32" alt="dtDeluge" /> | **[`dtDeluge/`](./dtDeluge/)** | **Transmission-Style BitTorrent & Magnet Client in CDE OSF/Motif Livery** | `Utilities Subpanel` |
| <img src="assets/icons/dtwrite.png" width="32" height="32" alt="dtWrite" /> | **[`dtWrite/`](./dtWrite/)** | **CDE Workstation Word Processor (LibreOffice Writer Clone — Office 365, ODT, WordPerfect & AbiWord)** | `Utilities Subpanel` |
| <img src="assets/icons/dtsheets.png" width="32" height="32" alt="dtSheets" /> | **[`dtSheets/`](./dtSheets/)** | **CDE Workstation Spreadsheet & Charting Suite (LibreOffice Calc Clone — 500+ Formulas, XLSX, Lotus 1-2-3, SYLK & dBASE)** | `Utilities Subpanel` |
| <img src="assets/icons/dtslides.png" width="32" height="32" alt="dtSlides" /> | **[`dtSlides/`](./dtSlides/)** | **CDE Presentation Studio & Fullscreen Presenter (LibreOffice Impress Clone — PPTX, ODP, Keynote & HTML5)** | `Utilities Subpanel` |
| <img src="assets/icons/dtpad.png" width="32" height="32" alt="dtPad" /> | **[`dtPad/`](./dtPad/)** | **Fullscreen Wacom Stylus Ruled Legal Pad, Vector Shapes & Multi-Page PDF Notebook** | `Utilities Subpanel` |
| <img src="assets/icons/dttask.png" width="32" height="32" alt="dtTask" /> | **[`dtTask/`](./dtTask/)** | **Native C11 / OSF Motif 2.3 Always-On-Top `Ctrl+Alt+Delete` Task & Hung Program Manager** | `Utilities / Root Menu` |
| <img src="assets/icons/dttray.png" width="32" height="32" alt="dtTray" /> | **[`dtTray/`](./dtTray/)** | **Native X11/Motif Embedded CDE Front Panel System Tray & Live CPU/RAM Perfmeter** | `Front Panel Switch` |
| <img src="assets/icons/dtaudio.png" width="32" height="32" alt="dtAudio" /> | **[`dtAudio/`](./dtAudio/)** | **Native C11 / OSF Motif 2.3 PipeWire & Multi-Channel ALSA Audio Mixer** | `Utilities / Tray` |
| <img src="assets/icons/dtwifi.png" width="32" height="32" alt="dtWifi" /> | **[`dtWifi/`](./dtWifi/)** | **Native C11 / OSF Motif 2.3 Wi-Fi Scanner & NetworkManager (`nmcli`) Applet** | `Utilities / Tray` |
| <img src="assets/icons/dtbluetooth.png" width="32" height="32" alt="dtBluetooth" /> | **[`dtBluetooth/`](./dtBluetooth/)** | **Native C11 / OSF Motif 2.3 BlueZ (`bluetoothctl`) Discovery, Audio & HID Manager** | `Utilities / Tray` |
| <img src="assets/icons/dtvpn.png" width="32" height="32" alt="dtVPN" /> | **[`dtVPN/`](./dtVPN/)** | **Native C11 / OSF Motif 2.3 WireGuard (`wg0`) Tunnel Applet & Live Strip-Chart** | `Utilities / Root Menu` |
| <img src="assets/icons/dtpower.png" width="32" height="32" alt="dtPower" /> | **[`dtPower/`](./dtPower/)** | **Native C11 / OSF Motif 2.3 Battery, Power Profile & ALS Auto-Backlight Manager** | `Utilities / Tray` |
| <img src="assets/icons/dtdrives.png" width="32" height="32" alt="dtDrives" /> | **[`dtDrives/`](./dtDrives/)** | **Native C11 / OSF Motif 2.3 Removable USB/SD Mounter & `AF_NETLINK` Automounter** | `Utilities Subpanel` |
| <img src="assets/icons/dtshot.png" width="32" height="32" alt="dtShot" /> | **[`dtShot/`](./dtShot/)** | **Native C11 / Xlib Crosshair Region Screenshot & Vector Arrow/Box Markup Studio** | `Utilities Subpanel` |
| <img src="assets/icons/dtnotify.png" width="32" height="32" alt="dtNotify" /> | **[`dtNotify/`](./dtNotify/)** | **Native C11 / OSF Motif 2.3 D-Bus Desktop Notification Daemon (`org.freedesktop.Notifications`)** | `Session Daemon` |
| <img src="assets/icons/dtosk.png" width="32" height="32" alt="dtOSK" /> | **[`dtOSK/`](./dtOSK/)** | **Focus-Safe Native C11 / OSF Motif 2.3 On-Screen Keyboard (`XTestFakeKeyEvent`)** | `Utilities Subpanel` |
| <img src="assets/icons/dtpen.png" width="32" height="32" alt="dtPen" /> | **[`dtPen/`](./dtPen/)** | **Native C11 / OSF Motif 2.3 Wacom Digitizer Tuner & Vector Ink Scratchpad** | `Utilities Subpanel` |
| <img src="assets/icons/dtrotate.png" width="32" height="32" alt="dtRotate" /> | **[`dtRotate/`](./dtRotate/)** | **Native C11 / OSF Motif 2.3 XRandR, Wacom & IIO Accelerometer Auto-Rotation Manager** | `Utilities / Root Menu` |
| <img src="assets/icons/dtsensors.png" width="32" height="32" alt="dtSensors" /> | **[`dtSensors/`](./dtSensors/)** | **Native C11 / OSF Motif 2.3 Artificial Horizon, Tilt-Compensated Compass & Thermal HUD** | `Utilities Subpanel` |
| <img src="assets/icons/dtwwan.png" width="32" height="32" alt="dtWWAN" /> | **[`dtWWAN/`](./dtWWAN/)** | **Native C11 / OSF Motif 2.3 4G LTE Cellular Modem, SMS & GNSS/GPS Field Deck** | `Radio Apps Subpanel` |
| <img src="assets/icons/dtperf.png" width="32" height="32" alt="dtPerf" /> | **[`dtPerf/`](./dtPerf/)** | **Native C11 / OSF Motif 2.3 SGI `gr_osview` / Sun `perfmeter` Workstation Monitor** | `Utilities / Tray` |
| <img src="assets/icons/dtsaver.png" width="32" height="32" alt="dtSaver" /> | **[`dtSaver/`](./dtSaver/)** | **Native C11 `libDtSvc` 3D Wireframe Terrain HUD & `/dev/shm` ESPHamClock Screensavers** | `Style Manager -> Screen` |
| <img src="assets/icons/dtwallpaper.png" width="32" height="32" alt="dtWallpaper" /> | **[`dtWallpaper/`](./dtWallpaper/)** | **Atomic Zero-Flicker Daily Bing Workspace Backdrop Engine & Motif Archive Browser** | `Utilities / Root Menu` |

---

## CDE Palette & Front Panel Architecture

1. **Dynamic OSF/Motif Palette Synchronization:** At launch, every app queries `xrdb` / Xrm for the active CDE `ColorPalette` (such as `Crimson.dp`, `Broica.dp`, `Alpine.dp`, or `Default.dp`) from `~/.dt/palettes` or `/usr/dt/palettes`, binding its 3D beveled chrome (`#AEB2C3`), selection highlight, warm cream sunken reading wells (`#FFF7E9`), and subtle vintage **greenbar** alternating list rows (`#EEF4DB`) automatically.
2. **Authentic Multi-Size XPM Icons:** Each folder ships `48×48` (`.l.pm` / `.pm`), `32×32` (`.m.pm`), `24×24` (`.s.pm`), and `16×16` (`.t.pm`) transparent X11 Pixmap icons for crisp rendering across the Front Panel, subpanels, `dtfile`, and minimized `dtwm` desktop icons.
3. **Scoped `DtDts` File Associations:** File double-click actions (`dtPics` for images, `dtPlay` for audio/video, `dtReader` for PDFs, `dtNotes` for RTF/Markdown/text, `dtZip` for archives, `dtDeluge` for `.torrent` & `magnet:`, `dtCalendar` for `.ics` invites) register cleanly inside `~/.dt/types/`.
4. **Multi-Column Subpanels & Centered Front Panel ([`dtSubpanel/`](./dtSubpanel/)):** Ships a lightweight `LD_PRELOAD` `dtwm` companion (`libdtwm_subpanel_cols.so` + `dtwm-wrapper`) that automatically splits tall subpanels (such as **Utilities**) into balanced two-column grids that never overlap the main Front Panel, while keeping the Front Panel locked bottom-center across **Restart Workspace Manager**.
5. **Session & Window-Manager `LD_PRELOAD` Companions ([`dtSession/`](./dtSession/)):** Ships C11/Xlib shims and helpers including `libdtterm_smartclip.so` (smart `Ctrl+C`/`Ctrl+V` X11 `CLIPBOARD` integration for stock `/usr/dt/bin/dtterm`), `libdtsession_lockwake.so` (automatic DPMS display wake on CDE lock prompt), `cde-restart-wm` (`_DtWmRestartNoConfirm`), `cde-apply-layout` (ToolTalk `DtWsm` workspace configurator), and `vscode-cde-wm` (event-driven 3D beveled Motif window frame enforcer for VS Code under `dtwm`).

---

## Quick Start & Installation

### System Dependencies (Debian / Ubuntu)

```bash
sudo apt update
sudo apt install -y \
  build-essential libmotif-dev libx11-dev libxt-dev libxpm-dev libpng-dev libxss-dev libxrender-dev libxtst-dev libdbus-1-dev \
  python3 python3-gi python3-gi-cairo gir1.2-gtk-3.0 gir1.2-gdkpixbuf-2.0 \
  gir1.2-gstreamer-1.0 gir1.2-gst-plugins-base-1.0 gstreamer1.0-plugins-good \
  gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav \
  gir1.2-webkit2-4.1 gir1.2-gtksource-4 gir1.2-evince-3.0 \
  libreoffice-core libreoffice-writer libreoffice-calc libreoffice-impress abiword \
  python3-pil python3-numpy python3-requests imagemagick p7zip-full
```

*(Note: `dtMail`, `dtCalendar`, `dtTerm`, and `dtCalc` also link against `/usr/dt/include` and `/usr/dt/lib` from a standard CDE installation.)*

### Install All 47 Applications

```bash
git clone https://github.com/andarazoroflove/dt.git
cd dt
./install-all.sh
```

Or install any individual application from its own directory:

```bash
cd dtPod && ./install.sh
```

After installing, reload the CDE Workspace Manager (**Workspace Menu -> Restart Workspace Manager**) so the Front Panel **Utilities**, **Mail**, and **Radio Apps** subpanels pick up all new icons.

---

## <img src="assets/icons/dtmail.png" width="40" height="40" align="absmiddle" alt="dtMail icon" /> dtMail

**Folder:** [`./dtMail/`](./dtMail/) &nbsp;•&nbsp; **Front Panel:** `Mail Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif (`libXm` / `libDtWidget`) • Python 3 Graph Sync • WebKit2GTK Reading Pane

A classic three-pane workstation mail client written in C and OSF/Motif 2.3 that binds dynamically to your active CDE color palette. Features zero-config Microsoft 365 browser sign-in (OAuth 2.0 + 2FA), an SQLite3 local message cache, vintage greenbar alternating message rows, an embedded HTML reading pane via X11 window reparenting, attachment chips, and 1-click RSVP integration with `dtCalendar`.

<p align="center">
  <img src="assets/screenshots/dtmail.png" alt="dtMail running under CDE dtwm" width="880" />
</p>

### Highlights
- **Dynamic CDE Palette Binding** — Reads `*ColorPalette` (`Crimson.dp`, `Broica.dp`, etc.) for 3D beveled Motif chrome, warm ivory wells (`#FFF7E9`), and subtle greenbar row shading (`#EEF4DB`), plus an optional Dark Motif toggle.
- **Zero-Config Microsoft 365 OAuth 2.0 + 2FA** — Sign in via WebKit2GTK (`cde-mail-webauth`) and sync folders, subfolders, and messages over Microsoft Graph v1.0.
- **Embedded HTML Reading Pane** — Safely renders HTML emails (JavaScript disabled) inside the bottom-right Motif `XmDrawingArea` with synchronized `Ctrl++` / `Ctrl+-` font scaling.
- **Meeting Invitation Banner** — Detects `.ics` and Exchange calendar invites with inline **Accept / Tentative / Decline** actions synchronized directly with `dtCalendar`.

```bash
cd dtMail && make && ./install.sh
```
---

## <img src="assets/icons/dtcalendar.png" width="40" height="40" align="absmiddle" alt="dtCalendar (`dtcm`) icon" /> dtCalendar (`dtcm`)

**Folder:** [`./dtCalendar/`](./dtCalendar/) &nbsp;•&nbsp; **Front Panel:** `Front Panel Date / Calendar (`Dtcm`)` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif (`libXm` / `libDtWidget`) • Python 3 Graph Calendar Engine

A drop-in native OSF/Motif replacement for stock CDE `dtcm` that shares OAuth 2.0 credentials seamlessly with `dtMail`. Displays interactive Month, Week, and Day schedules, supports creating and editing events with attendees, handles incoming `.ics` meeting invitations, and syncs bi-directionally with Microsoft 365.

<p align="center">
  <img src="assets/screenshots/dtcalendar.png" alt="dtCalendar (`dtcm`) running under CDE dtwm" width="880" />
</p>

### Highlights
- **Front Panel `Dtcm` Integration** — Launches directly when clicking the CDE Front Panel date/calendar icon.
- **Shared Microsoft 365 Sync** — Reuses `dtMail`'s OAuth2 token store (`~/.config/cde-mail/`) with file-locked automatic refresh.
- **Full Appointment & Attendee Editor** — Create, update, delete, and RSVP (`Accept`, `Tentative`, `Decline`) to meetings.
- **`.ics` File Import** — Double-click any `.ics` invitation in `dtfile` to import or inspect it directly.

```bash
cd dtCalendar && make && ./install.sh
```
---

## <img src="assets/icons/dtterm.png" width="40" height="40" align="absmiddle" alt="dtTerm icon" /> dtTerm

**Folder:** [`./dtTerm/`](./dtTerm/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif (`libXm`) • CDE `libDtTerm` (`DtCreateTerm`)

A multi-tab upgrade to CDE's classic `dtterm` that embeds genuine `DtCreateTerm` terminal widgets inside a 3D beveled Motif tab deck. Preserves authentic CDE terminal emulation, scrollbars, fonts, and palette resources while adding 1-click tab management and built-in smart clipboard shortcuts.

<p align="center">
  <img src="assets/screenshots/dtterm.png" alt="dtTerm running under CDE dtwm" width="880" />
</p>

### Highlights
- **Multi-Tab Motif Deck (`+ New Tab` / `Ctrl+Shift+T`)** — Open additional tabs that automatically inherit the active tab's working directory (`/proc/<pid>/cwd`), switch with `Ctrl+Tab` / `Alt+1`–`Alt+9`, and right-click tabs to **Duplicate**, **Rename**, or **Close Other Tabs**.
- **Built-in Smart Clipboard** — `Ctrl+C` copies selected text to `CLIPBOARD` and clears the highlight (or sends normal `^C` `SIGINT` when nothing is selected); `Ctrl+V` pastes from `CLIPBOARD`.
- **Dynamic CDE Palette & Retro Themes** — Syncs with your active CDE palette (`Crimson.dp`, `Broica.dp`, etc.) and switches instantly between **CDE Palette**, **Dark Workstation**, **Green Phosphor**, and **Amber Phosphor**, plus `[A-]`/`[A+]` (`Ctrl+-`/`Ctrl++`) font zoom.

```bash
cd dtTerm && ./install.sh
```
---

## <img src="assets/icons/dtpod.png" width="40" height="40" align="absmiddle" alt="dtPod icon" /> dtPod

**Folder:** [`./dtPod/`](./dtPod/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • GStreamer 1.0 • Cairo • Public iTunes API

A full-featured Apple Podcasts browser, subscription manager, and audio player requiring zero login or API keys. Search by show title, artist/creator, or browse the Apple Top 25 chart, subscribe to favorite shows, inspect high-resolution show and episode artwork, read formatted show notes, stream instantly, or right-click any episode to download it for offline listening.

<p align="center">
  <img src="assets/screenshots/dtpod.png" alt="dtPod running under CDE dtwm" width="880" />
</p>

### Highlights
- **Public Apple Podcasts API + RSS Engine** — Search shows, hosts, and artists or load Top Charts with zero account login.
- **Subscriptions & OPML Support** — Subscribe/unsubscribe in one click (`~/.config/dtpod/subscriptions.json`), plus OPML import and export.
- **High-Res Cover Artwork Cache** — Asynchronous disk/memory artwork cache rendering thumbnails in show lists and a `136×136` sunken Motif header frame.
- **Right-Click `Save Episode As...`** — Download episodes in the background with live progress, or stream directly with `-15s`/`+30s` skip and `0.75×`–`2.0×` playback speed.

```bash
cd dtPod && ./install.sh
```
---

## <img src="assets/icons/dtpaint.png" width="40" height="40" align="absmiddle" alt="dtPaint icon" /> dtPaint

**Folder:** [`./dtPaint/`](./dtPaint/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • Pillow • GdkPixbuf • ImageMagick

A faithful CDE clone of classic MS Paint upgraded to open and save every modern and vintage image format supported by `dtPics`. Combines the iconic MS Paint Ribbon workflow — selection modes, brushes, 20 geometric shapes, flood fill, Color 1 / Color 2 mouse buttons, and draggable canvas resize handles — with authentic CDE beveled chrome and custom vector tool icons.

<p align="center">
  <img src="assets/screenshots/dtpaint.png" alt="dtPaint running under CDE dtwm" width="880" />
</p>

### Highlights
- **Universal Image I/O** — Opens and exports `.png`, `.jpg`, `.bmp`, `.gif`, `.heic`, `.avif`, `.jxl`, `.webp`, `.tiff`, `.svg`, `.ico`, `.icns`, `.ppm`, `.xpm`, `.tga`, and `.psd`.
- **Full MS Paint Toolkit** — Rectangular & Free-Form Lasso selection (with **Transparent Selection** background keying), Cut/Copy/Paste floating selections, Pencil, Flood Fill, Text Box, Eraser (Color 2), Eyedropper, and Magnifier.
- **6 Brushes & 20 Geometry Shapes** — Round, Square, Calligraphy `/` & `\`, Airbrush Spray, and Marker brushes; Line, 2-step bendable Bezier Curve, Oval, Rounded Rect, Polygons, 4-way Arrows, 4/5/6-Point Stars, Speech Callout, Heart, and Lightning Bolt.
- **Seamless Workflow** — Integrated directly with `dtPics` and CDE Screenshot via **Open with dtPaint**, plus 30-step Undo/Redo.

```bash
cd dtPaint && ./install.sh
```
---

## <img src="assets/icons/dtplay.png" width="40" height="40" align="absmiddle" alt="dtPlay icon" /> dtPlay

**Folder:** [`./dtPlay/`](./dtPlay/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • GStreamer 1.0 (`playbin` + `gtksink` + `x264enc`)

A streamlined CDE music and movie player supporting `.wav`, `.mp3`, `.m4a`, `.m4v`, `.flac`, `.mp4`, `.mov`, `.avi`, `.mpeg`, `.mkv`, `.webm`, `.ogg`, and `.opus`. Opens to `~/Music` in `dtMail`'s signature greenbar directory browser (with `..` parent folder navigation), switches to a native video or retro 20-band spectrum stage on double-click, goes borderless fullscreen, and includes a 1-click **Make a Clip** snippet studio.

<p align="center">
  <img src="assets/screenshots/dtplay.png" alt="dtPlay running under CDE dtwm" width="880" />
</p>

### Highlights
- **Greenbar `~/Music` Browser** — Browse `~/Music` or navigate anywhere via `..` and quick folder shortcuts; double-click to play and click **`◀ Back to List`** anytime.
- **Borderless Full Screen (`F11` / `F`)** — Uses `_MOTIF_WM_HINTS` decoration removal + fullscreen state for edge-to-edge cinema playback in `dtwm` with auto-revealing bottom controls.
- **`✂ Make a Clip` (60s Snippet Studio)** — Captures up to 60 seconds of audio or video starting from the moment you press the button and opens it in a second **dtPlay Clip Studio** window to trim `Start`/`End` further or **Save Clip As**.
- **Default CDE Media Handler** — Registers `DtDts` and XDG MIME associations for double-clicked audio and video files.

```bash
cd dtPlay && ./install.sh
```
---

## <img src="assets/icons/dtirc.png" width="40" height="40" align="absmiddle" alt="dtIRC icon" /> dtIRC

**Folder:** [`./dtIRC/`](./dtIRC/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Python `ssl` Socket Engine • RFC 1459 / IRCv3 SASL

A full-featured CDE IRC client pre-wired to connect to `irc.libera.chat:6697` over TLS. Features saved NickServ credentials (`0600` permissions) with SASL PLAIN and customizable `IDENTIFY` commands, a left-hand ranked channel user list with right-click Operator actions, a directly editable top channel topic bar, cream-adapted mIRC colors, and instant font zoom buttons.

<p align="center">
  <img src="assets/screenshots/dtirc.png" alt="dtIRC running under CDE dtwm" width="880" />
</p>

### Highlights
- **Libera.Chat TLS & Saved NickServ Auth** — Supports both IRCv3 `SASL PLAIN` during connection and saved `/msg NickServ IDENTIFY` templates + a 1-click **`✔ Identify`** toolbar button.
- **Left-Hand Ranked User List & Right-Click Op Menu** — Sorts `~`, `&`, `@`, `%`, `+` ranks on the left; right-click any nick for **Op/Deop**, **Voice/Devoice**, **Half-Op**, **Kick**, **Ban (`*!*@host`)**, **Kick + Ban**, **Quiet/Unquiet (`+q`/`-q`)**, **WHOIS**, **PM**, and **CTCP**.
- **Top Editable Channel Topic Bar** — View and update the active channel's `TOPIC` directly from the top entry bar.
- **Cream-Refactored mIRC Colors & `[A−]`/`[A＋]` Zoom** — Full mIRC `00`–`99` color/bold/italic/underline parser tuned for high contrast on CDE's `#FFF7E9` cream background, plus 1-click text scaling (`8pt`–`26pt`) and complete `/command` support.

```bash
cd dtIRC && ./install.sh
```
---

## <img src="assets/icons/dtpics.png" width="40" height="40" align="absmiddle" alt="dtPics icon" /> dtPics

**Folder:** [`./dtPics/`](./dtPics/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • Pillow • GdkPixbuf • ImageMagick

A fast CDE image viewer and quick photo editor supporting modern mobile and web formats (HEIC/HEIF, AVIF, JPEG-XL, WebP, animated GIF, SVG, PSD, TIFF, PNG, JPEG, XPM). Includes rule-of-thirds cropping, rotation/skew straightening, 1-click Magic Color auto-enhancement, callout arrows/boxes/text stamps, and 1-click handoff to `dtPaint`.

<p align="center">
  <img src="assets/screenshots/dtpics.png" alt="dtPics running under CDE dtwm" width="880" />
</p>

### Highlights
- **Broad Format Decoding** — Natively views static and animated `.gif`/`.webp`, iPhone `.heic`, `.avif`, `.jxl`, `.svg`, `.psd`, `.ico`, `.xpm`, and standard raster formats.
- **1-Click Magic Color & Manual Levels** — Outlier-safe percentile white balance, adaptive gamma shadow lift, vibrancy, and unsharp clarity.
- **Quick Callouts & Geometry** — Interactive Crop with rule-of-thirds guides, Skew/Straighten preview dialog, Pen, Highlighter, Arrow, Box, and outlined Text overlays.
- **Direct `Open with dtPaint` Button** — Jump straight from viewing/cropping into full pixel editing in `dtPaint`.

```bash
cd dtPics && ./install.sh
```
---

## <img src="assets/icons/dtnotes.png" width="40" height="40" align="absmiddle" alt="dtNotes icon" /> dtNotes

**Folder:** [`./dtNotes/`](./dtNotes/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 • GtkSourceView 4 • WebKit2GTK Live Markdown Preview

A modern replacement for stock `dtpad` styled for CDE. Supports multi-tab editing, native Rich Text Format (`.rtf`) reading and writing with bold/italic/underline/font colors, side-by-side Markdown (`.md`) live preview, and syntax-highlighted plain text and source files.

<p align="center">
  <img src="assets/screenshots/dtnotes.png" alt="dtNotes running under CDE dtwm" width="880" />
</p>

### Highlights
- **Native `.rtf` Serializer & Parser** — Edit formatted Rich Text documents without heavyweight office suites.
- **Live Markdown Split Preview** — Toggle a live CDE-themed WebKit2 preview pane while writing `.md` documentation.
- **GtkSourceView 4 Engine** — Line numbers, undo/redo, find & replace, and syntax highlighting in warm CDE cream wells.

```bash
cd dtNotes && ./install.sh
```
---

## <img src="assets/icons/dtreader.png" width="40" height="40" align="absmiddle" alt="dtReader icon" /> dtReader

**Folder:** [`./dtReader/`](./dtReader/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 • EvinceDocument 3.0 & EvinceView 3.0 (Poppler)

A crisp, fast PDF viewer and fillable form editor for CDE powered by Poppler/Evince. Supports page thumbnails and document outlines, full-text search, rotation, printing, and direct on-page editing and atomic saving of interactive PDF AcroForm fields.

<p align="center">
  <img src="assets/screenshots/dtreader.png" alt="dtReader running under CDE dtwm" width="880" />
</p>

### Highlights
- **Interactive Fillable PDF Forms** — Click directly into PDF text fields, checkboxes, radio buttons, and dropdowns and save cleanly (`Ctrl+S` / `Ctrl+Shift+S`).
- **Sidebar Thumbnails & Outline Index** — Navigate long technical manuals and specifications effortlessly.
- **Native Print & Search** — Integrated GTK/CUPS printing and instant highlight search.

```bash
cd dtReader && ./install.sh
```
---

## <img src="assets/icons/dtzip.png" width="40" height="40" align="absmiddle" alt="dtZip icon" /> dtZip

**Folder:** [`./dtZip/`](./dtZip/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • `zipfile` / `tarfile` / `7z`

A classic UNIX/CDE archive utility supporting drag-and-drop extraction and creation of `.zip`, `.tar.gz`/`.tgz`, `.tar.bz2`, `.tar.xz`, `.tar.zst`, `.tar`, `.7z`, `.rar`, `.iso`, `.gz`, `.bz2`, and `.xz` archives, including `Extract Here` integration in `dtfile`.

<p align="center">
  <img src="assets/screenshots/dtzip.png" alt="dtZip running under CDE dtwm" width="880" />
</p>

### Highlights
- **Universal Archive Inspection & Extraction** — Browse contents, sizes, ratios, and timestamps before extracting.
- **Drag-and-Drop Archive Creation** — Drop files or folders onto `dtZip` to package `.zip`, `.tar.gz`, `.tar.xz`, or `.7z` archives.
- **CDE File Manager Integration** — Adds `Open` and `Extract Here (dtZip)` actions to archive data types.

```bash
cd dtZip && ./install.sh
```
---

## <img src="assets/icons/dtwine.png" width="40" height="40" align="absmiddle" alt="dtWine icon" /> dtWine

**Folder:** [`./dtWine/`](./dtWine/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Wine • Pure-Python PE/NE/ICO Icon Extractor

Manages classic Windows 95/98/XP/7/10 applications and offline GOG installers on CDE. Automatically configures compatible OpenGL WineD3D prefixes, extracts 32-bit PE and vintage 16-bit NE executable icons into multi-size CDE `.pm` XPM icons, and registers launchers directly into CDE's **Games** or **Personal Applications** Front Panel subpanels.

<p align="center">
  <img src="assets/screenshots/dtwine.png" alt="dtWine running under CDE dtwm" width="880" />
</p>

### Highlights
- **GOG & Classic Installer Wizard** — Installs `.exe`, `.msi`, `.bat`, or portable folders into clean Wine prefixes while filtering out `Uninstall`/`Setup`/`Readme` clutter.
- **Pure-Python PE32 / PE32+ / 16-Bit NE Icon Extractor** — Converts embedded Windows DIB icons + 1-bit AND masks into native CDE `.l.pm`/`.m.pm`/`.s.pm`/`.t.pm` icons.
- **Native C11 CDE Motif Framed Virtual Desktop (`dtwine-frame`) & Hardware Panel-Fitter (`dtwine-scale`)** — Wraps classic `640×480`..`1280×720` games inside a draggable 3D beveled OSF/Motif frame with **Minimize**, **Center**, **XRandR Fullscreen**, **Close**, and instant **`Pause / Break`** desktop toggle, plus zero-GPU-cost Intel i915 hardware panel-fitter scaling and Unity IL2CPP Wine PEB loader spin patching.
- **Per-App Windows Version & Runtime Tools** — Switch `win95`..`win10`, Winetricks runtimes, `winecfg`, and `regedit` in one click.

```bash
cd dtWine && ./install.sh
```
---

## <img src="assets/icons/dtupdate.png" width="40" height="40" align="absmiddle" alt="dtUpdate icon" /> dtUpdate

**Folder:** [`./dtUpdate/`](./dtUpdate/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • APT (`Status-Fd`) • ELF `ldd` / `dpkg -S` Dependency Analyzer

An all-in-one workstation update manager for Debian (`apt-get`) and custom CDE applications. Prompts securely for `sudo`, runs `apt-get update`, inspects every installed CDE C/Motif binary and Python utility to build a targeted rebuild plan **only when needed**, asks for explicit **Yes / No** confirmation, downloads and installs updates with a live progress bar, recompiles affected CDE binaries atomically, restarts `dtwm`, and shows a full post-update overview.

<p align="center">
  <img src="assets/screenshots/dtupdate.png" alt="dtUpdate running under CDE dtwm" width="880" />
</p>

### Highlights
- **In-Memory `sudo` Auth & `apt-get update`** — Prompts for your `sudo` password (kept strictly in session memory) and runs `apt-get update` + `apt-get -s dist-upgrade`.
- **Smart CDE Rebuild Planner (Only When Needed)** — Maps `ldd -r` shared library dependencies via `dpkg -S` and checks local source `mtime`s so unaffected CDE apps are never needlessly rebuilt.
- **Explicit `[✔ Yes]` / `[✖ No]` Plan Approval** — Presents itemized greenbar tables of pending Debian package upgrades and planned CDE binary rebuilds before modifying the system.
- **Live Progress Bar, Atomic Rebuilds & `dtwm` Restart** — Streams APT download/install percentages via `APT::Status-Fd`, atomically installs rebuilt Motif binaries, restarts the CDE Workspace Manager (`dtwm`), and displays a **Finished Overview** changelog.

```bash
cd dtUpdate && ./install.sh
```
---

## <img src="assets/icons/dtradio.png" width="40" height="40" align="absmiddle" alt="dtRadio icon" /> dtRadio

**Folder:** [`./dtRadio/`](./dtRadio/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • GStreamer 1.0 DSP • KiwiSDR WebSocket Engine • RTL-SDR (`rtl_fm`)

A tabletop 1980s/1990s HF communications receiver styled for CDE. Combines live `0–30 MHz` off-air HF/Shortwave reception via the public KiwiSDR network with curated shortwave relays, linked amateur repeaters, NOAA Weather Radio, emergency feeds, space/mission audio, and plug-and-play USB RTL-SDR dongle support.

<p align="center">
  <img src="assets/screenshots/dtradio.png" alt="dtRadio running under CDE dtwm" width="880" />
</p>

### Highlights
- **Vintage Receiver Faceplate** — Warm backlit ballistic analog **S-Meter**, glowing cyan-green **Vacuum Fluorescent Display (VFD)** + vernier slide-rule scale, and weighted spun-aluminum **VFO flywheel**.
- **Real-Time GStreamer Audio DSP Knobs** — Interactive rotary knobs and switches for **AF Gain**, **RF Gain**, **Squelch**, **Clarifier (`±2.50 kHz` RIT/Pitch)**, **IF Bandpass (`300 Hz` CW – `12 kHz` Wide)**, **Tone**, **Noise Blanker (`NB` + `NB Level`)**, and **ANL**.
- **Direct Emergency & NOAA Buttons + Hold-to-Save Memories** — Dedicated safety-orange **`FEMA / EMERG`** and NOAA-blue **`NOAA WX`** buttons, curated non-music category dropdowns, 12 press-and-hold memory presets (`M01`–`M12`), 1-click `.wav` aircheck recording, and plug-and-play **RTL-SDR** support.

```bash
cd dtRadio && ./install.sh
```
---

## <img src="assets/icons/dtscope.png" width="40" height="40" align="absmiddle" alt="dtScope icon" /> dtScope

**Folder:** [`./dtScope/`](./dtScope/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • NumPy FFT • GStreamer 1.0

A hybrid Tektronix 465B analog phosphor CRT + HP 54600 Digital Storage Oscilloscope (DSO) and bench signal generator. Taps directly into your desktop PipeWire/PulseAudio `.monitor` bus (visualizing `dtRadio` live) or microphone, pairing classic illuminated graticules with precision digital cursors and built-in RF/AF test synthesis.

<p align="center">
  <img src="assets/screenshots/dtscope.png" alt="dtScope running under CDE dtwm" width="880" />
</p>

### Highlights
- **Switchable Analog Phosphor & DSO CRT Modes** — Toggle between **`P31 Green`**, **`P7 Long-Persistence Amber`**, **`P4 Monochrome White`**, and **`DSO Digital`** with live `Vpp`, `Vrms`, `Freq Hz`, `Duty %`, and `THD` VFD readouts plus draggable `ΔT` / `ΔV` measurement cursors.
- **4-Mode Bench Display** — Real-time **Triggered Timebase (`Y-T`)**, **`4096-pt` Blackman-Harris FFT Spectrum (`dBFS` + Peak Hold)**, **Scrolling Audio Waterfall**, and **X-Y Lissajous Phase Scope**.
- **Integrated Signal, CTCSS & DTMF Generator** — Synthesize Sine, Square, Triangle, Sawtooth, White/Pink Noise, **2-Tone SSB IMD test pairs**, **38 EIA CTCSS PL sub-audible tones**, and **16-key DTMF bursts** straight to your audio output or loopback.

```bash
cd dtScope && ./install.sh
```
---

## <img src="assets/icons/dtdecoder.png" width="40" height="40" align="absmiddle" alt="dtDecoder icon" /> dtDecoder

**Folder:** [`./dtDecoder/`](./dtDecoder/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • NumPy DSP • GStreamer 1.0

A vintage multi-mode HF digital & facsimile audio decoder pairing a glowing waterfall and HAL-style **crossed-ellipse X-Y RTTY tuning scope** with live demodulators for **CW/Morse**, **RTTY (Baudot)**, **NOAA/FEMA SAME-EAS headers**, **HF Weather-Fax (`WEFAX` IOC 576)** thermal drum charts, and **Slow-Scan TV (`SSTV`)** images.

<p align="center">
  <img src="assets/screenshots/dtdecoder.png" alt="dtDecoder running under CDE dtwm" width="880" />
</p>

### Highlights
- **5 Off-Air Demodulators in One Console** — Adaptive-WPM **CW/Morse** pitch tracker, `45.45`/`50`/`75`-baud **ITA2 RTTY** (`170`/`425`/`850 Hz` shift + USOS), `520.83`-baud AFSK **NOAA/FEMA `ZCZC` SAME-EAS** alert decoder, **Alden Thermal-Drum `WEFAX`** (`120`/`240 LPM`, `IOC 576`), and **`SSTV`** (`Martin M1`, `Scottie S1`, `Robot 36`).
- **HAL ST-6000 Crossed-Ellipse Scope & Tuning Waterfall** — Classic dual-axis Mark/Space orthogonal tuning indicator alongside a clickable audio passband waterfall.
- **Built-In Closed-Loop Test Transmitters** — Every mode includes a `[▶ SEND TEST SIGNAL]` synthesizer (CW callsign messages, RTTY weather bulletins, SAME-EAS bursts, USCG surface pressure charts, and color SMPTE SSTV test cards) for zero-antenna bench testing.

```bash
cd dtDecoder && ./install.sh
```
---

## <img src="assets/icons/dtradar.png" width="40" height="40" align="absmiddle" alt="dtRadar icon" /> dtRadar

**Folder:** [`./dtRadar/`](./dtRadar/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • NOAA / NWS / SWPC Public Feeds

A 1990s NWS & space-weather workstation desk displaying animated **NEXRAD Doppler radar reflectivity loops**, **GOES-16/18 GeoColor & Clean IR satellite** sectors, live **NOAA SWPC X-Ray Flare / `Kp` / `SFI` HF Band-Condition matrices**, aviation **METAR/TAF** teletype reports, and backlit analog weather instruments.

<p align="center">
  <img src="assets/screenshots/dtradar.png" alt="dtRadar running under CDE dtwm" width="880" />
</p>

### Highlights
- **4 Tactical CRT Modes + Animated Loop Scrubber** — Switch instantly between **NEXRAD Doppler Slippy Map** (6-frame `30-min` `N0Q` reflectivity + rotating PPI sweep arm + NWS CAP warning polygons), **NWS Station RIDGE Radar**, **GOES-16/18 Satellite & Aurora Oval**, and the **HF Solar & Propagation Desk**.
- **Live Space Weather & HF Band Matrix** — Plots 6-hour GOES X-Ray flux (`A/B/C/M/X`), 3-hour Planetary `Kp` bars, `10.7cm SFI`, and calculated **`80m–6m` Day/Night Band Conditions (`GOOD / FAIR / POOR`)**.
- **Backlit Analog Weather Rack & Teletype** — Edge-lit **Barometer (`inHg`/`hPa`)**, **360° Wind Compass (`KT`/`MPH`)**, **Dual-Needle Thermometer/Dewpoint**, and sunken `#FFF7E9`/Amber **ICAO METAR & TAF** teletype strip.

```bash
cd dtRadar && ./install.sh
```
---

## <img src="assets/icons/dtsat.png" width="40" height="40" align="absmiddle" alt="dtSat icon" /> dtSat

**Folder:** [`./dtSat/`](./dtSat/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • SGP4/J2 Orbital Propagator • CelesTrak TLE

A NORAD / NASA mission-control orbital pass and amateur radio Doppler tracker. Computes multi-orbit ground tracks, radio horizon footprints, circular **Az/El polar sky-dome trajectories**, 24-hour pass tables, and real-time **uplink/downlink Doppler frequency correction** for the ISS, NOAA weather birds, and FM/linear amateur satellites.

<p align="center">
  <img src="assets/screenshots/dtsat.png" alt="dtSat running under CDE dtwm" width="880" />
</p>

### Highlights
- **Offline + Live CelesTrak SGP4/J2 Engine** — Ships with 15 built-in spacecraft TLEs (`ISS`, `SO-50`, `AO-91`, `RS-44`, `AO-7`, `IO-117`, `PO-101`, `NOAA 15/18/19`, `METEOR-M2 3`, `CSS`, `HST`) so it works 100% offline out of the box, plus 1-click `[⟳ UPDATE TLEs]` from CelesTrak.
- **NORAD World Map & Polar Az/El Sky-Dome** — Displays 3-orbit ground tracks, solar day/night terminator, Maidenhead grid, spherical radio footprint, and live antenna sky-dome pass arcs in **`NORAD Cyan/Blue`**, **`P31 Phosphor Green`**, or **`Amber Tactical`** themes.
- **Full-Duplex Radio Doppler Computer** — Real-time range-rate VFD computing exact Doppler-corrected RX downlink and TX uplink frequencies across satellite transponder presets, plus a sortable 24-hour `AOS / MAX EL / LOS` pass predictor.

```bash
cd dtSat && ./install.sh
```
---

## <img src="assets/icons/dtlog.png" width="40" height="40" align="absmiddle" alt="dtLog icon" /> dtLog

**Folder:** [`./dtLog/`](./dtLog/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • SQLite3 • ADIF 3.1.4

A shack QSO and SWL station logbook featuring 1-click **`Grab from dtRadio`** tuning import, an offline 265+ entity DXCC callsign prefix & zone resolver, a backlit **analog Great-Circle Azimuth Rotor Compass**, QSL card PNG/ASCII export, and full **ADIF (`.adi`)** import/export.

<p align="center">
  <img src="assets/screenshots/dtlog.png" alt="dtLog running under CDE dtwm" width="880" />
</p>

### Highlights
- **360° Analog Great-Circle Beam Compass & Offline DXCC Engine** — Type any amateur callsign or SWL station (`WWV`, `CHU`, `BBC`, etc.) to resolve DXCC country, CQ/ITU zones, instant dupe status, and live **Short-Path / Long-Path rotor bearings & distances (`km` / `mi`)**.
- **1-Click `[⚡ GRAB FROM dtRadio]` & WSJT-X Sync** — Pulls the live frequency, band, mode, and station title straight from `dtRadio` or imports `~/.local/share/WSJT-X/wsjtx_log.adi` with automatic duplicate skipping.
- **Greenbar SQLite Logbook & Vintage QSL Card Studio** — Tractor-feed `#FFF7E9`/`#EEF4DB` sortable log table with full **ADIF 3.1.4** round-trip export/import and custom Cairo **Postcard QSL `.PNG` & ASCII** generation.

```bash
cd dtLog && ./install.sh
```
---

## <img src="assets/icons/dtmaps.png" width="40" height="40" align="absmiddle" alt="dtMaps icon" /> dtMaps

**Folder:** [`./dtMaps/`](./dtMaps/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • SQLite Tile Cache • PSKReporter HTTP & Live MQTT

A GridTracker-style zoomable propagation atlas (`GRIDTRACKER DARK`, `TOPOGRAPHIC`, `DAYLIGHT`, `AMBER PHOSPHOR`, `NIGHT-VISION RED`) combining dedicated 24-hour **PSKReporter** station lookups with a live `mqtt.pskreporter.info` multi-mode **FT8 / FT4 / JS8 / CW / WSPR** firehose, shaded Maidenhead grid squares, band-colored great-circle geodesic arcs, solar greyline terminator, and ADIF/WSJT-X UDP log integration.

<p align="center">
  <img src="assets/screenshots/dtmaps.png" alt="dtMaps running under CDE dtwm" width="880" />
</p>

### Highlights
- **5-Mode Zoomable Slippy Atlas + Offline Vector World** — Smooth cursor-anchored wheel zoom (`z=2..15`), SQLite tile cache (`~/.cache/dtmaps/tiles.sqlite`), and embedded offline vector coastlines/borders across Dark, Topographic, Daylight, Amber Phosphor, and Night-Vision Red modes.
- **Dual PSKReporter Engine (24h HTTP + Live MQTT Firehose)** — Combines polite 5-minute cached `retrieve.pskreporter.info` 24-hour station queries (highlighted with pulsing gold geodesic arcs and SNR pills) with a pure-Python `mqtt.pskreporter.info:1883` live spot stream.
- **Maidenhead Grid Shading, Greyline & WSJT-X UDP** — Adaptive `2/4/6-char` Maidenhead grid overlay, Worked/Confirmed ADIF grid coloring, live `127.0.0.1:2237` WSJT-X UDP listener, solar greyline terminator, interactive **Range & Bearing Ruler**, and clickable `160m–2m` band filter pills.

```bash
cd dtMaps && ./install.sh
```
---

## <img src="assets/icons/dtdeck.png" width="40" height="40" align="absmiddle" alt="dtDeck icon" /> dtDeck

**Folder:** [`./dtDeck/`](./dtDeck/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • NumPy • GStreamer 1.0

A vintage TASCAM/TEAC-inspired 4-track `Simul-Sync` reel-to-reel and cassette studio deck featuring area-accurate spinning reels, dual warm-backlit **ballistic analog VU meters**, 4-digit mechanical drum + VFD counter, 4-channel fader/pan overdub mixer, `dtRadio` aircheck browser, 10-band graphic EQ, varispeed (`±20%`), and stereo `.wav` master bounce.

<p align="center">
  <img src="assets/screenshots/dtdeck.png" alt="dtDeck running under CDE dtwm" width="880" />
</p>

### Highlights
- **Switchable `10.5"` NAB Open-Reel & Compact Cassette Transport** — Area-conserving supply/takeup tape pack physics, capstan/pinch-roller animation, **`7.5` / `15 IPS`** speed modes, `RTZ` zero-return, `A–B` loop, and **`±20%` Pitch/Varispeed** flywheel.
- **Dual Warm-Backlit Ballistic VU Meters** — Classic `-20` to `+3 dB` red-zone analog needles with peak-clip jewel LEDs alongside a 4-digit mechanical odometer and VFD tape timer.
- **4-Track `Simul-Sync` Overdub Mixer & 10-Band EQ** — Per-track `REC ARM`, `MUTE`, `SOLO`, pan, fader, 10-band graphic equalizer (`31 Hz–16 kHz`), `dtRadio` recordings browser, built-in 4-track synth demo session, and 1-click stereo `.wav` bounce.

```bash
cd dtDeck && ./install.sh
```
---

## <img src="assets/icons/dtsys.png" width="40" height="40" align="absmiddle" alt="dtSys icon" /> dtSys

**Folder:** [`./dtSys/`](./dtSys/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • Linux `/proc` & `/sys`

A control-room analog needle gauge panel and SGI `gr_osview` / Sun `perfmeter` strip-chart rack monitoring CPU, RAM/Swap, Core Thermals (`x86_pkg_temp`), System Battery & AC Mains (`BAT0`/`BAT1` voltage, draw, wear, AC jewel lamps), Network RX/TX, Disk I/O, and live greenbar processes—with a 1-click `[COMPACT RACK]` desktop widget mode.

<p align="center">
  <img src="assets/screenshots/dtsys.png" alt="dtSys running under CDE dtwm" width="880" />
</p>

### Highlights
- **4 Edge-Lit Ballistic Analog Needle Dials** — Smooth spring-damped needles with peak-hold markers and jewel pilot lamps for **CPU %**, **Memory & Swap**, **Core Thermal (`°C`/`°F`)**, and **Battery / AC Power**, switchable between **Warm Incandescent Cream** and **Dark Radium Night** dials.
- **4 Rolling 120-Sample Drum / Strip-Chart Recorders** — Live **CPU & Load Avg**, **Network RX/TX**, **Disk I/O + `/` & `/home` Fuel Bars**, and an SGI-style **Per-Core Bar Matrix**, switchable between **Tractor-Feed Paper + Pen Ink** and **CRT Phosphor** traces.
- **Zero-Dependency `/proc` Process Inspector & `[COMPACT RACK]`** — Sortable `#FFF7E9` greenbar process table plus a `340×600` vertical desktop rack widget mode.

```bash
cd dtSys && ./install.sh
```
---

## <img src="assets/icons/dtnet.png" width="40" height="40" align="absmiddle" alt="dtNet icon" /> dtNet

**Folder:** [`./dtNet/`](./dtNet/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • `/proc/net` • Visual World Traceroute

A SunNet / SGI NetVisualizer workstation network console combining analog RX/TX throughput and latency/RF link gauges with a **Visual World-Map `traceroute` Radar** (plotting geolocated hop-by-hop great-circle arcs), live `/proc/net` socket/PID inspection, and LAN subnet/port bench tools.

<p align="center">
  <img src="assets/screenshots/dtnet.png" alt="dtNet running under CDE dtwm" width="880" />
</p>

### Highlights
- **3 Auto-Ranging Analog Network Dials & Phosphor Strip-Chart** — Ballistic gauges for **RX Throughput**, **TX Throughput**, and **Ping RTT / 802.11 Wi-Fi dBm**, paired with a dual-trace rolling throughput chart and live NIC IPv4/IPv6/MAC/MTU/error VFD inspector.
- **Visual World-Map `traceroute` Radar** — Traces any host (`traceroute -n`, `tracepath -n`, or automatic rootless `ping -t <ttl>` fallback), geolocates hops with local caching, and plots glowing neon great-circle hop arcs across an offline vector world map.
- **`/proc/net` Socket Inspector & Diagnostic Bench** — Pure-Python TCP/UDP IPv4/IPv6 socket-to-PID mapper, `/24` LAN & ARP neighbor sweeper, and built-in **DNS / TCP Banner / TLS Certificate / HTTP Header** bench tools.

```bash
cd dtNet && ./install.sh
```
---

## <img src="assets/icons/dtcalc.png" width="40" height="40" align="absmiddle" alt="dtCalc icon" /> dtCalc

**Folder:** [`./dtCalc/`](./dtCalc/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Xlib Double-Buffered VFD & 64-Bit LED Matrix

A native C11 and OSF/Motif workstation calculator inspired by classic HP-48 and HP-16C bench units. Features a custom-rendered **Vacuum Fluorescent Display** (`Cyan VFD`, `HP Red LED`, `Amber Plasma`, `Olive LCD`), switchable **4-level RPN stack** and **Algebraic** modes, **RF bench keys (`f↔λ`, `dBm↔W`, `LC MHz`, `dBV`)**, clickable **64-bit binary LED bit switches**, and a `#FFF7E9` Motif paper-tape roll.

<p align="center">
  <img src="assets/screenshots/dtcalc.png" alt="dtCalc running under CDE dtwm" width="880" />
</p>

### Highlights
- **Pure C11 + OSF/Motif 2.3 (`libXm`)** — Instantaneous native X11 startup with genuine 3D beveled `XmPushButton` tactile keycaps, dynamic CDE `xrdb` palette binding, and full keyboard navigation.
- **4-Level RPN Stack + Full Algebraic Expression Evaluator** — Toggle seamlessly between classic HP `T / Z / Y / X` RPN stack operations (`ENTER`, `SWAP`, `DROP`, `ROLL`, `LASTX`) and parenthesized algebraic infix evaluation.
- **RF / Electronics Bench Keys & Clickable 64-Bit Programmer Matrix** — Dedicated **`f↔λ`**, **`dBm↔W`**, **`dBV`**, **`∥R`** (parallel resistors), and **`LC MHz`** resonance keys alongside interactive `64/32/16/8-bit` `HEX / DEC / OCT / BIN` LED toggle switches and a copyable paper-tape roll.

```bash
cd dtCalc && ./install.sh
```
---

## <img src="assets/icons/dtdeluge.png" width="40" height="40" align="absmiddle" alt="dtDeluge icon" /> dtDeluge

**Folder:** [`./dtDeluge/`](./dtDeluge/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • Pure-Python BitTorrent (`BEP-3/9/10/15`)

A faithful Transmission-style BitTorrent client crafted in CDE OSF/Motif livery. Supports `.torrent` files (open, drag-and-drop, and `.torrent` creator), `magnet:` links (`ut_metadata`), HTTP/HTTPS and UDP trackers, SHA-1 piece verification, Transmission's 3-line transfer cards with beveled Motif progress bars, the 5-tab **Inspector** (`Info`, `Peers`, `Trackers`, `Files`, `Pieces`), and the bottom **Turtle Alt-Speed** limiter.

<p align="center">
  <img src="assets/screenshots/dtdeluge.png" alt="dtDeluge running under CDE dtwm" width="880" />
</p>

### Highlights
- **Zero-External-Daemon BitTorrent Engine (`BEP-3 / 9 / 10 / 15`)** — Built-in async peer wire loop supporting `.torrent` files, `magnet:` metadata exchange (`ut_metadata`), HTTP/HTTPS & UDP tracker announces, SHA-1 piece verification, token-bucket speed caps, and resume state persistence.
- **Signature Transmission Workflow in CDE Beveled Chrome** — Compact 3-line transfer rows on `#FFF7E9`/`#EEF4DB` greenbar paper with color-coded Motif 3D progress troughs (Sapphire downloading, Emerald seeding, Amber verifying, Slate paused) and status/search filter pills.
- **5-Tab Inspector Drawer & `.torrent` Creator** — Toggleable right-hand **Inspector** (`Info`, `Peers`, `Trackers`, `Files` with per-file priority/skip, and Cairo **Piece Availability Bitmap**), plus a built-in `.torrent` generator and 1-click **`[🐢 Alt-Speed]`** bandwidth turtle.

```bash
cd dtDeluge && ./install.sh
```
---

## <img src="assets/icons/dtwrite.png" width="40" height="40" align="absmiddle" alt="dtWrite icon" /> dtWrite

**Folder:** [`./dtWrite/`](./dtWrite/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • In-Process LibreOfficeKit 25.2 (`libmergedlo.so`)

A full-featured CDE OSF/Motif clone of **LibreOffice Writer** powered directly in-process by LibreOffice 25.2 (`libmergedlo.so` via `ctypes` `paintTile()` + UNO command bus). Combines live multi-page WYSIWYG layout, engraved horizontal/vertical Cairo workstation rulers (`in` / `cm`), dual beveled Motif toolbars, a contextual Table Bar, Track Changes, and a live Outline/Statistics/Thumbnail Navigator with bidirectional Open & Save As across **Microsoft Office 2019/365** and classic archival word processor formats.

<p align="center">
  <img src="assets/screenshots/dtwrite.png" alt="dtWrite running under CDE dtwm" width="880" />
</p>

### Highlights
- **In-Process LibreOffice 25.2 Writer Engine** — Zero-IPC `paintTile()` Cairo page rendering with interactive cursor blinking, multi-range selection highlights, 8-handle image/table geometry dragging, footnotes/endnotes, headers/footers, page breaks, multi-column page setups, and Track Changes.
- **Office 2019/365 + Obscure & Archival Format Suite** — Native Open & Save As for **Word 2019/365 (`.docx`, `.docm`, `.dotx`)**, **OpenDocument (`.odt`, `.ott`, `.fodt`)**, **Word 97–2003 (`.doc`)**, **WordPerfect 5.1+ (`.wpd` bidirectional binary WPC exporter + `libwpd` import)**, **AbiWord (`.abw`, `.zabw` bidirectional AWML 1.0)**, **MS Works (`.wps`)**, **Rich Text (`.rtf`)**, **Markdown (`.md`)**, **EPUB 3 (`.epub`)**, **HTML/XHTML**, and **PDF (`.pdf`)**, plus import for **Lotus Word Pro (`.lwp`)**, **ClarisWorks (`.cwk`)**, **Apple Pages (`.pages`)**, and **StarWriter (`.sxw`, `.sdw`)**.
- **6 Built-In Workstation Templates & Headless Verification** — Ships with *Formal Business Letter*, *Executive Technical Memo*, *Engineering RFC / Specification*, *Academic Paper (Two-Column)*, *Resume / CV*, and *Meeting Minutes*, verified end-to-end via `dtwrite --self-test`.

```bash
cd dtWrite && ./install.sh
```
---

## <img src="assets/icons/dtsheets.png" width="40" height="40" align="absmiddle" alt="dtSheets icon" /> dtSheets

**Folder:** [`./dtSheets/`](./dtSheets/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • In-Process LibreOfficeKit 25.2 (`libmergedlo.so`)

A full-featured CDE OSF/Motif clone of **LibreOffice Calc** powered in-process by LibreOffice 25.2. Pairs LibreOffice Calc's 500+ spreadsheet formula evaluator with custom Cairo-rendered 3D beveled Motif column (`A, B, C...`) and row (`1, 2, 3...`) headers, a sunken `#FFF7E9` Name Box & Formula Bar with an interactive **`fx` Function Wizard**, multi-sheet beveled bottom tabs, a live **6-type Cairo Chart Wizard**, and round-trip spreadsheet compatibility from **Excel 2019/365** back to **VisiCalc DIF**, **SYLK**, **dBASE III+**, **Lotus 1-2-3**, and **Gnumeric**.

<p align="center">
  <img src="assets/screenshots/dtsheets.png" alt="dtSheets running under CDE dtwm" width="880" />
</p>

### Highlights
- **500+ Calc Formulas, `fx` Wizard & Multi-Sheet Grid** — Full `SUM`, `VLOOKUP`, `XLOOKUP`, `INDEX`/`MATCH`, `SUMIFS`, `PMT`, `NPV`, `IRR`, `STDEV`, and matrix evaluation with live status-bar quick aggregates (`SUM`, `AVG`, `MIN`, `MAX`, `COUNT`), Freeze Panes, AutoFilter, Sort, Merge Cells, and Conditional Formatting presets.
- **Cairo Chart Studio** — Interactive **Clustered Bar, Horizontal Bar, Multi-Series Line, Area, Pie/Donut, and XY Scatter** chart generator that embeds crisp high-DPI charts directly onto the worksheet or exports standalone PNGs.
- **Universal Spreadsheet & Legacy Database Formats** — Bidirectional Open & Save As for **Excel 2019/365 (`.xlsx`, `.xlsm`, `.xltx`, plus `.xlsb` open)**, **OpenDocument (`.ods`, `.ots`, `.fods`)**, **Excel 97–2003 (`.xls`)**, **CSV/TSV**, **Symbolic Link (`.slk` with R1C1 formula preservation)**, **VisiCalc Data Interchange (`.dif`)**, **dBASE III+ (`.dbf`)**, **Lotus 1-2-3 (`.wk1`, `.wks`, `.123`)**, and **GNOME Gnumeric (`.gnumeric`)**, plus import for **Quattro Pro (`.wb2`, `.qpw`)** and **Apple Numbers (`.numbers`)**.

```bash
cd dtSheets && ./install.sh
```
---

## <img src="assets/icons/dtslides.png" width="40" height="40" align="absmiddle" alt="dtSlides icon" /> dtSlides

**Folder:** [`./dtSlides/`](./dtSlides/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • In-Process LibreOfficeKit 25.2 (`libmergedlo.so`)

A full-featured CDE OSF/Motif clone of **LibreOffice Impress & Presenter** powered in-process by LibreOffice 25.2. Features a three-pane Presentation Studio (live `paintPartTile()` **Slide Sorter** thumbnail strip, interactive WYSIWYG **Slide Canvas** with 8-handle object resizing + `#FFF7E9` **Speaker Notes** drawer, and a **Layouts / 8 Master Themes / Slide Transitions** deck), plus a borderless `F5` **Fullscreen Cinema Show** and dual-window **Presenter Console**.

<p align="center">
  <img src="assets/screenshots/dtslides.png" alt="dtSlides running under CDE dtwm" width="880" />
</p>

### Highlights
- **60 FPS Fullscreen Slide Show (`F5`) & Companion Presenter Console** — `_MOTIF_WM_HINTS` borderless fullscreen presentation engine with smooth Cairo transitions (`Fade`, `Push Left`, `Push Up`, `Wipe`, `Zoom`, `Dissolve`), glowing red **Laser Pointer (`L`)**, live **Presenter Ink Pen (`P`)**, Black/White screen blanking (`B`/`W`), and a companion **Presenter Console** showing Current Slide, Next Slide preview, scrollable Speaker Notes, and Elapsed Talk Timer.
- **8 Master Color Themes, Smart Layouts & SVG Vector Charts** — One-click deck restyling across *CDE Crimson Executive*, *Solaris Slate & Cyan*, *Alpine Teal*, *Midnight Engineering Dark*, *Ivory Academic*, *Emerald Financial*, *Amber Broadcast*, and *Clean Blueprint*, plus built-in vector shapes, tables, and charts.
- **Office 365, Keynote & Standalone HTML5 Export** — Open & Save As across **PowerPoint 2019/365 (`.pptx`, `.pptm`, `.ppsx`, `.potx`)**, **OpenDocument (`.odp`, `.otp`, `.fodp`)**, **PowerPoint 97–2003 (`.ppt`, `.pot`)**, **PDF**, **SVG**, **1920×1080 PNG/JPG**, and **zero-dependency interactive HTML5 web decks (`.html`)**, plus import for **Apple Keynote (`.key`)**, **ClarisWorks (`.cwk`)**, **StarImpress (`.sxi`, `.sdd`)**, **WordPerfect Graphics (`.wpg`)**, and **CGM (`.cgm`)**.

```bash
cd dtSlides && ./install.sh
```


---

## <img src="assets/icons/dtpad.png" width="40" height="40" align="absmiddle" alt="dtPad icon" /> dtPad

**Folder:** [`./dtPad/`](./dtPad/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** Python 3 • GTK 3 (CDE Motif CSS) • Cairo • XInput2 Wacom Digitizer • Vector PDF Engine

A pen-first fullscreen ruled legal pad and vector drawing notebook crafted for convertible/tablet CDE workstations (such as Wacom-equipped Toughbooks), while transparently handing `dtpad -server` login session calls off to stock `/usr/dt/bin/dtpad`.

<p align="center">
  <img src="assets/screenshots/dtpad.png" alt="dtPad running under CDE dtwm" width="880" />
</p>

### Highlights
- **4 Ruled Legal-Pad Themes & Blank Canvas Toggle** — Switch on the fly between *Pale Yellow*, *Crisp Bond White*, *Pale Pink*, and *Pale Blue* ruled paper (or toggle ruled lines off) without ever disturbing ink or objects.
- **Pressure Ink, Highlighter, Vector Shapes, Textboxes & Image Paste** — Variable stroke ink, translucent highlighter, layer-aware eraser, draggable/resizable vector shapes (rectangles, rounded boxes, circles, ovals, arrows), textboxes (with 1-tap `dtOSK`), and `Ctrl+V` image paste.
- **Multi-Page Vector `.pdf`, `.png` & `.dtpad` Export + Rotation Controls** — Saves lossless `.dtpad` JSON notebooks and multi-page vector PDFs, with built-in `0° / 90°L / 180° / 90°R` tablet rotation buttons wired to `dtRotate`.

```bash
cd dtPad && ./install.sh
```
---

## <img src="assets/icons/dttask.png" width="40" height="40" align="absmiddle" alt="dtTask icon" /> dtTask

**Folder:** [`./dtTask/`](./dtTask/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / Ctrl+Alt+Delete` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Xlib • `/proc` Telemetry

An instant-launch (`<30 ms`) native C11 and OSF/Motif 2.3 `Ctrl+Alt+Delete` Task & Hung Program Manager engineered specifically for CDE (`dtwm`) and fullscreen X11/Wine gaming.

<p align="center">
  <img src="assets/screenshots/dttask.png" alt="dtTask running under CDE dtwm" width="880" />
</p>

### Highlights
- **Genuine X11 Root-Stack Always-On-Top** — Raises cleanly above borderless/override-redirect fullscreen Wine games, occupies all CDE workspaces via `DtWsmOccupyAllWorkspaces`, and auto-clamps geometry even inside `640×480` / `800×600` modes.
- **Window-to-PID Correlation** — Correlates live X11 windows (`_NET_WM_PID`, `WM_NAME`, `WM_CLASS`, and Wine `.exe` processes) with `/proc` CPU% and RSS memory.
- **1-Click Hung App & Display Recovery** — Includes **End Task** (`WM_DELETE_WINDOW` + `SIGTERM`), **Force Kill (`-9`)**, **Click Window to Kill** (`XKillClient` crosshair picker), and **Reset Wine & Screen** (`wineserver -k` + native XRandR mode restoration).

```bash
cd dtTask && ./install.sh
```
---

## <img src="assets/icons/dttray.png" width="40" height="40" align="absmiddle" alt="dtTray icon" /> dtTray

**Folder:** [`./dtTray/`](./dtTray/) &nbsp;•&nbsp; **Front Panel:** `Embedded in Front Panel Switch` &nbsp;•&nbsp; **Stack:** C11 • Xlib • OSF/Motif ColorServer Integration

Embeds a double-buffered X11 mini system tray and live scrolling CPU/Memory `perfmeter` directly into the bottom row of the CDE Front Panel `Switch` area beneath workspace buttons `[ One ]` and `[ Two ]`, resolving 3D bevel colors directly from CDE's active `ColorServer` / `Xrm` palette.

<p align="center">
  <img src="assets/screenshots/dttray.png" alt="dtTray embedded inside CDE Front Panel Switch" width="680" />
</p>

### Highlights
- **Zero-Patch Native Front Panel Docking** — Reparents seamlessly into `dtwm`'s live `Switch` container while keeping `[ One ]` and `[ Two ]` side-by-side above it and locking the Front Panel centered at the bottom of the screen.
- **5 Interactive Hardware & Telemetry Cells** — Live **Wi-Fi** (`dtWifi` / right-click `dtWWAN`), **Bluetooth** (`dtBluetooth` / right-click power toggle), **Volume** (`dtAudio` / wheel `±5%` / right-click mute), **Battery % & AC** (`dtPower`), and **Live CPU+RAM Perfmeter** (`dtPerf`).

```bash
cd dtTray && ./install.sh
```
---

## <img src="assets/icons/dtaudio.png" width="40" height="40" align="absmiddle" alt="dtAudio icon" /> dtAudio

**Folder:** [`./dtAudio/`](./dtAudio/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / dtTray` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • PipeWire (`wpctl`) • ALSA (`amixer`)

A crisp dark OSF/Motif 2.3 multi-channel workstation audio mixer controlling PipeWire default output alongside hardware ALSA playback and microphone capture channels.

<p align="center">
  <img src="assets/screenshots/dtaudio.png" alt="dtAudio running under CDE dtwm" width="760" />
</p>

### Highlights
- **Unified PipeWire + ALSA Channel Strip** — Dedicated vertical Motif faders and mute toggles for PipeWire Master Output, ALSA Master, Speaker, Headphone, PCM, Mic In, and Mic Boost.
- **Hardware Auto-Mute & Speaker Test** — 1-click ALSA `Auto-Mute Mode` toggle and built-in acoustic channel verification.

```bash
cd dtAudio && ./install.sh
```
---

## <img src="assets/icons/dtwifi.png" width="40" height="40" align="absmiddle" alt="dtWifi icon" /> dtWifi

**Folder:** [`./dtWifi/`](./dtWifi/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / dtTray` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • NetworkManager (`nmcli`)

A fast native C11 / OSF Motif 2.3 wireless scanner and connection manager for CDE powered by NetworkManager.

<p align="center">
  <img src="assets/screenshots/dtwifi.png" alt="dtWifi running under CDE dtwm" width="720" />
</p>

### Highlights
- **Multi-BSSID Deduplication & Signal Bars** — Collapses mesh/multi-AP SSIDs to their strongest signal, displaying ASCII signal meters and WPA2/WPA3 security types.
- **Non-Blocking Connect & Masked Passphrase Dialog** — Connects asynchronously via `nmcli` and prompts for WPA2/WPA3 secrets in a native Motif dialog only when needed, plus supports `--wifi-on` / `--wifi-off` CLI flags.

```bash
cd dtWifi && ./install.sh
```
---

## <img src="assets/icons/dtbluetooth.png" width="40" height="40" align="absmiddle" alt="dtBluetooth icon" /> dtBluetooth

**Folder:** [`./dtBluetooth/`](./dtBluetooth/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / dtTray` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • BlueZ (`bluetoothctl`)

Native C11 / OSF Motif 2.3 Bluetooth peripheral manager for pairing and connecting A2DP headphones, keyboards, mice, and GNSS/TNC field gear under CDE.

<p align="center">
  <img src="assets/screenshots/dtbluetooth.png" alt="dtBluetooth running under CDE dtwm" width="720" />
</p>

### Highlights
- **Live Adapter Control & Background Discovery** — Toggle adapter power (`--bt-on` / `--bt-off`), run non-blocking device discovery scans, and sort active/paired peripherals automatically.
- **1-Click Pair, Trust, Connect & Remove** — Full lifecycle management over `bluetoothctl` without opening a terminal or GTK/GNOME applet.

```bash
cd dtBluetooth && ./install.sh
```
---

## <img src="assets/icons/dtvpn.png" width="40" height="40" align="absmiddle" alt="dtVPN icon" /> dtVPN

**Folder:** [`./dtVPN/`](./dtVPN/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / Workspace Menu` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Xlib • WireGuard (`wg-quick` / `nmcli`)

A compact native C11 / OSF Motif 2.3 WireGuard (`wg0`) tunnel controller with a live double-buffered RX/TX traffic strip-chart and dynamic minimized CDE desktop icon.

<p align="center">
  <img src="assets/screenshots/dtvpn.png" alt="dtVPN running under CDE dtwm" width="520" />
</p>

### Highlights
- **1-Click `wg0` Tunnel Control** — Brings `wg0` up or down asynchronously via NetworkManager, passwordless `sudo -n wg-quick`, or PolicyKit `pkexec`, plus supports `--on`, `--off`, and `--toggle` CLI flags.
- **Dynamic Green/Red Minimized `dtwm` Icon & Live Strip-Chart** — Updates `XWMHints` `IconPixmapHint` in real time so minimizing `dtVPN` onto the CDE desktop shows a bold **Green Padlock (`VPN: ON`)** or **Red Padlock (`VPN: OFF`)**.

```bash
cd dtVPN && ./install.sh
```
---

## <img src="assets/icons/dtpower.png" width="40" height="40" align="absmiddle" alt="dtPower icon" /> dtPower

**Folder:** [`./dtPower/`](./dtPower/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / dtTray` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Linux `power_supply` / `backlight` / IIO ALS

Native C11 / OSF Motif 2.3 battery telemetry, CPU power profile, and display backlight controller for mobile UNIX workstations.

<p align="center">
  <img src="assets/screenshots/dtpower.png" alt="dtPower running under CDE dtwm" width="720" />
</p>

### Highlights
- **Real-Time Wattage & Charge Telemetry** — Reads `/sys/class/power_supply` voltage, watt draw, charge percentage, and AC mains status.
- **Backlight Slider, ALS Auto-Brightness & Power Profiles** — Smooth hardware backlight slider (`--inc` / `--dec` hotkey support), Ambient Light Sensor (`ALS`) auto-brightness toggle, and `Power Saver` / `Balanced` / `Performance` profile switching.

```bash
cd dtPower && ./install.sh
```
---

## <img src="assets/icons/dtdrives.png" width="40" height="40" align="absmiddle" alt="dtDrives icon" /> dtDrives

**Folder:** [`./dtDrives/`](./dtDrives/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • `AF_NETLINK` Kernel Uevents • `udisksctl`

Pairs a native C11 / OSF Motif 2.3 removable media mounter (`cde-drives` / `dtDrives`) with an event-driven `AF_NETLINK` (`NETLINK_KOBJECT_UEVENT`) USB & SD/MMC automounter daemon (`cde-automount`).

<p align="center">
  <img src="assets/screenshots/dtdrives.png" alt="dtDrives running under CDE dtwm" width="760" />
</p>

### Highlights
- **Zero-Polling Kernel Netlink Automounter (`cde-automount`)** — Listens directly to kernel block uevents with `0%` idle CPU, mounting hot-plugged USB sticks and SDXC cards via `udisksctl` and firing a `dtNotify` toast while respecting manual unmounts via kernel `diskseq` tracking.
- **1-Click Mount, Safe Eject & Open in `dtfile`** — Inspect device paths, sizes, filesystems, labels, and mountpoints, then open directly in CDE File Manager (`dtfile`) or power down USB enclosures safely.

```bash
cd dtDrives && ./install.sh
```
---

## <img src="assets/icons/dtshot.png" width="40" height="40" align="absmiddle" alt="dtShot icon" /> dtShot

**Folder:** [`./dtShot/`](./dtShot/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Xlib • `libpng`

A fast C11 / Xlib screenshot and vector callout markup utility for CDE.

<p align="center">
  <img src="assets/screenshots/dtshot.png" alt="dtShot running under CDE dtwm" width="820" />
</p>

### Highlights
- **Full-Screen & Crosshair Rubber-Band Capture (`--region`)** — Grabs crisp 24-bit root or region XImages directly via Xlib and writes lossless PNGs to `~/Pictures/Screenshots`.
- **Interactive Vector Arrow & Box Callouts** — Draw Red, Cyan, or Amber vector arrows and bounding boxes with multi-step Undo, then save PNG or hand off in one click to `dtPics` or `dtPaint`.

```bash
cd dtShot && ./install.sh
```
---

## <img src="assets/icons/dtnotify.png" width="40" height="40" align="absmiddle" alt="dtNotify icon" /> dtNotify

**Folder:** [`./dtNotify/`](./dtNotify/) &nbsp;•&nbsp; **Front Panel:** `Background Session Daemon` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • `libdbus-1` (`org.freedesktop.Notifications`)

A lightweight C11 and OSF/Motif 2.3 implementation of the Freedesktop D-Bus Desktop Notifications specification (`org.freedesktop.Notifications`).

<p align="center">
  <img src="assets/screenshots/dtnotify.png" alt="dtNotify rendering a 3D beveled Motif D-Bus toast" width="520" />
</p>

### Highlights
- **Non-Focus-Stealing 3D Beveled Motif Toast Popups** — Stacks up to 4 concurrent `override_redirect` dark Motif notification cards in the top-right corner with cyan accent bars, click-to-dismiss, and automatic timeout expiry.
- **Zero Heavy Dependencies** — Binds `libdbus-1.so.3` dynamically in pure C (`<55 KB` binary) so `notify-send`, browsers, `dtDrives`, and `dtWallpaper` work natively under CDE.

```bash
cd dtNotify && ./install.sh
```
---

## <img src="assets/icons/dtosk.png" width="40" height="40" align="absmiddle" alt="dtOSK icon" /> dtOSK

**Folder:** [`./dtOSK/`](./dtOSK/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • X11 `XTestFakeKeyEvent` (`libXtst`)

A focus-safe native C11 / OSF Motif 2.3 on-screen keyboard designed for touchscreen and stylus-driven CDE workstations.

<p align="center">
  <img src="assets/screenshots/dtosk.png" alt="dtOSK running under CDE dtwm" width="840" />
</p>

### Highlights
- **True `XWMHints(input = False)` Focus Preservation** — Tapping keys on `dtOSK` never steals X11 input focus away from `dtTerm`, `dtWrite`, `dtMail`, or web browsers.
- **Full QWERTY + Sticky Modifiers** — Includes `Esc`, navigation arrows, `Tab`, `Caps`, sticky one-shot `Shift` / `Ctrl` / `Alt` / `Super` modifiers, and synthesized `XTestFakeKeyEvent` keystrokes.

```bash
cd dtOSK && ./install.sh
```
---

## <img src="assets/icons/dtpen.png" width="40" height="40" align="absmiddle" alt="dtPen icon" /> dtPen

**Folder:** [`./dtPen/`](./dtPen/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Xlib • `libpng` • `xsetwacom`

Native C11 / OSF Motif 2.3 Wacom digitizer calibration utility and zero-latency Xlib vector ink scratchpad.

<p align="center">
  <img src="assets/screenshots/dtpen.png" alt="dtPen running under CDE dtwm" width="780" />
</p>

### Highlights
- **1-Click Wacom Pressure & Palm-Rejection Tuning** — Switches `xsetwacom` stylus pressure curves (`Soft`, `Balanced`, `Firm`) and toggles capacitive finger touch on/off for rock-solid palm rejection.
- **Engineering Dark-Grid Vector Scratchpad** — Multi-color (`Cyan`, `White`, `Amber`, `Red`, `Green`) and multi-width (`Fine`, `Med`, `Bold`) stroke engine with Undo and direct 24-bit PNG export.

```bash
cd dtPen && ./install.sh
```
---

## <img src="assets/icons/dtrotate.png" width="40" height="40" align="absmiddle" alt="dtRotate icon" /> dtRotate

**Folder:** [`./dtRotate/`](./dtRotate/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / Workspace Menu` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • `xrandr` • `xsetwacom` • Linux IIO `pthread` Daemon

Synchronizes XRandR screen rotation (`0°`, `90° CCW`, `180°`, `90° CW`), Wacom stylus/multitouch input coordinate matrices, touchpad palm-disable, and CDE wallpaper scaling, paired with the `cde-autohw-daemon` IIO accelerometer auto-rotation daemon.

<p align="center">
  <img src="assets/screenshots/dtrotate.png" alt="dtRotate running under CDE dtwm" width="720" />
</p>

### Highlights
- **Synchronized Display + Digitizer Matrix Rotation** — Keeps stylus, touchscreen, external monitors (`--auto-display`), and CDE backdrops aligned across landscape and portrait tablet orientations.
- **Threaded IIO Hardware Daemon (`cde-autohw-daemon`)** — Polls 3-axis accelerometer orientation and ROHM USB HID ambient light sensors on separate threads so UI controls stay instantaneous.

```bash
cd dtRotate && ./install.sh
```
---

## <img src="assets/icons/dtsensors.png" width="40" height="40" align="absmiddle" alt="dtSensors icon" /> dtSensors

**Folder:** [`./dtSensors/`](./dtSensors/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Double-Buffered Xlib • Linux IIO & `hwmon`

An avionics-inspired C11 / Xlib / OSF Motif 2.3 hardware sensor and attitude instrumentation deck reading Linux Industrial I/O (`/sys/bus/iio/devices`) and thermal sensors in real time.

<p align="center">
  <img src="assets/screenshots/dtsensors.png" alt="dtSensors running under CDE dtwm" width="820" />
</p>

### Highlights
- **Live Artificial Horizon & Tilt-Compensated Magnetic Compass** — Renders a 20 FPS pitch/roll attitude indicator (with zero-offset calibration) alongside a 360° compass rose and cardinal heading readout.
- **Ambient Light Lux, 3D Gyroscope & Thermal Deck** — Displays live illuminance (`lux`), 3-axis accelerometer/gyroscope vectors, CPU/PCH package temperatures, and battery wattage.

```bash
cd dtSensors && ./install.sh
```
---

## <img src="assets/icons/dtwwan.png" width="40" height="40" align="absmiddle" alt="dtWWAN icon" /> dtWWAN

**Folder:** [`./dtWWAN/`](./dtWWAN/) &nbsp;•&nbsp; **Front Panel:** `Radio Apps Subpanel / dtTray` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • ModemManager (`mmcli`)

Native C11 / OSF Motif 2.3 4G LTE cellular transceiver, SMS, and GNSS/GPS field console powered by ModemManager.

<p align="center">
  <img src="assets/screenshots/dtwwan.png" alt="dtWWAN running under CDE dtwm" width="760" />
</p>

### Highlights
- **Cellular Transceiver & Signal Telemetry** — Displays carrier, access technology (`LTE`/`HSPA`), signal quality bar, IMEI, and 1-click radio/WWAN connection controls.
- **Integrated GNSS/GPS Fix & SIM SMS Reader** — Streams live 3D GPS latitude, longitude, altitude, and UTC fix timestamps (with 1-click clipboard copy) alongside stored modem/SIM SMS messages.

```bash
cd dtWWAN && ./install.sh
```
---

## <img src="assets/icons/dtperf.png" width="40" height="40" align="absmiddle" alt="dtPerf icon" /> dtPerf

**Folder:** [`./dtPerf/`](./dtPerf/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / dtTray Perfmeter` &nbsp;•&nbsp; **Stack:** C11 • OSF/Motif 2.3 (`libXm`) • Double-Buffered Xlib • `/proc` Telemetry

A fast C11 / Xlib / OSF Motif 2.3 workstation performance monitor inspired by SGI IRIX `gr_osview` and Sun CDE `perfmeter`.

<p align="center">
  <img src="assets/screenshots/dtperf.png" alt="dtPerf running under CDE dtwm" width="780" />
</p>

### Highlights
- **Triple Oscilloscope Strip-Charts + Per-Core Bars** — Tracks **CPU Utilization** (`User` + `Kernel` overlay), **Physical Memory & Swap**, and auto-ranging **Network Throughput (`RX`/`TX`)** above individual per-core bar meters.
- **Selectable `0.5s` / `1.0s` / `2.0s` Cadence** — Launches standalone or with a single click on the embedded `dtTray` Front Panel perfmeter.

```bash
cd dtPerf && ./install.sh
```
---

## <img src="assets/icons/dtsaver.png" width="40" height="40" align="absmiddle" alt="dtSaver icon" /> dtSaver

**Folder:** [`./dtSaver/`](./dtSaver/) &nbsp;•&nbsp; **Front Panel:** `CDE Style Manager -> Screen` &nbsp;•&nbsp; **Stack:** C11 • Xlib / `Xrender` / `libXss` • CDE `libDtSvc` (`DtSaverGetWindows`) • POSIX `/dev/shm`

Native C11 screensaver and staged display-power suite integrating directly with CDE `dtsession` and **Style Manager -> Screen**:

<p align="center">
  <img src="assets/screenshots/dtsaver.png" alt="dtSaver 3D wireframe terrain HUD running under CDE dtwm" width="820" />
</p>

### Highlights
- **3D Perspective Wireframe Terrain & Telemetry HUD (`cde-saver-hud`)** — Renders a synth/SGI 3D terrain flyover with a live clock, battery, load-average, thermal, and magnetic heading HUD inside `dtsession` lock windows, Style Manager preview boxes, or standalone (`--window`).
- **Boot-Persistent `/dev/shm` ESPHamClock Saver & Staged Idle Controller (`cde-hamclock-saver` + `cde-hamclock-mgr`)** — Streams a headless `1600×960` `ESPHamClock` framebuffer over shared memory (with interactive Unix-socket mouse/keyboard passthrough) and enforces staged `15m` unlocked saver, `20m` backlight dim, and `30m` `LockDisplay` + DPMS power-off.

```bash
cd dtSaver && ./install.sh
```
---

## <img src="assets/icons/dtwallpaper.png" width="40" height="40" align="absmiddle" alt="dtWallpaper icon" /> dtWallpaper

**Folder:** [`./dtWallpaper/`](./dtWallpaper/) &nbsp;•&nbsp; **Front Panel:** `Utilities Subpanel / Workspace Menu` &nbsp;•&nbsp; **Stack:** Python 3 • `ctypes` `libX11` / `libXm` / `libDtSvc` • CDE `dtksh` Motif Dialog

An atomic, zero-flicker daily Bing wallpaper engine built specifically for CDE's multi-workspace `DtWsm` backdrop architecture.

<p align="center">
  <img src="assets/screenshots/dtwallpaper.png" alt="dtWallpaper backdrop and Motif info dialog under CDE dtwm" width="820" />
</p>

### Highlights
- **Atomic `RetainPermanent` X11 Pixmap Swap** — Paints 24-bit scaled backdrops directly onto `dtwm`'s per-workspace backdrop windows with zero grey-screen lag on login or wake (`--auto` / `--reapply`).
- **Offline Archive Navigation & Favorite Lock** — Browse `--prev` / `--next` across cached wallpapers even when offline, lock favorites with `--toggle-keep`, and inspect photo metadata via `--info`.

```bash
cd dtWallpaper && ./install.sh
```
---

## Companion Architecture Packs: [`dtSubpanel/`](./dtSubpanel/) & [`dtSession/`](./dtSession/)

Alongside the 47 applications above, `./install-all.sh` builds and installs two native C11 / `LD_PRELOAD` CDE session infrastructure packs:
- **[`dtSubpanel/`](./dtSubpanel/)** (`libdtwm_subpanel_cols.so` + `dtwm-wrapper`) — Automatically reflows tall CDE Front Panel subpanels (such as **Utilities**) into balanced multi-column grids that never overlap the main Front Panel.
- **[`dtSession/`](./dtSession/)** (`libdtterm_smartclip.so`, `libdtsession_lockwake.so`, `cde-restart-wm`, `cde-apply-layout`, `vscode-cde-wm`, plus sanitized `dtwmrc.sample` & `sessionetc.sample`) — Adds smart `Ctrl+C`/`Ctrl+V` clipboard support to stock `dtterm`, DPMS display wake on lock-screen input, zero-confirm `dtwm` restarts, and native 3D beveled Motif resize borders for Visual Studio Code under `dtwm`.

---

## License

Released under the [MIT License](./LICENSE).
