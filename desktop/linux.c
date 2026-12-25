#define _GNU_SOURCE
#include "kin.h"
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MAX_SIDE = 108, WIDTH = 390, HEIGHT = 338, ICON = 56 };
static const char *names[PET_COUNT] = {"Ginger", "Midnight", "Calico", "Golden", "Dart"};
static const int sizes[] = {48, 72, 108};
static const int actions[] = {MEOW, SPIN, LOADING, ROLL, PURR, STRETCH};
static const char *verbs[] = {"Call", "Spin", "Load", "Roll", "Purr", "Stretch"};
static int side = 72;
static Display *d;
static Window root, panel, pet;
static Atom close_window;
static int screen, selected = MIDNIGHT, paused, pending, xi, randr_event;
static XImage *frame;
static GC gc, overlay_gc;
static XftDraw *labels;
static XftFont *font, *heading;
static XRRMonitorInfo *monitors;
static int count;
static int composited;
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void text(int x, int y, const char *s, XftFont *style, unsigned color) {
    XftColor ink = {.pixel = color,
                    .color = {((color >> 16) & 255) * 257, ((color >> 8) & 255) * 257,
                              (color & 255) * 257, 65535}};
    XftDrawStringUtf8(labels, &ink, style, x, y, (const FcChar8 *)s, (int)strlen(s));
}

static void box(int x, int y, int w, int h, unsigned color) {
    XSetForeground(d, gc, color);
    XFillRectangle(d, panel, gc, x, y, w, h);
}

static XImage *image(Visual *visual, int depth, int size) {
    XImage *im = XCreateImage(d, visual, depth, ZPixmap, 0, NULL, size, size, 32, 0);
    if (!im || !(im->data = calloc(size, im->bytes_per_line))) {
        fputs("Cannot allocate image\n", stderr);
        exit(1);
    }
    return im;
}

static unsigned rgb(unsigned c, unsigned background) {
    unsigned a = c >> 24, b = 255 - a;
    unsigned red = ((c & 255) * a + (background >> 16) * b) / 255;
    unsigned green = (((c >> 8) & 255) * a + ((background >> 8) & 255) * b) / 255;
    unsigned blue = (((c >> 16) & 255) * a + (background & 255) * b) / 255;
    return (red << 16) | (green << 8) | blue;
}

static void controls(void) {
    const unsigned ink = 0x25213b, paper = 0xfff9ec;
    box(0, 0, WIDTH, HEIGHT, paper);
    text(18, 33, "Pointerkin", heading, ink);
    text(18, 57, "Choose a companion with 1 to 5", font, ink);
    XImage *im = image(DefaultVisual(d, screen), DefaultDepth(d, screen), ICON);
    for (int i = 0; i < PET_COUNT; i++) {
        int x = 16 + 72 * i;
        unsigned bg = i == selected ? 0xffdb85 : paper;
        box(x, 73, 69, 93, bg);
        unsigned *p = kin_preview(ICON, i, IDLE, .25f, .3f, 1);
        for (int j = 0; j < ICON * ICON; j++)
            XPutPixel(im, j % ICON, j / ICON, rgb(p[j], bg));
        XPutImage(d, panel, gc, im, 0, 0, x + 6, 77, ICON, ICON);
        XGlyphInfo bounds;
        XftTextExtentsUtf8(d, font, (FcChar8 *)names[i], strlen(names[i]), &bounds);
        text(x + (69 - bounds.xOff) / 2, 155, names[i], font, ink);
    }
    XDestroyImage(im);
    const char *options[] = {"Small", "Medium", "Large"};
    for (int i = 0; i < 3; i++) {
        box(16 + 120 * i, 177, 116, 35, side == sizes[i] ? 0xffdb85 : 0xeee5d7);
        text(49 + 120 * i, 200, options[i], font, ink);
    }
    for (int i = 0; i < 6; i++) {
        box(16 + 60 * i, 222, 56, 33, 0xeee5d7);
        text(21 + 60 * i, 244, verbs[i], font, paused ? 0x655d69 : ink);
    }
    box(16, 274, 217, 44, ink);
    box(243, 274, 130, 44, 0xeee5d7);
    text(67, 301, paused ? "Resume  [Space]" : "Pause  [Space]", font, paper);
    text(281, 301, "Quit  [Q]", font, ink);
}

static void monitors_changed(void) {
    if (monitors)
        XRRFreeMonitors(monitors);
    monitors = XRRGetMonitors(d, root, True, &count);
    if (!monitors)
        count = 0;
}

static int bound(int x, int left, int width) {
    if (x < left || width < side)
        return left;
    return x > left + width - side ? left + width - side : x;
}

