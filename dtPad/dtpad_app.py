#!/usr/bin/env python3
"""
dtPad — Fullscreen Toughbook Pen Legal Pad & Drawing Pad for CDE
=================================================================
Tailored for Panasonic Toughbook CF-C2 (Wacom 056a:5005 + XInput2 stylus/touch)
running Common Desktop Environment (dtwm).

Features:
- Fullscreen window under CDE dtwm with a single-line, pen-friendly Motif toolbar
  directly beneath the window-close title bar.
- 4 ruled legal-pad paper themes: White, Pale Yellow (default), Pale Pink, Pale Blue
  (swapping colors NEVER wipes page contents).
- Ruled Lines ON/OFF toggle button (switch between legal pad & blank drawing pad
  at any time without losing ink or objects).
- Pen stroke thickness control (- / badge / + & preset popover), Pen Ink Color
  chooser (12 quick inks + full RGB wheel), thick translucent Highlighter brush,
  and layer-aware Eraser (never leaves colored streaks when changing paper color).
- Textbox tool: click/drag to add editable, movable, resizable keyboard text boxes
  (with 1-tap Toughbook On-Screen Keyboard helper).
- Clipboard Image Paste (Ctrl+V or Paste button): paste images directly onto the pad,
  drag to move, and grab corner/edge handles with the pen to resize.
- Polygons / Shapes box right on the single-line toolbar: Square, Rectangle, Circle,
  Oval, Rounded Rectangle, and Arrows — draw AND resize/move with pen handles.
- Save & Export to multi-page vector .pdf, .png, and lossless editable .dtpad JSON.
- Tablet rotational buttons (0°, 90°L, 180°, 90°R, Cycle) wired to cde-rotate-screen
  with automatic fullscreen window + Wacom calibration refresh.
"""

import base64
import copy
import datetime
import io
import json
import math
import os
import signal
import socket
import subprocess
import sys
import time
from pathlib import Path

# Safety pass-through: if CDE dtsession invokes lowercase `dtpad -server` at login,
# hand off cleanly to stock `/usr/dt/bin/dtpad` so session startup is unaffected.
if any(flag in sys.argv[1:] for flag in ("-server", "-standAlone", "-noBlocking")):
    stock_dtpad = "/usr/dt/bin/dtpad"
    if os.path.exists(stock_dtpad):
        os.execv(stock_dtpad, [stock_dtpad] + sys.argv[1:])

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GdkPixbuf", "2.0")
gi.require_version("Pango", "1.0")
gi.require_version("PangoCairo", "1.0")
from gi.repository import Gtk, Gdk, GdkPixbuf, GLib, Pango, PangoCairo
import cairo

HOME = Path.home()
SAVE_DIR = HOME / "Documents" / "dtPad"
STATE_DIR = HOME / ".local" / "share" / "dtpad"
SINGLETON_SOCK = f"/tmp/dtpad_{os.getuid()}.sock"
ROTATE_BIN = str(HOME / ".local" / "bin" / "cde-rotate-screen")
OSK_BIN = str(HOME / ".local" / "bin" / "cde-osk")

PAPER_THEMES = {
    "white": {
        "name": "White",
        "bg": (0.988, 0.988, 0.980),          # #FCFCFA crisp bond paper
        "hex": "#FCFCFA",
        "rule": (0.630, 0.775, 0.895, 0.42),  # gentle, slightly dimmer sky-blue rule
        "margin": (0.830, 0.360, 0.360, 0.44),# subtle double red margin
        "head": (0.530, 0.690, 0.830, 0.48),
    },
    "yellow": {
        "name": "Pale Yellow",
        "bg": (1.000, 0.969, 0.745),          # #FFF7BE canary legal pad
        "hex": "#FFF7BE",
        "rule": (0.545, 0.735, 0.865, 0.42),  # gentle, slightly dimmer cyan-blue legal rule
        "margin": (0.825, 0.320, 0.320, 0.45),# subtle double red margin
        "head": (0.470, 0.655, 0.800, 0.48),
    },
    "pink": {
        "name": "Pale Pink",
        "bg": (1.000, 0.898, 0.929),          # #FFE5ED rose legal pad
        "hex": "#FFE5ED",
        "rule": (0.755, 0.595, 0.695, 0.38),  # soft, dimmed plum-rose rule
        "margin": (0.720, 0.260, 0.390, 0.42),# soft rose double margin
        "head": (0.680, 0.490, 0.605, 0.46),
    },
    "blue": {
        "name": "Pale Blue",
        "bg": (0.894, 0.949, 0.992),          # #E4F2FD pastel blue pad
        "hex": "#E4F2FD",
        "rule": (0.550, 0.715, 0.865, 0.42),  # soft steel-blue rule
        "margin": (0.785, 0.330, 0.350, 0.44),# soft coral double margin
        "head": (0.465, 0.630, 0.795, 0.48),
    },
}

QUICK_INKS = [
    ("Jet Black",       "#141619"),
    ("Legal Blue",      "#123E8A"),
    ("Royal Blue",      "#1E64D8"),
    ("Crimson Red",     "#C62828"),
    ("Forest Green",    "#1B6E32"),
    ("Deep Purple",     "#5E2B97"),
    ("Burnt Orange",    "#D85A12"),
    ("Sepia Brown",     "#5D3A1A"),
    ("Teal",            "#006978"),
    ("Magenta",         "#AD1457"),
    ("Slate Gray",      "#4A5568"),
    ("White Chalk",     "#FFFFFF"),
]

HIGHLIGHT_COLORS = [
    ("Neon Yellow",     "#FFE600"),
    ("Soft Green",      "#56F06E"),
    ("Pastel Pink",     "#FF6EB4"),
    ("Sky Cyan",        "#38D6FF"),
    ("Peach Orange",    "#FFB347"),
]

SHAPE_KINDS = [
    ("square", "Square / Rectangle (drag side handles for rectangle)"),
    ("circle", "Circle (1:1)"),
    ("oval",   "Oval / Ellipse"),
    ("rrect",  "Rounded Rectangle"),
    ("arrow",  "Arrow"),
]

RULE_SPACING = 30.0
TOP_HEADER_GAP = 54.0
LEFT_MARGIN_X = 82.0


def hex_to_rgba(hex_str: str, alpha: float = 1.0) -> tuple[float, float, float, float]:
    h = hex_str.lstrip("#")
    if len(h) != 6:
        return (0.08, 0.09, 0.10, alpha)
    return (
        int(h[0:2], 16) / 255.0,
        int(h[2:4], 16) / 255.0,
        int(h[4:6], 16) / 255.0,
        alpha,
    )


def rgba_to_hex(rgba: tuple) -> str:
    r = max(0, min(255, int(round(rgba[0] * 255))))
    g = max(0, min(255, int(round(rgba[1] * 255))))
    b = max(0, min(255, int(round(rgba[2] * 255))))
    return f"#{r:02X}{g:02X}{b:02X}"


def load_cde_palette() -> tuple[str, str]:
    chrome, sel = "#aeb2c3", "#2c567e"
    try:
        out = subprocess.check_output(["xrdb", "-query"], text=True, stderr=subprocess.DEVNULL)
        pal_name = "Crimson.dp"
        for ln in out.splitlines():
            if "ColorPalette:" in ln:
                pal_name = ln.split(":", 1)[1].strip()
                break
        for pdir in (HOME / ".dt/palettes", Path("/usr/dt/palettes")):
            pf = pdir / pal_name
            if pf.is_file():
                hexes = [l.strip() for l in pf.read_text().splitlines() if l.strip().startswith("#")]
                if len(hexes) >= 3:
                    def norm16(h):
                        h = h.lstrip("#")
                        return f"#{h[0:2]}{h[4:6]}{h[8:10]}" if len(h) == 12 else "#" + h[:6]
                    chrome, sel = norm16(hexes[1]), norm16(hexes[2])
                break
    except Exception:
        pass
    return chrome, sel


def _shade_hex(hex_col: str, factor: float) -> str:
    h = hex_col.lstrip("#")
    if len(h) != 6:
        return hex_col
    r = max(0, min(255, int(int(h[0:2], 16) * factor)))
    g = max(0, min(255, int(int(h[2:4], 16) * factor)))
    b = max(0, min(255, int(int(h[4:6], 16) * factor)))
    return f"#{r:02x}{g:02x}{b:02x}"


def build_css(chrome: str, sel: str) -> bytes:
    hi = _shade_hex(chrome, 1.09)
    lo = _shade_hex(chrome, 0.93)
    hov_hi = _shade_hex(chrome, 1.15)
    sel_hi = _shade_hex(sel, 1.14)
    sel_lo = _shade_hex(sel, 0.88)
    return f"""
    window, dialog, popover, .background {{
        background-color: {chrome};
        color: #111318;
        font-family: "DejaVu Sans", "Liberation Sans", sans-serif;
        font-size: 7.8pt;
    }}
    .dtpad-bar {{
        background-image: linear-gradient(to bottom, {hi}, {lo});
        padding: 3px 3px;
        border-top: 1px solid #f4f6fb;
        border-bottom: 2px solid #4d5160;
    }}
    .dtpad-group {{
        padding: 0px 2px;
        border-right: 1px solid #6c7184;
        box-shadow: 1px 0px 0px #e8ebf4;
        margin-right: 2px;
    }}
    button.pad-btn, togglebutton.pad-btn {{
        min-height: 28px;
        min-width: 17px;
        padding: 1px 2px;
        margin: 0px 0px;
        border-radius: 1px;
        background-image: linear-gradient(to bottom, {hi}, {lo});
        color: #12151c;
        border-top: 1px solid #f6f8fd;
        border-left: 1px solid #f6f8fd;
        border-right: 1px solid #484c5a;
        border-bottom: 1px solid #484c5a;
        box-shadow: inset -1px -1px 0px rgba(0, 0, 0, 0.12), inset 1px 1px 0px rgba(255, 255, 255, 0.35);
        font-weight: 600;
    }}
    button.pad-btn:hover, togglebutton.pad-btn:hover {{
        background-image: linear-gradient(to bottom, {hov_hi}, {chrome});
    }}
    button.pad-btn:active, togglebutton.pad-btn:checked {{
        background-image: linear-gradient(to bottom, {sel_lo}, {sel_hi});
        color: #ffffff;
        border-top: 1px solid #262a36;
        border-left: 1px solid #262a36;
        border-right: 1px solid #eef0f7;
        border-bottom: 1px solid #eef0f7;
        box-shadow: inset 1px 1px 2px rgba(0, 0, 0, 0.35);
    }}
    togglebutton.rot-active:checked {{
        background-image: linear-gradient(to bottom, #1d522d, #29703f);
        color: #ffffff;
    }}
    button.swatch-btn {{
        min-height: 28px;
        min-width: 20px;
        padding: 1px 1px;
        margin: 0px 0px;
        border-radius: 1px;
        background-image: linear-gradient(to bottom, {hi}, {lo});
        border-top: 1px solid #f6f8fd;
        border-left: 1px solid #f6f8fd;
        border-right: 1px solid #484c5a;
        border-bottom: 1px solid #484c5a;
    }}
    button.swatch-active {{
        background-image: linear-gradient(to bottom, {sel_lo}, {sel_hi});
        border-top: 1px solid #222630;
        border-left: 1px solid #222630;
        border-right: 1px solid #f0f2f8;
        border-bottom: 1px solid #f0f2f8;
    }}
    .toast-lbl {{
        background-color: #1c222d;
        color: #f7f9fc;
        padding: 5px 12px;
        border: 1px solid #d8dee9;
        font-weight: bold;
    }}
    """.encode("utf-8")


# ---------------------------------------------------------------------------
# Wacom Hardware Helper (056a:5005 + optional EMR Stylus)
# ---------------------------------------------------------------------------
class WacomHelper:
    def __init__(self):
        self.saved_props: dict[str, dict[str, str]] = {}

    def list_devices(self) -> list[str]:
        devs = []
        try:
            out = subprocess.check_output(
                ["xsetwacom", "--list", "devices"],
                text=True,
                stderr=subprocess.DEVNULL,
                timeout=1.5,
            )
            for line in out.splitlines():
                if "\tid:" in line:
                    devs.append(line.split("\tid:", 1)[0].strip())
        except Exception:
            pass
        return devs

    def tune_for_handwriting(self):
        for dev in self.list_devices():
            if dev not in self.saved_props:
                orig = {}
                for prop in ("Gesture", "Suppress", "RawSample"):
                    try:
                        val = subprocess.check_output(
                            ["xsetwacom", "--get", dev, prop],
                            text=True,
                            stderr=subprocess.DEVNULL,
                            timeout=1.0,
                        ).strip()
                        if val and "does not exist" not in val:
                            orig[prop] = val
                    except Exception:
                        pass
                self.saved_props[dev] = orig
            # Ensure crisp small handwriting loops and instant touch-down response
            for prop, val in (("Gesture", "off"), ("Suppress", "1"), ("RawSample", "2")):
                if prop in self.saved_props.get(dev, {}):
                    subprocess.run(
                        ["xsetwacom", "--set", dev, prop, val],
                        stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL,
                    )

    def restore(self):
        for dev, props in self.saved_props.items():
            for prop, val in props.items():
                subprocess.run(
                    ["xsetwacom", "--set", dev, prop, val],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                )


