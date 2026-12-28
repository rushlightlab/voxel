// Voxel Win32 window and event pump (gpu/native/vx_win32.c).
// Owns the HWND, Per-Monitor-V2 DPI awareness, and a small thread-local event ring that
// the WndProc fills while vx_app_poll drains it. No GDI painting: D3D12 owns the client area.
#include "vx_internal.h"

#include <objbase.h>
#include <shobjidl.h>
#include <stdio.h>
#include <winreg.h>

#include "voxel_icon.inc"

// When voxel.exe is linked as a Windows GUI subsystem app and launched from Explorer, Start Menu,
// or Inno Setup (no console attached), Windows leaves STD_OUTPUT_HANDLE / STD_ERROR_HANDLE as NULL.
// Blood's std.sys.Stdio writes fail on a NULL handle and exit(1). Redirect any missing standard
// handle to NUL before main() runs; redirected pipes/files (CLI/CI) are left untouched.
static bool std_handle_valid(DWORD which) {
    HANDLE h = GetStdHandle(which);
    if (!h || h == INVALID_HANDLE_VALUE) return false;
    DWORD ft = GetFileType(h);
    return ft == FILE_TYPE_DISK || ft == FILE_TYPE_CHAR || ft == FILE_TYPE_PIPE;
}

__attribute__((constructor))
static void vx_ensure_stdio_handles(void) {
    if (!std_handle_valid(STD_OUTPUT_HANDLE)) {
        HANDLE hn = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
        if (hn != INVALID_HANDLE_VALUE) {
            (void)SetStdHandle(STD_OUTPUT_HANDLE, hn);
            (void)freopen("NUL", "w", stdout);
        }
    }
    if (!std_handle_valid(STD_ERROR_HANDLE)) {
        HANDLE hn = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
        if (hn != INVALID_HANDLE_VALUE) {
            (void)SetStdHandle(STD_ERROR_HANDLE, hn);
            (void)freopen("NUL", "w", stderr);
        }
    }
    if (!std_handle_valid(STD_INPUT_HANDLE)) {
        HANDLE hn = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
        if (hn != INVALID_HANDLE_VALUE) {
            (void)SetStdHandle(STD_INPUT_HANDLE, hn);
            (void)freopen("NUL", "r", stdin);
        }
    }
}

static INIT_ONCE g_win_once = INIT_ONCE_STATIC_INIT;
static bool g_class_ready = false;
static HICON g_icon_big = NULL;
static HICON g_icon_small = NULL;
static HCURSOR g_cursor_arrow = NULL;

// Builds a Win32 HICON from the compiled-in design/icon/voxel.ico (PNG-compressed entries).
// CreateIconFromResourceEx supports PNG payloads on Vista+; no external resource file needed
// because Blood's Ffi linker does not accept .res inputs.
static HICON vx_app_icon(int want_px) {
    const unsigned char *p = g_voxel_icon_ico;
    if (p[0] != 0u || p[1] != 0u || p[2] != 1u || p[3] != 0u) return NULL;
    unsigned int count = (unsigned int)p[4] | ((unsigned int)p[5] << 8u);
    int best = -1;
    int best_diff = 1 << 30;
    for (unsigned int i = 0; i < count; ++i) {
        const unsigned char *e = p + 6u + i * 16u;
        int px = e[0] == 0u ? 256 : (int)e[0];
        int diff = px - want_px;
        if (diff < 0) diff = -diff;
        if (diff < best_diff) {
            best_diff = diff;
            best = (int)i;
        }
    }
    if (best < 0) return NULL;
    const unsigned char *e = p + 6u + (unsigned int)best * 16u;
    uint32_t size = (uint32_t)e[8] | ((uint32_t)e[9] << 8u) | ((uint32_t)e[10] << 16u) | ((uint32_t)e[11] << 24u);
    uint32_t off = (uint32_t)e[12] | ((uint32_t)e[13] << 8u) | ((uint32_t)e[14] << 16u) | ((uint32_t)e[15] << 24u);
    if ((uint64_t)off + (uint64_t)size > (uint64_t)sizeof(g_voxel_icon_ico) || size < 8u) return NULL;
    return (HICON)CreateIconFromResourceEx(
        (PBYTE)(p + off), size, TRUE, 0x00030000u, want_px, want_px, LR_DEFAULTCOLOR);
}

