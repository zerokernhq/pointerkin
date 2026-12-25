#define _GNU_SOURCE
#include "kin.h"
#include <X11/XF86keysym.h>
#include <X11/Xatom.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <endian.h>
#include <errno.h>
#include <fontconfig/fontconfig.h>
#include <pthread.h>
#include <stdint.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MAX_SIDE = 108, WIDTH = 390, HEIGHT = 382, PET_STEP = 360 / PET_COUNT, ICON = PET_STEP - 6 };
static const char *names[PET_COUNT] = {"Maple", "Ink", "Pearl", "Mist", "Chai", "Fern"};
static const char *coats[PET_COUNT] = {"orange tabby", "black",      "white",
                                       "blue grey",    "seal point", "red fox"};
static const int sizes[] = {48, 72, 108};
static const int actions[] = {MEOW, SPIN, LOADING, ROLL, PURR, STRETCH};
static const char *verbs[] = {"Call", "Spin", "Load", "Roll", "Hearts", "Stretch"};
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
static int can_hide, pointer_hidden, show_pointer;

static void hide_pointer(int hide) {
    if (!can_hide || hide == pointer_hidden)
        return;
    if (hide)
        XFixesHideCursor(d, root);
    else
        XFixesShowCursor(d, root);
    pointer_hidden = hide;
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

// Use the PulseAudio simple ABI only when requested, including PipeWire's Pulse server.
// Audio can block on a device. Keep a single waiting cue and interrupt superseded clips.
typedef struct {
    int format;
    uint32_t rate;
    uint8_t channels;
} SampleSpec;
typedef struct {
    uint32_t max, target, prebuffer, minimum, fragment;
} BufferAttr;
static struct {
    void *(*open)(const char *, const char *, int, const char *, const char *, const SampleSpec *,
                  const void *, const BufferAttr *, int *);
    int (*write)(void *, const void *, size_t, int *);
    int (*drain)(void *, int *);
    void (*close)(void *);
} pulse;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static unsigned char *queued;
static uint32_t length;
static unsigned generation;
static int sound, audio_started;

static void *playback(void *unused) {
    (void)unused;
    enum { PA_SAMPLE_S16LE = 3, PA_STREAM_PLAYBACK = 1 };
    const SampleSpec format = {PA_SAMPLE_S16LE, 22050, 1};
    const BufferAttr buffer = {UINT32_MAX, 2048, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    for (;;) {
        pthread_mutex_lock(&lock);
        while (!queued)
            pthread_cond_wait(&ready, &lock);
        unsigned char *clip = queued;
        uint32_t remaining = length;
        unsigned ticket = generation;
        queued = NULL;
        pthread_mutex_unlock(&lock);

        void *stream = pulse.open(NULL, "Pointerkin", PA_STREAM_PLAYBACK, NULL, "Pet", &format,
                                  NULL, &buffer, NULL);
        if (stream) {
            unsigned char *at = clip;
            while (remaining) {
                pthread_mutex_lock(&lock);
                int cancelled = ticket != generation;
                pthread_mutex_unlock(&lock);
                size_t n = remaining > 1024 ? 1024 : remaining;
                if (cancelled || pulse.write(stream, at, n, NULL) < 0)
                    break;
                remaining -= n;
                at += n;
            }
            if (!remaining)
                pulse.drain(stream, NULL);
            pulse.close(stream);
        } else {
            fputs("Pointerkin could not open the PulseAudio playback device.\n", stderr);
        }
        free(clip);
    }
    return NULL;
}

static int start_sound(void) {
    if (audio_started)
        return 1;
    void *lib = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib)
        return 0;
    pulse.open = dlsym(lib, "pa_simple_new");
    pulse.write = dlsym(lib, "pa_simple_write");
    pulse.drain = dlsym(lib, "pa_simple_drain");
    pulse.close = dlsym(lib, "pa_simple_free");
    pthread_t worker;
    if (!pulse.open || !pulse.write || !pulse.drain || !pulse.close ||
        pthread_create(&worker, NULL, playback, NULL)) {
        dlclose(lib);
        return 0;
    }
    pthread_detach(worker);
    audio_started = 1;
    return 1;
}

static void cue(const unsigned char *wav) {
    uint32_t bytes = 0;
    unsigned char *clip = NULL;
    if (wav) {
        memcpy(&bytes, wav + 40, sizeof(bytes));
        bytes = le32toh(bytes);
        clip = malloc(bytes);
        if (!clip)
            return;
        memcpy(clip, wav + 44, bytes);
    }
    pthread_mutex_lock(&lock);
    ++generation;
    free(queued);
    queued = clip;
    length = bytes;
    if (queued)
        pthread_cond_signal(&ready);
    pthread_mutex_unlock(&lock);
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

static void centered(int x, int width, int y, const char *s, unsigned color) {
    XGlyphInfo bounds;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)s, strlen(s), &bounds);
    text(x + (width - bounds.xOff) / 2, y, s, font, color);
}

