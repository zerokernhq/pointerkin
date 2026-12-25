#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include "kin.h"

enum {
    TRAY = WM_APP + 1,
    PET = 100,
    PAUSE = 205,
    QUIT,
    SOUND,
    SHOW_POINTER,
    PLAY = 300,
    SCALE = 400,
    MAX_SIDE = 256
};
static const WCHAR *names[PET_COUNT] = {L"Maple (orange tabby)", L"Ink (black)",
                                        L"Pearl (white)",        L"Mist (blue grey)",
                                        L"Chai (seal point)",    L"Fern (red fox)"};

static const struct {
    const WCHAR *label;
    int action;
} tricks[] = {{L"Call", MEOW}, {L"Spin", SPIN},   {L"Load", LOADING},
              {L"Roll", ROLL}, {L"Hearts", PURR}, {L"Stretch", STRETCH}};

static const int sizes[] = {48, 72, 108};
static int scale = 1;
static NOTIFYICONDATAW tray;
static UINT restart;
static BOOL paused, modern_tray, sound, volume_held;
static BOOL pointer_hidden, show_pointer;
static HMODULE magnification;
static BOOL(WINAPI *set_cursor_visible)(BOOL);
static BOOL(WINAPI *end_magnification)(void);
static unsigned char *playing;
static int pet = MIDNIGHT, pending;
static HDC canvas;
static DWORD *bits;
static LARGE_INTEGER frequency, previous;
static HANDLE timer;
static int delay;
static HMONITOR active_monitor;
static LONGLONG frame_ticks, deadline;