typedef BOOL(WINAPI *PFN_AdjustWindowRectExForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);
typedef BOOL(WINAPI *PFN_SetProcessDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static PFN_AdjustWindowRectExForDpi g_adjust_for_dpi = NULL;

static LRESULT CALLBACK vx_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

// Releases relative-mouse capture (clip region, capture, hidden cursor). Safe when not captured.
static void capture_release(VxApp *a) {
    if (!a || !a->mouse_captured) return;
    a->mouse_captured = false;
    (void)ClipCursor(NULL);
    if (a->hwnd && GetCapture() == a->hwnd) (void)ReleaseCapture();
    (void)ShowCursor(TRUE);
    if (g_cursor_arrow) (void)SetCursor(g_cursor_arrow);
    if (a->hwnd) {
        POINT c;
        c.x = a->cap_cx;
        c.y = a->cap_cy;
        (void)ClientToScreen(a->hwnd, &c);
        (void)SetCursorPos(c.x, c.y);
    }
}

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
    g_cursor_arrow = LoadCursorW(NULL, IDC_ARROW);
    wc.hCursor = g_cursor_arrow;
    g_icon_big = vx_app_icon(48);
    g_icon_small = vx_app_icon(16);
    wc.hIcon = g_icon_big;
    wc.hIconSm = g_icon_small;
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
        capture_release(a);
        push_event(a, VX_EV_FOCUS, 0u, 0, 0, 0, 0, 0u, 0u);
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            (void)SetCursor(a->mouse_captured ? NULL : g_cursor_arrow);
            return TRUE;
        }
        break;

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

    case WM_CHAR: {
        // Typed characters (WM_CHAR carries UTF-16 code units): drop control codes (Backspace /
        // Enter / Tab arrive as key events and keep their key handling) and combine surrogate
        // pairs into one UTF-32 code point in VX_EV_CHAR.a.
        uint32_t cu = (uint32_t)(wp & 0xFFFFu);
        if (cu < 0x20u || cu == 0x7Fu) return 0;
        if (cu >= 0xD800u && cu <= 0xDBFFu) {
            a->char_pending = cu;
            return 0;
        }
        if (cu >= 0xDC00u && cu <= 0xDFFFu) {
            uint32_t hi = a->char_pending;
            a->char_pending = 0u;
            if (hi < 0xD800u || hi > 0xDBFFu) return 0;
            cu = 0x10000u + ((hi - 0xD800u) << 10) + (cu - 0xDC00u);
        } else {
            a->char_pending = 0u;
        }
        push_event(a, VX_EV_CHAR, 0u, (int32_t)cu, 0, 0, 0, 0u, 0u);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (a->mouse_captured) {
            // Relative mode: accumulate the offset from the client-area center and recenter the
            // cursor; no absolute move events are queued while captured.
            int32_t mx = mouse_x(lp);
            int32_t my = mouse_y(lp);
            int32_t dx = mx - a->cap_cx;
            int32_t dy = my - a->cap_cy;
            if (dx != 0 || dy != 0) {
                a->cap_dx += (float)dx;
                a->cap_dy += (float)dy;
                POINT c;
                c.x = a->cap_cx;
                c.y = a->cap_cy;
                (void)ClientToScreen(hwnd, &c);
                (void)SetCursorPos(c.x, c.y);
            }
            return 0;
        }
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
        if (!a->mouse_captured && (wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) == 0u &&
            GetCapture() == hwnd) {
            (void)ReleaseCapture();
        }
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

    case WM_DROPFILES: {
        // Drag & drop: keep the first dropped path (UTF-8, safely truncated) for the next poll.
        HDROP hd = (HDROP)(void *)wp;
        wchar_t wpath[1024];
        UINT n = DragQueryFileW(hd, 0u, wpath, 1024u);
        if (n > 0u && n < 1024u) {
            char utf8[2048];
            int m = WideCharToMultiByte(CP_UTF8, 0u, wpath, (int)n, utf8, (int)sizeof(utf8) - 1, NULL, NULL);
            if (m > 0) {
                utf8[m] = '\0';
                size_t len = (size_t)m;
                if (len >= sizeof(a->drop_path)) {
                    len = sizeof(a->drop_path) - 1u;
                    while (len > 0u && ((unsigned char)utf8[len] & 0xC0u) == 0x80u) len--;
                }
                memcpy(a->drop_path, utf8, len);
                a->drop_path[len] = '\0';
                a->drop_pending = true;
            }
        }
        DragFinish(hd);
        return 0;
    }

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
    // Explicit WM_SETICON covers title bar, Alt+Tab and taskbar at all DPI scales.
    if (g_icon_big) (void)SendMessageW(hwnd, WM_SETICON, (WPARAM)ICON_BIG, (LPARAM)g_icon_big);
    if (g_icon_small) (void)SendMessageW(hwnd, WM_SETICON, (WPARAM)ICON_SMALL, (LPARAM)g_icon_small);
    (void)DragAcceptFiles(hwnd, TRUE);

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
    // Pump initial creation/show messages immediately so Windows clears the launch
    // feedback cursor (IDC_APPSTARTING / IDC_WAIT) before synchronous world loading begins.
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0u, 0u, PM_REMOVE)) {
        (void)TranslateMessage(&msg);
        (void)DispatchMessageW(&msg);
    }
    if (g_cursor_arrow) (void)SetCursor(g_cursor_arrow);
}

