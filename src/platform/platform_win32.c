/* Windows platform layer: Win32 window + Vulkan surface (vulkan-1.dll loaded at runtime). */
#include "../lx_internal.h"
#if LX_OS_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <winver.h>
#include <wchar.h>
#include <stdio.h>
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>

static struct {
    HWND hwnd;
    bool shown;          /* the opening picture is up; from here on the engine paints the window */
    HMODULE libvk;
    PFN_vkGetInstanceProcAddr gipa;
    HCURSOR cursors[7];
    int cursor;
    HCURSOR custom;      /* the game's pointer picture (Set Cursor), a real system cursor with its transparency */
    bool custom_on;
    bool quit;
    bool borderless, intercept_close, close_requested;
    WCHAR high_surrogate;
    char clipboard[8192];
} W;

static LxKey map_vk(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return (LxKey)vk;
    if (vk >= '0' && vk <= '9') return (LxKey)vk;
    if (vk >= VK_F1 && vk <= VK_F12) return (LxKey)(LX_KEY_F1 + (vk - VK_F1));
    switch (vk) {
    case VK_SPACE: return LX_KEY_SPACE;
    case VK_ESCAPE: return LX_KEY_ESCAPE;
    case VK_RETURN: return LX_KEY_ENTER;
    case VK_TAB: return LX_KEY_TAB;
    case VK_BACK: return LX_KEY_BACKSPACE;
    case VK_DELETE: return LX_KEY_DELETE;
    case VK_INSERT: return LX_KEY_INSERT;
    case VK_LEFT: return LX_KEY_LEFT;
    case VK_RIGHT: return LX_KEY_RIGHT;
    case VK_UP: return LX_KEY_UP;
    case VK_DOWN: return LX_KEY_DOWN;
    case VK_HOME: return LX_KEY_HOME;
    case VK_END: return LX_KEY_END;
    case VK_PRIOR: return LX_KEY_PAGE_UP;
    case VK_NEXT: return LX_KEY_PAGE_DOWN;
    case VK_SHIFT: return LX_KEY_SHIFT;
    case VK_CONTROL: return LX_KEY_CTRL;
    case VK_MENU: return LX_KEY_ALT;
    default: return LX_KEY_UNKNOWN;
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:   /* only until the engine draws; after that it would flicker while resizing */
        if (W.shown) return 1;
        break;
    case WM_PAINT:
        if (!W.shown) {   /* waiting for the graphics: say so */
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            wchar_t name[256] = L"";
            GetWindowTextW(h, name, 256);
            HFONT font = CreateFontW(-28, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"), old = (HFONT)SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(150, 152, 158));
            DrawTextW(dc, name, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
            EndPaint(h, &ps);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (W.intercept_close) W.close_requested = true;
        else W.quit = true;
        return 0;
    case WM_NCCALCSIZE:
        /* borderless: the client area covers the whole window (the app draws the title bar), but the
           window keeps WS_THICKFRAME so Windows still snaps, animates and resizes it. When maximised,
           Windows positions it past the screen edge by the frame size; pull the client area back in. */
        if (W.borderless && wp) {
            if (IsZoomed(h)) {
                NCCALCSIZE_PARAMS *p = (NCCALCSIZE_PARAMS *)lp;
                int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                p->rgrc[0].left += fx; p->rgrc[0].right -= fx;
                p->rgrc[0].top += fy; p->rgrc[0].bottom -= fy;
            }
            return 0;
        }
        break;
    case WM_NCACTIVATE:
        if (W.borderless) return DefWindowProcW(h, msg, wp, -1);   /* don't paint a frame on focus changes */
        break;
    case WM_SIZE:
        g_lx_input.width = LOWORD(lp);
        g_lx_input.height = HIWORD(lp);
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        LxKey k = map_vk(wp);
        if (k) g_lx_input.keys[k] = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
        if (wp == VK_F4 && (GetKeyState(VK_MENU) & 0x8000)) {
            if (W.intercept_close) W.close_requested = true;
            else W.quit = true;
        }
        return 0;
    }
    case WM_CHAR: {
        WCHAR c = (WCHAR)wp;
        if (c >= 0xD800 && c <= 0xDBFF) { W.high_surrogate = c; return 0; }
        uint32_t cp = c;
        if (c >= 0xDC00 && c <= 0xDFFF && W.high_surrogate) {
            cp = 0x10000 + (((uint32_t)W.high_surrogate - 0xD800) << 10) + (c - 0xDC00);
            W.high_surrogate = 0;
        }
        if (cp >= 32 && cp != 127) lx_input_push_char(cp);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        g_lx_input.mouse[LX_MOUSE_LEFT] = msg == WM_LBUTTONDOWN;
        if (msg == WM_LBUTTONDOWN) SetCapture(h); else ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
        g_lx_input.mouse[LX_MOUSE_RIGHT] = msg == WM_RBUTTONDOWN;
        return 0;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        g_lx_input.mouse[LX_MOUSE_MIDDLE] = msg == WM_MBUTTONDOWN;
        return 0;
    case WM_MOUSEWHEEL:
        g_lx_input.wheel += (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
        return 0;
    case WM_MOUSEMOVE:
        if (g_lx_input.mouse_locked) {   /* movement away from the hold point; the pointer is put back after the messages */
            int cx, cy;
            lx_mouse_lock_point(&cx, &cy);
            g_lx_input.mouse_delta_accum.x += (float)(GET_X_LPARAM(lp) - cx);
            g_lx_input.mouse_delta_accum.y += (float)(GET_Y_LPARAM(lp) - cy);
            g_lx_input.mouse_pos = lx_v2((float)cx, (float)cy);
        } else g_lx_input.mouse_pos = lx_v2((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(g_lx_input.mouse_hidden ? NULL : W.custom_on ? W.custom : W.cursors[W.cursor]); return TRUE; }
        break;
    case WM_SETFOCUS: g_lx_input.focused = true; return 0;
    case WM_KILLFOCUS:
        g_lx_input.focused = false;
        memset(g_lx_input.keys, 0, sizeof g_lx_input.keys);
        memset(g_lx_input.mouse, 0, sizeof g_lx_input.mouse);
        return 0;
    case WM_DPICHANGED:
        g_lx_input.dpi_scale = (float)HIWORD(wp) / 96.0f;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

uint32_t lx_platform_surface_generation(void) { return 0; }
void *lx_platform_vk_loader(void) { return (void *)W.gipa; }

int lx_platform_vk_extensions(const char **out, int max) {
    if (max < 2) return 0;
    out[0] = VK_KHR_SURFACE_EXTENSION_NAME;
    out[1] = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
    return 2;
}

bool lx_platform_vk_create_surface(void *instance, void *out_surface) {
    PFN_vkCreateWin32SurfaceKHR create = (PFN_vkCreateWin32SurfaceKHR)W.gipa((VkInstance)instance, "vkCreateWin32SurfaceKHR");
    if (!create) return false;
    VkWin32SurfaceCreateInfoKHR ci = {VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hinstance = GetModuleHandleW(NULL);
    ci.hwnd = W.hwnd;
    return create((VkInstance)instance, &ci, NULL, (VkSurfaceKHR *)out_surface) == VK_SUCCESS;
}

bool lx_platform_init(const LxWindowDesc *d) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    typedef BOOL(WINAPI * SetDpiCtx)(HANDLE);
    SetDpiCtx set_ctx = (SetDpiCtx)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (set_ctx) set_ctx((HANDLE)-4); /* PER_MONITOR_AWARE_V2 */
    else SetProcessDPIAware();

    W.libvk = LoadLibraryW(L"vulkan-1.dll");
    if (!W.libvk) { LX_ERROR("vulkan-1.dll not found - install a Vulkan capable GPU driver"); return false; }
    W.gipa = (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(W.libvk, "vkGetInstanceProcAddr");
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    /* icon resource 1 is embedded by CMake (editor: Luxora icon, games: controller or the project's Icon.ico) */
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    wc.hbrBackground = CreateSolidBrush(RGB(30, 31, 34));   /* dark from the first moment: without a colour of its own a window opens white */
    wc.lpszClassName = L"LuxoraWindow";
    RegisterClassExW(&wc);

    wchar_t title[256];
    MultiByteToWideChar(CP_UTF8, 0, d->title ? d->title : "Luxora", -1, title, 256);
    int w = d->width > 0 ? d->width : 1600, h = d->height > 0 ? d->height : 900;
    W.borderless = d->borderless && !d->fullscreen;
    DWORD style = d->fullscreen ? (WS_POPUP | WS_VISIBLE)
                : W.borderless ? (WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
                : WS_OVERLAPPEDWINDOW;
    RECT r = {0, 0, w, h};
    if (!W.borderless) AdjustWindowRect(&r, style, FALSE);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (d->fullscreen) { x = 0; y = 0; r.right = GetSystemMetrics(SM_CXSCREEN); r.left = 0; r.bottom = GetSystemMetrics(SM_CYSCREEN); r.top = 0; }
    W.hwnd = CreateWindowExW(0, wc.lpszClassName, title, style, x, y, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!W.hwnd) { LX_ERROR("CreateWindow failed"); return false; }
    W.cursors[0] = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    W.cursors[1] = LoadCursorW(NULL, (LPCWSTR)IDC_IBEAM);
    W.cursors[2] = LoadCursorW(NULL, (LPCWSTR)IDC_SIZEWE);
    W.cursors[3] = LoadCursorW(NULL, (LPCWSTR)IDC_SIZENS);
    W.cursors[4] = LoadCursorW(NULL, (LPCWSTR)IDC_HAND);
    W.cursors[5] = LoadCursorW(NULL, (LPCWSTR)IDC_SIZENWSE);
    W.cursors[6] = LoadCursorW(NULL, (LPCWSTR)IDC_SIZENESW);
    if (W.borderless) /* apply the frame change so WM_NCCALCSIZE removes the caption */
        SetWindowPos(W.hwnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
    GetDpiForWindowFn gdfw = (GetDpiForWindowFn)GetProcAddress(user32, "GetDpiForWindow");
    g_lx_input.dpi_scale = gdfw ? (float)gdfw(W.hwnd) / 96.0f : 1.0f;
    ShowWindow(W.hwnd, d->maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    UpdateWindow(W.hwnd);   /* paint it now: the graphics take a moment to start and nothing else would until then */
    W.shown = true;
    RECT cr;
    GetClientRect(W.hwnd, &cr);
    g_lx_input.width = cr.right - cr.left;
    g_lx_input.height = cr.bottom - cr.top;
    return true;
}

void lx_platform_shutdown(void) {
    if (W.hwnd) DestroyWindow(W.hwnd);
    memset(&W, 0, sizeof W);
}

void lx_platform_set_title(const char *title) {
    wchar_t t[256];
    MultiByteToWideChar(CP_UTF8, 0, title, -1, t, 256);
    SetWindowTextW(W.hwnd, t);
}

void lx_platform_set_cursor(int c) {
    if (c >= 0 && c < 7 && c != W.cursor) { W.cursor = c; if (!g_lx_input.mouse_hidden && !W.custom_on) SetCursor(W.cursors[c]); }
}

/* a 32-bit colour cursor: BGRA with its own alpha (soft edges and see-through parts stay), hotspot where it clicks */
bool lx_platform_cursor_image(const uint8_t *rgba, int w, int h, int hx, int hy) {
    if (!rgba || w <= 0 || h <= 0) return false;
    BITMAPV5HEADER bi;
    memset(&bi, 0, sizeof bi);
    bi.bV5Size = sizeof bi;
    bi.bV5Width = w;
    bi.bV5Height = -h;   /* top-down */
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00ff0000;
    bi.bV5GreenMask = 0x0000ff00;
    bi.bV5BlueMask = 0x000000ff;
    bi.bV5AlphaMask = 0xff000000;
    HDC dc = GetDC(NULL);
    void *bits = NULL;
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color || !bits) return false;
    uint8_t *dst = (uint8_t *)bits;
    for (int i = 0; i < w * h; i++) {
        dst[i * 4 + 0] = rgba[i * 4 + 2];
        dst[i * 4 + 1] = rgba[i * 4 + 1];
        dst[i * 4 + 2] = rgba[i * 4 + 0];
        dst[i * 4 + 3] = rgba[i * 4 + 3];
    }
    HBITMAP mask = CreateBitmap(w, h, 1, 1, NULL);
    ICONINFO ii;
    memset(&ii, 0, sizeof ii);
    ii.fIcon = FALSE;
    ii.xHotspot = (DWORD)hx;
    ii.yHotspot = (DWORD)hy;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    HCURSOR cur = (HCURSOR)CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    if (!cur) return false;
    if (W.custom) {
        if (W.custom_on && !g_lx_input.mouse_hidden) SetCursor(cur);
        DestroyCursor(W.custom);
    }
    W.custom = cur;
    return true;
}

void lx_platform_set_intercept_close(bool on) { W.intercept_close = on; }

/* ---- editing a built .exe: icon and version resources ---- */
#define RES_LANG MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
static void to_wide(const char *s, wchar_t *w, int cap) { MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap); }

typedef struct ResList { LPWSTR name[64]; WORD lang[64]; int type[64]; int n; } ResList;
static BOOL CALLBACK enum_langs(HMODULE m, LPCWSTR type, LPCWSTR name, WORD lang, LONG_PTR u) {
    LX_UNUSED(m); LX_UNUSED(type);
    ResList *l = (ResList *)u;
    if (l->n < 64 && IS_INTRESOURCE(name)) { l->name[l->n] = (LPWSTR)name; l->lang[l->n] = lang; l->n++; }
    return TRUE;
}
static BOOL CALLBACK enum_names(HMODULE m, LPCWSTR type, LPWSTR name, LONG_PTR u) {
    EnumResourceLanguagesW(m, type, name, enum_langs, u);
    return TRUE;
}

bool lx_exe_set_icon(const char *exe, const char *ico_path) {
    size_t size;
    unsigned char *ico = (unsigned char *)lx_file_read(ico_path, &size);
    if (!ico || size < 6) { lx_free(ico); return false; }
    int count = ico[4] | ico[5] << 8;
    if (count <= 0 || size < 6 + 16 * (size_t)count) { lx_free(ico); return false; }
    wchar_t wexe[LX_PATH_MAX];
    to_wide(exe, wexe, LX_PATH_MAX);
    /* find the icons the file has now (ids and languages), so exactly those get replaced */
    ResList old = {0};
    HMODULE mod = LoadLibraryExW(wexe, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (mod) {
        EnumResourceNamesW(mod, RT_ICON, enum_names, (LONG_PTR)&old);
        int icons = old.n;
        EnumResourceNamesW(mod, RT_GROUP_ICON, enum_names, (LONG_PTR)&old);
        for (int i = 0; i < old.n; i++) old.type[i] = i < icons ? 3 : 14;   /* RT_ICON / RT_GROUP_ICON */
        FreeLibrary(mod);
    }
    HANDLE h = BeginUpdateResourceW(wexe, FALSE);
    if (!h) { LX_WARN("BeginUpdateResource failed (%lu)", GetLastError()); lx_free(ico); return false; }
    for (int i = 0; i < old.n; i++)
        if (!UpdateResourceW(h, MAKEINTRESOURCEW(old.type[i]), old.name[i], old.lang[i], NULL, 0))
            LX_WARN("Removing old icon resource failed (%lu)", GetLastError());
    /* group directory: like the .ico header, but each entry ends in a resource id instead of a file offset */
    size_t gsize = 6 + 14 * (size_t)count;
    unsigned char *grp = lx_calloc(1, gsize);
    memcpy(grp, ico, 6);
    bool ok = true;
    for (int i = 0; i < count && ok; i++) {
        const unsigned char *e = ico + 6 + 16 * i;
        uint32_t bytes, offset;
        memcpy(&bytes, e + 8, 4);
        memcpy(&offset, e + 12, 4);
        if ((size_t)offset + bytes > size) { ok = false; break; }
        unsigned char *g = grp + 6 + 14 * i;
        memcpy(g, e, 12);
        uint16_t id = (uint16_t)(i + 1);
        memcpy(g + 12, &id, 2);
        ok = UpdateResourceW(h, RT_ICON, MAKEINTRESOURCEW(id), RES_LANG, ico + offset, bytes) != 0;
        if (!ok) LX_WARN("Writing icon image %d failed (%lu)", i + 1, GetLastError());
    }
    if (ok) {
        ok = UpdateResourceW(h, RT_GROUP_ICON, MAKEINTRESOURCEW(1), RES_LANG, grp, (DWORD)gsize) != 0;
        if (!ok) LX_WARN("Writing the icon group failed (%lu)", GetLastError());
    }
    if (!EndUpdateResourceW(h, !ok)) { LX_WARN("EndUpdateResource failed (%lu)", GetLastError()); ok = false; }
    lx_free(grp);
    lx_free(ico);
    return ok;
}

/* VS_VERSIONINFO is a tree of length-prefixed, 32-bit aligned blocks */
typedef struct VBuf { unsigned char *d; size_t n, cap; } VBuf;
static void vb_put(VBuf *b, const void *p, size_t n) {
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 256; b->d = lx_realloc(b->d, b->cap); }
    memcpy(b->d + b->n, p, n);
    b->n += n;
}
static void vb_align(VBuf *b) { static const unsigned char z[4] = {0}; if (b->n & 3) vb_put(b, z, 4 - (b->n & 3)); }
static size_t vb_begin(VBuf *b, uint16_t value_len, uint16_t type, const wchar_t *key) {
    vb_align(b);
    size_t at = b->n;
    uint16_t hdr[3] = {0, value_len, type};
    vb_put(b, hdr, 6);
    vb_put(b, key, (wcslen(key) + 1) * sizeof(wchar_t));
    vb_align(b);
    return at;
}
static void vb_end(VBuf *b, size_t at) { uint16_t len = (uint16_t)(b->n - at); memcpy(b->d + at, &len, 2); }
static void vb_string(VBuf *b, const wchar_t *key, const char *value) {
    wchar_t w[256];
    to_wide(value && value[0] ? value : " ", w, 256);
    size_t at = vb_begin(b, (uint16_t)(wcslen(w) + 1), 1, key);
    vb_put(b, w, (wcslen(w) + 1) * sizeof(wchar_t));
    vb_end(b, at);
}

bool lx_exe_set_version(const char *exe, const char *product, const char *company, const char *version) {
    unsigned v[4] = {1, 0, 0, 0};
    sscanf(version && version[0] ? version : "1.0.0", "%u.%u.%u.%u", &v[0], &v[1], &v[2], &v[3]);
    char ver[64], file[LX_NAME_MAX + 8];
    snprintf(ver, sizeof ver, "%u.%u.%u", v[0], v[1], v[2]);
    lx_strcpy(file, sizeof file, lx_path_filename(exe));
    VBuf b = {0};
    size_t root = vb_begin(&b, (uint16_t)sizeof(VS_FIXEDFILEINFO), 0, L"VS_VERSION_INFO");
    VS_FIXEDFILEINFO fi;
    memset(&fi, 0, sizeof fi);
    fi.dwSignature = 0xFEEF04BD;
    fi.dwStrucVersion = 0x00010000;
    fi.dwFileVersionMS = fi.dwProductVersionMS = (v[0] << 16) | v[1];
    fi.dwFileVersionLS = fi.dwProductVersionLS = (v[2] << 16) | v[3];
    fi.dwFileFlagsMask = VS_FFI_FILEFLAGSMASK;
    fi.dwFileOS = VOS_NT_WINDOWS32;
    fi.dwFileType = VFT_APP;
    vb_put(&b, &fi, sizeof fi);
    size_t sfi = vb_begin(&b, 0, 1, L"StringFileInfo");
    size_t tbl = vb_begin(&b, 0, 1, L"040904b0");
    char copyright[LX_NAME_MAX + 32];
    snprintf(copyright, sizeof copyright, "Copyright (C) %s", company && company[0] ? company : product);
    vb_string(&b, L"CompanyName", company && company[0] ? company : product);
    vb_string(&b, L"FileDescription", product);
    vb_string(&b, L"FileVersion", ver);
    vb_string(&b, L"InternalName", product);
    vb_string(&b, L"LegalCopyright", copyright);
    vb_string(&b, L"OriginalFilename", file);
    vb_string(&b, L"ProductName", product);
    vb_string(&b, L"ProductVersion", ver);
    vb_end(&b, tbl);
    vb_end(&b, sfi);
    size_t vfi = vb_begin(&b, 0, 1, L"VarFileInfo");
    size_t var = vb_begin(&b, 4, 0, L"Translation");
    uint32_t trans = 0x04b00409;
    vb_put(&b, &trans, 4);
    vb_end(&b, var);
    vb_end(&b, vfi);
    vb_end(&b, root);
    wchar_t wexe[LX_PATH_MAX];
    to_wide(exe, wexe, LX_PATH_MAX);
    HANDLE h = BeginUpdateResourceW(wexe, FALSE);
    bool ok = h && UpdateResourceW(h, RT_VERSION, MAKEINTRESOURCEW(VS_VERSION_INFO), RES_LANG, b.d, (DWORD)b.n);
    if (h) ok = EndUpdateResourceW(h, !ok) && ok;
    lx_free(b.d);
    return ok;
}
void lx_platform_set_icon(const uint8_t *rgba, int w, int h) { LX_UNUSED(rgba); LX_UNUSED(w); LX_UNUSED(h); } /* from the .exe resource */
bool lx_platform_take_close_request(void) {
    bool r = W.close_requested;
    W.close_requested = false;
    return r;
}
void lx_platform_window_minimize(void) { ShowWindow(W.hwnd, SW_MINIMIZE); }
bool lx_platform_window_maximized(void) { return IsZoomed(W.hwnd) != 0; }
void lx_platform_window_toggle_maximize(void) { ShowWindow(W.hwnd, IsZoomed(W.hwnd) ? SW_RESTORE : SW_MAXIMIZE); }
/* Windows' own move/size loop: Aero snap, shake, multi-monitor all work. It swallows the button
   release, so clear the button state here. */
void lx_platform_window_begin_move(void) {
    ReleaseCapture();
    g_lx_input.mouse[LX_MOUSE_LEFT] = false;
    SendMessageW(W.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
}
void lx_platform_window_begin_resize(int edges) {
    static const WPARAM ht[16] = {0, HTLEFT, HTRIGHT, 0, HTTOP, HTTOPLEFT, HTTOPRIGHT, 0, HTBOTTOM, HTBOTTOMLEFT, HTBOTTOMRIGHT, 0, 0, 0, 0, 0};
    WPARAM h = ht[edges & 15];
    if (!h) return;
    ReleaseCapture();
    g_lx_input.mouse[LX_MOUSE_LEFT] = false;
    SendMessageW(W.hwnd, WM_NCLBUTTONDOWN, h, 0);
}

const char *lx_platform_clipboard_get(void) {
    if (!OpenClipboard(W.hwnd)) return W.clipboard;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *ws = GlobalLock(h);
        if (ws) { WideCharToMultiByte(CP_UTF8, 0, ws, -1, W.clipboard, sizeof W.clipboard, NULL, NULL); GlobalUnlock(h); }
    }
    CloseClipboard();
    return W.clipboard;
}

void lx_platform_clipboard_set(const char *text) {
    lx_strcpy(W.clipboard, sizeof W.clipboard, text);
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)n * sizeof(wchar_t));
    if (!mem) return;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, GlobalLock(mem), n);
    GlobalUnlock(mem);
    if (OpenClipboard(W.hwnd)) {
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, mem);
        CloseClipboard();
    } else GlobalFree(mem);
}

bool lx_platform_pump(void) {
    lx_input_begin_frame();
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) W.quit = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    /* the game's pointer: locked (hidden, held still) or hidden (a custom image is drawn instead) */
    bool blocked = g_lx_input.mouse_lock_blocked || !g_lx_input.focused || GetForegroundWindow() != W.hwnd || g_lx_input.width <= 0;
    bool lock = g_lx_input.mouse_lock_want && !blocked;
    bool image = g_lx_input.mouse_image[0] != 0;
    bool native = image && g_lx_input.mouse_native && W.custom;   /* the picture is a real cursor: shown, not hidden */
    bool hide = !g_lx_input.mouse_lock_blocked && (lock || g_lx_input.mouse_hide_want || (image && !native));
    bool custom_on = native && !g_lx_input.mouse_lock_blocked && !hide;
    if (hide != g_lx_input.mouse_hidden || custom_on != W.custom_on) {
        g_lx_input.mouse_hidden = hide;
        W.custom_on = custom_on;
        POINT p;
        GetCursorPos(&p);
        SetCursorPos(p.x, p.y);   /* makes Windows ask for the cursor again (WM_SETCURSOR) */
    }
    if (lock != g_lx_input.mouse_locked) {
        g_lx_input.mouse_locked = lock;
        if (lock) {
            RECT r;
            GetClientRect(W.hwnd, &r);
            POINT a = {r.left, r.top}, b = {r.right, r.bottom};
            ClientToScreen(W.hwnd, &a);
            ClientToScreen(W.hwnd, &b);
            RECT clip = {a.x, a.y, b.x, b.y};
            ClipCursor(&clip);
        } else ClipCursor(NULL);
    }
    int lcx, lcy;
    if (g_lx_input.mouse_locked && lx_mouse_lock_point(&lcx, &lcy)) {
        POINT c = {lcx, lcy};
        ClientToScreen(W.hwnd, &c);
        SetCursorPos(c.x, c.y);
        g_lx_input.mouse_pos = lx_v2((float)lcx, (float)lcy);
        g_lx_input.prev_mouse_pos = g_lx_input.mouse_pos;
    }
    return !W.quit;
}


int lx_platform_run_process(const char *cmd, const char *workdir, void (*cb)(const char *, void *), void *u) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    wchar_t wcmd[4096], wdir[LX_PATH_MAX];
    char full[4096];
    snprintf(full, sizeof full, "cmd.exe /C \"%s\"", cmd);
    MultiByteToWideChar(CP_UTF8, 0, full, -1, wcmd, 4096);
    if (workdir) MultiByteToWideChar(CP_UTF8, 0, workdir, -1, wdir, LX_PATH_MAX);
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, workdir ? wdir : NULL, &si, &pi)) {
        CloseHandle(rd); CloseHandle(wr);
        return -1;
    }
    CloseHandle(wr);
    char buf[1024], line[2048];
    int ln = 0;
    DWORD got;
    while (ReadFile(rd, buf, sizeof buf, &got, NULL) && got > 0) {
        for (DWORD i = 0; i < got; i++) {
            char c = buf[i];
            if (c == '\n' || ln == (int)sizeof line - 1) {
                line[ln] = 0;
                if (ln && line[ln - 1] == '\r') line[ln - 1] = 0;
                if (cb) cb(line, u);
                ln = 0;
            } else line[ln++] = c;
        }
    }
    if (ln) { line[ln] = 0; if (cb) cb(line, u); }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(rd);
    return (int)code;
}

void lx_platform_open_folder(const char *path) {
    wchar_t w[LX_PATH_MAX];
    MultiByteToWideChar(CP_UTF8, 0, path, -1, w, LX_PATH_MAX);
    ShellExecuteW(NULL, L"open", w, NULL, NULL, SW_SHOWNORMAL);
}
#endif