# ---------------------------------------------------------------------------
# Page Data Model
# ---------------------------------------------------------------------------
class PadPage:
    def __init__(self, width: int = 1366, height: int = 1366, paper: str = "yellow", show_lines: bool = True):
        self.width = max(1366, width)
        self.height = max(1366, height)
        self.paper = paper if paper in PAPER_THEMES else "yellow"
        self.show_lines = show_lines
        # strokes: list of dicts {kind: 'pen'|'highlighter'|'eraser', color:[r,g,b,a], width:float, points:[[x,y,p],...]}
        self.strokes: list[dict] = []
        # objects: list of dicts:
        #   image: {id, type:'image', x, y, w, h, png_b64}
        #   shape: {id, type:'shape', shape:'square'|'rect'|'circle'|'oval'|'rrect'|'arrow', x1, y1, x2, y2, color:[r,g,b,a], width:float}
        #   text:  {id, type:'text', x, y, w, h, text:str, font_size:int, color:[r,g,b,a]}
        self.objects: list[dict] = []
        self._pixbuf_cache: dict[str, GdkPixbuf.Pixbuf] = {}
        self.ink_dirty = True
        self.ink_surface: cairo.ImageSurface | None = None
        self.hilite_surface: cairo.ImageSurface | None = None

    def clone_state(self) -> dict:
        return {
            "width": self.width,
            "height": self.height,
            "paper": self.paper,
            "show_lines": self.show_lines,
            "strokes": copy.deepcopy(self.strokes),
            "objects": copy.deepcopy(self.objects),
        }

    def restore_state(self, st: dict):
        self.width = st["width"]
        self.height = st["height"]
        self.paper = st["paper"]
        self.show_lines = st["show_lines"]
        self.strokes = copy.deepcopy(st["strokes"])
        self.objects = copy.deepcopy(st["objects"])
        self.ink_dirty = True

    def ensure_size(self, min_w: int, min_h: int):
        nw = max(self.width, min_w)
        nh = max(self.height, min_h)
        if nw != self.width or nh != self.height:
            self.width = nw
            self.height = nh
            self.ink_dirty = True

    def get_pixbuf(self, obj: dict) -> GdkPixbuf.Pixbuf | None:
        oid = obj["id"]
        if oid in self._pixbuf_cache:
            return self._pixbuf_cache[oid]
        try:
            raw = base64.b64decode(obj["png_b64"])
            loader = GdkPixbuf.PixbufLoader.new_with_type("png")
            loader.write(raw)
            loader.close()
            pb = loader.get_pixbuf()
            if pb:
                self._pixbuf_cache[oid] = pb
            return pb
        except Exception:
            return None

    def to_dict(self) -> dict:
        return {
            "width": self.width,
            "height": self.height,
            "paper": self.paper,
            "show_lines": self.show_lines,
            "strokes": self.strokes,
            "objects": self.objects,
        }

    @classmethod
    def from_dict(cls, d: dict) -> "PadPage":
        p = cls(
            width=int(d.get("width", 1366)),
            height=int(d.get("height", 1366)),
            paper=d.get("paper", "yellow"),
            show_lines=bool(d.get("show_lines", True)),
        )
        p.strokes = d.get("strokes", [])
        p.objects = d.get("objects", [])
        p.ink_dirty = True
        return p


# ---------------------------------------------------------------------------
# Rendering Helpers (Shared by Live Canvas, PNG Export, and Vector PDF Export)
# ---------------------------------------------------------------------------
def draw_smooth_stroke_path(cr: cairo.Context, pts: list, base_w: float, kind: str, color: list | tuple):
    if not pts:
        return
    cr.save()
    if kind == "eraser":
        cr.set_operator(cairo.OPERATOR_CLEAR)
        cr.set_line_cap(cairo.LINE_CAP_ROUND)
        cr.set_line_join(cairo.LINE_JOIN_ROUND)
        cr.set_line_width(base_w)
    elif kind == "highlighter":
        cr.set_operator(cairo.OPERATOR_SOURCE)
        cr.set_source_rgba(color[0], color[1], color[2], 0.36)
        cr.set_line_cap(cairo.LINE_CAP_BUTT)
        cr.set_line_join(cairo.LINE_JOIN_ROUND)
        cr.set_line_width(base_w)
    else:
        cr.set_operator(cairo.OPERATOR_OVER)
        cr.set_source_rgba(color[0], color[1], color[2], color[3] if len(color) > 3 else 1.0)
        cr.set_line_cap(cairo.LINE_CAP_ROUND)
        cr.set_line_join(cairo.LINE_JOIN_ROUND)

    n = len(pts)
    if n == 1:
        x, y = pts[0][0], pts[0][1]
        p = pts[0][2] if len(pts[0]) > 2 else 1.0
        r = max(0.75, (base_w * (0.65 + 0.35 * p)) / 2.0)
        if kind == "highlighter":
            cr.rectangle(x - base_w * 0.25, y - base_w * 0.5, base_w * 0.5, base_w)
            cr.fill()
        else:
            cr.arc(x, y, r, 0, 2 * math.pi)
            cr.fill()
        cr.restore()
        return

    # Check if stroke has meaningful pressure variation (pen)
    has_var_p = (kind == "pen") and any(abs((pt[2] if len(pt) > 2 else 1.0) - 1.0) > 0.04 for pt in pts)
    if not has_var_p:
        cr.set_line_width(base_w)
        cr.move_to(pts[0][0], pts[0][1])
        for i in range(1, n - 1):
            mx = 0.5 * (pts[i][0] + pts[i + 1][0])
            my = 0.5 * (pts[i][1] + pts[i + 1][1])
            cr.curve_to(pts[i][0], pts[i][1], pts[i][0], pts[i][1], mx, my)
        cr.line_to(pts[-1][0], pts[-1][1])
        cr.stroke()
    else:
        # Pressure-sensitive segmented quadratic spline
        prev_x, prev_y = pts[0][0], pts[0][1]
        for i in range(1, n):
            cx, cy = pts[i][0], pts[i][1]
            p = pts[i][2] if len(pts[i]) > 2 else 1.0
            if i < n - 1:
                nx, ny = 0.5 * (cx + pts[i + 1][0]), 0.5 * (cy + pts[i + 1][1])
            else:
                nx, ny = cx, cy
            cr.set_line_width(max(0.8, base_w * (0.45 + 0.65 * p)))
            cr.move_to(prev_x, prev_y)
            cr.curve_to(cx, cy, cx, cy, nx, ny)
            cr.stroke()
            prev_x, prev_y = nx, ny
    cr.restore()


def draw_paper_background(cr: cairo.Context, page: PadPage, draw_w: float, draw_h: float):
    theme = PAPER_THEMES.get(page.paper, PAPER_THEMES["yellow"])
    bg = theme["bg"]
    cr.save()
    cr.set_source_rgb(bg[0], bg[1], bg[2])
    cr.rectangle(0, 0, draw_w, draw_h)
    cr.fill()

    if page.show_lines:
        # Subtle legal-pad top header double line
        hc = theme["head"]
        cr.set_source_rgba(*hc)
        cr.set_line_width(1.1)
        cr.move_to(0, TOP_HEADER_GAP - 4)
        cr.line_to(draw_w, TOP_HEADER_GAP - 4)
        cr.stroke()
        cr.set_line_width(0.75)
        cr.move_to(0, TOP_HEADER_GAP)
        cr.line_to(draw_w, TOP_HEADER_GAP)
        cr.stroke()

        # Horizontal ruled notepad lines (gentle, slightly dimmer print)
        rc = theme["rule"]
        cr.set_source_rgba(*rc)
        cr.set_line_width(0.85)
        y = TOP_HEADER_GAP + RULE_SPACING
        while y < draw_h:
            yy = int(y) + 0.5
            cr.move_to(0, yy)
            cr.line_to(draw_w, yy)
            y += RULE_SPACING
        cr.stroke()

        # Classic legal-pad double vertical left margin line
        mc = theme["margin"]
        cr.set_source_rgba(*mc)
        cr.set_line_width(0.95)
        for dx in (0.0, 4.0):
            xx = LEFT_MARGIN_X + dx + 0.5
            cr.move_to(xx, 0)
            cr.line_to(xx, draw_h)
        cr.stroke()
    cr.restore()


def draw_shape_object(cr: cairo.Context, obj: dict):
    cr.save()
    col = obj.get("color", [0.08, 0.09, 0.10, 1.0])
    lw = float(obj.get("width", 3.0))
    cr.set_source_rgba(col[0], col[1], col[2], col[3] if len(col) > 3 else 1.0)
    cr.set_line_width(lw)
    cr.set_line_join(cairo.LINE_JOIN_ROUND)
    cr.set_line_cap(cairo.LINE_CAP_ROUND)

    kind = obj.get("shape", "rect")
    x1, y1 = float(obj["x1"]), float(obj["y1"])
    x2, y2 = float(obj["x2"]), float(obj["y2"])

    if kind == "arrow":
        dx = x2 - x1
        dy = y2 - y1
        dist = math.hypot(dx, dy)
        cr.move_to(x1, y1)
        cr.line_to(x2, y2)
        cr.stroke()
        if dist > 4.0:
            angle = math.atan2(dy, dx)
            head_len = max(12.0, min(36.0, lw * 4.2 + 8.0))
            spread = 0.48
            ax1 = x2 - head_len * math.cos(angle - spread)
            ay1 = y2 - head_len * math.sin(angle - spread)
            ax2 = x2 - head_len * math.cos(angle + spread)
            ay2 = y2 - head_len * math.sin(angle + spread)
            cr.move_to(ax1, ay1)
            cr.line_to(x2, y2)
            cr.line_to(ax2, ay2)
            cr.stroke()
        cr.restore()
        return

    rx = min(x1, x2)
    ry = min(y1, y2)
    rw = max(2.0, abs(x2 - x1))
    rh = max(2.0, abs(y2 - y1))

    if kind in ("rect", "square"):
        cr.rectangle(rx, ry, rw, rh)
        cr.stroke()
    elif kind == "rrect":
        rad = min(rw * 0.22, rh * 0.22, 28.0)
        cr.new_sub_path()
        cr.arc(rx + rw - rad, ry + rad, rad, -math.pi / 2, 0)
        cr.arc(rx + rw - rad, ry + rh - rad, rad, 0, math.pi / 2)
        cr.arc(rx + rad, ry + rh - rad, rad, math.pi / 2, math.pi)
        cr.arc(rx + rad, ry + rad, rad, math.pi, 3 * math.pi / 2)
        cr.close_path()
        cr.stroke()
    elif kind in ("oval", "circle"):
        cx = rx + rw / 2.0
        cy = ry + rh / 2.0
        cr.save()
        cr.translate(cx, cy)
        cr.scale(rw / 2.0, rh / 2.0)
        cr.arc(0, 0, 1.0, 0, 2 * math.pi)
        cr.restore()
        cr.stroke()
    cr.restore()


def draw_text_object(cr: cairo.Context, obj: dict):
    txt = obj.get("text", "")
    if not txt:
        return
    cr.save()
    col = obj.get("color", [0.08, 0.09, 0.10, 1.0])
    fsize = int(obj.get("font_size", 16))
    x = float(obj["x"])
    y = float(obj["y"])
    w = max(60.0, float(obj.get("w", 260.0)))

    layout = PangoCairo.create_layout(cr)
    desc = Pango.FontDescription(f"DejaVu Sans {fsize}")
    layout.set_font_description(desc)
    layout.set_width(int((w - 10) * Pango.SCALE))
    layout.set_wrap(Pango.WrapMode.WORD_CHAR)
    layout.set_text(txt, -1)

    cr.set_source_rgba(col[0], col[1], col[2], col[3] if len(col) > 3 else 1.0)
    cr.move_to(x + 5, y + 4)
    PangoCairo.show_layout(cr, layout)
    cr.restore()


def draw_image_object(cr: cairo.Context, page: PadPage, obj: dict):
    pb = page.get_pixbuf(obj)
    if not pb:
        return
    pw = max(1, pb.get_width())
    ph = max(1, pb.get_height())
    x = float(obj["x"])
    y = float(obj["y"])
    w = max(16.0, float(obj["w"]))
    h = max(16.0, float(obj["h"]))
    cr.save()
    cr.translate(x, y)
    cr.scale(w / pw, h / ph)
    Gdk.cairo_set_source_pixbuf(cr, pb, 0, 0)
    cr.get_source().set_filter(cairo.FILTER_BILINEAR)
    cr.paint()
    cr.restore()


def rebuild_page_surfaces(page: PadPage):
    w, h = int(page.width), int(page.height)
    page.ink_surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    page.hilite_surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
    cr_ink = cairo.Context(page.ink_surface)
    cr_hi = cairo.Context(page.hilite_surface)

    for st in page.strokes:
        k = st.get("kind", "pen")
        col = st.get("color", [0.08, 0.09, 0.10, 1.0])
        bw = float(st.get("width", 3.0))
        pts = st.get("points", [])
        if k == "highlighter":
            draw_smooth_stroke_path(cr_hi, pts, bw, "highlighter", col)
        elif k == "eraser":
            draw_smooth_stroke_path(cr_ink, pts, bw, "eraser", col)
            draw_smooth_stroke_path(cr_hi, pts, bw, "eraser", col)
        else:
            draw_smooth_stroke_path(cr_ink, pts, bw, "pen", col)
    page.ink_dirty = False


def render_full_page(cr: cairo.Context, page: PadPage, draw_w: float, draw_h: float, for_pdf: bool = False):
    draw_paper_background(cr, page, draw_w, draw_h)

    # 1. Pasted Images (underneath annotations so you can write/highlight over pasted diagrams!)
    for obj in page.objects:
        if obj["type"] == "image":
            draw_image_object(cr, page, obj)

    # 2. Highlighter & Pen Ink Layers
    has_eraser = any(s.get("kind") == "eraser" for s in page.strokes)
    if for_pdf and not has_eraser:
        # Pure infinite-resolution vector Bézier curves in PDF when no pixel eraser was used!
        for st in page.strokes:
            if st.get("kind") == "highlighter":
                cr.save()
                col = st.get("color", [1.0, 0.9, 0.0, 0.36])
                cr.set_source_rgba(col[0], col[1], col[2], 0.34)
                cr.set_line_cap(cairo.LINE_CAP_BUTT)
                cr.set_line_join(cairo.LINE_JOIN_ROUND)
                pts = st.get("points", [])
                bw = float(st.get("width", 22.0))
                if len(pts) == 1:
                    cr.rectangle(pts[0][0] - bw * 0.25, pts[0][1] - bw * 0.5, bw * 0.5, bw)
                    cr.fill()
                elif len(pts) > 1:
                    cr.set_line_width(bw)
                    cr.move_to(pts[0][0], pts[0][1])
                    for i in range(1, len(pts) - 1):
                        mx = 0.5 * (pts[i][0] + pts[i + 1][0])
                        my = 0.5 * (pts[i][1] + pts[i + 1][1])
                        cr.curve_to(pts[i][0], pts[i][1], pts[i][0], pts[i][1], mx, my)
                    cr.line_to(pts[-1][0], pts[-1][1])
                    cr.stroke()
                cr.restore()
        for st in page.strokes:
            if st.get("kind", "pen") == "pen":
                draw_smooth_stroke_path(cr, st.get("points", []), float(st.get("width", 3.0)), "pen", st.get("color", [0.08, 0.09, 0.10, 1.0]))
    else:
        if page.ink_dirty or page.ink_surface is None or page.hilite_surface is None:
            rebuild_page_surfaces(page)
        cr.save()
        cr.set_source_surface(page.hilite_surface, 0, 0)
        cr.paint()
        cr.set_source_surface(page.ink_surface, 0, 0)
        cr.paint()
        cr.restore()

    # 3. Shapes / Polygons & Textboxes
    for obj in page.objects:
        if obj["type"] == "shape":
            draw_shape_object(cr, obj)
        elif obj["type"] == "text":
            draw_text_object(cr, obj)