static void name_icon(void) {
    char title[64];
    snprintf(title, sizeof title, "Pointerkin - %s (%s)", names[selected], coats[selected]);
    XSetIconName(d, panel, title);
}

static void panel_icon(void) {
    static const uint32_t pixels[] = {
#include "icon.inc"
    };
    // Xlib expects a native long per 32-bit property value even on LP64.
    enum { length = sizeof pixels / sizeof pixels[0] };
    unsigned long values[length];
    for (int i = 0; i < length; i++)
        values[i] = pixels[i];
    XChangeProperty(d, panel, XInternAtom(d, "_NET_WM_ICON", False), XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)values, length);
}

static void controls(void) {
    const unsigned ink = 0x25213b, paper = 0xfff9ec;
    box(0, 0, WIDTH, HEIGHT, paper);
    text(18, 33, "Pointerkin", heading, ink);
    text(18, 57, "Choose a pet with keys 1 to 6", font, ink);
    box(245, 16, 127, 35, sound ? 0xffdb85 : 0xeee5d7);
    centered(245, 127, 39, sound ? "Sound on  [M]" : "Sound off  [M]", ink);
    XImage *im = image(DefaultVisual(d, screen), DefaultDepth(d, screen), ICON);
    for (int i = 0; i < PET_COUNT; i++) {
        int x = 16 + PET_STEP * i, width = PET_STEP - 4;
        unsigned bg = i == selected ? 0xffdb85 : 0xeee5d7;
        box(x, 73, width, 93, bg);
        if (i == selected)
            box(x, 163, width, 3, ink);
        unsigned *p = kin_preview(ICON, i, IDLE, .25f, .3f, 1);
        for (int j = 0; j < ICON * ICON; j++)
            XPutPixel(im, j % ICON, j / ICON, rgb(p[j], bg));
        XPutImage(d, panel, gc, im, 0, 0, x + (width - ICON) / 2, 80, ICON, ICON);
        centered(x, width, 154, names[i], ink);
    }
    XDestroyImage(im);
    const char *options[] = {"Small", "Medium", "Large"};
    for (int i = 0; i < 3; i++) {
        box(16 + 120 * i, 177, 116, 35, side == sizes[i] ? 0xffdb85 : 0xeee5d7);
        centered(16 + 120 * i, 116, 200, options[i], ink);
    }
    for (int i = 0; i < 6; i++) {
        box(16 + 60 * i, 222, 56, 33, 0xeee5d7);
        centered(16 + 60 * i, 56, 244, verbs[i], paused ? 0x655d69 : ink);
    }
    box(16, 274, 217, 44, ink);
    box(243, 274, 130, 44, 0xeee5d7);
    centered(16, 217, 301, paused ? "Resume  [Space]" : "Pause  [Space]", paper);
    centered(243, 130, 301, "Quit  [Q]", ink);
    box(16, 328, 357, 35, show_pointer ? 0xffdb85 : 0xeee5d7);
    centered(16, 357, 351,
             !can_hide      ? "System pointer always visible"
             : show_pointer ? "Hide pointer  [P]"
                            : "Show pointer  [P]",
             ink);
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
    if (!XQueryPointer(d, root, &ignored, &ignored, &x, &y, &tmp, &tmp, &mask)) {
        hide_pointer(0);
        XFlush(d);
        return;
    }
    if (mask & Button1Mask)
        pending |= LEFT;
    if (mask & Button2Mask)
        pending |= MIDDLE;
    if (mask & Button3Mask)
        pending |= RIGHT;
    kin_tick(dt, x, y, pending, side);
    if (sound) {
        const unsigned char *wav = kin_sound();
        if (wav)
            cue(wav);
    }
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
    // Override-redirect windows have no window manager to keep them above newly opened apps.
    XWindowChanges position = {.x = bound((int)kin_x() - side / 2, left, width),
                               .y = bound((int)kin_y() - side / 2, top, height),
                               .stack_mode = Above};
    XConfigureWindow(d, pet, CWX | CWY | CWStackMode, &position);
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
    hide_pointer(!show_pointer);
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
                pending = (pending & ~REVERSE) | WHEEL | (b == 4 || b == 6 ? REVERSE : 0);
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
        if (y >= 73 && y < 166 && x >= 16 && x < 372 && (x - 16) % PET_STEP < PET_STEP - 4)
            key = XK_1 + (x - 16) / PET_STEP;
        if (y >= 16 && y < 51 && x >= 245 && x < 372)
            key = XK_m;
        if (y >= 274 && y < 318 && x >= 16 && x < 233)
            key = XK_space;
        if (y >= 274 && y < 318 && x >= 243 && x < 373)
            key = XK_q;
        if (y >= 328 && y < 363 && x >= 16 && x < 373)
            key = XK_p;
    }
    // Only react to media keys delivered to our focused window. Desktop shortcuts keep priority.
    if (key == XF86XK_AudioRaiseVolume || key == XF86XK_AudioLowerVolume ||
        key == XF86XK_AudioMute) {
        if (!paused && kin_action() != MEOW) {
            kin_play(MEOW);
            *next = 0;
        }
        return 1;
    }
    if (key == XK_q)
        return 0;
    if (key == XK_p && can_hide) {
        show_pointer = !show_pointer;
    } else if (key == XK_m) {
        sound = !sound && start_sound();
        if (!sound) {
            cue(NULL);
            if (!audio_started)
                fputs("Pointerkin requires libpulse-simple.so.0 to play sound.\n", stderr);
        }
    } else if (key == XK_space) {
        paused = !paused;
        listen(!paused);
        pending = 0;
        if (paused) {
            hide_pointer(0);
            cue(NULL);
            XUnmapWindow(d, pet);
        } else
            XMapRaised(d, pet);
    } else if (key >= XK_F7 && key <= XK_F9) {
        side = sizes[key - XK_F7];
        XResizeWindow(d, pet, side, side);
        if (!composited)
            XShapeCombineMask(d, pet, ShapeBounding, 0, 0, None, ShapeSet);
    } else if (!paused && key >= XK_F1 && key <= XK_F6) {
        pending = 0;
        // Consume travel to the button before it can cancel Call or Load.
        if (e.type == ButtonRelease)
            kin_tick(0, e.xbutton.x_root, e.xbutton.y_root, 0, side);
        kin_play(actions[key - XK_F1]);
    } else if (key >= XK_1 && key < XK_1 + PET_COUNT) {
        cue(NULL);
        selected = (int)(key - XK_1);
        kin_pet(selected);
        name_icon();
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
    if (XQueryExtension(d, RANDR_NAME, &a, &randr_event, &b) && XRRQueryVersion(d, &a, &b) &&
        (a > 1 || (a == 1 && b >= 5)))
        XRRSelectInput(d, root, RRScreenChangeNotifyMask);
    else
        randr_event = 0;
    can_hide = XFixesQueryExtension(d, &a, &b) && XFixesQueryVersion(d, &a, &b) && a >= 4;
    if (XQueryExtension(d, "XInputExtension", &xi, &a, &b)) {
        // XI 2.1 delivers wheel events during another application's drag.
        a = 2;
        b = 1;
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
    panel_icon();
    name_icon();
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
    double previous = now(), next = 0, next_layout = 0;
    struct pollfd fd = {ConnectionNumber(d), POLLIN, 0};
    int result = 0;
    for (;;) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (!input(e, &next))
                goto done;
        }
        double t = now();
        if (!paused && t >= next) {
            // A logical monitor split can change without a RandR screen size event.
            if (randr_event && t >= next_layout) {
                monitors_changed();
                next_layout = t + 2;
            }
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
            result = 1;
            break;
        }
    }
done:
    hide_pointer(0);
    cue(NULL);
    if (monitors)
        XRRFreeMonitors(monitors);
    XDestroyImage(frame);
    XFreeGC(d, gc);
    XFreeGC(d, overlay_gc);
    XftDrawDestroy(labels);
    XftFontClose(d, font);
    XftFontClose(d, heading);
    XCloseDisplay(d);
    FcFini();
    return result;
}
