# dtSlides — CDE Presentation Studio & Slide Show Engine

`dtSlides` is a full-featured, workstation-grade Common Desktop Environment (CDE) OSF/Motif clone of **LibreOffice Impress & Presenter**, powered in-process by **LibreOfficeKit 25.2**, **GTK 3**, **Cairo**, and **NumPy**.

---

## Key Features

### 1. Authentic CDE OSF/Motif Workstation Studio
- **Dynamic CDE Palette Binding**: Reads the active `ColorPalette` from `xrdb` (`~/.dt/palettes` / `/usr/dt/palettes`), styling toolbars in 3D beveled `#AEB2C3` Motif chrome, `#FFF7E9` sunken cream Speaker Notes & dialog wells, and `#EEF4DB` greenbar slide browsers.
- **3-Pane Classic Impress Workstation Layout + Light-Table Sorter Grid**:
  - **Left Pane (`210px`)**: Scrollable **Slide Sorter Thumbnail Strip** rendering live `16:9` / `4:3` previews via `paintPartTile()` with slide badges, transition glyphs, active crimson/gold Motif bevel frame, and right-click context actions (`New Slide After`, `Duplicate`, `Delete`, `Move Up`, `Move Down`, `Export Slide PNG`).
  - **Center Stage**: Sunken dark-slate studio desk framing the drop-shadowed interactive WYSIWYG slide canvas (optional alignment gridlines & center snap crosshair guides, `Ctrl+Scroll` zoom `25%`–`300%`, and `Fit Slide`), above a collapsible **Sunken `#FFF7E9` Speaker Notes Drawer**.
  - **Right Pane (`245px`, collapsible)**: Quick **6-Icon Slide Layout Grid**, **8 Master Deck Color Themes**, and **Slide Transition & Timing Panel** (`None`, `Cross-Fade`, `Push Left`, `Push Up`, `Barn-Door Wipe`, `Iris / Zoom`, `Dissolve`, `0.3s`–`1.5s` duration, `Apply to All Slides`, and `Manual` or `3s`–`60s` Auto-Advance).
  - **Slide Sorter Light-Table Grid**: Toggleable multi-column overview for rapid visual reordering, duplication, and deck organization.

### 2. Interactive Canvas Editing, Vector Shapes, Tables & Charts
- Direct in-process **LibreOfficeKit 25.2** editing with blinking visible text caret, text range highlights, and **8-handle Graphic / Shape / Textbox selection & drag-resize**.
- Two-row workstation command ribbon:
  - **Row 1 (Presentation & Insert)**: `New`, `Templates ▾`, `Open`, `Save`, `Save As`, `Export PDF`, `Export HTML5` | `Undo`, `Redo` | `+ New Slide`, `Duplicate`, `Delete`, `Move ↑`, `Move ↓` | `Text Box`, `Shape ▾` (`Rectangle`, `Rounded Rectangle`, `Circle/Ellipse`, `Right Arrow`, `Speech Callout`, `5-Point Star`, `Diamond`, `Line`), `Image`, `Table`, `📊 Chart` | `▶ Start Show (F5)`, `▶ Current (Shift+F5)`, `🖥 Console`.
  - **Row 2 (Formatting & Arrangement)**: `Layout ▾`, `Theme ▾`, Font Family, Font Size, `B`, `I`, `U`, `Shadow`, `Text Color`, `Fill Color` | `Left`, `Center`, `Right`, `• List`, `1. List` | `Front`, `Back` | `▦ Slide Sorter Grid`.
- **Interactive Vector Chart Studio (`📊 Chart`)**: Live-previewed builder for Clustered Column, Horizontal Benchmark Bars, Multi-Point Trend Line, and Executive Donut / Pie charts synchronized with the active Master Theme.

