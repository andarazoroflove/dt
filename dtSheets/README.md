# dtSheets — CDE Workstation Spreadsheet & Charting Suite

`dtSheets` is a Common Desktop Environment (CDE) OSF/Motif workstation clone of **LibreOffice Calc**, pairing authentic 3D beveled Motif chrome, dynamic `xrdb` `ColorPalette` integration, custom Cairo row/column rulers, a 125+ function **Function Wizard**, and a built-in **High-DPI Cairo Chart Wizard** with an in-process **LibreOfficeKit 25.2 (`scalc`)** calculation and tile-rendering engine.

---

## Highlights

- **In-Process LibreOfficeKit 25.2 `scalc` Engine**:
  - Full Excel/Calc formula evaluation (`SUM`, `AVERAGE`, `VLOOKUP`, `INDEX`/`MATCH`, `PMT`, `NPV`, `IRR`, `IFERROR`, `SUMIFS`, `STDEV`, `LINEST`, etc.), cell styles, conditional number formatting, sorting, AutoFilter, Freeze Panes, merged cells, and embedded graphics.
  - Non-blocking VCL event pump (`AcquireSolarMutex` / `Reschedule(False)` / `ReleaseSolarMutex`) integrated cleanly with the GTK 3 main loop.
- **Authentic CDE OSF/Motif Livery**:
  - Dynamically binds to the active CDE `xrdb` palette (`~/.dt/palettes/` or `/usr/dt/palettes/`) with `#AEB2C3` 3D raised/sunken bevels, `#FFF7E9` warm cream formula and dialog wells, and `#EEF4DB` greenbar lists.
  - **Custom Cairo 3D Beveled Column (`A, B, C...`) & Row (`1, 2, 3...`) Headers** aligned pixel-for-pixel with `.uno:ViewRowColumnHeaders` across scroll and zoom levels (`50%`–`300%`), complete with active-cell gold/blue highlighting, click-to-select row/column, and drag-border resizing.
  - **Classic Formula Bar**: Sunken Name Box (`A1`, `B2:E12`), `[fx]` Function Wizard dialog, `[∑]` Quick AutoSum menu, `[✖]`/`[✔]` edit controls, and live `LOK_CALLBACK_CELL_FORMULA` synchronization.
  - **Motif Sheet Tab Bar & Live Selection Status Bar**: Multi-sheet 3D tabs (`Insert`, `Rename`, `Duplicate`, `Delete`) plus live `COUNT`, `SUM`, `AVG`, `MIN`, and `MAX` readouts over any selected range.
- **High-DPI Cairo Chart Wizard (`📊 Insert Chart`)**:
  - Generates crisp workstation charts (**Clustered Column**, **Horizontal Bar**, **Multi-Series Line**, **Area**, **Pie / Donut**, and **XY Scatter + Linear Trendline**) directly from selected cell ranges and embeds them onto the worksheet via `.uno:InsertGraphic` (or exports standalone PNGs).
- **5 Built-In Workstation Templates** (`Templates` menu):
  1. *Quarterly Financial Budget & Variance Rollup*
  2. *Engineering Bill of Materials (BOM) & Unit Cost Model*
  3. *Loan Amortization & NPV/PMT Financial Calculator*
  4. *Scientific Telemetry Log & Linear Regression*
  5. *Software Sprint & Milestone Tracker*

---

## Comprehensive File Format Support

### Open Support
- **Microsoft Office 2019 / 365 & Legacy Excel**: `.xlsx`, `.xlsm`, `.xltx`, `.xltm`, `.xlsb` (Excel Binary Workbook), `.xls`, `.xlt`, `.xml`
- **OpenDocument**: `.ods`, `.ots`, `.fods`
- **Classic & Workstation Spreadsheets**:
  - **Lotus 1-2-3**: `.wk1`, `.wks`, `.123`, `.wk3`, `.wk4`
  - **Quattro Pro**: `.wb1`, `.wb2`, `.wq1`, `.qpw`
  - **SYLK (Symbolic Link)**: `.slk`, `.sylk`
  - **VisiCalc DIF (Data Interchange Format)**: `.dif`
  - **dBASE III+ / IV Table**: `.dbf`
  - **Gnumeric XML Spreadsheet**: `.gnumeric`, `.gnm` (gzipped or plain XML)
  - **Apple Numbers / ClarisWorks / MS Works / StarCalc**: `.numbers`, `.cwk`, `.wps`, `.sxc`, `.stc`, `.sdc`
  - **Delimited & Web Tables**: `.csv`, `.tsv`, `.tab`, `.html`

### Save & Save As Support
- **Office 2019 / 365 Workbook (`.xlsx`)**, **Macro-Enabled (`.xlsm`)**, and **Excel Template (`.xltx`)**
- **OpenDocument Spreadsheet (`.ods`)**, **Template (`.ots`)**, and **Flat XML (`.fods`)**
- **Legacy Excel 97–2003 (`.xls`)**
- **CSV (`.csv`)** and **TSV (`.tsv`)**
- **SYLK Symbolic Link (`.slk`)** (preserves values and R1C1 formulas)
- **VisiCalc DIF (`.dif`)** (`TABLE` / `VECTORS` / `TUPLES` / `DATA` / `BOT` / `EOD`)
- **dBASE III+ Binary Table (`.dbf`)** (`0x03` header, typed `C`/`N` field descriptors, records)
- **Lotus 1-2-3 Release 2 Binary Worksheet (`.wk1`)** (`BOF 0x0406`, IEEE-754 `NUMBER`, `LABEL`, `EOF`)
- **Gnumeric XML Workbook (`.gnumeric`)** (gzipped `gnm:Workbook` v10 XML)
- **HTML Table Report (`.html`)**, **PDF Document (`.pdf`)**, and **PNG Sheet Snapshot (`.png`)**

---

## Installation & Usage

```bash
./install.sh
```

Installs:
- `~/.local/bin/dtsheets` (and `~/.local/bin/dtSheets` symlink)
- `~/.dt/icons/dtsheets.{pm,l.pm,m.pm,s.pm,t.pm}`
- `~/.dt/types/dtsheets.dt` and `~/.dt/types/fp_dynamic/dtsheets1.fp`

### CLI Usage

```bash
dtsheets                         # Blank workbook
dtsheets quarterly_model.xlsx    # Open existing spreadsheet
dtsheets --self-test             # Headless LibreOfficeKit & format round-trip verification
DT_SCREENSHOT_DEMO=1 dtsheets    # Launch pre-populated multi-sheet budget + chart showcase
```