void vx_win32_destroy_window(VxApp *a) {
    if (!a) return;
    capture_release(a);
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
            if (!a->quit_requested) {
                a->quit_requested = true;
                push_event(a, VX_EV_CLOSE, 0u, 0, 0, 0, 0, 0u, 0u);
            }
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

bool vx_win32_set_mouse_capture(VxApp *a, bool on) {
    if (!a) return false;
    if (!on) {
        capture_release(a);
        return true;
    }
    if (a->mouse_captured) return true;
    if (!a->hwnd || !IsWindow(a->hwnd)) return false;
    RECT cr;
    if (!GetClientRect(a->hwnd, &cr)) return false;
    LONG cw = cr.right - cr.left;
    LONG ch = cr.bottom - cr.top;
    if (cw <= 0 || ch <= 0) return false;
    a->cap_cx = cw / 2;
    a->cap_cy = ch / 2;
    a->cap_dx = 0.0f;
    a->cap_dy = 0.0f;

    POINT tl, br, ctr;
    tl.x = 0;
    tl.y = 0;
    br.x = cw;
    br.y = ch;
    (void)ClientToScreen(a->hwnd, &tl);
    (void)ClientToScreen(a->hwnd, &br);
    RECT clip;
    clip.left = tl.x;
    clip.top = tl.y;
    clip.right = br.x;
    clip.bottom = br.y;
    (void)ClipCursor(&clip);
    ctr.x = a->cap_cx;
    ctr.y = a->cap_cy;
    (void)ClientToScreen(a->hwnd, &ctr);
    (void)SetCursorPos(ctr.x, ctr.y);
    (void)SetCapture(a->hwnd);
    (void)ShowCursor(FALSE);
    a->mouse_captured = true;
    return true;
}

bool vx_win32_mouse_delta(VxApp *a, float out[2]) {
    if (!a || !out) return false;
    out[0] = a->cap_dx;
    out[1] = a->cap_dy;
    a->cap_dx = 0.0f;
    a->cap_dy = 0.0f;
    return true;
}

// Opens a folder/file in the Windows shell (Studio "Open folder", "Open output folder").
bool vx_open_folder(const char *path_utf8) {
    if (!path_utf8 || path_utf8[0] == '\0') return false;
    wchar_t wpath[1024];
    if (!utf8_to_wide(path_utf8, wpath, 1024)) return false;
    HINSTANCE r = ShellExecuteW(NULL, L"open", wpath, NULL, NULL, SW_SHOWNORMAL);
    return (INT_PTR)r > 32;
}

// Relaunches the currently running executable as a fresh process (used by Settings -> Restart to apply GPU).
bool vx_relaunch_self(void) {
    wchar_t exe[1024];
    DWORD n = GetModuleFileNameW(NULL, exe, 1024);
    if (n == 0u || n >= 1024u) return false;
    STARTUPINFOW si = {0};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(exe, NULL, NULL, NULL, FALSE, 0u, NULL, NULL, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// Copies complete PNG file bytes to the clipboard under the registered "PNG" format. Applications
// that paste images from the clipboard (browsers, Word, Slack, Discord, …) read this format.
bool vx_clipboard_copy_png(const uint8_t *bytes, size_t len) {
    if (!bytes || len == 0u) return false;
    UINT fmt = RegisterClipboardFormatW(L"PNG");
    if (fmt == 0u) return false;
    bool opened = false;
    for (int attempt = 0; attempt < 8 && !opened; attempt++) {
        if (OpenClipboard(NULL)) {
            opened = true;
            break;
        }
        Sleep(10u);
    }
    if (!opened) return false;
    bool ok = false;
    if (EmptyClipboard()) {
        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, len);
        if (mem) {
            void *dst = GlobalLock(mem);
            if (dst) {
                memcpy(dst, bytes, len);
                GlobalUnlock(mem);
                if (SetClipboardData(fmt, mem)) {
                    ok = true;
                } else {
                    GlobalFree(mem);
                }
            } else {
                GlobalFree(mem);
            }
        }
    }
    CloseClipboard();
    return ok;
}

// ---------------------------------------------------------------------------
// World picker dialog, System theme lookup, drag-drop path poll
// ---------------------------------------------------------------------------

// Returns the longest prefix of `s[0..len)` that ends on a complete UTF-8 code-point boundary.
static size_t utf8_safe_len(const char *s, size_t len) {
    if (!s || len == 0u) return 0u;
    size_t start = len;
    while (start > 0u && ((unsigned char)s[start - 1u] & 0xC0u) == 0x80u) {
        start--;
    }
    if (start == 0u) return 0u;
    unsigned char lead = (unsigned char)s[start - 1u];
    size_t expected = 1u;
    if ((lead & 0x80u) == 0u) {
        expected = 1u;
    } else if ((lead & 0xE0u) == 0xC0u) {
        expected = 2u;
    } else if ((lead & 0xF0u) == 0xE0u) {
        expected = 3u;
    } else if ((lead & 0xF8u) == 0xF0u) {
        expected = 4u;
    } else {
        return start - 1u;
    }
    size_t seq_start = start - 1u;
    if (len - seq_start < expected) return seq_start;
    return len;
}

// Copies a UTF-8 string into a fixed output buffer, NUL-terminated and truncated on a code-point
// boundary (never splits a multi-byte sequence or leaves a trailing partial sequence).
static void copy_utf8_out(char *out, size_t out_cap, const char *src) {
    if (!out || out_cap == 0u) return;
    out[0] = '\0';
    if (!src) return;
    size_t n = strlen(src);
    if (n >= out_cap) n = out_cap - 1u;
    n = utf8_safe_len(src, n);
    if (n > 0u) memcpy(out, src, n);
    out[n] = '\0';
}

// Test hook: VOXEL_TEST_WORLD_PICK=<path> makes vx_open_folder_dialog return <path> as if the
// user had picked it (no dialog is shown). Unset/empty disables the hook.
static bool test_world_pick(char *out_utf8, size_t out_cap) {
    wchar_t wpath[1024];
    DWORD n = GetEnvironmentVariableW(L"VOXEL_TEST_WORLD_PICK", wpath, 1024u);
    if (n == 0u || n >= 1024u) return false;
    char utf8[3072];
    int m = WideCharToMultiByte(CP_UTF8, 0u, wpath, (int)n, utf8, (int)sizeof(utf8), NULL, NULL);
    if (m <= 0) return false;
    utf8[m < (int)sizeof(utf8) ? m : (int)sizeof(utf8) - 1] = '\0';
    copy_utf8_out(out_utf8, out_cap, utf8);
    return out_utf8 && out_utf8[0] != '\0';
}

// Modal folder picker: IFileOpenDialog (FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
// FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR), owner = the app window. On OK the picked folder's
// filesystem path is written to out_utf8 as UTF-8 (NUL-terminated, safely truncated). Returns
// false on cancel/error. Blocks the UI thread while open (the frame loop pauses).
bool vx_open_folder_dialog(uint64_t handle, const char *title_utf8, char *out_utf8, size_t out_cap) {
    if (out_utf8 && out_cap > 0u) out_utf8[0] = '\0';
    if (!out_utf8 || out_cap == 0u) return false;
    if (test_world_pick(out_utf8, out_cap)) return true;

    VxApp *a = vx_app_from_handle(handle);
    HWND owner = (a && a->hwnd && IsWindow(a->hwnd)) ? a->hwnd : NULL;

    HRESULT init_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool did_init = SUCCEEDED(init_hr);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) return false;

    // Well-known GUIDs (avoids depending on uuid.lib / IID_PPV_ARGS macros in C).
    static const CLSID clsid_file_open_dialog = {
        0xDC1C5A9Cu, 0xE88Au, 0x4ddeu, {0xA5u, 0xA1u, 0x60u, 0xF8u, 0x2Au, 0x20u, 0xAEu, 0xF7u}
    };
    static const IID iid_file_open_dialog = {
        0xd57c7288u, 0xd4adu, 0x4768u, {0xbeu, 0x02u, 0x9du, 0x96u, 0x95u, 0x32u, 0xd9u, 0x60u}
    };

    bool ok = false;
    IFileOpenDialog *dlg = NULL;
    HRESULT hr = CoCreateInstance(&clsid_file_open_dialog, NULL, CLSCTX_INPROC_SERVER,
                                  &iid_file_open_dialog, (void **)&dlg);
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0u;
        if (SUCCEEDED(dlg->lpVtbl->GetOptions(dlg, &opts))) {
            opts = opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
            (void)dlg->lpVtbl->SetOptions(dlg, opts);
        }
        wchar_t wtitle[256];
        if (utf8_to_wide(title_utf8, wtitle, 256)) {
            (void)dlg->lpVtbl->SetTitle(dlg, wtitle);
        }
        hr = dlg->lpVtbl->Show(dlg, owner);
        if (SUCCEEDED(hr)) {
            IShellItem *item = NULL;
            if (SUCCEEDED(dlg->lpVtbl->GetResult(dlg, &item)) && item) {
                PWSTR wpath = NULL;
                if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &wpath)) && wpath) {
                    char utf8[4096];
                    int m = WideCharToMultiByte(CP_UTF8, 0u, wpath, -1, utf8, (int)sizeof(utf8), NULL, NULL);
                    if (m > 0) {
                        utf8[sizeof(utf8) - 1u] = '\0';
                        copy_utf8_out(out_utf8, out_cap, utf8);
                        ok = out_utf8[0] != '\0';
                    }
                    CoTaskMemFree(wpath);
                }
                item->lpVtbl->Release(item);
            }
        }
        dlg->lpVtbl->Release(dlg);
    }
    if (did_init) CoUninitialize();
    return ok;
}

