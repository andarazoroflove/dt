/*
 * libdtsession_lockwake.so: Click-or-Key Password Prompt Module for CDE dtsession
 *
 * Preloaded only into /usr/dt/bin/dtsession (immediately strips itself from
 * LD_PRELOAD in the constructor so child desktop apps run with a clean env):
 *  - Strips PointerMotionMask from dtsession's lock-screen XtGrabPointer() and
 *    XtAddEventHandler() / XtRemoveEventHandler() calls.
 *  - Result: Moving the mouse wakes a sleeping/dimmed display to show the live
 *    screensaver without popping up the CDE password dialog; the password box
 *    only appears on a mouse click (ButtonPress) or key press (KeyPress).
 *  - Security is unchanged: dtsession still holds an active pointer grab
 *    (ButtonPressMask) and full keyboard grab while locked.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Intrinsic.h>

typedef int (*fn_XtGrabPointer)(Widget, _XtBoolean, unsigned int, int, int, Window, Cursor, Time);
typedef void (*fn_XtAddEventHandler)(Widget, EventMask, _XtBoolean, XtEventHandler, XtPointer);
typedef void (*fn_XtRemoveEventHandler)(Widget, EventMask, _XtBoolean, XtEventHandler, XtPointer);

__attribute__((constructor))
static void lockwake_clean_preload(void) {
    /* Strip LD_PRELOAD immediately so dtwm, dtterm, and all child apps run clean */
    unsetenv("LD_PRELOAD");
}

int XtGrabPointer(Widget widget, _XtBoolean owner_events, unsigned int event_mask,
                  int pointer_mode, int keyboard_mode, Window confine_to,
                  Cursor cursor, Time time) {
    static fn_XtGrabPointer real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_XtGrabPointer)dlsym(RTLD_NEXT, "XtGrabPointer");
    }
    if (!real_fn) return GrabNotViewable;

    if (event_mask == (unsigned int)(ButtonPressMask | PointerMotionMask)) {
        event_mask = (unsigned int)ButtonPressMask;
    }
    return real_fn(widget, owner_events, event_mask, pointer_mode,
                   keyboard_mode, confine_to, cursor, time);
}

void XtAddEventHandler(Widget widget, EventMask event_mask, _XtBoolean nonmaskable,
                       XtEventHandler proc, XtPointer closure) {
    static fn_XtAddEventHandler real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_XtAddEventHandler)dlsym(RTLD_NEXT, "XtAddEventHandler");
    }
    if (!real_fn) return;

    if (!nonmaskable &&
        event_mask == (EventMask)(KeyPressMask | ButtonPressMask | PointerMotionMask)) {
        event_mask = (EventMask)(KeyPressMask | ButtonPressMask);
    }
    real_fn(widget, event_mask, nonmaskable, proc, closure);
}

void XtRemoveEventHandler(Widget widget, EventMask event_mask, _XtBoolean nonmaskable,
                          XtEventHandler proc, XtPointer closure) {
    static fn_XtRemoveEventHandler real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_XtRemoveEventHandler)dlsym(RTLD_NEXT, "XtRemoveEventHandler");
    }
    if (!real_fn) return;

    if (!nonmaskable &&
        event_mask == (EventMask)(KeyPressMask | ButtonPressMask | PointerMotionMask)) {
        event_mask = (EventMask)(KeyPressMask | ButtonPressMask);
    }
    real_fn(widget, event_mask, nonmaskable, proc, closure);
}
