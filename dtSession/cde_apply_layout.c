/*
 * cde-apply-layout: Live CDE 2-Workspace & Front Panel Reload Helper
 * Opens a ToolTalk procid via ttdt_open() so DtWsmDeleteWorkspace() cleanly
 * deletes workspaces beyond [One, Two], then calls _DtWmRestartNoConfirm().
 */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Intrinsic.h>
#include <Xm/Xm.h>
#include <Dt/Dt.h>
#include <Dt/Wsm.h>

extern char *ttdt_open(int *ttfd, const char *toolname, const char *vendor,
                       const char *version, int sendStarted);
extern void tttk_Xt_input_handler(XtPointer procid, int *source, XtInputId *id);
extern int _DtWmRestartNoConfirm(Display *display, Window root);

int main(int argc, char **argv) {
    int do_restart = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-restart") == 0) do_restart = 0;
    }

    XtAppContext app;
    XtSetLanguageProc(NULL, NULL, NULL);
    Widget top = XtVaAppInitialize(&app, "CdeApplyLayout", NULL, 0, &argc, argv, NULL,
                                   XmNmappedWhenManaged, False, XmNwidth, 4, XmNheight, 4, NULL);
    XtRealizeWidget(top);

    Display *dpy = XtDisplay(top);
    Window root = DefaultRootWindow(dpy);

    DtAppInitialize(app, dpy, top, argv[0], (char *)"CdeApplyLayout");

    int ttfd = -1;
    char *procid = ttdt_open(&ttfd, "CdeApplyLayout", "CDE", "1.0", 1);
    if (procid && ttfd >= 0) {
        XtAppAddInput(app, ttfd, (XtPointer)XtInputReadMask, tttk_Xt_input_handler, procid);
    }

    Atom *ws = NULL;
    int nws = 0;
    if (DtWsmGetWorkspaceList(dpy, root, &ws, &nws) == Success && ws) {
        printf("  Current CDE workspaces before trim: %d\n", nws);
        for (int i = nws - 1; i >= 2; i--) {
            int rc = DtWsmDeleteWorkspace(top, ws[i]);
            printf("  Deleted workspace index %d (rc=%d)\n", i, rc);
            XSync(dpy, False);
            for (int k = 0; k < 8; k++) {
                while (XtAppPending(app)) {
                    XtAppProcessEvent(app, XtIMAll);
                }
                struct timespec ts = {0, 35000000L};
                nanosleep(&ts, NULL);
            }
        }
        XtFree((char *)ws);
    }

    if (do_restart) {
        int rrc = _DtWmRestartNoConfirm(dpy, root);
        printf("  Triggered silent dtwm restart (rc=%d)\n", rrc);
        XSync(dpy, False);
    }

    return 0;
}
