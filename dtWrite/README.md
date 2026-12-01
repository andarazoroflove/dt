# dtWrite — CDE Workstation Word Processor

**`dtWrite`** is a Common Desktop Environment (CDE) OSF/Motif clone of **LibreOffice Writer**, powered in-process by **LibreOfficeKit 25.2** (`libmergedlo.so`) with GTK 3, custom Cairo page/ruler/overlay rendering, and universal modern & classic word-processing document support.

![dtWrite Icon](../assets/icons/dtwrite.png)

## Highlights

- **Authentic CDE OSF/Motif Workstation Livery**:
  - Dynamically queries `xrdb -query` and `~/.dt/palettes` / `/usr/dt/palettes` (e.g. `Crimson.dp`) for beveled 3D Motif chrome (`#AEB2C3` fallback), active selection highlights, warm cream `#FFF7E9` entry/list wells, and `#EEF4DB` greenbar sidebar rows.
  - Dual Motif toolbars (Standard + Typography/Paragraph Formatting) with custom crisp Cairo vector icons, plus an auto-revealing **Contextual Table Bar** when editing inside tables.
  - Custom Cairo **Horizontal & Vertical Workstation Rulers** (inch/cm switchable) synchronized live with `getPartPageRectangles()` and `LOK_CALLBACK_RULER_UPDATE`, displaying page margins and active paragraph indents.
  - Collapsible left **Document Navigator & Page Thumbnails** pane with live heading outline jump, document statistics, and multi-page thumbnail previews rendered via `paintTile()`.
  - Collapsible **Find & Replace Bar** (`Ctrl+F` / `Ctrl+H`) with Find Prev/Next, Highlight All, Replace, Replace All, and Match Case.
  - Native CDE Motif dialogs for **Insert Table**, **Insert/Edit Hyperlink**, **Page Setup & Margins**, **Special Characters**, **Insert Comment**, **Go to Page**, and **Word Count & Document Statistics**.
  - **6 Built-In Workstation Document Templates**:
    1. *Executive Business Letter*
    2. *UNIX Engineering Specification (RFC / Design Doc)*
    3. *Academic / IEEE Two-Section Paper*
    4. *Professional Resume / CV*
    5. *Project Meeting Minutes & Action Table*
    6. *Classic Memorandum*

## Universal File Format Support

### Open Formats
- **Microsoft Office 2019 / 365 & Legacy Word**: `.docx`, `.docm`, `.dotx`, `.dotm`, `.doc`, `.dot`, `.xml`
- **OpenDocument (ODF)**: `.odt`, `.ott`, `.fodt`
- **WordPerfect**: `.wpd`, `.wp`, `.wp5`, `.wp6`
- **AbiWord**: `.abw`, `.zabw`
- **Classic & Workstation Word Processors**: Microsoft Works (`.wps`), Lotus Word Pro (`.lwp`), ClarisWorks / AppleWorks (`.cwk`), Apple Pages (`.pages`), StarWriter / OpenOffice 1.0 (`.sxw`, `.stw`, `.sdw`), PocketWord (`.psw`), Hangul (`.hwp`), T602 (`.602`), FictionBook (`.fb2`)
- **Web, Markup & Plain Text**: Rich Text (`.rtf`), GitHub-Flavored Markdown (`.md`, `.markdown`), HTML / XHTML (`.html`, `.htm`, `.xhtml`), Plain Text (`.txt`)

### Save & Save As Formats
- **Office 2019 / 365 Word**: `.docx`, `.docm`, `.dotx` (OOXML Word Template)
- **OpenDocument**: `.odt`, `.ott`, `.fodt`
- **Legacy Word 97–2003**: `.doc`
- **WordPerfect 5.1 Binary**: `.wpd` (genuine 16-byte `\xffWPC` binary exporter preserving headings, paragraphs, tables, bold/italic/underline paired codes, page breaks, and WP multinational characters — round-trips cleanly via `libwpd`)
- **AbiWord**: `.abw` and gzip-compressed `.zabw` (dual-engine AWML 1.0 XML serializer + `/usr/bin/abiword` integration, round-tripping cleanly via `libabw`)
- **Rich Text & Works Compatible**: `.rtf`, `.wps`
- **Web, Markup & Publishing**: GitHub-Flavored Markdown (`.md`), HTML5 (`.html`), XHTML (`.xhtml`), DocBook/XML (`.xml`), EPUB E-Book (`.epub`), PDF Document (`.pdf`), PNG Page Image (`.png`), Plain Text (`.txt`)

## Keyboard Shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+N` | New Blank Document |
| `Ctrl+O` | Open Document |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As |
| `Ctrl+P` | Print / Export PDF |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cut / Copy / Paste |
| `Ctrl+A` | Select All |
| `Ctrl+F` / `Ctrl+H` | Find & Replace Bar |
| `Ctrl+B` / `Ctrl+I` / `Ctrl+U` | Bold / Italic / Underline |
| `Ctrl+L` / `Ctrl+E` / `Ctrl+R` / `Ctrl+J` | Align Left / Center / Right / Justify |
| `Ctrl+K` | Insert Hyperlink |
| `Ctrl+Return` | Insert Page Break |
| `Ctrl+F12` | Insert Table Dialog |
| `F5` | Toggle Document Navigator Sidebar |
| `Ctrl++` / `Ctrl+-` / `Ctrl+0` | Zoom In / Zoom Out / 100% |

## Installation & Verification

```bash
# Run deterministic headless self-test (verifies LOKit boot, rendering, and all format round-trips)
./dtwrite --self-test

# Install binary, CDE Front Panel control, icons, and File Manager associations
./install.sh
```