static void draw(float dt) {
    Window ignored;
    int x, y, tmp;
    unsigned mask;
    if (!XQueryPointer(d, root, &ignored, &ignored, &x, &y, &tmp, &tmp, &mask))
        return;
    if (mask & Button1Mask)
        pending |= LEFT;
    if (mask & Button2Mask)
        pending |= MIDDLE;
    if (mask & Button3Mask)
        pending |= RIGHT;
    kin_tick(dt, x, y, pending, side);
    pending = 0;
    int left = 0, top = 0, width = DisplayWidth(d, screen), height = DisplayHeight(d, screen);
    for (int i = 0; i < count; i++) {
        XRRMonitorInfo m = monitors[i];
        if (x >= m.x && x < m.x + m.width && y >= m.y && y < m.y + m.height) {
            left = m.x;
            top = m.y;
            width = m.width;
            height = m.height;
            break;
        }
    }
    XMoveWindow(d, pet, bound((int)kin_x() - side / 2, left, width),
                bound((int)kin_y() - side / 2, top, height));
    unsigned *p = kin_render(side);
    char shape[(MAX_SIDE + 7) / 8 * MAX_SIDE] = {0};
    for (int row = 0; row < side; row++) {
        unsigned *out = (unsigned *)(frame->data + row * frame->bytes_per_line);
        char *bits = shape + row * ((side + 7) / 8);
        for (int col = 0; col < side; col++) {
            unsigned rgba = *p++, pixel = 0;
            unsigned alpha = rgba >> 24;
            if (alpha) {
                if (!composited && alpha >= 112)
                    bits[col / 8] |= 1 << (col % 8);
                if (composited && alpha < 255)
                    pixel = rgb(rgba, 0) | (alpha << 24);
                else
                    pixel = (rgba & 0xff00ff00) | ((rgba & 255) << 16) | ((rgba >> 16) & 255);
            }
            if (frame->bits_per_pixel == 32 && frame->byte_order == LSBFirst)
                out[col] = pixel;
            else
                XPutPixel(frame, col, row, pixel);
        }
    }
    if (!composited) {
        Pixmap bits = XCreateBitmapFromData(d, pet, shape, side, side);
        XShapeCombineMask(d, pet, ShapeBounding, 0, 0, bits, ShapeSet);
        XFreePixmap(d, bits);
    }
    XPutImage(d, pet, overlay_gc, frame, 0, 0, 0, 0, side, side);
    XFlush(d);
}

static void companion(void) {
    XVisualInfo argb;
    char name[64];
    snprintf(name, sizeof name, "_NET_WM_CM_S%d", screen);
    composited = XGetSelectionOwner(d, XInternAtom(d, name, False)) != None &&
                 XMatchVisualInfo(d, screen, 32, TrueColor, &argb);
    Visual *v = composited ? argb.visual : DefaultVisual(d, screen);
    int depth = composited ? 32 : DefaultDepth(d, screen);
    XSetWindowAttributes attr = {.override_redirect = True,
                                 .colormap = XCreateColormap(d, root, v, AllocNone)};
    pet = XCreateWindow(d, root, 0, 0, side, side, 0, depth, InputOutput, v,
                        CWOverrideRedirect | CWColormap | CWBackPixel | CWBorderPixel, &attr);
    XStoreName(d, pet, "Pointerkin companion");
    XShapeCombineRectangles(d, pet, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
    overlay_gc = XCreateGC(d, pet, 0, NULL);
    frame = image(v, depth, MAX_SIDE);
    XMapRaised(d, pet);
}

static void listen(int enabled) {
    if (!xi)
        return;
    unsigned char bits[XIMaskLen(XI_RawMotion)] = {0};
    if (enabled) {
        XISetMask(bits, XI_RawMotion);
        XISetMask(bits, XI_RawButtonPress);
    }
    XIEventMask m = {XIAllMasterDevices, sizeof bits, bits};
    XISelectEvents(d, root, &m, 1);
}

static int input(XEvent e, double *next) {
    if (randr_event && e.type == randr_event + RRScreenChangeNotify) {
        XRRUpdateConfiguration(&e);
        monitors_changed();
    }
    if (e.type == GenericEvent && xi && e.xcookie.extension == xi && XGetEventData(d, &e.xcookie)) {
        if (e.xcookie.evtype == XI_RawButtonPress) {
            int b = ((XIRawEvent *)e.xcookie.data)->detail;
            if (b == 1)
                pending |= LEFT;
            if (b == 2)
                pending |= MIDDLE;
            if (b == 3)
                pending |= RIGHT;
            if (b >= 4 && b <= 7)
                pending |= WHEEL;
        }
        if (kin_delay() > 16)
            *next = 0;
        XFreeEventData(d, &e.xcookie);
    }
    if (e.xany.window != panel)
        return 1;
    if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == close_window)
        return 0;
    if (e.type == Expose && e.xexpose.count == 0)
        controls();
    KeySym key = NoSymbol;
    if (e.type == KeyPress)
        key = XLookupKeysym(&e.xkey, 0);
    if (e.type == ButtonRelease && e.xbutton.button == Button1) {
        int x = e.xbutton.x, y = e.xbutton.y;
        if (y >= 177 && y < 212 && x >= 16 && x < 372)
            key = XK_F7 + (x - 16) / 120;
        if (y >= 222 && y < 255 && x >= 16 && x < 372)
            key = XK_F1 + (x - 16) / 60;
        if (y >= 73 && y < 166 && x >= 16 && x < 373)
            key = XK_1 + (x - 16) / 72;
        if (y >= 274 && y < 318 && x >= 16 && x < 233)
            key = XK_space;
        if (y >= 274 && y < 318 && x >= 243 && x < 373)
            key = XK_q;
    }
    if (key == XK_q)
        return 0;
    if (key == XK_space) {
        paused = !paused;
        listen(!paused);
        pending = 0;
        if (paused)
            XUnmapWindow(d, pet);
        else
            XMapRaised(d, pet);
    } else if (key >= XK_F7 && key <= XK_F9) {
        side = sizes[key - XK_F7];
        XResizeWindow(d, pet, side, side);
        if (!composited)
            XShapeCombineMask(d, pet, ShapeBounding, 0, 0, None, ShapeSet);
    } else if (!paused && key >= XK_F1 && key <= XK_F6) {
        pending = 0;
        kin_play(actions[key - XK_F1]);
    } else if (key >= XK_1 && key < XK_1 + PET_COUNT) {
        selected = (int)(key - XK_1);
        kin_pet(selected);
    } else
        return 1;
    controls();
    *next = 0;
    return 1;
}