// Copies a UTF-8 string into a fixed output buffer, used by the file picker.
static bool file_pick_hook(char *out_utf8, size_t out_cap) {
    wchar_t wpath[1024];
    DWORD n = GetEnvironmentVariableW(L"VOXEL_TEST_FILE_PICK", wpath, 1024u);
    if (n == 0u || n >= 1024u) return false;
    char utf8[3072];
    int m = WideCharToMultiByte(CP_UTF8, 0u, wpath, (int)n, utf8, (int)sizeof(utf8), NULL, NULL);
    if (m <= 0) return false;
    utf8[m < (int)sizeof(utf8) ? m : (int)sizeof(utf8) - 1] = '\0';
    copy_utf8_out(out_utf8, out_cap, utf8);
    return out_utf8 && out_utf8[0] != '\0';
}

// Parses a UTF-8 filter spec into COMDLG_FILTERSPEC groups:
//   "*.png;*.jpg"                       -> { L"Images", <pattern> }, { L"All files", L"*.*" }
//   "Label|*.png;*.jpg\nLabel2|*.*"     -> one group per line (up to 8)
// Returns the number of groups written to `specs`/`wbuf`.
static UINT build_file_filters(const char *filter_utf8, COMDLG_FILTERSPEC *specs, wchar_t *wbuf,
                               size_t wcap, UINT max_groups) {
    if (!filter_utf8 || filter_utf8[0] == '\0' || !specs || !wbuf || max_groups < 2u) return 0u;
    UINT count = 0u;
    size_t wpos = 0u;
    const char *line = filter_utf8;
    while (*line && count + 1u < max_groups) {
        const char *end = line;
        while (*end && *end != '\n' && *end != '\r') end++;
        size_t len = (size_t)(end - line);
        if (len > 0u) {
            // Split optional "Label|patterns" on the first '|'. Without '|' the default label
            // "Images" is used.
            const char *bar = NULL;
            for (size_t i = 0u; i < len; i++) {
                if (line[i] == '|') { bar = line + i; break; }
            }
            const char *pat = line;
            size_t pat_len = len;
            char label_utf8[64];
            const char *lab = "Images";
            if (bar) {
                size_t ll = (size_t)(bar - line);
                if (ll > 0u && ll < sizeof(label_utf8)) {
                    memcpy(label_utf8, line, ll);
                    label_utf8[ll] = '\0';
                    lab = label_utf8;
                }
                pat = bar + 1;
                pat_len = len - ll - 1u;
            }
            if (pat_len > 0u) {
                wchar_t wlab[64];
                wchar_t wpat[512];
                int nl = MultiByteToWideChar(CP_UTF8, 0u, lab, -1, wlab, 64);
                int np = MultiByteToWideChar(CP_UTF8, 0u, pat, (int)pat_len, wpat, 511);
                if (nl > 0 && np > 0) {
                    wpat[np] = L'\0';
                    size_t llen = (size_t)nl; // includes NUL
                    size_t plen = (size_t)np + 1u;
                    if (wpos + llen + plen <= wcap) {
                        wchar_t *wl = wbuf + wpos;
                        memcpy(wl, wlab, llen * sizeof(wchar_t));
                        wpos += llen;
                        wchar_t *wp = wbuf + wpos;
                        memcpy(wp, wpat, plen * sizeof(wchar_t));
                        wpos += plen;
                        specs[count].pszName = wl;
                        specs[count].pszSpec = wp;
                        count++;
                    }
                }
            }
        }
        line = end;
        while (*line == '\n' || *line == '\r') line++;
    }
    if (count == 0u) return 0u;
    // Always offer an "All files" fallback group when there is room.
    if (count + 1u < max_groups && wpos + 12u + 6u <= wcap) {
        static const wchar_t all_name[] = L"All files";
        static const wchar_t all_pat[] = L"*.*";
        wchar_t *wl = wbuf + wpos;
        memcpy(wl, all_name, sizeof(all_name));
        wpos += sizeof(all_name) / sizeof(wchar_t);
        wchar_t *wp = wbuf + wpos;
        memcpy(wp, all_pat, sizeof(all_pat));
        wpos += sizeof(all_pat) / sizeof(wchar_t);
        specs[count].pszName = wl;
        specs[count].pszSpec = wp;
        count++;
    }
    return count;
}

