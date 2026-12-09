#include "ui/Window.h"

#include <windows.h>

#include <dwmapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <filesystem>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
    constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE_ = 20;
    constexpr DWORD DWMWA_WINDOW_CORNER_PREFERENCE_ = 33;
    constexpr DWORD DWMWA_BORDER_COLOR_ = 34;
    constexpr DWORD DWMWA_CAPTION_COLOR_ = 35;
    constexpr int DWMWCP_ROUND_ = 2;
    constexpr COLORREF DWMWA_COLOR_NONE_ = 0xFFFFFFFE;
    constexpr UINT WM_WAKE = WM_APP + 1;
    const wchar_t* CLASS_NAME = L"SSS.Window";

    std::wstring widen(const std::string& text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end())).wstring();
    }
}

struct Window::Native {
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HGLRC gl = nullptr;
    int minWidth = 0;
    int minHeight = 0;
    bool sizing = false;
    bool painting = false;
    bool closed = false;
    bool startMaximized = false;
    Window* owner = nullptr;

    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR) ((CREATESTRUCTW*) lParam)->lpCreateParams);
        }
        auto* self = (Native*) GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (ImGui::GetCurrentContext() != nullptr && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
            return 1;
        }
        return self != nullptr && self->hwnd != nullptr ? self->handle(msg, wParam, lParam)
                                                       : DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void paint() {
        if (painting || !owner->onPaint) return;
        painting = true;
        owner->onPaint();
        painting = false;
    }

    LRESULT handle(UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
            case WM_NCCALCSIZE:
                if (wParam == TRUE) {
                    if (IsZoomed(hwnd)) {
                        // A maximized frameless window overhangs the screen by the invisible frame.
                        auto* params = (NCCALCSIZE_PARAMS*) lParam;
                        UINT dpi = GetDpiForWindow(hwnd);
                        int fx = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                        int fy = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                        params->rgrc[0].left += fx;
                        params->rgrc[0].right -= fx;
                        params->rgrc[0].top += fy;
                        params->rgrc[0].bottom -= fy;
                    }
                    return 0;
                }
                break;
            case WM_NCHITTEST: {
                POINT p = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &p);
                if (!IsZoomed(hwnd)) {
                    RECT client;
                    GetClientRect(hwnd, &client);
                    int edge = MulDiv(6, GetDpiForWindow(hwnd), 96);
                    bool l = p.x < edge, r = p.x >= client.right - edge, t = p.y < edge, b = p.y >= client.bottom - edge;
                    if (t && l) return HTTOPLEFT;
                    if (t && r) return HTTOPRIGHT;
                    if (b && l) return HTBOTTOMLEFT;
                    if (b && r) return HTBOTTOMRIGHT;
                    if (l) return HTLEFT;
                    if (r) return HTRIGHT;
                    if (t) return HTTOP;
                    if (b) return HTBOTTOM;
                }
                return owner->dragArea && owner->dragArea((float) p.x, (float) p.y) ? HTCAPTION : HTCLIENT;
            }
            case WM_NCACTIVATE: return DefWindowProcW(hwnd, msg, wParam, -1);
            case WM_GETMINMAXINFO: {
                auto* info = (MINMAXINFO*) lParam;
                info->ptMinTrackSize = {minWidth, minHeight};
                return 0;
            }
            case WM_SIZE:
                if (wParam != SIZE_MINIMIZED) {
                    owner->width = LOWORD(lParam);
                    owner->height = HIWORD(lParam);
                    if (sizing) paint();
                }
                return 0;
            case WM_DPICHANGED: {
                const RECT* r = (const RECT*) lParam;
                SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            case WM_ENTERSIZEMOVE:
                sizing = true;
                SetTimer(hwnd, 1, USER_TIMER_MINIMUM, nullptr);
                return 0;
            case WM_EXITSIZEMOVE:
                sizing = false;
                KillTimer(hwnd, 1);
                return 0;
            case WM_TIMER:
                if (wParam == 1 && sizing) paint();
                return 0;
            case WM_PAINT:
                if (sizing) {
                    PAINTSTRUCT ps;
                    BeginPaint(hwnd, &ps);
                    paint();
                    EndPaint(hwnd, &ps);
                    return 0;
                }
                break;
            case WM_ERASEBKGND: return 1;
            case WM_SYSCOMMAND:
                if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
                break;
            case WM_CLOSE:
                if (!owner->onClose || owner->onClose()) DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY:
                closed = true;
                PostQuitMessage(0);
                return 0;
            default: break;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

Window::Window() : native(std::make_unique<Native>()) {
    native->owner = this;
}

Window::~Window() {
    if (native->gl != nullptr) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplWin32_Shutdown();
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(native->gl);
    }
    if (native->hwnd != nullptr && IsWindow(native->hwnd)) DestroyWindow(native->hwnd);
}