# ---------------------------------------------------------------------------
# Custom Mini Icon Painters for Single-Line Motif Pen Toolbar
# ---------------------------------------------------------------------------
def make_toolbar_icon(kind: str, w: int = 15, h: int = 15) -> Gtk.DrawingArea:
    da = Gtk.DrawingArea()
    da.set_size_request(w, h)

    def on_draw(widget, cr: cairo.Context):
        sc = widget.get_style_context()
        fg = sc.get_color(sc.get_state())
        is_sel = bool(sc.get_state() & Gtk.StateFlags.CHECKED) or (fg.red > 0.85 and fg.green > 0.85)
        ink = (fg.red, fg.green, fg.blue, 1.0)

        if kind == "new":
            cr.set_source_rgb(0.98, 0.98, 0.99)
            cr.move_to(2.5, 1.5)
            cr.line_to(9.5, 1.5)
            cr.line_to(12.5, 4.5)
            cr.line_to(12.5, 13.5)
            cr.line_to(2.5, 13.5)
            cr.close_path()
            cr.fill_preserve()
            cr.set_source_rgb(0.22, 0.25, 0.32)
            cr.set_line_width(1.1)
            cr.stroke()
            cr.set_source_rgb(0.16, 0.58, 0.24)
            cr.set_line_width(1.7)
            cr.move_to(7.5, 5.5)
            cr.line_to(7.5, 10.5)
            cr.move_to(5.0, 8.0)
            cr.line_to(10.0, 8.0)
            cr.stroke()

        elif kind == "open":
            cr.set_source_rgb(0.92, 0.72, 0.26)
            cr.move_to(1.5, 3.5)
            cr.line_to(6.0, 3.5)
            cr.line_to(7.5, 5.0)
            cr.line_to(13.5, 5.0)
            cr.line_to(12.5, 12.5)
            cr.line_to(1.5, 12.5)
            cr.close_path()
            cr.fill_preserve()
            cr.set_source_rgb(0.38, 0.26, 0.08)
            cr.set_line_width(1.0)
            cr.stroke()

        elif kind == "save":
            cr.set_source_rgb(0.18, 0.38, 0.74)
            cr.rectangle(2.0, 1.5, 11.0, 12.0)
            cr.fill_preserve()
            cr.set_source_rgb(0.10, 0.16, 0.28)
            cr.set_line_width(1.0)
            cr.stroke()
            cr.set_source_rgb(0.92, 0.94, 0.97)
            cr.rectangle(4.0, 1.8, 7.0, 4.2)
            cr.fill()
            cr.set_source_rgb(0.96, 0.96, 0.98)
            cr.rectangle(3.8, 8.0, 7.4, 5.0)
            cr.fill()

        elif kind == "clear":
            cr.set_source_rgb(0.98, 0.96, 0.88)
            cr.rectangle(2.0, 2.0, 9.5, 11.0)
            cr.fill_preserve()
            cr.set_source_rgb(0.30, 0.30, 0.36)
            cr.set_line_width(1.0)
            cr.stroke()
            cr.set_source_rgb(0.80, 0.20, 0.20)
            cr.set_line_width(1.7)
            cr.move_to(4.2, 5.0)
            cr.line_to(9.5, 10.3)
            cr.move_to(9.5, 5.0)
            cr.line_to(4.2, 10.3)
            cr.stroke()

        elif kind == "undo":
            cr.set_source_rgba(*ink)
            cr.set_line_width(1.7)
            cr.arc(8.5, 8.8, 4.2, -math.pi * 0.85, math.pi * 0.35)
            cr.stroke()
            cr.move_to(3.2, 3.6)
            cr.line_to(3.2, 7.6)
            cr.line_to(7.2, 7.6)
            cr.stroke()

        elif kind == "redo":
            cr.set_source_rgba(*ink)
            cr.set_line_width(1.7)
            cr.arc_negative(6.5, 8.8, 4.2, -math.pi * 0.15, math.pi * 0.65)
            cr.stroke()
            cr.move_to(11.8, 3.6)
            cr.line_to(11.8, 7.6)
            cr.line_to(7.8, 7.6)
            cr.stroke()

        elif kind == "paste":
            cr.set_source_rgb(0.74, 0.54, 0.30)
            cr.rectangle(2.0, 3.0, 9.5, 10.5)
            cr.fill_preserve()
            cr.set_source_rgb(0.30, 0.20, 0.10)
            cr.set_line_width(1.0)
            cr.stroke()
            cr.set_source_rgb(0.97, 0.98, 1.0)
            cr.rectangle(4.5, 5.0, 8.5, 8.5)
            cr.fill_preserve()
            cr.set_source_rgb(0.24, 0.32, 0.46)
            cr.stroke()
            cr.set_source_rgb(0.55, 0.58, 0.65)
            cr.rectangle(4.5, 1.5, 4.5, 2.2)
            cr.fill()

        elif kind.startswith("paper:"):
            pk = kind.split(":", 1)[1]
            info = PAPER_THEMES[pk]
            bg = info["bg"]
            cr.set_source_rgb(*bg)
            cr.rectangle(1.5, 1.5, w - 3.0, h - 3.0)
            cr.fill()
            # Mini ruled lines + red margin
            rc = info["rule"]
            cr.set_source_rgba(rc[0], rc[1], rc[2], 0.85)
            cr.set_line_width(1.0)
            for yy in (5.5, 9.5, 13.5):
                if yy < h - 2:
                    cr.move_to(2.0, yy)
                    cr.line_to(w - 2.0, yy)
            cr.stroke()
            mc = info["margin"]
            cr.set_source_rgba(mc[0], mc[1], mc[2], 0.9)
            cr.move_to(5.5, 2.0)
            cr.line_to(5.5, h - 2.0)
            cr.stroke()
            cr.set_source_rgb(0.18, 0.20, 0.25)
            cr.set_line_width(1.1)
            cr.rectangle(1.5, 1.5, w - 3.0, h - 3.0)
            cr.stroke()

        elif kind == "lines":
            cr.set_source_rgba(*ink)
            cr.set_line_width(1.3)
            for yy in (3.5, 7.5, 11.5):
                cr.move_to(2.0, yy)
                cr.line_to(13.0, yy)
            cr.stroke()
            cr.set_source_rgb(0.88, 0.32, 0.32) if not is_sel else cr.set_source_rgb(1.0, 0.72, 0.72)
            cr.set_line_width(1.3)
            cr.move_to(4.5, 1.5)
            cr.line_to(4.5, 13.5)
            cr.stroke()

        elif kind == "pen":
            cr.save()
            cr.translate(7.5, 7.5)
            cr.rotate(-math.pi / 4.0)
            cr.set_source_rgb(0.18, 0.32, 0.62) if not is_sel else cr.set_source_rgb(0.88, 0.94, 1.0)
            cr.rectangle(-5.5, -2.0, 8.5, 4.0)
            cr.fill()
            cr.set_source_rgb(0.88, 0.72, 0.25)
            cr.move_to(3.0, -2.0)
            cr.line_to(6.8, 0.0)
            cr.line_to(3.0, 2.0)
            cr.close_path()
            cr.fill()
            cr.restore()

        elif kind == "highlighter":
            cr.save()
            cr.translate(7.5, 7.5)
            cr.rotate(-math.pi / 4.0)
            cr.set_source_rgb(0.24, 0.26, 0.30) if not is_sel else cr.set_source_rgb(0.85, 0.88, 0.94)
            cr.rectangle(-6.0, -2.6, 8.0, 5.2)
            cr.fill()
            cr.set_source_rgb(1.0, 0.90, 0.05)
            cr.move_to(2.0, -2.6)
            cr.line_to(6.5, -1.4)
            cr.line_to(6.5, 2.6)
            cr.line_to(2.0, 2.6)
            cr.close_path()
            cr.fill()
            cr.restore()

        elif kind == "eraser":
            cr.save()
            cr.translate(7.5, 7.5)
            cr.rotate(-math.pi / 5.0)
            cr.set_source_rgb(0.95, 0.56, 0.64)
            cr.rectangle(-5.5, -2.8, 6.5, 5.6)
            cr.fill()
            cr.set_source_rgb(0.28, 0.52, 0.82)
            cr.rectangle(1.0, -2.8, 4.5, 5.6)
            cr.fill()
            cr.set_source_rgb(0.18, 0.20, 0.25)
            cr.set_line_width(0.9)
            cr.rectangle(-5.5, -2.8, 11.0, 5.6)
            cr.stroke()
            cr.restore()

        elif kind == "text":
            cr.set_source_rgba(*ink)
            cr.set_line_width(1.8)
            cr.move_to(3.0, 3.0)
            cr.line_to(12.0, 3.0)
            cr.move_to(7.5, 3.0)
            cr.line_to(7.5, 12.5)
            cr.move_to(5.2, 12.5)
            cr.line_to(9.8, 12.5)
            cr.stroke()

        elif kind == "select":
            cr.set_source_rgba(*ink)
            cr.set_line_width(1.4)
            cr.move_to(7.5, 1.8)
            cr.line_to(7.5, 13.2)
            cr.move_to(1.8, 7.5)
            cr.line_to(13.2, 7.5)
            cr.stroke()
            for dx, dy in ((0, -5.7), (0, 5.7), (-5.7, 0), (5.7, 0)):
                cr.arc(7.5 + dx, 7.5 + dy, 1.4, 0, 2 * math.pi)
                cr.fill()
        return False

    da.connect("draw", on_draw)
    return da


def make_shape_icon_widget(kind: str) -> Gtk.DrawingArea:
    da = Gtk.DrawingArea()
    da.set_size_request(16, 16)

    def on_draw(_w, cr: cairo.Context):
        cr.set_line_width(1.6)
        sc = _w.get_style_context()
        rgba = sc.get_color(sc.get_state())
        fill_a = 0.16
        if kind == "square":
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, fill_a)
            cr.rectangle(2.5, 2.5, 11, 11)
            cr.fill_preserve()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, 1.0)
            cr.stroke()
        elif kind == "circle":
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, fill_a)
            cr.arc(8, 8, 5.5, 0, 2 * math.pi)
            cr.fill_preserve()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, 1.0)
            cr.stroke()
        elif kind == "oval":
            cr.save()
            cr.translate(8, 8)
            cr.scale(6.2, 3.9)
            cr.arc(0, 0, 1.0, 0, 2 * math.pi)
            cr.restore()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, fill_a)
            cr.fill_preserve()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, 1.0)
            cr.stroke()
        elif kind == "rrect":
            r = 2.8
            x, y, w, h = 2.0, 3.5, 12.0, 9.0
            cr.new_sub_path()
            cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
            cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
            cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
            cr.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
            cr.close_path()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, fill_a)
            cr.fill_preserve()
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, 1.0)
            cr.stroke()
        elif kind == "arrow":
            cr.set_source_rgba(rgba.red, rgba.green, rgba.blue, 1.0)
            cr.move_to(2.5, 13.0)
            cr.line_to(13.5, 3.0)
            cr.stroke()
            cr.move_to(8.5, 3.0)
            cr.line_to(13.5, 3.0)
            cr.line_to(13.5, 8.0)
            cr.stroke()
        return False

    da.connect("draw", on_draw)
    return da