### 3. Borderless Fullscreen Show (`F5`) & Companion Presenter Console
- **`_MOTIF_WM_HINTS` Borderless Cinema Mode**: Removes `dtwm` decorations for edge-to-edge fullscreen slide projection with `60 FPS` Cairo transitions.
- **Live Presenter Tools**:
  - `Space` / `Right` / `Down` / `Left-Click`: Next slide
  - `Left` / `Up` / `BackSpace` / `Right-Click`: Previous slide
  - `Home` / `End`: First / Last slide
  - `L` (or `Ctrl` + Mouse Move): **Glowing Red Laser Pointer** with fading trail
  - `P` (`1` = Red, `2` = Cyan, `3` = Gold, `C` = Clear): **Live Presenter Ink Pen**
  - `B` / `W`: Black-out / White-out audience screen
  - `Esc`: Exit fullscreen show
- **Companion Presenter Console (`🖥 Console`)**: Dedicated workstation window displaying Current Slide, Next Slide preview, zoomable `#FFF7E9` Speaker Notes (`A-` / `A+`), slide counter, wall clock, and a `Start / Pause / Reset` **Talk Elapsed Timer**.

### 4. Built-In Multi-Slide Templates & 8 Master Color Themes
- **4 Built-In Multi-Slide Presentation Templates**:
  1. *CDE Workstation Architecture & Executive Briefing* (5 slides — auto-loaded when `DT_SCREENSHOT_DEMO=1`)
  2. *Engineering Systems Design & Benchmark Review* (4 slides)
  3. *Quarterly Product Roadmap & Metrics Pitch* (4 slides)
  4. *Academic Research Seminar Deck* (4 slides)
- **8 Master Deck Color Themes**:
  *CDE Crimson Executive*, *Workstation Slate & Cyan*, *Solaris Midnight*, *Warm Ivory Academic*, *Forest Engineering*, *Amber Phosphor*, *Blueprint Technical*, and *Clean Daylight*.

---

## Supported File Formats

### Open Support
- **Microsoft Office 2019 / 365 & Legacy PowerPoint**: `.pptx`, `.pptm`, `.ppsx`, `.potx`, `.potm`, `.ppt`, `.pps`, `.pot`
- **OpenDocument Presentation & Drawing**: `.odp`, `.otp`, `.fodp`, `.odg`, `.fodg`
- **Apple Keynote & ClarisWorks / AppleWorks**: `.key`, `.cwk`
- **StarImpress / OpenOffice 1.0**: `.sxi`, `.sti`, `.sdd`, `.sda`
- **WordPerfect Graphics & Computer Graphics Metafile**: `.wpg`, `.cgm`

### Save & Export Support
1. **Office 2019 / 365 PowerPoint Presentation (`.pptx`)**
2. **Office 2019 / 365 PowerPoint Macro-Enabled (`.pptm`)**
3. **Office 2019 / 365 PowerPoint Auto-Show (`.ppsx`)**
4. **Office 2019 / 365 PowerPoint Template (`.potx`)**
5. **OpenDocument Presentation (`.odp`)**, **Template (`.otp`)**, and **Flat XML (`.fodp`)**
6. **PowerPoint 97–2003 Legacy (`.ppt`)** and **Template (`.pot`)**
7. **PDF Presentation Deck (`.pdf`)**
8. **SVG Vector Slide (`.svg`)**
9. **Standalone Interactive HTML5 Presentation Deck (`.html`)** — zero-dependency single-file web viewer with keyboard navigation, fullscreen toggle (`F`), thumbnail light-table (`G`), laser pointer (`L`), and speaker notes drawer (`N`)
10. **High-DPI Slide Raster Exports (`.png`, `.jpg`)** at `1920×1080`

---

## Installation & Verification

```bash
# Run deterministic headless self-test (verifies LOKit 25.2, tile rendering & all format round-trips)
./dtslides --self-test

# Install binary, CDE XPM icons, Front Panel control & MIME Action definitions
./install.sh

# Launch presentation studio (or open any deck directly)
dtslides
dtslides quarterly_review.pptx
```
