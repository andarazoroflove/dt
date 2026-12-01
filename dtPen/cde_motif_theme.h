#ifndef CDE_MOTIF_THEME_H
#define CDE_MOTIF_THEME_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Intrinsic.h>
#include <Xm/XmAll.h>

typedef struct {
    Pixel bg_window;
    Pixel bg_card;
    Pixel bg_well;
    Pixel bg_button;
    Pixel fg_primary;
    Pixel fg_muted;
    Pixel accent_on;
    Pixel accent_mute;
    Pixel list_select;
} CdeDarkPalette;

static Pixel cde_alloc_color(Display *dpy, Colormap cmap, const char *hex, Pixel fallback) {
    XColor col, exact;
    if (XAllocNamedColor(dpy, cmap, hex, &col, &exact)) {
        return col.pixel;
    }
    return fallback;
}

static void cde_init_dark_palette(Widget toplevel, const char *app_class, CdeDarkPalette *pal) {
    Display *dpy = XtDisplay(toplevel);
    int scr = DefaultScreen(dpy);
    Colormap cmap = DefaultColormap(dpy, scr);
    Pixel blk = BlackPixel(dpy, scr);
    Pixel wht = WhitePixel(dpy, scr);

    pal->bg_window   = cde_alloc_color(dpy, cmap, "#21252D", blk);
    pal->bg_card     = cde_alloc_color(dpy, cmap, "#2A303C", blk);
    pal->bg_well     = cde_alloc_color(dpy, cmap, "#15181E", blk);
    pal->bg_button   = cde_alloc_color(dpy, cmap, "#343C4C", blk);
    pal->fg_primary  = cde_alloc_color(dpy, cmap, "#EDF2F7", wht);
    pal->fg_muted    = cde_alloc_color(dpy, cmap, "#A0AEC0", wht);
    pal->accent_on   = cde_alloc_color(dpy, cmap, "#38B2AC", wht);
    pal->accent_mute = cde_alloc_color(dpy, cmap, "#E53E3E", wht);
    pal->list_select = cde_alloc_color(dpy, cmap, "#2B6CB0", wht);

    /* Override CDE global *background/#AEAEB2B2C3C3 with higher-specificity AppClass rules */
    XrmDatabase db = XtDatabase(dpy);
    if (db && app_class) {
        char line[256];
        const char *rules[][2] = {
            {"*background",                 "#21252D"},
            {"*foreground",                 "#EDF2F7"},
            {"*XmFrame*background",         "#2A303C"},
            {"*XmPushButton*background",    "#343C4C"},
            {"*XmPushButton*foreground",    "#EDF2F7"},
            {"*XmToggleButton*foreground",  "#EDF2F7"},
            {"*XmLabel*foreground",         "#EDF2F7"},
            {"*XmScale*foreground",         "#EDF2F7"},
            {"*XmList*background",          "#15181E"},
            {"*XmList*foreground",          "#EDF2F7"},
            {"*XmList*selectColor",         "#2B6CB0"},
            {"*XmTextField*background",     "#15181E"},
            {"*XmTextField*foreground",     "#EDF2F7"},
            {"*troughColor",                "#13161B"},
            {"*highlightColor",             "#63B3ED"},
            {"*fontList", "-dt-interface system-medium-r-normal-m*-*-*-*-*-*-*-*-*:"},
            {"*XmList*fontList", "-dt-interface user-medium-r-normal-m*-*-*-*-*-*-*-*-*:"},
            {"*XmTextField*fontList", "-dt-interface user-medium-r-normal-m*-*-*-*-*-*-*-*-*:"},
        };
        size_t n = sizeof(rules) / sizeof(rules[0]);
        for (size_t i = 0; i < n; i++) {
            snprintf(line, sizeof(line), "%s%s: %s", app_class, rules[i][0], rules[i][1]);
            XrmPutLineResource(&db, line);
        }
    }

    XmChangeColor(toplevel, pal->bg_window);
}

/* Recursively apply authentic Motif 3D bevel shading via XmChangeColor */
static void cde_theme_widget_tree(Widget w, const CdeDarkPalette *pal, Pixel surface_bg) {
    if (!w) return;

    if (XmIsList(w) || XmIsTextField(w) || XmIsText(w)) {
        XmChangeColor(w, pal->bg_well);
        XtVaSetValues(w, XmNforeground, pal->fg_primary, NULL);
        return;
    }

    if (XmIsPushButton(w)) {
        XmChangeColor(w, pal->bg_button);
        XtVaSetValues(w, XmNforeground, pal->fg_primary, NULL);
        return;
    }

    if (XmIsScrollBar(w)) {
        XmChangeColor(w, pal->bg_button);
        XtVaSetValues(w, XmNtroughColor, pal->bg_well, NULL);
        return;
    }

    if (XmIsScale(w)) {
        XmChangeColor(w, surface_bg);
        XtVaSetValues(w, XmNforeground, pal->fg_primary, NULL);
        Widget sb = XtNameToWidget(w, "Scrollbar");
        if (sb) {
            XmChangeColor(sb, pal->bg_button);
            XtVaSetValues(sb, XmNtroughColor, pal->bg_well, NULL);
        }
    } else if (XmIsToggleButton(w)) {
        XmChangeColor(w, surface_bg);
        XtVaSetValues(w,
                      XmNforeground, pal->fg_primary,
                      XmNindicatorOn, XmINDICATOR_FILL,
                      XmNindicatorSize, 15,
                      NULL);
    } else {
        XmChangeColor(w, surface_bg);
        if (XmIsLabel(w)) {
            XtVaSetValues(w, XmNforeground, pal->fg_primary, NULL);
        }
    }

    if (XtIsComposite(w)) {
        WidgetList children = NULL;
        Cardinal num_children = 0;
        XtVaGetValues(w, XmNchildren, &children, XmNnumChildren, &num_children, NULL);
        for (Cardinal i = 0; i < num_children; i++) {
            Pixel next_bg = surface_bg;
            if (XmIsFrame(children[i])) {
                next_bg = pal->bg_card;
            }
            cde_theme_widget_tree(children[i], pal, next_bg);
        }
    }
}

static void cde_set_label_text(Widget label, const char *text) {
    if (!label) return;
    XmString xms = XmStringCreateLocalized((char *)(text ? text : ""));
    XtVaSetValues(label, XmNlabelString, xms, NULL);
    XmStringFree(xms);
}

#endif /* CDE_MOTIF_THEME_H */