int main(void) {
    if (getenv("WAYLAND_DISPLAY") && !getenv("DISPLAY")) {
        fputs("Pointerkin needs an X11 session for desktop tracking.\n", stderr);
        return 1;
    }
    if (!(d = XOpenDisplay(NULL))) {
        fputs("Cannot open the X11 display.\n", stderr);
        return 1;
    }
    screen = DefaultScreen(d);
    root = RootWindow(d, screen);
    int a, b;
    if (!XShapeQueryVersion(d, &a, &b) || a < 1 || (a == 1 && b < 1) ||
        DefaultDepth(d, screen) < 24) {
        fputs("Pointerkin needs X Shape 1.1 and a true-color display.\n", stderr);
        return 1;
    }
    if (XRRQueryExtension(d, &randr_event, &b) && XRRQueryVersion(d, &a, &b) && (a > 1 || b >= 5)) {
        XRRSelectInput(d, root, RRScreenChangeNotifyMask);
        monitors_changed();
    } else
        randr_event = 0;
    if (XQueryExtension(d, "XInputExtension", &xi, &a, &b)) {
        a = 2;
        b = 0;
        if (XIQueryVersion(d, &a, &b) != Success)
            xi = 0;
    }
    font = XftFontOpenName(d, screen, "sans:pixelsize=13");
    heading = XftFontOpenName(d, screen, "sans:bold:pixelsize=23");
    if (!font || !heading) {
        fputs("Install a sans-serif font to run Pointerkin.\n", stderr);
        return 1;
    }
    panel = XCreateSimpleWindow(d, root, 50, 50, WIDTH, HEIGHT, 0, 0, 0xfff9ec);
    gc = XCreateGC(d, panel, 0, NULL);
    labels = XftDrawCreate(d, panel, DefaultVisual(d, screen), DefaultColormap(d, screen));
    XStoreName(d, panel, "Pointerkin");
    XClassHint hint = {"pointerkin", "Pointerkin"};
    XSetClassHint(d, panel, &hint);
    XSizeHints bounds = {.flags = PMinSize | PMaxSize,
                         .min_width = WIDTH,
                         .max_width = WIDTH,
                         .min_height = HEIGHT,
                         .max_height = HEIGHT};
    XSetWMNormalHints(d, panel, &bounds);
    close_window = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, panel, &close_window, 1);
    XSelectInput(d, panel, ExposureMask | ButtonReleaseMask | KeyPressMask);
    XMapWindow(d, panel);
    companion();
    listen(1);
    double previous = now(), next = 0;
    struct pollfd fd = {ConnectionNumber(d), POLLIN, 0};
    for (;;) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (!input(e, &next))
                goto done;
        }
        double t = now();
        if (!paused && t >= next) {
            draw((float)(t - previous));
            previous = t;
            // Advance from the deadline so scheduler jitter does not accumulate.
            int delay = kin_delay();
            double period = delay == 16 ? 1.0 / 60 : delay * .001;
            if (t - next > period * .5)
                next = t;
            next += period;
        }
        if (XPending(d))
            continue;
        double wait = next - now();
        struct timespec timeout = {.tv_nsec = wait > 0 ? (long)(wait * 1e9) : 0};
        if (ppoll(&fd, 1, paused ? NULL : &timeout, NULL) < 0 && errno != EINTR) {
            perror("ppoll");
            return 1;
        }
    }
done:
    if (monitors)
        XRRFreeMonitors(monitors);
    XDestroyImage(frame);
    XFreeGC(d, gc);
    XFreeGC(d, overlay_gc);
    XftDrawDestroy(labels);
    XftFontClose(d, font);
    XftFontClose(d, heading);
    XCloseDisplay(d);
    return 0;
}