// Modal file picker for images (logo / overlay image). Same IFileOpenDialog setup as the folder
// picker but FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM (no FOS_PICKFOLDERS) and COMDLG_FILTERSPEC
// groups parsed from `filter_utf8` (see build_file_filters). Test hook: VOXEL_TEST_FILE_PICK.
bool vx_open_file_dialog(uint64_t handle, const char *title_utf8, const char *filter_utf8,
                         char *out_utf8, size_t out_cap) {
    if (out_utf8 && out_cap > 0u) out_utf8[0] = '\0';
    if (!out_utf8 || out_cap == 0u) return false;
    if (file_pick_hook(out_utf8, out_cap)) return true;

    VxApp *a = vx_app_from_handle(handle);
    HWND owner = (a && a->hwnd && IsWindow(a->hwnd)) ? a->hwnd : NULL;

    HRESULT init_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool did_init = SUCCEEDED(init_hr);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) return false;

    static const CLSID clsid_file_open_dialog = {
        0xDC1C5A9Cu, 0xE88Au, 0x4ddeu, {0xA5u, 0xA1u, 0x60u, 0xF8u, 0x2Au, 0x20u, 0xAEu, 0xF7u}
    };
    static const IID iid_file_open_dialog = {
        0xd57c7288u, 0xd4adu, 0x4768u, {0xbeu, 0x02u, 0x9du, 0x96u, 0x95u, 0x32u, 0xd9u, 0x60u}
    };

    bool ok = false;
    IFileOpenDialog *dlg = NULL;
    HRESULT hr = CoCreateInstance(&clsid_file_open_dialog, NULL, CLSCTX_INPROC_SERVER,
                                  &iid_file_open_dialog, (void **)&dlg);
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0u;
        if (SUCCEEDED(dlg->lpVtbl->GetOptions(dlg, &opts))) {
            opts = (opts & ~(DWORD)FOS_PICKFOLDERS) |
                   FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
            (void)dlg->lpVtbl->SetOptions(dlg, opts);
        }
        COMDLG_FILTERSPEC specs[8];
        wchar_t wbuf[1024];
        UINT ng = build_file_filters(filter_utf8, specs, wbuf, 1024u, 8u);
        if (ng > 0u) {
            (void)dlg->lpVtbl->SetFileTypes(dlg, ng, specs);
            (void)dlg->lpVtbl->SetFileTypeIndex(dlg, 1u);
        }
        wchar_t wtitle[256];
        if (utf8_to_wide(title_utf8, wtitle, 256)) {
            (void)dlg->lpVtbl->SetTitle(dlg, wtitle);
        }
        hr = dlg->lpVtbl->Show(dlg, owner);
        if (SUCCEEDED(hr)) {
            IShellItem *item = NULL;
            if (SUCCEEDED(dlg->lpVtbl->GetResult(dlg, &item)) && item) {
                PWSTR wpath = NULL;
                if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &wpath)) && wpath) {
                    char utf8[4096];
                    int m = WideCharToMultiByte(CP_UTF8, 0u, wpath, -1, utf8, (int)sizeof(utf8), NULL, NULL);
                    if (m > 0) {
                        utf8[sizeof(utf8) - 1u] = '\0';
                        copy_utf8_out(out_utf8, out_cap, utf8);
                        ok = out_utf8[0] != '\0';
                    }
                    CoTaskMemFree(wpath);
                }
                item->lpVtbl->Release(item);
            }
        }
        dlg->lpVtbl->Release(dlg);
    }
    if (did_init) CoUninitialize();
    return ok;
}

// Reads HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme:
// returns 1 for the light app theme, 0 for dark, -1 when the value is missing/unreadable.
int32_t vx_system_light_theme(void) {
    DWORD value = 0u;
    DWORD size = (DWORD)sizeof(value);
    LONG r = RegGetValueW(HKEY_CURRENT_USER,
                          L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                          L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &value, &size);
    if (r != ERROR_SUCCESS) return -1;
    return value != 0u ? 1 : 0;
}

// Polls the first path dropped on the window since the last call (WM_DROPFILES). Copies the
// UTF-8 path into out_utf8 (NUL-terminated, safely truncated) and clears the pending drop.
bool vx_take_dropped_path(uint64_t handle, char *out_utf8, size_t out_cap) {
    if (out_utf8 && out_cap > 0u) out_utf8[0] = '\0';
    if (!out_utf8 || out_cap == 0u) return false;
    VxApp *a = vx_app_from_handle(handle);
    if (!a || !a->drop_pending) return false;
    copy_utf8_out(out_utf8, out_cap, a->drop_path);
    a->drop_pending = false;
    a->drop_path[0] = '\0';
    return out_utf8[0] != '\0';
}
