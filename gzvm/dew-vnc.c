// SPDX-License-Identifier: GPL-2.0-or-later
#include "qemu/osdep.h"
#include "ui/console.h"
#include "ui/input.h"
#include "ui/surface.h"
#include <rfb/rfb.h>
#include <rfb/keysym.h>

static rfbScreenInfoPtr screen;
static DisplayChangeListener listener;
static pixman_image_t *frame;
static char *passwords[2];

static void pointer_event(int mask, int x, int y, rfbClientPtr cl)
{
    QemuConsole *c = listener.con;
    qemu_input_queue_abs(c, INPUT_AXIS_X, x, 0, screen->width - 1);
    qemu_input_queue_abs(c, INPUT_AXIS_Y, y, 0, screen->height - 1);
    qemu_input_queue_btn(c, INPUT_BUTTON_LEFT, mask & 1);
    qemu_input_queue_btn(c, INPUT_BUTTON_MIDDLE, mask & 2);
    qemu_input_queue_btn(c, INPUT_BUTTON_RIGHT, mask & 4);
    qemu_input_event_sync();
}

static void keyboard(rfbBool down, rfbKeySym key, rfbClientPtr cl)
{
    static const char rows[] = "1234567890-=\b\tqwertyuiop[]\r\001asdfghjkl;'`\002\\zxcvbnm,./";
    const char *p;
    unsigned code;
    switch (key) {
    case XK_Escape: code = 1; break;
    case XK_Return: code = 28; break;
    case XK_BackSpace: code = 14; break;
    case XK_Tab: code = 15; break;
    case XK_space: code = 57; break;
    case XK_Left: code = 105; break;
    case XK_Right: code = 106; break;
    case XK_Up: code = 103; break;
    case XK_Down: code = 108; break;
    case XK_Delete: code = 111; break;
    case XK_Shift_L: case XK_Shift_R: code = 42; break;
    case XK_Control_L: case XK_Control_R: code = 29; break;
    case XK_Alt_L: case XK_Alt_R: code = 56; break;
    default:
        if (key < 33 || key > 126) { return; }
        p = strchr(rows, g_ascii_tolower(key));
        if (!p) { return; }
        code = 2 + (p - rows);
    }
    if (code < qemu_input_map_linux_to_qcode_len) {
        qemu_input_event_send_key_qcode(listener.con, qemu_input_map_linux_to_qcode[code], down);
    }
}

static void update(DisplayChangeListener *d, int x, int y, int w, int h)
{
    DisplaySurface *s = qemu_console_surface(d->con);
    if (!frame || !s) { return; }
    pixman_image_composite32(PIXMAN_OP_SRC, s->image, NULL, frame,
                             x, y, 0, 0, x, y, w, h);
    rfbMarkRectAsModified(screen, x, y, x + w, y + h);
}

static void resize(DisplayChangeListener *d, DisplaySurface *s)
{
    int w = surface_width(s), h = surface_height(s);
    pixman_image_t *old = frame;
    frame = pixman_image_create_bits(PIXMAN_x8r8g8b8, w, h, NULL, 0);
    if (!frame) { abort(); }
    if (!screen) {
        int argc = 1; char *argv[] = { "dew", NULL };
        screen = rfbGetScreen(&argc, argv, w, h, 8, 3, 4);
        screen->listenInterface = htonl(INADDR_LOOPBACK);
        screen->port = 5900;
        screen->ipv6port = 0;
        screen->passwordCheck = rfbCheckPasswordByList;
        screen->authPasswdData = passwords;
        screen->kbdAddEvent = keyboard;
        screen->ptrAddEvent = pointer_event;
        screen->frameBuffer = (char *)pixman_image_get_data(frame);
        rfbInitServer(screen);
    } else {
        rfbNewFramebuffer(screen, (char *)pixman_image_get_data(frame), w, h, 8, 3, 4);
    }
    screen->serverFormat.redShift = 16;
    screen->serverFormat.greenShift = 8;
    screen->serverFormat.blueShift = 0;
    if (old) { pixman_image_unref(old); }
    update(d, 0, 0, w, h);
}

static void refresh(DisplayChangeListener *d)
{
    graphic_hw_update(d->con);
    if (screen) { rfbProcessEvents(screen, 0); }
}

void dew_vnc_init(void);
void dew_vnc_init(void)
{
    static const DisplayChangeListenerOps ops = {
        .dpy_name = "dew-vnc", .dpy_refresh = refresh,
        .dpy_gfx_update = update, .dpy_gfx_switch = resize,
    };
    const char *pw = getenv("DEW_VNC_PASSWORD");
    if (!pw || strlen(pw) != 8) { return; }
    passwords[0] = g_strdup(pw);
    listener.con = qemu_console_lookup_by_index(0);
    if (!listener.con || !qemu_console_is_graphic(listener.con)) {
        fprintf(stderr, "VNC: no graphical console\n");
        exit(1);
    }
    listener.ops = &ops;
    register_displaychangelistener(&listener);
}