// ShowCursor only affects our input queue. Use the system visibility API
// without replacing cursor files or changing the user's pointer scheme.
static void init_pointer(void) {
    // Wine exports these functions as stubs that abort when called.
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version"))
        return;
    magnification = LoadLibraryExW(L"Magnification.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!magnification)
        return;
    BOOL(WINAPI * init)(void) = (void *)GetProcAddress(magnification, "MagInitialize");
    end_magnification = (void *)GetProcAddress(magnification, "MagUninitialize");
    set_cursor_visible = (void *)GetProcAddress(magnification, "MagShowSystemCursor");
    if (!init || !end_magnification || !set_cursor_visible || !init())
        set_cursor_visible = NULL;
}

static void hide_pointer(BOOL hide) {
    if (!set_cursor_visible || hide == pointer_hidden)
        return;
    if (set_cursor_visible(!hide))
        pointer_hidden = hide;
    else if (hide)
        show_pointer = TRUE;
}

static HBITMAP bitmap(int side, DWORD **data) {
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = side;
    info.bmiHeader.biHeight = -side;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *pixels = NULL;
    HBITMAP image = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    *data = pixels;
    return image;
}

// UpdateLayeredWindow expects premultiplied BGRA, the core draws straight RGBA.
static void convert(DWORD *out, int stride, const unsigned *rgba, int side) {
    for (int y = 0; y < side; y++, out += stride) {
        for (int x = 0; x < side; x++) {
            unsigned c = *rgba++, a = c >> 24;
            unsigned r = (c & 255) * a / 255;
            unsigned g = ((c >> 8) & 255) * a / 255;
            unsigned b = ((c >> 16) & 255) * a / 255;
            out[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

static BOOL add_icon(void) {
    if (!Shell_NotifyIconW(NIM_ADD, &tray))
        return FALSE;
    tray.uVersion = NOTIFYICON_VERSION_4;
    modern_tray = Shell_NotifyIconW(NIM_SETVERSION, &tray);
    return TRUE;
}

static void track_mouse(HWND window) {
    RAWINPUTDEVICE mouse = {1, 2, window ? RIDEV_INPUTSINK : RIDEV_REMOVE, window};
    // Position and held buttons still work through polling if raw input isn't available.
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
}

static void stop_sound(void) {
    if (playing) {
        PlaySoundW(NULL, NULL, 0);
        free(playing);
        playing = NULL;
    }
}

static void play_sound(void) {
    const unsigned char *wav = kin_sound();
    if (!wav)
        return;
    stop_sound();
    DWORD bytes;
    memcpy(&bytes, wav + 40, sizeof(bytes));
    size_t length = (size_t)bytes + 44;
    // PlaySound retains the buffer after returning. The next cue reuses the engine buffer.
    playing = malloc(length);
    if (!playing)
        return;
    memcpy(playing, wav, length);
    if (!PlaySoundA((LPCSTR)playing, NULL, SND_ASYNC | SND_MEMORY | SND_NODEFAULT)) {
        stop_sound();
        sound = FALSE;
    }
}

static void stop(HWND window) {
    hide_pointer(FALSE);
    stop_sound();
    paused = TRUE;
    track_mouse(NULL);
    pending = 0;
    CancelWaitableTimer(timer);
    ShowWindow(window, SW_HIDE);
}

// Read only the three volume controls. Let Windows handle the key normally.
static BOOL volume_pressed(void) {
    return GetAsyncKeyState(VK_VOLUME_UP) < 0 || GetAsyncKeyState(VK_VOLUME_DOWN) < 0 ||
           GetAsyncKeyState(VK_VOLUME_MUTE) < 0;
}

static int buttons(void) {
    int mask = pending;
    pending = 0;
    if (GetAsyncKeyState(VK_LBUTTON) < 0)
        mask |= LEFT;
    if (GetAsyncKeyState(VK_RBUTTON) < 0)
        mask |= RIGHT;
    if (GetAsyncKeyState(VK_MBUTTON) < 0)
        mask |= MIDDLE;
    return mask;
}

static LONG clamp(LONG x, LONG low, LONG high) { return x < low ? low : (x > high ? high : x); }

static int pet_size(HWND window) {
    return clamp(MulDiv(sizes[scale], GetDpiForWindow(window), 96), 48, MAX_SIDE);
}

static BOOL render(HWND window, POINT mouse, float dt) {
    HMONITOR monitor = MonitorFromPoint(mouse, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info = {.cbSize = sizeof(info)};
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info))
        return FALSE;
    if (monitor != active_monitor) {
        active_monitor = monitor;
        DEVMODEW mode = {.dmSize = sizeof(mode)};
        DWORD hz = EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)
                       ? mode.dmDisplayFrequency
                       : 0;
        if (hz < 40 || hz > 600)
            hz = 60;
        // Use an integral number of refresh periods, capped at 90 draws per second.
        frame_ticks = frequency.QuadPart * ((hz + 89) / 90) / hz;
    }
    int side = pet_size(window);
    BOOL volume = volume_pressed();
    if (volume && !volume_held)
        kin_play(MEOW);
    volume_held = volume;
    kin_tick(dt, mouse.x, mouse.y, buttons(), side);
    if (sound)
        play_sound();
    convert(bits, MAX_SIDE, kin_render(side), side);
    RECT r = set_cursor_visible && !show_pointer ? info.rcMonitor : info.rcWork;
    POINT pos = {clamp((LONG)kin_x() - side / 2, r.left, r.right - side),
                 clamp((LONG)kin_y() - side / 2, r.top, r.bottom - side)};
    POINT origin = {0};
    SIZE size = {side, side};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(window, NULL, &pos, &size, canvas, &origin, 0, &blend, ULW_ALPHA))
        return FALSE;
    if (!IsWindowVisible(window))
        ShowWindow(window, SW_SHOWNOACTIVATE);
    return TRUE;
}

static void tick(HWND window) {
    if (paused)
        return;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    float dt = (float)(now.QuadPart - previous.QuadPart) / frequency.QuadPart;
    previous = now;

    POINT mouse;
    if (GetCursorPos(&mouse) && render(window, mouse, dt)) {
        hide_pointer(!show_pointer);
        delay = kin_delay();
    } else {
        hide_pointer(FALSE);
        ShowWindow(window, SW_HIDE);
        delay = 250;
    }
    LONGLONG period = delay == 16 ? frame_ticks : frequency.QuadPart * delay / 1000;
    if (deadline > now.QuadPart || now.QuadPart - deadline > period / 2)
        deadline = now.QuadPart;
    deadline += period;
    QueryPerformanceCounter(&now);
    LARGE_INTEGER due = {.QuadPart = (now.QuadPart - deadline) * 10000000 / frequency.QuadPart};
    if (due.QuadPart > -10000)
        due.QuadPart = -10000;
    if (!SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
        PostQuitMessage(1);
}

static void start(HWND window) {
    paused = FALSE;
    volume_held = volume_pressed();
    track_mouse(window);
    QueryPerformanceCounter(&previous);
    tick(window);
}

static void show_menu(HWND window) {
    POINT point;
    if (!GetCursorPos(&point))
        return;
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;
    for (int i = 0; i < PET_COUNT; ++i)
        AppendMenuW(menu, MF_STRING, PET + i, names[i]);
    CheckMenuRadioItem(menu, PET, PET + PET_COUNT - 1, PET + pet, MF_BYCOMMAND);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    HMENU play = CreatePopupMenu();
    if (play) {
        for (int i = 0; i < (int)ARRAYSIZE(tricks); i++)
            AppendMenuW(play, MF_STRING, PLAY + i, tricks[i].label);
        if (!AppendMenuW(menu, MF_POPUP | (paused ? MF_GRAYED : 0), (UINT_PTR)play, L"Play"))
            DestroyMenu(play);
    }
    HMENU size = CreatePopupMenu();
    if (size) {
        AppendMenuW(size, MF_STRING, SCALE, L"Small");
        AppendMenuW(size, MF_STRING, SCALE + 1, L"Medium");
        AppendMenuW(size, MF_STRING, SCALE + 2, L"Large");
        CheckMenuRadioItem(size, SCALE, SCALE + 2, SCALE + scale, MF_BYCOMMAND);
        if (!AppendMenuW(menu, MF_POPUP, (UINT_PTR)size, L"Size"))
            DestroyMenu(size);
    }
    AppendMenuW(menu, MF_STRING | (sound ? MF_CHECKED : 0), SOUND, L"Sound");
    AppendMenuW(menu,
                MF_STRING | (show_pointer || !set_cursor_visible ? MF_CHECKED : 0) |
                    (set_cursor_visible ? 0 : MF_GRAYED),
                SHOW_POINTER, L"Show pointer");
    AppendMenuW(menu, MF_STRING, PAUSE, paused ? L"Resume" : L"Pause");
    AppendMenuW(menu, MF_STRING, QUIT, L"Quit Pointerkin");
    // The overlay stops following the mouse during the blocking menu loop.
    hide_pointer(FALSE);
    SetForegroundWindow(window);
    int selected =
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, point.x, point.y, 0, window, NULL);
    DestroyMenu(menu);
    PostMessageW(window, WM_NULL, 0, 0);
    pending = 0;
    QueryPerformanceCounter(&previous);
    if (selected)
        SendMessageW(window, WM_COMMAND, selected, 0);
}

static LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    if (restart && message == restart) {
        if (!add_icon())
            PostQuitMessage(1);
        return 0;
    }
    switch (message) {
    case WM_ENDSESSION:
        if (wp)
            hide_pointer(FALSE);
        break;
    case WM_DISPLAYCHANGE:
        active_monitor = NULL;
        break;
    case WM_INPUT: {
        if (paused)
            break;
        RAWINPUT input;
        UINT size = sizeof(input);
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) !=
                (UINT)-1 &&
            input.header.dwType == RIM_TYPEMOUSE) {
            USHORT flags = input.data.mouse.usButtonFlags;
            if (flags & RI_MOUSE_LEFT_BUTTON_DOWN)
                pending |= LEFT;
            if (flags & RI_MOUSE_RIGHT_BUTTON_DOWN)
                pending |= RIGHT;
            if (flags & RI_MOUSE_MIDDLE_BUTTON_DOWN)
                pending |= MIDDLE;
            if (flags & (RI_MOUSE_WHEEL | RI_MOUSE_HWHEEL)) {
                SHORT delta = (SHORT)input.data.mouse.usButtonData;
                int reverse = flags & RI_MOUSE_WHEEL ? delta > 0 : delta < 0;
                pending = (pending & ~REVERSE) | WHEEL | (reverse ? REVERSE : 0);
            }
            if (delay > 16 && delay <= 100) {
                delay = 16;
                LARGE_INTEGER due = {.QuadPart = -1};
                if (!SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
                    PostQuitMessage(1);
            }
        }
        break;
    }
    case TRAY:
        if (modern_tray ? (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT ||
                           LOWORD(lp) == WM_CONTEXTMENU)
                        : (lp == WM_LBUTTONUP || lp == WM_RBUTTONUP))
            show_menu(w);
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == QUIT)
            PostQuitMessage(0);
        if (id >= SCALE && id < SCALE + (int)ARRAYSIZE(sizes))
            scale = id - SCALE;
        if (!paused && id >= PLAY && id < PLAY + (int)ARRAYSIZE(tricks)) {
            // TrackPopupMenu stops our ticks. Consume menu travel before playing the trick.
            POINT point;
            if (GetCursorPos(&point))
                kin_tick(0, point.x, point.y, 0, pet_size(w));
            kin_play(tricks[id - PLAY].action);
        }
        if (id == SOUND) {
            sound = !sound;
            if (!sound)
                stop_sound();
        }
        if (id == SHOW_POINTER && set_cursor_visible) {
            show_pointer = !show_pointer;
            hide_pointer(!paused && !show_pointer && IsWindowVisible(w));
        }
        if (id == PAUSE) {
            if (paused)
                start(w);
            else
                stop(w);
        }
        if (id >= PET && id < PET + PET_COUNT) {
            stop_sound();
            pet = id - PET;
            kin_pet(pet);
        }
        return 0;
    }
    case WM_DESTROY:
        hide_pointer(FALSE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, message, wp, lp);
}

