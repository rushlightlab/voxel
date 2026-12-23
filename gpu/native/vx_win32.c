// Voxel Win32 window and event pump (gpu/native/vx_win32.c).
// Owns the HWND, Per-Monitor-V2 DPI awareness, and a small thread-local event ring that
// the WndProc fills while vx_app_poll drains it. No GDI painting: D3D12 owns the client area.
#include "vx_internal.h"

static INIT_ONCE g_win_once = INIT_ONCE_STATIC_INIT;
static bool g_class_ready = false;

typedef BOOL(WINAPI *PFN_AdjustWindowRectExForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);
typedef BOOL(WINAPI *PFN_SetProcessDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static PFN_AdjustWindowRectExForDpi g_adjust_for_dpi = NULL;

static LRESULT CALLBACK vx_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static BOOL CALLBACK vx_win_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;

    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        g_adjust_for_dpi = (PFN_AdjustWindowRectExForDpi)(void *)GetProcAddress(user32, "AdjustWindowRectExForDpi");
        PFN_SetProcessDpiAwarenessContext set_dpi =
            (PFN_SetProcessDpiAwarenessContext)(void *)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (set_dpi) {
            (void)set_dpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        } else {
            (void)SetProcessDPIAware();
        }
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = vx_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = NULL; // avoid a white GDI flash before the first D3D12 frame
    wc.lpszClassName = L"VoxelWindowClass";
    ATOM a = RegisterClassExW(&wc);
    g_class_ready = (a != 0) || (GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
    return TRUE;
}

static void ensure_win_init(void) {
    InitOnceExecuteOnce(&g_win_once, vx_win_init_cb, NULL, NULL);
}

static void adjust_window_rect(RECT *rc, DWORD style, DWORD ex_style, UINT dpi) {
    if (g_adjust_for_dpi) {
        (void)g_adjust_for_dpi(rc, style, FALSE, ex_style, dpi);
    } else {
        (void)AdjustWindowRectEx(rc, style, FALSE, ex_style);
    }
}

static bool utf8_to_wide(const char *utf8, wchar_t *out, int cap) {
    if (!out || cap <= 0) return false;
    out[0] = L'\0';
    if (!utf8 || utf8[0] == '\0') return false;
    int n = MultiByteToWideChar(CP_UTF8, 0u, utf8, -1, out, cap);
    if (n <= 0) {
        out[0] = L'\0';
        return false;
    }
    out[cap - 1] = L'\0';
    return true;
}

void vx_win32_push_event(VxApp *a, const VxEvent *ev) {
    if (!a || !ev) return;
    if (a->events.count >= VX_MAX_PENDING_EVENTS) {
        // Drop the oldest event rather than blocking the window procedure.
        a->events.head = (a->events.head + 1u) % VX_MAX_PENDING_EVENTS;
        a->events.count--;
    }
    uint32_t idx = (a->events.head + a->events.count) % VX_MAX_PENDING_EVENTS;
    a->events.items[idx] = *ev;
    a->events.count++;
}

static void push_event(VxApp *a, uint32_t kind, uint32_t flags, int32_t av, int32_t bv,
                       int32_t x, int32_t y, uint32_t w, uint32_t h) {
    VxEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = kind;
    ev.flags = flags;
    ev.a = av;
    ev.b = bv;
    ev.x = x;
    ev.y = y;
    ev.w = w;
    ev.h = h;
    vx_win32_push_event(a, &ev);
}

static int32_t mouse_x(LPARAM lp) { return (int32_t)(int16_t)LOWORD(lp); }
static int32_t mouse_y(LPARAM lp) { return (int32_t)(int16_t)HIWORD(lp); }

static LRESULT CALLBACK vx_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    VxApp *a = (VxApp *)(void *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)(void *)lp;
        a = cs ? (VxApp *)cs->lpCreateParams : NULL;
        if (a) {
            a->hwnd = hwnd;
            (void)SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)a);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!a) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_CLOSE:
        // Defer destruction to vx_app_destroy so Blood can drain events and exit cleanly.
        a->quit_requested = true;
        push_event(a, VX_EV_CLOSE, 0u, 0, 0, 0, 0, 0u, 0u);
        return 0;

    case WM_DESTROY:
        a->window_destroyed = true;
        return 0;

    case WM_NCDESTROY:
        if (a->hwnd == hwnd) a->hwnd = NULL;
        (void)SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wp, lp);

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        (void)BeginPaint(hwnd, &ps);
        (void)EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE: {
        uint32_t w = (uint32_t)LOWORD(lp);
        uint32_t h = (uint32_t)HIWORD(lp);
        if (wp == SIZE_MINIMIZED || w == 0u || h == 0u) return 0;
        a->client_w = w;
        a->client_h = h;
        push_event(a, VX_EV_RESIZE, 0u, 0, 0, 0, 0, w, h);
        return 0;
    }

    case WM_DPICHANGED: {
        const RECT *suggested = (const RECT *)(void *)lp;
        if (suggested) {
            (void)SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                               suggested->right - suggested->left, suggested->bottom - suggested->top,
                               SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }

    case WM_SETFOCUS:
        push_event(a, VX_EV_FOCUS, 0u, 1, 0, 0, 0, 0u, 0u);
        return 0;

    case WM_KILLFOCUS:
        push_event(a, VX_EV_FOCUS, 0u, 0, 0, 0, 0, 0u, 0u);
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        uint32_t repeat = ((lp & (1LL << 30)) != 0) ? VX_KEY_REPEAT : 0u;
        push_event(a, VX_EV_KEY_DOWN, repeat, (int32_t)wp, (int32_t)(lp & 0xFF), 0, 0, 0u, 0u);
        if (msg == WM_SYSKEYDOWN) return DefWindowProcW(hwnd, msg, wp, lp); // keeps Alt+F4 working
        return 0;
    }

    case WM_KEYUP:
    case WM_SYSKEYUP:
        push_event(a, VX_EV_KEY_UP, 0u, (int32_t)wp, (int32_t)(lp & 0xFF), 0, 0, 0u, 0u);
        if (msg == WM_SYSKEYUP) return DefWindowProcW(hwnd, msg, wp, lp);
        return 0;

    case WM_MOUSEMOVE:
        push_event(a, VX_EV_MOUSE_MOVE, (uint32_t)wp, 0, 0, mouse_x(lp), mouse_y(lp), 0u, 0u);
        return 0;

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
        int32_t button = (msg == WM_LBUTTONDOWN) ? 1 : ((msg == WM_RBUTTONDOWN) ? 2 : 3);
        (void)SetCapture(hwnd);
        push_event(a, VX_EV_MOUSE_DOWN, (uint32_t)wp, button, 0, mouse_x(lp), mouse_y(lp), 0u, 0u);
        return 0;
    }

    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        int32_t button = (msg == WM_LBUTTONUP) ? 1 : ((msg == WM_RBUTTONUP) ? 2 : 3);
        (void)ReleaseCapture();
        push_event(a, VX_EV_MOUSE_UP, (uint32_t)wp, button, 0, mouse_x(lp), mouse_y(lp), 0u, 0u);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int32_t delta = (int32_t)(int16_t)HIWORD(wp);
        POINT pt;
        pt.x = mouse_x(lp);
        pt.y = mouse_y(lp);
        (void)ScreenToClient(hwnd, &pt);
        push_event(a, VX_EV_MOUSE_WHEEL, (uint32_t)LOWORD(wp), delta, 0, (int32_t)pt.x, (int32_t)pt.y, 0u, 0u);
        return 0;
    }

    case WM_SYSCOMMAND:
        // Swallow Alt/menu activation so Alt+F4 (SC_CLOSE) still closes but Alt alone does not stall.
        if ((wp & 0xFFF0u) == SC_KEYMENU) return 0;
        return DefWindowProcW(hwnd, msg, wp, lp);

    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