# ---------------------------------------------------------------------------
# Main dtPad Window
# ---------------------------------------------------------------------------
class DtPadWindow(Gtk.Window):
    def __init__(self, initial_file: str | None = None):
        super().__init__(type=Gtk.WindowType.TOPLEVEL)
        self.set_title("dtPad")
        self.set_wmclass("dtPad", "DtPad")

        for d in (SAVE_DIR, STATE_DIR):
            try:
                d.mkdir(parents=True, exist_ok=True)
            except OSError:
                pass

        chrome, sel = load_cde_palette()
        prov = Gtk.CssProvider()
        prov.load_from_data(build_css(chrome, sel))
        Gtk.StyleContext.add_provider_for_screen(
            Gdk.Screen.get_default(), prov, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )

        self.wacom = WacomHelper()
        self.wacom.tune_for_handwriting()

        # Document & Undo/Redo state
        scr = Gdk.Screen.get_default()
        init_w = max(1366, scr.get_width())
        init_h = max(1366, scr.get_height())
        self.pages: list[PadPage] = [PadPage(width=init_w, height=init_h, paper="yellow", show_lines=True)]
        self.page_idx: int = 0
        self.current_path: Path | None = None
        self.dirty: bool = False
        self.undo_stack: list[dict] = []
        self.redo_stack: list[dict] = []
        self._obj_seq = 1

        # Active Tool & Ink settings
        self.tool: str = "pen"          # pen | highlighter | eraser | text | select | shape:<kind>
        self.pen_color: tuple = hex_to_rgba("#123E8A", 1.0)  # Classic legal-pad ballpoint blue-black
        self.hilite_color: tuple = hex_to_rgba("#FFE600", 0.36)
        self.pen_width: float = 3.0
        self.hilite_width: float = 22.0
        self.eraser_width: float = 24.0
        self.text_font_size: int = 16

        # Live interaction state
        self.active_touch_seq = None
        self.last_touch_ev_ts: float = 0.0
        self.active_stroke: dict | None = None
        self.last_pt_time: float = 0.0
        self.selected_obj_id: str | None = None
        self.drag_mode: str | None = None   # None | 'draw_shape' | 'move_obj' | 'resize_nw'.. | 'arrow_p1' | 'arrow_p2'
        self.drag_start: tuple[float, float] = (0.0, 0.0)
        self.drag_orig_obj: dict | None = None
        self.true_fullscreen: bool = False
        self._updating_toggles: bool = False
        self._last_screen_wh: tuple[int, int] = (scr.get_width(), scr.get_height())
        self._current_rot: str = self._query_xrandr_rotation()

        # Build UI:
        # Directly under dtwm's window-close title bar sits ONE single-line toolbar,
        # and everything beneath it is the scrollable legal pad canvas!
        root_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.add(root_vbox)

        self._build_single_line_toolbar(root_vbox)
        self._build_canvas_area(root_vbox)
        self._build_shortcuts()

        # Screen rotation & monitor geometry auto-refresh signals
        scr.connect("size-changed", self._on_screen_geometry_changed)
        scr.connect("monitors-changed", self._on_screen_geometry_changed)
        self.connect("focus-in-event", lambda *_: self.wacom.tune_for_handwriting() or False)
        self.connect("delete-event", self._on_delete_event)

        # Poll screen geometry/rotation every 1.2s as backup for external xrandr/hardware triggers
        GLib.timeout_add(1200, self._poll_rotation_watchdog)

        # Size window to fill screen under dtwm so dtwm's close bar is at the very top
        self.set_default_size(scr.get_width() - 10, scr.get_height() - 32)
        self.move(0, 0)
        self.show_all()
        self.toast_box.hide()
        self._update_scroll_arrows_visibility()
        GLib.timeout_add(120, self._fit_window_to_screen)
        GLib.timeout_add(380, self._fit_window_to_screen)

        if initial_file and os.path.isfile(initial_file):
            self.load_from_file(Path(initial_file))

    @property
    def page(self) -> PadPage:
        return self.pages[self.page_idx]

    def _next_id(self) -> str:
        self._obj_seq += 1
        return f"obj_{int(time.time() * 1000)}_{self._obj_seq}"

    # -----------------------------------------------------------------------
    # Single-Line Pen-Friendly Toolbar Construction
    # -----------------------------------------------------------------------
    def _build_single_line_toolbar(self, parent_vbox: Gtk.Box):
        outer_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        outer_bar.get_style_context().add_class("dtpad-bar")

        # Left/Right quick scroll steppers (shown automatically in narrow 768px portrait mode
        # so the toolbar stays strictly on ONE single line without wrapping or hiding buttons!)
        self.btn_scroll_l = Gtk.Button(label="◀")
        self.btn_scroll_l.get_style_context().add_class("pad-btn")
        self.btn_scroll_l.set_tooltip_text("Scroll toolbar left")
        self.btn_scroll_l.connect("clicked", lambda *_: self._scroll_toolbar(-180))
        outer_bar.pack_start(self.btn_scroll_l, False, False, 0)

        self.tb_scroller = Gtk.ScrolledWindow()
        self.tb_scroller.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.NEVER)
        self.tb_scroller.set_kinetic_scrolling(False)
        outer_bar.pack_start(self.tb_scroller, True, True, 0)

        self.btn_scroll_r = Gtk.Button(label="▶")
        self.btn_scroll_r.get_style_context().add_class("pad-btn")
        self.btn_scroll_r.set_tooltip_text("Scroll toolbar right")
        self.btn_scroll_r.connect("clicked", lambda *_: self._scroll_toolbar(180))
        outer_bar.pack_end(self.btn_scroll_r, False, False, 0)

        self.tb_inner_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=1)
        self.tb_scroller.add(self.tb_inner_bar)
        bar = self.tb_inner_bar

        def make_group() -> Gtk.Box:
            g = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=1)
            g.get_style_context().add_class("dtpad-group")
            bar.pack_start(g, False, False, 0)
            return g

        def pack_icon_label(btn: Gtk.Button, icon_kind: str | None, label: str | None):
            hb = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
            if icon_kind:
                hb.pack_start(make_toolbar_icon(icon_kind, 14, 14), False, False, 0)
            if label:
                hb.pack_start(Gtk.Label(label=label), False, False, 0)
            btn.add(hb)

        def add_btn(grp: Gtk.Box, label: str | None, tip: str, cb, icon_kind: str | None = None) -> Gtk.Button:
            b = Gtk.Button()
            b.get_style_context().add_class("pad-btn")
            b.set_tooltip_text(tip)
            b.set_focus_on_click(False)
            pack_icon_label(b, icon_kind, label)
            b.connect("clicked", cb)
            grp.pack_start(b, False, False, 0)
            return b

        # 1. File / Sheet Controls: New, Open, Save (.pdf/.dtpad/.png), Clear
        g_file = make_group()
        add_btn(g_file, "New", "Start a new legal pad sheet (Ctrl+N)", self.on_new_clicked, "new")
        add_btn(g_file, "Open", "Open saved .dtpad note or image (Ctrl+O)", self.on_open_clicked, "open")
        self.btn_save = add_btn(g_file, "Save", "Save as .pdf, .dtpad, or .png (Ctrl+S)", self.on_save_clicked, "save")
        add_btn(g_file, "Clear", "Clear current page (Undo-able)", self.on_clear_clicked, "clear")

        # 2. Undo / Redo / Paste Image
        g_edit = make_group()
        add_btn(g_edit, None, "Undo (Ctrl+Z)", lambda *_: self.undo(), "undo")
        add_btn(g_edit, None, "Redo (Ctrl+Y)", lambda *_: self.redo(), "redo")
        add_btn(g_edit, "Paste", "Paste image from clipboard & resize/move (Ctrl+V)", self.on_paste_clicked, "paste")

        # 3. Paper Colors (White, Pale Yellow, Pale Pink, Pale Blue — never wipes contents!) + Lines ON/OFF
        g_paper = make_group()
        self.paper_btns: dict[str, Gtk.Button] = {}
        for key in ("white", "yellow", "pink", "blue"):
            info = PAPER_THEMES[key]
            sb = Gtk.Button()
            sb.set_tooltip_text(f"Paper Color: {info['name']} (preserves all notes)")
            sb.set_focus_on_click(False)
            sb.get_style_context().add_class("swatch-btn")
            sb.add(make_toolbar_icon(f"paper:{key}", 18, 18))
            sb.connect("clicked", lambda _b, k=key: self.set_paper_color(k))
            g_paper.pack_start(sb, False, False, 0)
            self.paper_btns[key] = sb

        self.btn_lines = Gtk.ToggleButton()
        self.btn_lines.get_style_context().add_class("pad-btn")
        pack_icon_label(self.btn_lines, "lines", "Lines")
        self.btn_lines.set_active(True)
        self.btn_lines.set_focus_on_click(False)
        self.btn_lines.set_tooltip_text("Toggle legal-pad ruled lines ON / OFF (drawing pad mode)")
        self.btn_lines.connect("toggled", self.on_lines_toggled)
        g_paper.pack_start(self.btn_lines, False, False, 0)

        # 4. Writing, Highlighter, Eraser, Textbox & Move/Resize Tools
        g_tools = make_group()
        self.tool_btns: dict[str, Gtk.ToggleButton] = {}
        for t_id, t_lbl, t_tip in (
            ("pen",         "Pen",    "Toughbook Pen / Ink Writing Tool"),
            ("highlighter", "Hilite", "Thick Translucent Highlighter Brush"),
            ("eraser",      "Erase",  "Eraser (erases ink or deletes tapped object)"),
            ("text",        "Text",   "Add Keyboard Textbox (tap pad to place, double-tap to edit)"),
            ("select",      "Move",   "Select, Move & Resize pasted images, shapes, or textboxes"),
        ):
            tb = Gtk.ToggleButton()
            tb.get_style_context().add_class("pad-btn")
            pack_icon_label(tb, t_id, t_lbl)
            tb.set_tooltip_text(t_tip)
            tb.set_focus_on_click(False)
            tb.connect("toggled", self._on_tool_btn_toggled, t_id)
            g_tools.pack_start(tb, False, False, 0)
            self.tool_btns[t_id] = tb

        # 5. Stroke Thickness Control & Ink Color Chooser
        g_ink = make_group()
        self.btn_ink_color = Gtk.Button()
        self.btn_ink_color.get_style_context().add_class("pad-btn")
        self.btn_ink_color.set_tooltip_text("Choose Pen / Shape / Text Ink Color (or Highlighter tint)")
        self.btn_ink_color.set_focus_on_click(False)
        self.ink_swatch_da = Gtk.DrawingArea()
        self.ink_swatch_da.set_size_request(15, 14)
        self.ink_swatch_da.connect("draw", self._draw_ink_swatch)
        ink_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        ink_box.pack_start(Gtk.Label(label="Ink"), False, False, 0)
        ink_box.pack_start(self.ink_swatch_da, False, False, 0)
        self.btn_ink_color.add(ink_box)
        self.btn_ink_color.connect("clicked", self.on_ink_color_clicked)
        g_ink.pack_start(self.btn_ink_color, False, False, 0)

        add_btn(g_ink, "−", "Thinner stroke", lambda *_: self.adjust_thickness(-1))
        self.btn_width = Gtk.Button(label="3px")
        self.btn_width.get_style_context().add_class("pad-btn")
        self.btn_width.set_focus_on_click(False)
        self.btn_width.set_tooltip_text("Pen / Shape / Eraser Thickness (tap for presets & slider)")
        self.btn_width.connect("clicked", self.on_thickness_popover)
        g_ink.pack_start(self.btn_width, False, False, 0)
        add_btn(g_ink, "+", "Thicker stroke", lambda *_: self.adjust_thickness(1))

        # 6. Polygons & Arrows Box (Square, Rect, Circle, Oval, Rounded Rect, Arrow)
        g_shapes = make_group()
        for s_id, s_tip in SHAPE_KINDS:
            tkey = f"shape:{s_id}"
            sb = Gtk.ToggleButton()
            sb.get_style_context().add_class("pad-btn")
            sb.set_tooltip_text(f"Draw & Resize {s_tip}")
            sb.set_focus_on_click(False)
            sb.add(make_shape_icon_widget(s_id))
            sb.connect("toggled", self._on_tool_btn_toggled, tkey)
            g_shapes.pack_start(sb, False, False, 0)
            self.tool_btns[tkey] = sb

        # 7. Multi-Page Sheet Stepper (for multi-page notes & PDFs)
        g_page = make_group()
        add_btn(g_page, "‹", "Previous Page", lambda *_: self.switch_page(-1))
        self.lbl_page = Gtk.Label(label="1/1")
        self.lbl_page.set_margin_start(2)
        self.lbl_page.set_margin_end(2)
        g_page.pack_start(self.lbl_page, False, False, 0)
        add_btn(g_page, "›", "Next / Add Page", lambda *_: self.next_or_add_page())

        # 8. Tablet Rotational Buttons (0°, 90°L, 180°, 90°R, Cycle) with Auto-Refresh
        g_rot = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=1)
        bar.pack_start(g_rot, False, False, 0)
        self.rot_btns: dict[str, Gtk.ToggleButton] = {}
        for r_key, r_lbl, r_flag, r_tip in (
            ("normal",   "0°",   "--normal",   "Landscape (0° Normal) + Auto-Refresh"),
            ("left",     "90L",  "--left",     "Portrait Left (90° CCW) + Auto-Refresh"),
            ("inverted", "180°", "--inverted", "Upside Down (180° Inverted) + Auto-Refresh"),
            ("right",    "90R",  "--right",    "Portrait Right (90° CW) + Auto-Refresh"),
        ):
            rb = Gtk.ToggleButton(label=r_lbl)
            rb.get_style_context().add_class("pad-btn")
            rb.get_style_context().add_class("rot-active")
            rb.set_tooltip_text(r_tip)
            rb.set_focus_on_click(False)
            rb.connect("clicked", lambda _b, fk=r_key, fl=r_flag: self.rotate_tablet(fk, fl))
            g_rot.pack_start(rb, False, False, 0)
            self.rot_btns[r_key] = rb

        add_btn(g_rot, "↻", "Cycle Screen Orientation 90° + Auto-Refresh", lambda *_: self.rotate_tablet("cycle", "--cycle"))

        parent_vbox.pack_start(outer_bar, False, False, 0)
        self._sync_toolbar_states()

    def _scroll_toolbar(self, delta: float):
        adj = self.tb_scroller.get_hadjustment()
        if adj:
            upper = max(0.0, adj.get_upper() - adj.get_page_size())
            adj.set_value(max(0.0, min(upper, adj.get_value() + delta)))

    def _update_scroll_arrows_visibility(self):
        w = self.get_allocated_width() or Gdk.Screen.get_default().get_width()
        nat_w = self.tb_inner_bar.get_preferred_width()[1] if hasattr(self, "tb_inner_bar") else 1300
        if w < nat_w + 12:
            self.btn_scroll_l.show()
            self.btn_scroll_r.show()
        else:
            self.btn_scroll_l.hide()
            self.btn_scroll_r.hide()

    # -----------------------------------------------------------------------
    # Canvas & Toast Overlay Construction (Fixed, Immovable Sheet!)
    # -----------------------------------------------------------------------
    def _build_canvas_area(self, parent_vbox: Gtk.Box):
        overlay = Gtk.Overlay()
        parent_vbox.pack_start(overlay, True, True, 0)

        # Pack DrawingArea directly with NO ScrolledWindow so GTK kinetic touch
        # panning NEVER moves/scrolls the paper — pen strokes ALWAYS write ink!
        self.canvas = Gtk.DrawingArea()
        self.canvas.set_size_request(240, 200)
        self.canvas.set_hexpand(True)
        self.canvas.set_vexpand(True)
        self.canvas.set_can_focus(True)
        self.canvas.add_events(
            Gdk.EventMask.BUTTON_PRESS_MASK
            | Gdk.EventMask.BUTTON_RELEASE_MASK
            | Gdk.EventMask.POINTER_MOTION_MASK
            | Gdk.EventMask.TOUCH_MASK
        )
        self.canvas.connect("draw", self.on_canvas_draw)
        self.canvas.connect("touch-event", self.on_canvas_touch)
        self.canvas.connect("button-press-event", self.on_canvas_button_press)
        self.canvas.connect("motion-notify-event", self.on_canvas_motion)
        self.canvas.connect("button-release-event", self.on_canvas_button_release)
        overlay.add(self.canvas)

        # Non-intrusive toast status badge (bottom-right)
        self.toast_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        self.toast_box.set_halign(Gtk.Align.END)
        self.toast_box.set_valign(Gtk.Align.END)
        self.toast_box.set_margin_end(16)
        self.toast_box.set_margin_bottom(14)
        self.toast_lbl = Gtk.Label(label="")
        self.toast_lbl.get_style_context().add_class("toast-lbl")
        self.toast_box.pack_start(self.toast_lbl, False, False, 0)
        overlay.add_overlay(self.toast_box)
        self._toast_timer_id: int | None = None

    def show_toast(self, msg: str, ms: int = 2200):
        self.toast_lbl.set_text(msg)
        self.toast_box.show_all()
        if self._toast_timer_id:
            GLib.source_remove(self._toast_timer_id)

        def _hide():
            self.toast_box.hide()
            self._toast_timer_id = None
            return False

        self._toast_timer_id = GLib.timeout_add(ms, _hide)

    def _build_shortcuts(self):
        self.connect("key-press-event", self.on_key_press)

    def on_key_press(self, _widget, event: Gdk.EventKey) -> bool:
        ctrl = bool(event.state & Gdk.ModifierType.CONTROL_MASK)
        shift = bool(event.state & Gdk.ModifierType.SHIFT_MASK)
        kv = event.keyval

        if ctrl and kv in (Gdk.KEY_z, Gdk.KEY_Z):
            if shift:
                self.redo()
            else:
                self.undo()
            return True
        if ctrl and kv in (Gdk.KEY_y, Gdk.KEY_Y):
            self.redo()
            return True
        if ctrl and kv in (Gdk.KEY_v, Gdk.KEY_V):
            self.on_paste_clicked(None)
            return True
        if ctrl and kv in (Gdk.KEY_s, Gdk.KEY_S):
            self.on_save_clicked(None)
            return True
        if ctrl and kv in (Gdk.KEY_n, Gdk.KEY_N):
            self.on_new_clicked(None)
            return True
        if ctrl and kv in (Gdk.KEY_o, Gdk.KEY_O):
            self.on_open_clicked(None)
            return True
        if kv in (Gdk.KEY_Delete, Gdk.KEY_BackSpace) and self.selected_obj_id:
            self.delete_selected_object()
            return True
        if kv == Gdk.KEY_Escape:
            if self.selected_obj_id:
                self.selected_obj_id = None
                self.canvas.queue_draw()
                return True
        if kv == Gdk.KEY_F11:
            self.true_fullscreen = not self.true_fullscreen
            if self.true_fullscreen:
                self.fullscreen()
            else:
                self.unfullscreen()
                self.maximize()
            return True
        return False

    # -----------------------------------------------------------------------
    # Toolbar Actions & Popovers
    # -----------------------------------------------------------------------
    def _sync_toolbar_states(self):
        self._updating_toggles = True
        try:
            for k, b in self.tool_btns.items():
                b.set_active(k == self.tool)
            for k, sb in self.paper_btns.items():
                ctx = sb.get_style_context()
                if k == self.page.paper:
                    ctx.add_class("swatch-active")
                else:
                    ctx.remove_class("swatch-active")
            self.btn_lines.set_active(self.page.show_lines)
            w = self._current_active_width()
            self.btn_width.set_label(f"{int(round(w))}px")
            self.lbl_page.set_text(f"{self.page_idx + 1}/{len(self.pages)}")
            for rk, rb in self.rot_btns.items():
                rb.set_active(rk == self._current_rot)
            self.ink_swatch_da.queue_draw()
        finally:
            self._updating_toggles = False

    def _current_active_width(self) -> float:
        if self.tool == "highlighter":
            return self.hilite_width
        if self.tool == "eraser":
            return self.eraser_width
        return self.pen_width

    def _on_tool_btn_toggled(self, btn: Gtk.ToggleButton, tool_id: str):
        if self._updating_toggles:
            return
        if not btn.get_active():
            # Keep active button depressed if user taps the already-selected tool
            self._sync_toolbar_states()
            return
        self.tool = tool_id
        if tool_id in ("pen", "highlighter", "eraser"):
            self.selected_obj_id = None
        self._sync_toolbar_states()
        self.canvas.queue_draw()

    def set_paper_color(self, key: str):
        if key not in PAPER_THEMES:
            return
        # Swapping paper color NEVER wipes contents — only changes background & line palette!
        self.page.paper = key
        self.dirty = True
        self._sync_toolbar_states()
        self.canvas.queue_draw()
        self.show_toast(f"Paper: {PAPER_THEMES[key]['name']}")

    def on_lines_toggled(self, btn: Gtk.ToggleButton):
        if self._updating_toggles:
            return
        self.page.show_lines = btn.get_active()
        self.dirty = True
        self.canvas.queue_draw()
        self.show_toast("Notepad Lines ON" if self.page.show_lines else "Drawing Pad Mode (Lines OFF)")

    def _draw_ink_swatch(self, _da, cr: cairo.Context):
        col = self.hilite_color if self.tool == "highlighter" else self.pen_color
        cr.set_source_rgb(col[0], col[1], col[2])
        cr.rectangle(1, 1, 13, 12)
        cr.fill()
        cr.set_source_rgb(0.15, 0.15, 0.18)
        cr.set_line_width(1.0)
        cr.rectangle(0.5, 0.5, 14, 13)
        cr.stroke()
        return False

    def adjust_thickness(self, step_dir: int):
        presets = [1, 2, 3, 4, 6, 8, 12, 16, 22, 30, 42]
        cur = self._current_active_width()
        idx = min(range(len(presets)), key=lambda i: abs(presets[i] - cur))
        nidx = max(0, min(len(presets) - 1, idx + step_dir))
        self.set_active_thickness(float(presets[nidx]))

    def set_active_thickness(self, val: float):
        val = max(1.0, min(60.0, float(val)))
        if self.tool == "highlighter":
            self.hilite_width = val
        elif self.tool == "eraser":
            self.eraser_width = val
        else:
            self.pen_width = val
            # If a shape is currently selected, live-update its stroke thickness too!
            obj = self._find_obj(self.selected_obj_id)
            if obj and obj["type"] == "shape":
                self.push_undo()
                obj["width"] = val
                self.dirty = True
                self.canvas.queue_draw()
        self._sync_toolbar_states()

    def on_thickness_popover(self, btn: Gtk.Button):
        pop = Gtk.Popover.new(btn)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        box.set_border_width(8)

        lbl = Gtk.Label(label="Stroke Thickness")
        box.pack_start(lbl, False, False, 0)

        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=3)
        for px in (1, 2, 3, 5, 8, 12, 18, 24, 34):
            pb = Gtk.Button(label=f"{px}")
            pb.get_style_context().add_class("pad-btn")
            pb.connect("clicked", lambda _b, v=px: (self.set_active_thickness(v), pop.popdown()))
            row.pack_start(pb, False, False, 0)
        box.pack_start(row, False, False, 0)

        adj = Gtk.Adjustment(value=self._current_active_width(), lower=1.0, upper=52.0, step_increment=1.0, page_increment=4.0)
        scale = Gtk.Scale(orientation=Gtk.Orientation.HORIZONTAL, adjustment=adj)
        scale.set_digits(0)
        scale.set_size_request(240, 32)
        scale.connect("value-changed", lambda s: self.set_active_thickness(s.get_value()))
        box.pack_start(scale, False, False, 0)

        pop.add(box)
        pop.show_all()

    def on_ink_color_clicked(self, btn: Gtk.Button):
        pop = Gtk.Popover.new(btn)
        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        vbox.set_border_width(8)

        vbox.pack_start(Gtk.Label(label="Pen / Shape / Text Ink Colors"), False, False, 0)
        grid = Gtk.Grid(column_spacing=4, row_spacing=4)
        for idx, (name, hx) in enumerate(QUICK_INKS):
            cb = Gtk.Button()
            cb.set_size_request(34, 30)
            cb.set_tooltip_text(name)
            cp = Gtk.CssProvider()
            cp.load_from_data(f"button {{ background-color: {hx}; border: 1px solid #222; }}".encode())
            cb.get_style_context().add_provider(cp, Gtk.STYLE_PROVIDER_PRIORITY_USER)
            cb.connect("clicked", lambda _b, h=hx: (self._apply_chosen_ink(h, is_hilite=False), pop.popdown()))
            grid.attach(cb, idx % 6, idx // 6, 1, 1)
        vbox.pack_start(grid, False, False, 0)

        vbox.pack_start(Gtk.Label(label="Highlighter Marker Tints"), False, False, 0)
        hrow = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        for name, hx in HIGHLIGHT_COLORS:
            hb = Gtk.Button()
            hb.set_size_request(40, 28)
            hb.set_tooltip_text(f"Highlighter: {name}")
            cp = Gtk.CssProvider()
            cp.load_from_data(f"button {{ background-color: {hx}; border: 1px solid #222; }}".encode())
            hb.get_style_context().add_provider(cp, Gtk.STYLE_PROVIDER_PRIORITY_USER)
            hb.connect("clicked", lambda _b, h=hx: (self._apply_chosen_ink(h, is_hilite=True), pop.popdown()))
            hrow.pack_start(hb, False, False, 0)
        vbox.pack_start(hrow, False, False, 0)

        custom_btn = Gtk.Button(label="Custom Color Wheel...")
        custom_btn.get_style_context().add_class("pad-btn")
        custom_btn.connect("clicked", lambda *_: (pop.popdown(), self._open_color_wheel_dialog()))
        vbox.pack_start(custom_btn, False, False, 0)

        pop.add(vbox)
        pop.show_all()

    def _apply_chosen_ink(self, hex_col: str, is_hilite: bool):
        if is_hilite:
            self.hilite_color = hex_to_rgba(hex_col, 0.36)
            self.tool = "highlighter"
        else:
            self.pen_color = hex_to_rgba(hex_col, 1.0)
            if self.tool == "highlighter":
                self.tool = "pen"
            obj = self._find_obj(self.selected_obj_id)
            if obj and obj["type"] in ("shape", "text"):
                self.push_undo()
                obj["color"] = list(self.pen_color)
                self.dirty = True
                self.canvas.queue_draw()
        self._sync_toolbar_states()

    def _open_color_wheel_dialog(self):
        dlg = Gtk.ColorChooserDialog(title="Choose Ink Color", transient_for=self)
        cur = self.hilite_color if self.tool == "highlighter" else self.pen_color
        dlg.set_rgba(Gdk.RGBA(cur[0], cur[1], cur[2], 1.0))
        if dlg.run() == Gtk.ResponseType.OK:
            c = dlg.get_rgba()
            hx = rgba_to_hex((c.red, c.green, c.blue))
            self._apply_chosen_ink(hx, is_hilite=(self.tool == "highlighter"))
        dlg.destroy()

    # -----------------------------------------------------------------------
    # Undo / Redo / Clear / New / Multi-Page
    # -----------------------------------------------------------------------
    def push_undo(self):
        self.undo_stack.append({
            "page_idx": self.page_idx,
            "state": self.page.clone_state(),
        })
        if len(self.undo_stack) > 50:
            self.undo_stack.pop(0)
        self.redo_stack.clear()

    def undo(self):
        if not self.undo_stack:
            self.show_toast("Nothing to undo")
            return
        snap = self.undo_stack.pop()
        pidx = snap["page_idx"]
        if 0 <= pidx < len(self.pages):
            self.redo_stack.append({"page_idx": pidx, "state": self.pages[pidx].clone_state()})
            self.page_idx = pidx
            self.page.restore_state(snap["state"])
            self.selected_obj_id = None
            self._sync_toolbar_states()
            self.canvas.queue_draw()
            self.show_toast("Undo")

    def redo(self):
        if not self.redo_stack:
            self.show_toast("Nothing to redo")
            return
        snap = self.redo_stack.pop()
        pidx = snap["page_idx"]
        if 0 <= pidx < len(self.pages):
            self.undo_stack.append({"page_idx": pidx, "state": self.pages[pidx].clone_state()})
            self.page_idx = pidx
            self.page.restore_state(snap["state"])
            self.selected_obj_id = None
            self._sync_toolbar_states()
            self.canvas.queue_draw()
            self.show_toast("Redo")

    def on_clear_clicked(self, _btn):
        if not self.page.strokes and not self.page.objects:
            self.show_toast("Page is already clear")
            return
        self.push_undo()
        self.page.strokes.clear()
        self.page.objects.clear()
        self.page.ink_dirty = True
        self.selected_obj_id = None
        self.dirty = True
        self.canvas.queue_draw()
        self.show_toast("Page cleared (tap ↶ Undo to restore)")

    def on_new_clicked(self, _btn):
        has_content = any(p.strokes or p.objects for p in self.pages)
        if has_content and self.dirty:
            dlg = Gtk.MessageDialog(
                transient_for=self,
                modal=True,
                message_type=Gtk.MessageType.QUESTION,
                buttons=Gtk.ButtonsType.NONE,
                text="Start a new legal pad?",
            )
            dlg.format_secondary_text("Would you like to quick-save your current pad before starting a new one?")
            dlg.add_buttons(
                "Quick Save & New", 1,
                "Discard & New", 2,
                "Cancel", Gtk.ResponseType.CANCEL,
            )
            resp = dlg.run()
            dlg.destroy()
            if resp == 1:
                self.quick_save_bundle()
            elif resp != 2:
                return

        cur_paper = self.page.paper
        cur_lines = self.page.show_lines
        scr = Gdk.Screen.get_default()
        nw = max(1366, scr.get_width())
        nh = max(1366, scr.get_height())
        self.pages = [PadPage(width=nw, height=nh, paper=cur_paper, show_lines=cur_lines)]
        self.page_idx = 0
        self.current_path = None
        self.dirty = False
        self.selected_obj_id = None
        self.undo_stack.clear()
        self.redo_stack.clear()
        self.set_title("dtPad")
        self._sync_toolbar_states()
        self.canvas.queue_draw()
        self.show_toast("New legal pad ready")

    def switch_page(self, delta: int):
        nidx = self.page_idx + delta
        if 0 <= nidx < len(self.pages):
            self.page_idx = nidx
            self.selected_obj_id = None
            self._sync_toolbar_states()
            self.canvas.queue_draw()
            self.show_toast(f"Page {self.page_idx + 1} of {len(self.pages)}")

    def next_or_add_page(self):
        if self.page_idx + 1 < len(self.pages):
            self.switch_page(1)
        else:
            scr = Gdk.Screen.get_default()
            np = PadPage(
                width=max(1366, scr.get_width()),
                height=max(1366, scr.get_height()),
                paper=self.page.paper,
                show_lines=self.page.show_lines,
            )
            self.pages.append(np)
            self.page_idx = len(self.pages) - 1
            self.selected_obj_id = None
            self.dirty = True
            self._sync_toolbar_states()
            self.canvas.queue_draw()
            self.show_toast(f"Added Page {self.page_idx + 1}")

    # -----------------------------------------------------------------------
    # Save / Export (.pdf, .dtpad, .png) & Open
    # -----------------------------------------------------------------------
    def on_save_clicked(self, btn):
        anchor = btn or self.btn_save
        pop = Gtk.Popover.new(anchor)
        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
        vbox.set_border_width(8)

        b_quick = Gtk.Button(label="Quick Save (.pdf + .dtpad in ~/Documents/dtPad)")
        b_quick.get_style_context().add_class("pad-btn")
        b_quick.connect("clicked", lambda *_: (pop.popdown(), self.quick_save_bundle()))
        vbox.pack_start(b_quick, False, False, 0)

        b_pdf = Gtk.Button(label="Save As PDF (.pdf)...")
        b_pdf.get_style_context().add_class("pad-btn")
        b_pdf.connect("clicked", lambda *_: (pop.popdown(), self.save_as_dialog("pdf")))
        vbox.pack_start(b_pdf, False, False, 0)

        b_pad = Gtk.Button(label="Save Editable Note (.dtpad)...")
        b_pad.get_style_context().add_class("pad-btn")
        b_pad.connect("clicked", lambda *_: (pop.popdown(), self.save_as_dialog("dtpad")))
        vbox.pack_start(b_pad, False, False, 0)

        b_png = Gtk.Button(label="Export Current Page as PNG (.png)...")
        b_png.get_style_context().add_class("pad-btn")
        b_png.connect("clicked", lambda *_: (pop.popdown(), self.save_as_dialog("png")))
        vbox.pack_start(b_png, False, False, 0)

        pop.add(vbox)
        pop.show_all()

    def quick_save_bundle(self):
        if self.current_path and self.current_path.suffix == ".dtpad":
            stem = self.current_path.stem
            folder = self.current_path.parent
        else:
            ts = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
            stem = f"Pad_{ts}"
            folder = SAVE_DIR
        pad_path = folder / f"{stem}.dtpad"
        pdf_path = folder / f"{stem}.pdf"
        self.save_dtpad(pad_path)
        self.export_pdf(pdf_path)
        self.current_path = pad_path
        self.dirty = False
        self.set_title(f"dtPad - {stem}")
        self.show_toast(f"Saved {stem}.pdf & .dtpad in {folder.name}/")

    def save_as_dialog(self, fmt: str):
        dlg = Gtk.FileChooserDialog(
            title=f"Save as .{fmt.upper()}",
            transient_for=self,
            action=Gtk.FileChooserAction.SAVE,
        )
        dlg.add_buttons(
            "Keyboard (OSK)", 77,
            Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL,
            Gtk.STOCK_SAVE, Gtk.ResponseType.OK,
        )
        dlg.set_do_overwrite_confirmation(True)
        dlg.set_current_folder(str(SAVE_DIR))
        ts = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
        base = self.current_path.stem if self.current_path else f"Pad_{ts}"
        dlg.set_current_name(f"{base}.{fmt}")

        while True:
            resp = dlg.run()
            if resp == 77:
                self._launch_osk()
                continue
            break

        fname = dlg.get_filename()
        dlg.destroy()
        if resp != Gtk.ResponseType.OK or not fname:
            return
        out = Path(fname)
        if out.suffix.lower() != f".{fmt}":
            out = out.with_suffix(f".{fmt}")

        if fmt == "pdf":
            self.export_pdf(out)
            # Also keep sidecar .dtpad if none yet so user doesn't lose editability
            self.dirty = False
            self.show_toast(f"Saved PDF: {out.name}")
        elif fmt == "png":
            self.export_png(out)
            self.show_toast(f"Exported PNG: {out.name}")
        else:
            self.save_dtpad(out)
            self.current_path = out
            self.dirty = False
            self.set_title(f"dtPad - {out.stem}")
            self.show_toast(f"Saved Note: {out.name}")

    def save_dtpad(self, path: Path):
        payload = {
            "app": "dtPad",
            "version": 1,
            "saved_at": datetime.datetime.now().isoformat(),
            "pages": [p.to_dict() for p in self.pages],
        }
        path.write_text(json.dumps(payload), encoding="utf-8")

    def export_pdf(self, path: Path):
        # Determine active bounding content or screen geometry per page so PDF pages fit cleanly
        scr = Gdk.Screen.get_default()
        vw = max(768, scr.get_width())
        vh = max(768, scr.get_height())

        surf = cairo.PDFSurface(str(path), vw, vh)
        cr = cairo.Context(surf)
        for p in self.pages:
            pw, ph = self._compute_export_size(p, vw, vh)
            surf.set_size(pw, ph)
            render_full_page(cr, p, pw, ph, for_pdf=True)
            cr.show_page()
        surf.finish()

    def export_png(self, path: Path):
        scr = Gdk.Screen.get_default()
        pw, ph = self._compute_export_size(self.page, max(768, scr.get_width()), max(768, scr.get_height()))
        surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, int(pw), int(ph))
        cr = cairo.Context(surf)
        render_full_page(cr, self.page, pw, ph, for_pdf=False)
        surf.write_to_png(str(path))

    def _compute_export_size(self, page: PadPage, min_w: int, min_h: int) -> tuple[float, float]:
        max_x = float(min_w)
        max_y = float(min_h)
        for st in page.strokes:
            for pt in st.get("points", []):
                max_x = max(max_x, pt[0] + 40)
                max_y = max(max_y, pt[1] + 40)
        for obj in page.objects:
            if obj["type"] in ("image", "text"):
                max_x = max(max_x, float(obj["x"]) + float(obj["w"]) + 40)
                max_y = max(max_y, float(obj["y"]) + float(obj["h"]) + 40)
            elif obj["type"] == "shape":
                max_x = max(max_x, float(obj["x1"]) + 40, float(obj["x2"]) + 40)
                max_y = max(max_y, float(obj["y1"]) + 40, float(obj["y2"]) + 40)
        return (min(max_x, float(page.width)), min(max_y, float(page.height)))

    def on_open_clicked(self, _btn):
        dlg = Gtk.FileChooserDialog(
            title="Open dtPad Note or Image",
            transient_for=self,
            action=Gtk.FileChooserAction.OPEN,
        )
        dlg.add_buttons(Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL, Gtk.STOCK_OPEN, Gtk.ResponseType.OK)
        dlg.set_current_folder(str(SAVE_DIR))

        flt = Gtk.FileFilter()
        flt.set_name("dtPad Notes & Images (*.dtpad, *.png, *.jpg)")
        for pat in ("*.dtpad", "*.png", "*.jpg", "*.jpeg", "*.bmp", "*.webp"):
            flt.add_pattern(pat)
        dlg.add_filter(flt)

        resp = dlg.run()
        fname = dlg.get_filename()
        dlg.destroy()
        if resp == Gtk.ResponseType.OK and fname:
            self.load_from_file(Path(fname))

    def load_from_file(self, path: Path):
        try:
            if path.suffix.lower() == ".dtpad":
                data = json.loads(path.read_text(encoding="utf-8"))
                raw_pages = data.get("pages", [])
                if raw_pages:
                    self.pages = [PadPage.from_dict(rp) for rp in raw_pages]
                    self.page_idx = 0
                    self.current_path = path
                    self.dirty = False
                    self.selected_obj_id = None
                    self.undo_stack.clear()
                    self.redo_stack.clear()
                    self.set_title(f"dtPad - {path.stem}")
                    self._sync_toolbar_states()
                    self.canvas.queue_draw()
                    self.show_toast(f"Opened {path.name}")
            else:
                pb = GdkPixbuf.Pixbuf.new_from_file(str(path))
                if pb:
                    self._insert_pixbuf_object(pb)
                    self.show_toast(f"Inserted image {path.name}")
        except Exception as exc:
            self.show_toast(f"Open failed: {exc}")

    # -----------------------------------------------------------------------
    # Clipboard Image Paste, Move & Resize
    # -----------------------------------------------------------------------
    def on_paste_clicked(self, _btn):
        clip = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        pb = clip.wait_for_image()
        if pb is None:
            # Fallback: check if file URI or path to an image is in clipboard
            uris = clip.wait_for_uris() or []
            for u in uris:
                if u.startswith("file://"):
                    p = Path(GLib.filename_from_uri(u)[0])
                    if p.is_file():
                        try:
                            pb = GdkPixbuf.Pixbuf.new_from_file(str(p))
                            break
                        except Exception:
                            pass
            if pb is None:
                txt = clip.wait_for_text()
                if txt:
                    cand = Path(txt.strip())
                    if cand.is_file() and cand.suffix.lower() in (".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp"):
                        try:
                            pb = GdkPixbuf.Pixbuf.new_from_file(str(cand))
                        except Exception:
                            pass
                    elif txt.strip():
                        # Paste plain text as a movable textbox!
                        self._create_textbox(120, 110, initial_text=txt.strip())
                        self.show_toast("Pasted clipboard text as Textbox")
                        return

        if pb is None:
            self.show_toast("Clipboard has no image to paste")
            return

        self._insert_pixbuf_object(pb)
        self.show_toast("Image pasted — drag inside to move, drag handles to resize")

    def _insert_pixbuf_object(self, pb: GdkPixbuf.Pixbuf):
        ok, png_bytes = pb.save_to_bufferv("png", [], [])
        if not ok:
            return
        self.push_undo()

        vw = self.canvas.get_allocated_width() or 900
        vh = self.canvas.get_allocated_height() or 650

        iw = float(pb.get_width())
        ih = float(pb.get_height())
        max_w = vw * 0.58
        max_h = vh * 0.58
        scale = min(1.0, max_w / max(1.0, iw), max_h / max(1.0, ih))
        w = max(48.0, iw * scale)
        h = max(48.0, ih * scale)
        x = max(40.0, (vw - w) / 2.0)
        y = max(40.0, (vh - h) / 2.0)

        oid = self._next_id()
        obj = {
            "id": oid,
            "type": "image",
            "x": x,
            "y": y,
            "w": w,
            "h": h,
            "png_b64": base64.b64encode(png_bytes).decode("ascii"),
        }
        self.page._pixbuf_cache[oid] = pb
        self.page.objects.append(obj)
        self.selected_obj_id = oid
        self.tool = "select"
        self.dirty = True
        self._sync_toolbar_states()
        self.canvas.queue_draw()

    # -----------------------------------------------------------------------
    # Textbox Creation & Inline Keyboard Dialog
    # -----------------------------------------------------------------------
    def _create_textbox(self, x: float, y: float, w: float = 300.0, h: float = 80.0, initial_text: str = ""):
        txt, fsize = self._prompt_textbox_editor(initial_text, self.text_font_size)
        if txt is None or not txt.strip():
            return
        self.text_font_size = fsize
        self.push_undo()
        oid = self._next_id()
        est_h = self._measure_text_height(txt, fsize, max(120.0, w))
        obj = {
            "id": oid,
            "type": "text",
            "x": x,
            "y": y,
            "w": max(120.0, w),
            "h": max(38.0, est_h + 12.0),
            "text": txt,
            "font_size": fsize,
            "color": list(self.pen_color),
        }
        self.page.objects.append(obj)
        self.selected_obj_id = oid
        self.dirty = True
        self.canvas.queue_draw()

    def _edit_existing_textbox(self, obj: dict):
        txt, fsize = self._prompt_textbox_editor(obj.get("text", ""), int(obj.get("font_size", 16)))
        if txt is None:
            return
        self.push_undo()
        if not txt.strip():
            self.page.objects = [o for o in self.page.objects if o["id"] != obj["id"]]
            self.selected_obj_id = None
        else:
            obj["text"] = txt
            obj["font_size"] = fsize
            obj["h"] = max(36.0, self._measure_text_height(txt, fsize, float(obj["w"])) + 12.0)
        self.dirty = True
        self.canvas.queue_draw()

    def _measure_text_height(self, txt: str, fsize: int, w: float) -> float:
        surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, 16, 16)
        cr = cairo.Context(surf)
        layout = PangoCairo.create_layout(cr)
        layout.set_font_description(Pango.FontDescription(f"DejaVu Sans {fsize}"))
        layout.set_width(int(max(50.0, w - 10) * Pango.SCALE))
        layout.set_wrap(Pango.WrapMode.WORD_CHAR)
        layout.set_text(txt, -1)
        _pw, ph = layout.get_pixel_size()
        return float(ph)

    def _prompt_textbox_editor(self, initial_text: str, fsize: int) -> tuple[str | None, int]:
        dlg = Gtk.Dialog(title="Textbox", transient_for=self, modal=True)
        dlg.set_default_size(420, 210)
        dlg.add_buttons(
            "On-Screen Keyboard", 77,
            Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL,
            Gtk.STOCK_OK, Gtk.ResponseType.OK,
        )
        area = dlg.get_content_area()
        area.set_spacing(6)
        area.set_border_width(8)

        top = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        top.pack_start(Gtk.Label(label="Font Size:"), False, False, 0)
        spin = Gtk.SpinButton.new_with_range(8, 72, 2)
        spin.set_value(fsize)
        top.pack_start(spin, False, False, 0)
        area.pack_start(top, False, False, 0)

        sw = Gtk.ScrolledWindow()
        sw.set_vexpand(True)
        tv = Gtk.TextView()
        tv.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        tv.set_left_margin(6)
        tv.set_right_margin(6)
        tv.set_top_margin(6)
        buf = tv.get_buffer()
        buf.set_text(initial_text)
        sw.add(tv)
        area.pack_start(sw, True, True, 0)

        dlg.show_all()
        tv.grab_focus()

        while True:
            resp = dlg.run()
            if resp == 77:
                self._launch_osk()
                tv.grab_focus()
                continue
            break

        out_size = int(spin.get_value())
        if resp == Gtk.ResponseType.OK:
            s_it, e_it = buf.get_bounds()
            res_txt = buf.get_text(s_it, e_it, True)
            dlg.destroy()
            return res_txt, out_size
        dlg.destroy()
        return None, out_size

    def _launch_osk(self):
        if os.path.exists(OSK_BIN):
            subprocess.Popen([OSK_BIN], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    # -----------------------------------------------------------------------
    # Object Selection, Hit-Testing & Pen-Friendly Resize Handles
    # -----------------------------------------------------------------------
    def _find_obj(self, oid: str | None) -> dict | None:
        if not oid:
            return None
        for o in self.page.objects:
            if o["id"] == oid:
                return o
        return None

    def _obj_bbox(self, obj: dict) -> tuple[float, float, float, float]:
        if obj["type"] in ("image", "text"):
            return float(obj["x"]), float(obj["y"]), float(obj["w"]), float(obj["h"])
        x1, y1, x2, y2 = float(obj["x1"]), float(obj["y1"]), float(obj["x2"]), float(obj["y2"])
        rx, ry = min(x1, x2), min(y1, y2)
        return rx, ry, max(12.0, abs(x2 - x1)), max(12.0, abs(y2 - y1))

    def _obj_handles(self, obj: dict) -> dict[str, tuple[float, float]]:
        if obj["type"] == "shape" and obj.get("shape") == "arrow":
            mx = 0.5 * (float(obj["x1"]) + float(obj["x2"]))
            my = 0.5 * (float(obj["y1"]) + float(obj["y2"]))
            return {
                "arrow_p1": (float(obj["x1"]), float(obj["y1"])),
                "arrow_p2": (float(obj["x2"]), float(obj["y2"])),
                "delete":   (mx, my - 22.0),
            }
        x, y, w, h = self._obj_bbox(obj)
        return {
            "nw": (x, y),
            "n":  (x + w / 2, y),
            "ne": (x + w, y),
            "e":  (x + w, y + h / 2),
            "se": (x + w, y + h),
            "s":  (x + w / 2, y + h),
            "sw": (x, y + h),
            "w":  (x, y + h / 2),
            "delete": (x + w + 14, y - 14),
        }

    def _hit_test_handles(self, obj: dict, px: float, py: float) -> str | None:
        # Generous 18px radius so Toughbook pen taps handles effortlessly
        for hname, (hx, hy) in self._obj_handles(obj).items():
            if math.hypot(px - hx, py - hy) <= 18.0:
                return hname
        return None

    def _hit_test_any_object(self, px: float, py: float) -> dict | None:
        for obj in reversed(self.page.objects):
            if obj["type"] == "shape" and obj.get("shape") == "arrow":
                # Distance from point to arrow segment
                x1, y1, x2, y2 = float(obj["x1"]), float(obj["y1"]), float(obj["x2"]), float(obj["y2"])
                dx, dy = x2 - x1, y2 - y1
                l2 = dx * dx + dy * dy
                t = 0.0 if l2 == 0 else max(0.0, min(1.0, ((px - x1) * dx + (py - y1) * dy) / l2))
                projx, projy = x1 + t * dx, y1 + t * dy
                if math.hypot(px - projx, py - projy) <= 16.0:
                    return obj
            else:
                x, y, w, h = self._obj_bbox(obj)
                if (x - 8) <= px <= (x + w + 8) and (y - 8) <= py <= (y + h + 8):
                    return obj
        return None

    def delete_selected_object(self):
        if not self.selected_obj_id:
            return
        self.push_undo()
        self.page.objects = [o for o in self.page.objects if o["id"] != self.selected_obj_id]
        self.selected_obj_id = None
        self.dirty = True
        self.canvas.queue_draw()
        self.show_toast("Object deleted")

    # -----------------------------------------------------------------------
    # Canvas Drawing (Paper + Objects + Live Stroke + Resize Handles)
    # -----------------------------------------------------------------------
    def on_canvas_draw(self, widget: Gtk.DrawingArea, cr: cairo.Context) -> bool:
        alloc = widget.get_allocation()
        dw = max(float(alloc.width), float(self.page.width))
        dh = max(float(alloc.height), float(self.page.height))

        render_full_page(cr, self.page, dw, dh, for_pdf=False)

        # Live active stroke preview
        if self.active_stroke:
            st = self.active_stroke
            k = st["kind"]
            if k == "eraser":
                pts = st["points"]
                if pts:
                    lx, ly = pts[-1][0], pts[-1][1]
                    cr.save()
                    cr.set_source_rgba(0.2, 0.2, 0.25, 0.7)
                    cr.set_line_width(1.2)
                    cr.arc(lx, ly, st["width"] / 2.0, 0, 2 * math.pi)
                    cr.stroke()
                    cr.restore()
            else:
                draw_smooth_stroke_path(cr, st["points"], st["width"], k, st["color"])

        # Selection box + pen-friendly resize handles
        sel = self._find_obj(self.selected_obj_id)
        if sel:
            self._draw_selection_handles(cr, sel)

        return False

    def _draw_selection_handles(self, cr: cairo.Context, obj: dict):
        cr.save()
        if not (obj["type"] == "shape" and obj.get("shape") == "arrow"):
            x, y, w, h = self._obj_bbox(obj)
            cr.set_source_rgba(0.12, 0.42, 0.85, 0.85)
            cr.set_line_width(1.4)
            cr.set_dash([5.0, 4.0])
            cr.rectangle(x, y, w, h)
            cr.stroke()
            cr.set_dash([])

        for hname, (hx, hy) in self._obj_handles(obj).items():
            if hname == "delete":
                cr.set_source_rgba(0.82, 0.18, 0.20, 0.95)
                cr.arc(hx, hy, 9.0, 0, 2 * math.pi)
                cr.fill()
                cr.set_source_rgb(1, 1, 1)
                cr.set_line_width(1.8)
                cr.move_to(hx - 4, hy - 4)
                cr.line_to(hx + 4, hy + 4)
                cr.move_to(hx + 4, hy - 4)
                cr.line_to(hx - 4, hy + 4)
                cr.stroke()
            else:
                cr.set_source_rgb(1.0, 1.0, 1.0)
                cr.rectangle(hx - 6, hy - 6, 12, 12)
                cr.fill()
                cr.set_source_rgb(0.10, 0.38, 0.82)
                cr.set_line_width(1.8)
                cr.rectangle(hx - 6, hy - 6, 12, 12)
                cr.stroke()
        cr.restore()

    # -----------------------------------------------------------------------
    # Input Pipeline: Sequence-Locked Touch + Wacom Pen/Eraser + Mouse
    # -----------------------------------------------------------------------
    def on_canvas_touch(self, _widget, event: Gdk.EventTouch) -> bool:
        seq = event.get_event_sequence()
        et = event.type
        self.last_touch_ev_ts = time.monotonic()

        if et == Gdk.EventType.TOUCH_BEGIN:
            if self.active_touch_seq is None:
                self.active_touch_seq = seq
                self._pointer_down(event.x, event.y, pressure=None, is_eraser=False, click_count=1)
            # Ignore secondary simultaneous touch sequences (palm/knuckle rejection!)
            return True
        elif et == Gdk.EventType.TOUCH_UPDATE:
            if seq == self.active_touch_seq:
                self._pointer_move(event.x, event.y, pressure=None)
            return True
        elif et in (Gdk.EventType.TOUCH_END, Gdk.EventType.TOUCH_CANCEL):
            if seq == self.active_touch_seq:
                self.active_touch_seq = None
                self._pointer_up(event.x, event.y)
            return True
        return False

    def _extract_hw_pen_info(self, event) -> tuple[float | None, bool, bool]:
        """Returns (pressure_or_none, is_eraser, is_touchscreen_dup)."""
        sdev = event.get_source_device()
        src = sdev.get_source() if sdev else Gdk.InputSource.MOUSE
        if src == Gdk.InputSource.TOUCHSCREEN:
            if self.active_touch_seq is not None or (time.monotonic() - self.last_touch_ev_ts) < 0.08:
                return None, False, True
        is_eraser = (src == Gdk.InputSource.ERASER)
        pressure = None
        if src in (Gdk.InputSource.PEN, Gdk.InputSource.ERASER):
            ok, pval = event.get_axis(Gdk.AxisUse.PRESSURE)
            if ok:
                pressure = max(0.05, min(1.0, float(pval)))
        return pressure, is_eraser, False

    def on_canvas_button_press(self, _widget, event: Gdk.EventButton) -> bool:
        if event.button != 1:
            return False
        pressure, is_eraser, is_dup = self._extract_hw_pen_info(event)
        if is_dup:
            return True
        clicks = 2 if event.type == Gdk.EventType._2BUTTON_PRESS else 1
        self._pointer_down(event.x, event.y, pressure=pressure, is_eraser=is_eraser, click_count=clicks)
        return True

    def on_canvas_motion(self, _widget, event: Gdk.EventMotion) -> bool:
        if not (event.state & Gdk.ModifierType.BUTTON1_MASK) and self.active_stroke is None and self.drag_mode is None:
            return False
        pressure, _is_eraser, is_dup = self._extract_hw_pen_info(event)
        if is_dup:
            return True
        self._pointer_move(event.x, event.y, pressure=pressure)
        return True

    def on_canvas_button_release(self, _widget, event: Gdk.EventButton) -> bool:
        if event.button != 1:
            return False
        _p, _e, is_dup = self._extract_hw_pen_info(event)
        if is_dup:
            return True
        self._pointer_up(event.x, event.y)
        return True

    # -----------------------------------------------------------------------
    # Unified Pointer Logic (Ink, Shapes, Textboxes, Resize/Move Handles)
    # -----------------------------------------------------------------------
    def _pointer_down(self, x: float, y: float, pressure: float | None, is_eraser: bool, click_count: int):
        # Clamp/ensure backing surface covers pointer coordinate without moving/scrolling paper
        if x >= self.page.width - 8 or y >= self.page.height - 8:
            self.page.ensure_size(int(x + 64), int(y + 64))

        eff_tool = "eraser" if is_eraser else self.tool

        # 1. If an object is already selected, check its resize/delete/interior handles FIRST
        #    (unless user switched to Pen/Highlighter/Eraser explicitly to draw over an image!)
        sel = self._find_obj(self.selected_obj_id)
        if sel and eff_tool not in ("pen", "highlighter", "eraser"):
            h = self._hit_test_handles(sel, x, y)
            if h == "delete":
                self.delete_selected_object()
                return
            if h:
                self.push_undo()
                self.drag_mode = h
                self.drag_start = (x, y)
                self.drag_orig_obj = copy.deepcopy(sel)
                return
            hit_sel = self._hit_test_any_object(x, y)
            if hit_sel and hit_sel["id"] == sel["id"]:
                if click_count == 2 and sel["type"] == "text":
                    self._edit_existing_textbox(sel)
                    return
                self.push_undo()
                self.drag_mode = "move_obj"
                self.drag_start = (x, y)
                self.drag_orig_obj = copy.deepcopy(sel)
                return

        # 2. Eraser: if user taps an object while no ink is under tip, or erases ink
        if eff_tool == "eraser":
            hit = self._hit_test_any_object(x, y)
            if hit and hit["type"] in ("shape", "text"):
                self.push_undo()
                self.page.objects = [o for o in self.page.objects if o["id"] != hit["id"]]
                self.selected_obj_id = None
                self.dirty = True
                self.canvas.queue_draw()
                return
            self._begin_ink_stroke(x, y, pressure, "eraser")
            return

        # 3. Select / Move tool
        if eff_tool == "select":
            hit = self._hit_test_any_object(x, y)
            if hit:
                self.selected_obj_id = hit["id"]
                if click_count == 2 and hit["type"] == "text":
                    self._edit_existing_textbox(hit)
                    return
                self.push_undo()
                self.drag_mode = "move_obj"
                self.drag_start = (x, y)
                self.drag_orig_obj = copy.deepcopy(hit)
            else:
                self.selected_obj_id = None
            self.canvas.queue_draw()
            return

        # 4. Textbox tool
        if eff_tool == "text":
            hit = self._hit_test_any_object(x, y)
            if hit and hit["type"] == "text":
                self.selected_obj_id = hit["id"]
                self._edit_existing_textbox(hit)
                return
            self._create_textbox(x, y)
            return

        # 5. Polygons / Shapes tool (shape:<kind>)
        if eff_tool.startswith("shape:"):
            skind = eff_tool.split(":", 1)[1]
            self.push_undo()
            oid = self._next_id()
            nobj = {
                "id": oid,
                "type": "shape",
                "shape": skind,
                "x1": x,
                "y1": y,
                "x2": x + 2.0,
                "y2": y + 2.0,
                "color": list(self.pen_color),
                "width": self.pen_width,
            }
            self.page.objects.append(nobj)
            self.selected_obj_id = oid
            self.drag_mode = "draw_shape"
            self.drag_start = (x, y)
            self.drag_orig_obj = copy.deepcopy(nobj)
            self.dirty = True
            self.canvas.queue_draw()
            return

        # 6. Pen or Highlighter stroke
        self._begin_ink_stroke(x, y, pressure, eff_tool)

    def _begin_ink_stroke(self, x: float, y: float, pressure: float | None, kind: str):
        self.push_undo()
        p = pressure if pressure is not None else 0.88
        col = list(self.hilite_color if kind == "highlighter" else self.pen_color)
        bw = self.hilite_width if kind == "highlighter" else (self.eraser_width if kind == "eraser" else self.pen_width)
        self.active_stroke = {
            "kind": kind,
            "color": col,
            "width": bw,
            "points": [[x, y, p]],
            "hw_pressure": (pressure is not None),
        }
        self.last_pt_time = time.monotonic()
        if kind == "eraser":
            # Apply immediate live clear on backing surfaces
            if self.page.ink_surface is None:
                rebuild_page_surfaces(self.page)
            self._stamp_eraser_segment([[x, y, 1.0]], bw)
        self.dirty = True
        self.canvas.queue_draw()

    def _pointer_move(self, x: float, y: float, pressure: float | None):
        if self.active_stroke is not None:
            pts = self.active_stroke["points"]
            lx, ly = pts[-1][0], pts[-1][1]
            dist = math.hypot(x - lx, y - ly)
            if dist < 1.1:
                return
            now = time.monotonic()
            dt = max(0.001, now - self.last_pt_time)
            self.last_pt_time = now

            if pressure is not None:
                p = pressure
            else:
                # Subtle natural velocity tapering for capacitive Toughbook stylus
                vel = dist / dt  # px/sec
                p = max(0.62, min(1.02, 1.02 - (vel / 3800.0) * 0.34))
                p = 0.65 * pts[-1][2] + 0.35 * p

            pts.append([x, y, p])
            if self.active_stroke["kind"] == "eraser":
                self._stamp_eraser_segment(pts[-2:], self.active_stroke["width"])
            self.canvas.queue_draw()
            return

        if self.drag_mode and self.selected_obj_id and self.drag_orig_obj:
            obj = self._find_obj(self.selected_obj_id)
            if not obj:
                return
            sx, sy = self.drag_start
            dx, dy = x - sx, y - sy
            orig = self.drag_orig_obj

            if self.drag_mode == "draw_shape":
                sk = obj.get("shape", "rect")
                nx2, ny2 = x, y
                if sk in ("square", "circle"):
                    side = max(abs(x - sx), abs(y - sy))
                    nx2 = sx + (side if x >= sx else -side)
                    ny2 = sy + (side if y >= sy else -side)
                obj["x2"], obj["y2"] = nx2, ny2
            elif self.drag_mode == "move_obj":
                if obj["type"] in ("image", "text"):
                    obj["x"] = orig["x"] + dx
                    obj["y"] = orig["y"] + dy
                else:
                    obj["x1"] = orig["x1"] + dx
                    obj["y1"] = orig["y1"] + dy
                    obj["x2"] = orig["x2"] + dx
                    obj["y2"] = orig["y2"] + dy
            elif self.drag_mode == "arrow_p1":
                obj["x1"], obj["y1"] = x, y
            elif self.drag_mode == "arrow_p2":
                obj["x2"], obj["y2"] = x, y
            else:
                self._apply_box_resize(obj, orig, self.drag_mode, dx, dy)

            self.dirty = True
            self.canvas.queue_draw()

    def _apply_box_resize(self, obj: dict, orig: dict, handle: str, dx: float, dy: float):
        if obj["type"] in ("image", "text"):
            ox, oy, ow, oh = float(orig["x"]), float(orig["y"]), float(orig["w"]), float(orig["h"])
        else:
            ox = min(float(orig["x1"]), float(orig["x2"]))
            oy = min(float(orig["y1"]), float(orig["y2"]))
            ow = max(12.0, abs(float(orig["x2"]) - float(orig["x1"])))
            oh = max(12.0, abs(float(orig["y2"]) - float(orig["y1"])))

        nx, ny, nw, nh = ox, oy, ow, oh
        if "e" in handle:
            nw = max(24.0, ow + dx)
        if "s" in handle:
            nh = max(24.0, oh + dy)
        if "w" in handle:
            nw = max(24.0, ow - dx)
            nx = ox + (ow - nw)
        if "n" in handle:
            nh = max(24.0, oh - dy)
            ny = oy + (oh - nh)

        # Keep 1:1 aspect ratio when dragging corners of a Square, Circle, or Image
        if handle in ("nw", "ne", "sw", "se"):
            if obj["type"] == "image":
                ratio = ow / max(1.0, oh)
                nh = max(24.0, nw / ratio)
                if "n" in handle:
                    ny = oy + (oh - nh)
            elif obj["type"] == "shape" and obj.get("shape") in ("square", "circle"):
                side = max(nw, nh)
                if "w" in handle:
                    nx = ox + (ow - side)
                if "n" in handle:
                    ny = oy + (oh - side)
                nw = nh = side

        if obj["type"] == "image":
            obj["x"], obj["y"], obj["w"], obj["h"] = nx, ny, nw, nh
        elif obj["type"] == "text":
            obj["x"], obj["y"], obj["w"] = nx, ny, nw
            txt_h = self._measure_text_height(obj.get("text", ""), int(obj.get("font_size", 16)), nw)
            obj["h"] = max(nh, txt_h + 12.0)
        else:
            obj["x1"], obj["y1"], obj["x2"], obj["y2"] = nx, ny, nx + nw, ny + nh

    def _stamp_eraser_segment(self, pts: list, bw: float):
        if self.page.ink_surface and self.page.hilite_surface:
            draw_smooth_stroke_path(cairo.Context(self.page.ink_surface), pts, bw, "eraser", [0, 0, 0, 1])
            draw_smooth_stroke_path(cairo.Context(self.page.hilite_surface), pts, bw, "eraser", [0, 0, 0, 1])

    def _pointer_up(self, _x: float, _y: float):
        if self.active_stroke is not None:
            st = {
                "kind": self.active_stroke["kind"],
                "color": self.active_stroke["color"],
                "width": self.active_stroke["width"],
                "points": self.active_stroke["points"],
            }
            self.page.strokes.append(st)
            if self.page.ink_surface is None or self.page.hilite_surface is None:
                rebuild_page_surfaces(self.page)
            else:
                if st["kind"] == "highlighter":
                    draw_smooth_stroke_path(cairo.Context(self.page.hilite_surface), st["points"], st["width"], "highlighter", st["color"])
                elif st["kind"] == "pen":
                    draw_smooth_stroke_path(cairo.Context(self.page.ink_surface), st["points"], st["width"], "pen", st["color"])
            self.active_stroke = None
            self.canvas.queue_draw()

        if self.drag_mode == "draw_shape":
            obj = self._find_obj(self.selected_obj_id)
            if obj:
                # If user only tapped without dragging, create a clean default-sized shape
                if math.hypot(float(obj["x2"]) - float(obj["x1"]), float(obj["y2"]) - float(obj["y1"])) < 8.0:
                    obj["x2"] = float(obj["x1"]) + 110.0
                    obj["y2"] = float(obj["y1"]) + (110.0 if obj.get("shape") in ("square", "circle") else 74.0)
        self.drag_mode = None
        self.drag_orig_obj = None
        self.canvas.queue_draw()

    # -----------------------------------------------------------------------
    # Tablet Screen Rotation & Automatic Fullscreen Geometry Refresh
    # -----------------------------------------------------------------------
    def _query_xrandr_rotation(self) -> str:
        try:
            out = subprocess.check_output(["xrandr", "--query"], text=True, stderr=subprocess.DEVNULL, timeout=1.2)
            for line in out.splitlines():
                if " connected" in line:
                    head = line.split("(", 1)[0]
                    for tok in ("inverted", "left", "right"):
                        if f" {tok} " in f" {head} ":
                            return tok
                    return "normal"
        except Exception:
            pass
        return "normal"

    def rotate_tablet(self, rot_key: str, flag: str):
        if not os.path.exists(ROTATE_BIN):
            self.show_toast("cde-rotate-screen not found")
            return
        subprocess.Popen([ROTATE_BIN, flag], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # Schedule automatic post-rotation refreshes as XRandR & dtwm settle
        for delay in (220, 520, 950):
            GLib.timeout_add(delay, self._auto_refresh_after_rotation)

    def _on_screen_geometry_changed(self, *_args):
        for delay in (80, 320, 700):
            GLib.timeout_add(delay, self._auto_refresh_after_rotation)

    def _poll_rotation_watchdog(self) -> bool:
        scr = Gdk.Screen.get_default()
        wh = (scr.get_width(), scr.get_height())
        if wh != self._last_screen_wh:
            self._last_screen_wh = wh
            self._auto_refresh_after_rotation()
        return True

    def _auto_refresh_after_rotation(self) -> bool:
        self._current_rot = self._query_xrandr_rotation()
        self.wacom.tune_for_handwriting()
        self._fit_window_to_screen()
        self._sync_toolbar_states()
        self._update_scroll_arrows_visibility()
        self.canvas.queue_draw()
        return False

    def _fit_window_to_screen(self) -> bool:
        scr = Gdk.Screen.get_default()
        sw = scr.get_width()
        sh = scr.get_height()
        self._last_screen_wh = (sw, sh)

        # Ensure page surface covers full rotated width & height without cropping ink
        self.page.ensure_size(sw, sh)

        # Size outer dtwm frame explicitly to (0, 0, sw, sh) using real frame extents!
        # Unlike dtwm's static f.maximize cache, explicit frame-aware sizing works
        # identically in both 1366x768 Landscape AND 768x1366 Portrait!
        if self.true_fullscreen:
            self.fullscreen()
        else:
            self.unmaximize()
            bw, bh = 0, 0
            gdk_win = self.get_window()
            if gdk_win:
                fe = gdk_win.get_frame_extents()
                ca = self.get_allocation()
                if fe.width >= ca.width > 50 and (fe.width - ca.width) < 60:
                    bw = fe.width - ca.width
                if fe.height >= ca.height > 50 and (fe.height - ca.height) < 90:
                    bh = fe.height - ca.height
            target_w = max(320, sw - bw)
            target_h = max(320, sh - bh)
            self.move(0, 0)
            self.resize(target_w, target_h)

        self._update_scroll_arrows_visibility()
        self.canvas.queue_draw()
        return False

    # -----------------------------------------------------------------------
    # Clean Shutdown
    # -----------------------------------------------------------------------
    def _on_delete_event(self, *_args) -> bool:
        if self.dirty and any(p.strokes or p.objects for p in self.pages):
            dlg = Gtk.MessageDialog(
                transient_for=self,
                modal=True,
                message_type=Gtk.MessageType.QUESTION,
                buttons=Gtk.ButtonsType.NONE,
                text="Save changes to your dtPad legal pad before closing?",
            )
            dlg.add_buttons(
                "Quick Save & Close", 1,
                "Close Without Saving", 2,
                "Cancel", Gtk.ResponseType.CANCEL,
            )
            resp = dlg.run()
            dlg.destroy()
            if resp == 1:
                self.quick_save_bundle()
            elif resp != 2:
                return True

        self.wacom.restore()
        self._cleanup_singleton()
        Gtk.main_quit()
        return False

    def _cleanup_singleton(self):
        try:
            if os.path.exists(SINGLETON_SOCK):
                os.unlink(SINGLETON_SOCK)
        except Exception:
            pass


# ---------------------------------------------------------------------------
# Singleton IPC (so pressing the Toughbook A1 bezel button launches dtPad or
# raises the active dtPad window immediately without losing work!)
# ---------------------------------------------------------------------------
def try_raise_existing(initial_file: str | None, force_new: bool) -> bool:
    if force_new or not os.path.exists(SINGLETON_SOCK):
        return False
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(0.6)
        s.connect(SINGLETON_SOCK)
        cmd = f"OPEN:{initial_file}" if initial_file else "RAISE"
        s.sendall(cmd.encode("utf-8"))
        s.close()
        return True
    except Exception:
        try:
            os.unlink(SINGLETON_SOCK)
        except Exception:
            pass
        return False


def start_singleton_listener(win: DtPadWindow):
    try:
        if os.path.exists(SINGLETON_SOCK):
            os.unlink(SINGLETON_SOCK)
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(SINGLETON_SOCK)
        srv.listen(4)
        srv.setblocking(False)
    except Exception:
        return

    def _on_sock_io(fd, _cond):
        try:
            conn, _ = srv.accept()
            msg = conn.recv(2048).decode("utf-8", errors="ignore").strip()
            conn.close()
            if msg.startswith("OPEN:"):
                fpath = msg.split("OPEN:", 1)[1]
                if os.path.isfile(fpath):
                    win.load_from_file(Path(fpath))
            win.deiconify()
            win.present()
            gdk_win = win.get_window()
            if gdk_win:
                gdk_win.raise_()
                gdk_win.focus(Gdk.CURRENT_TIME)
        except Exception:
            pass
        return True

    GLib.io_add_watch(srv.fileno(), GLib.IO_IN, _on_sock_io)


def main():
    force_new = "--new" in sys.argv[1:]
    files = [a for a in sys.argv[1:] if not a.startswith("-")]
    init_file = files[0] if files else None

    if try_raise_existing(init_file, force_new):
        return

    win = DtPadWindow(initial_file=init_file)
    start_singleton_listener(win)
    signal.signal(signal.SIGINT, lambda *_: (win.wacom.restore(), win._cleanup_singleton(), Gtk.main_quit()))
    Gtk.main()


if __name__ == "__main__":
    main()