static int run(HWND window) {
    start(window);
    for (;;) {
        DWORD event =
            MsgWaitForMultipleObjectsEx(1, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (event == WAIT_FAILED)
            return 1;
        if (event == WAIT_OBJECT_0)
            tick(window);
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                return (int)msg.wParam;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE old, LPSTR args, int show) {
    (void)old;
    (void)args;
    (void)show;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE single = CreateMutexW(NULL, FALSE, L"Local\\Pointerkin");
    if (!single)
        return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(single);
        return 0;
    }
    int status = 1;
    WNDCLASSW klass = {.hInstance = instance,
                       .lpfnWndProc = procedure,
                       .lpszClassName = L"Pointerkin",
                       .hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1))};
    DWORD style =
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED;
    HWND window = NULL;
    if (RegisterClassW(&klass))
        window = CreateWindowExW(style, klass.lpszClassName, L"Pointerkin", WS_POPUP, 0, 0, 1, 1,
                                 NULL, NULL, instance, NULL);
    restart = RegisterWindowMessageW(L"TaskbarCreated");
    canvas = CreateCompatibleDC(NULL);
    HBITMAP image = bitmap(MAX_SIDE, &bits);
    // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is absent from older MinGW headers.
    timer = CreateWaitableTimerExW(NULL, NULL, 0x2, TIMER_ALL_ACCESS);
    if (!timer)
        timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    tray = (NOTIFYICONDATAW){.cbSize = sizeof(tray),
                             .hWnd = window,
                             .uID = 1,
                             .uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP,
                             .uCallbackMessage = TRAY,
                             .hIcon = LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                 GetSystemMetrics(SM_CXSMICON),
                                                 GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR),
                             .szTip = L"Pointerkin"};
    if (window && canvas && image && timer && tray.hIcon && QueryPerformanceFrequency(&frequency) &&
        SelectObject(canvas, image) && add_icon()) {
        init_pointer();
        status = run(window);
        stop(window);
        Shell_NotifyIconW(NIM_DELETE, &tray);
    }
    if (tray.hIcon)
        DestroyIcon(tray.hIcon);
    if (window && IsWindow(window))
        DestroyWindow(window);
    if (set_cursor_visible) {
        hide_pointer(FALSE);
        end_magnification();
    }
    if (magnification)
        FreeLibrary(magnification);
    if (timer)
        CloseHandle(timer);
    if (canvas)
        DeleteDC(canvas);
    if (image)
        DeleteObject(image);
    CloseHandle(single);
    if (status)
        MessageBoxW(NULL, L"Could not start the desktop overlay or tray icon.", L"Pointerkin",
                    MB_OK | MB_ICONERROR);
    return status;
}