bool vx_win32_create_window(VxApp *a, const char *title_utf8, uint32_t w, uint32_t h) {
    if (!a) return false;
    ensure_win_init();
    if (!g_class_ready) {
        vx_set_error("window class registration failed (GetLastError=%lu)", (unsigned long)GetLastError());
        return false;
    }

    wchar_t wtitle[256];
    if (!utf8_to_wide(title_utf8, wtitle, 256)) {
        (void)utf8_to_wide("Voxel", wtitle, 256);
    }

    DWORD style = (DWORD)WS_OVERLAPPEDWINDOW;
    DWORD ex_style = 0u;
    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = (LONG)w;
    rc.bottom = (LONG)h;
    adjust_window_rect(&rc, style, ex_style, 96u);
    LONG ww = rc.right - rc.left;
    LONG wh = rc.bottom - rc.top;
    if (ww < 1) ww = 1;
    if (wh < 1) wh = 1;

    RECT work;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0u, &work, 0u)) {
        work.left = 0;
        work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    int x = work.left + ((work.right - work.left) - ww) / 2;
    int y = work.top + ((work.bottom - work.top) - wh) / 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;

    HWND hwnd = CreateWindowExW(ex_style, L"VoxelWindowClass", wtitle, style, x, y, ww, wh, NULL, NULL,
                                GetModuleHandleW(NULL), a);
    if (!hwnd) {
        vx_set_error("CreateWindowExW failed (GetLastError=%lu)", (unsigned long)GetLastError());
        return false;
    }
    a->hwnd = hwnd;

    RECT cr;
    if (GetClientRect(hwnd, &cr)) {
        a->client_w = (uint32_t)(cr.right - cr.left);
        a->client_h = (uint32_t)(cr.bottom - cr.top);
    } else {
        a->client_w = w;
        a->client_h = h;
    }
    if (a->client_w == 0u || a->client_h == 0u) {
        a->client_w = w > 0u ? w : 1u;
        a->client_h = h > 0u ? h : 1u;
    }
    // Tell the caller the real client size right away (WM_SIZE may have fired before params existed).
    push_event(a, VX_EV_RESIZE, 0u, 0, 0, 0, 0, a->client_w, a->client_h);
    return true;
}

void vx_win32_show_window(VxApp *a) {
    if (!a || !a->hwnd) return;
    ShowWindow(a->hwnd, SW_SHOW);
    UpdateWindow(a->hwnd);
}

void vx_win32_destroy_window(VxApp *a) {
    if (!a) return;
    HWND hwnd = a->hwnd;
    if (hwnd) {
        (void)SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (IsWindow(hwnd)) (void)DestroyWindow(hwnd);
        a->hwnd = NULL;
    }
}

uint32_t vx_win32_poll(VxApp *a, VxEvent *out, uint32_t cap) {
    if (!a) return 0u;
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0u, 0u, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            a->quit_requested = true;
            continue;
        }
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
    }
    if (!out || cap == 0u) return 0u;
    uint32_t n = 0u;
    while (n < cap && a->events.count > 0u) {
        out[n] = a->events.items[a->events.head];
        a->events.head = (a->events.head + 1u) % VX_MAX_PENDING_EVENTS;
        a->events.count--;
        n++;
    }
    return n;
}

bool vx_win32_set_title(VxApp *a, const char *title_utf8) {
    if (!a || !a->hwnd) return false;
    wchar_t wtitle[256];
    if (!utf8_to_wide(title_utf8, wtitle, 256)) return false;
    return SetWindowTextW(a->hwnd, wtitle) != FALSE;
}