bool Window::create(const std::string& title, int w, int h, int minW, int minH, bool maximized) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = Native::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    wc.lpszClassName = CLASS_NAME;
    RegisterClassExW(&wc);

    POINT cursor;
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info = {sizeof(info)};
    GetMonitorInfoW(monitor, &info);
    UINT dpiX = 96, dpiY = 96;
    using GetDpi = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    if (auto get = (GetDpi) (void*) GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor")) {
        get(monitor, 0, &dpiX, &dpiY);
    }
    float scale = dpiX / 96.0f;
    RECT area = info.rcWork;
    int pw = std::min((int) (w * scale), (int) (area.right - area.left));
    int ph = std::min((int) (h * scale), (int) (area.bottom - area.top));
    native->minWidth = (int) (minW * scale);
    native->minHeight = (int) (minH * scale);

    DWORD style = WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    native->hwnd = CreateWindowExW(WS_EX_APPWINDOW, CLASS_NAME, widen(title).c_str(), style,
                                   area.left + (area.right - area.left - pw) / 2,
                                   area.top + (area.bottom - area.top - ph) / 2, pw, ph, nullptr, nullptr,
                                   wc.hInstance, native.get());
    if (native->hwnd == nullptr) return false;
    MARGINS margins = {1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(native->hwnd, &margins);
    int corner = DWMWCP_ROUND_;
    DwmSetWindowAttribute(native->hwnd, DWMWA_WINDOW_CORNER_PREFERENCE_, &corner, sizeof(corner));
    COLORREF none = DWMWA_COLOR_NONE_;
    DwmSetWindowAttribute(native->hwnd, DWMWA_CAPTION_COLOR_, &none, sizeof(none));
    DwmSetWindowAttribute(native->hwnd, DWMWA_BORDER_COLOR_, &none, sizeof(none));
    SetWindowPos(native->hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    native->dc = GetDC(native->hwnd);
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1};
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    int format = ChoosePixelFormat(native->dc, &pfd);
    if (format == 0 || !SetPixelFormat(native->dc, format, &pfd)) return false;
    native->gl = wglCreateContext(native->dc);
    if (native->gl == nullptr || !wglMakeCurrent(native->dc, native->gl)) return false;
    using SwapInterval = BOOL(WINAPI*)(int);
    if (auto swap = (SwapInterval) (void*) wglGetProcAddress("wglSwapIntervalEXT")) swap(1);

    RECT client;
    GetClientRect(native->hwnd, &client);
    width = client.right;
    height = client.bottom;
    ImGui_ImplWin32_InitForOpenGL(native->hwnd);
    ImGui_ImplOpenGL3_Init("#version 130");
    native->startMaximized = maximized;
    return true;
}

void Window::show() {
    ShowWindow(native->hwnd, native->startMaximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    UpdateWindow(native->hwnd);
}

bool Window::pump(double waitMs) {
    if (waitMs >= 1.0) {
        MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) native->closed = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return !native->closed;
}

void Window::newFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::GetIO().DisplaySize = ImVec2((float) width, (float) height);
}

void Window::present() {
    SwapBuffers(native->dc);
}

void Window::minimize() {
    ShowWindow(native->hwnd, SW_MINIMIZE);
}

void Window::toggleMaximize() {
    ShowWindow(native->hwnd, IsZoomed(native->hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

bool Window::maximized() const {
    return IsZoomed(native->hwnd) != FALSE;
}

bool Window::minimized() const {
    return IsIconic(native->hwnd) != FALSE;
}

void Window::close() {
    PostMessageW(native->hwnd, WM_CLOSE, 0, 0);
}

void Window::setDark(bool dark) {
    BOOL value = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(native->hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_, &value, sizeof(value));
}

float Window::dpiScale() const {
    return GetDpiForWindow(native->hwnd) / 96.0f;
}

void Window::wake() {
    PostMessageW(native->hwnd, WM_WAKE, 0, 0);
}

void Window::pickFolder(const std::string& start, std::function<void(std::string)> done) {
    std::string picked;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IShellItem* folder = nullptr;
        if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(widen(start).c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
            dialog->SetFolder(folder);
            folder->Release();
        }
        IShellItem* result = nullptr;
        if (SUCCEEDED(dialog->Show(native->hwnd)) && SUCCEEDED(dialog->GetResult(&result))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                std::u8string utf8 = std::filesystem::path(path).u8string();
                picked.assign(utf8.begin(), utf8.end());
                CoTaskMemFree(path);
            }
            result->Release();
        }
        dialog->Release();
    }
    done(picked);
}
