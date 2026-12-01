/*
 * libdtterm_smartclip.so: Smart Ctrl+C / Ctrl+V Clipboard Module for CDE dtterm
 *
 * Hooks DtCreateTerm() in /usr/dt/bin/dtterm (and immediately unsets LD_PRELOAD so
 * child shells/processes run with a completely clean environment):
 *  - Ctrl+C: If text is selected in dtterm, copies to CLIPBOARD and clears selection;
 *            if NO text is selected, passes normal ^C (SIGINT) to the terminal pty!
 *  - Ctrl+V: Pastes from CLIPBOARD (falling back to PRIMARY selection if empty).
 *  - Ctrl+Shift+C / Ctrl+Shift+V: Explicit clipboard copy / paste.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <X11/Intrinsic.h>

typedef Widget (*fn_DtCreateTerm)(Widget, char *, ArgList, Cardinal);
typedef Boolean (*fn_CopyClip)(Widget, Time);
typedef Boolean (*fn_PasteClip)(Widget, Time);
typedef void (*fn_DisownSel)(Widget);
typedef void (*fn_LoseSel)(Widget, Atom *);

static fn_CopyClip  g_copy_clip  = NULL;
static fn_PasteClip g_paste_clip = NULL;
static fn_DisownSel g_disown_sel = NULL;
static fn_LoseSel   g_lose_sel   = NULL;
static int g_actions_registered  = 0;

static Time extract_event_time(XEvent *ev) {
    if (!ev) return CurrentTime;
    if (ev->type == KeyPress || ev->type == KeyRelease) return ev->xkey.time;
    if (ev->type == ButtonPress || ev->type == ButtonRelease) return ev->xbutton.time;
    return CurrentTime;
}

static void resolve_dtterm_syms(void) {
    if (!g_copy_clip) {
        g_copy_clip  = (fn_CopyClip)dlsym(RTLD_DEFAULT, "_DtTermPrimSelectCopyClipboard");
        g_paste_clip = (fn_PasteClip)dlsym(RTLD_DEFAULT, "_DtTermPrimSelectPasteClipboard");
        g_disown_sel = (fn_DisownSel)dlsym(RTLD_DEFAULT, "_DtTermPrimSelectDisown");
        g_lose_sel   = (fn_LoseSel)dlsym(RTLD_DEFAULT, "_DtTermPrimSelectLoseSelection");
    }
}

static void action_smart_ctrl_c(Widget w, XEvent *ev, String *params, Cardinal *num_params) {
    resolve_dtterm_syms();
    int force_copy = (num_params && *num_params > 0 && params && params[0] &&
                      strcmp(params[0], "force") == 0);
    Time t = extract_event_time(ev);

    if (g_copy_clip && g_copy_clip(w, t)) {
        /* Clear visual highlight and disown PRIMARY so a 2nd Ctrl+C sends SIGINT */
        Atom primary = XA_PRIMARY;
        if (g_lose_sel) g_lose_sel(w, &primary);
        if (g_disown_sel) g_disown_sel(w);
        return;
    }

    if (!force_copy) {
        /* Nothing highlighted -> send normal ^C (SIGINT) to shell */
        XtCallActionProc(w, "self-insert", ev, params, num_params ? *num_params : 0);
    }
}

static void action_smart_ctrl_v(Widget w, XEvent *ev, String *params, Cardinal *num_params) {
    resolve_dtterm_syms();
    Time t = extract_event_time(ev);
    if (g_paste_clip && g_paste_clip(w, t)) {
        return;
    }
    /* Fallback to X11 PRIMARY selection if CLIPBOARD was empty */
    XtCallActionProc(w, "copy-to", ev, params, num_params ? *num_params : 0);
}

static XtActionsRec g_smart_actions[] = {
    {"smart-ctrl-c", action_smart_ctrl_c},
    {"smart-ctrl-v", action_smart_ctrl_v}
};

static const char *k_smart_translations =
    "Ctrl Shift <Key>c: smart-ctrl-c(force)\n"
    "Ctrl Shift <Key>v: smart-ctrl-v()\n"
    "~Shift ~Meta ~Alt Ctrl <Key>c: smart-ctrl-c()\n"
    "~Shift ~Meta ~Alt Ctrl <Key>v: smart-ctrl-v()";

Widget DtCreateTerm(Widget parent, char *name, ArgList arglist, Cardinal argcount) {
    /* Strip LD_PRELOAD before dtterm forks the user's login/shell pty */
    unsetenv("LD_PRELOAD");

    fn_DtCreateTerm real_create = (fn_DtCreateTerm)dlsym(RTLD_NEXT, "DtCreateTerm");
    if (!real_create) return NULL;

    Widget term = real_create(parent, name, arglist, argcount);
    if (term) {
        XtAppContext app = XtWidgetToApplicationContext(term);
        if (app && !g_actions_registered) {
            XtAppAddActions(app, g_smart_actions, XtNumber(g_smart_actions));
            g_actions_registered = 1;
        }
        XtTranslations trans = XtParseTranslationTable(k_smart_translations);
        if (trans) {
            XtOverrideTranslations(term, trans);
        }
    }
    return term;
}
