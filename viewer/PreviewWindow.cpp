#include "PreviewWindow.h"
#include "PreviewFrame.h"
#include "scene.h"
#include <system_error>

namespace {
    struct WindowState {
        PreviewFrame frame;
        bool resizing = false;
        bool dirty = true;
    };

    // CreateWindowExW 在返回 HWND 前就会发送消息，因此从 WM_NCCREATE 开始绑定状态。
    LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!state) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_ENTERSIZEMOVE:
            state->resizing = true;
            return 0;
        case WM_EXITSIZEMOVE:
            state->resizing = false;
            return 0;
        case WM_DPICHANGED: {
            // 窗口跨显示器时采用系统建议的外框尺寸，后续 WM_SIZE 会给出实际像素大小。
            const auto& r = *reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SIZE:
            // 连续拖动期间只重绘缓存。退出系统的移动/缩放循环后再渲染最终尺寸。
            state->dirty = wp != SIZE_MINIMIZED;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client{};
            GetClientRect(hwnd, &client);
            if (!IsRectEmpty(&ps.rcPaint))
                state->frame.paint(dc, client.right, client.bottom);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_DESTROY:
            state->dirty = false;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void render_if_needed(HWND hwnd, WindowState& state, const Scene& scene, RenderOptions opt) {
        if (!state.dirty || state.resizing || IsIconic(hwnd)) return;
        RECT client{};
        GetClientRect(hwnd, &client);
        const int w = client.right, h = client.bottom;
        if (w <= 0 || h <= 0) return;
        state.dirty = false;

        // 限制大屏上的 CPU 光栅化开销，保留客户区宽高比。最小化恢复到原尺寸时复用缓存。
        const double scale = std::min(1.0, 1600.0 / std::max(w, h));
        opt.width = std::max(1L, std::lround(w * scale));
        opt.height = std::max(1L, std::lround(h * scale));
        if (opt.width == state.frame.width() && opt.height == state.frame.height()) return;

        state.frame.set(scene.render(opt));
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    [[noreturn]] void window_error(const char* function) {
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), function);
    }
}

int run_preview(const Scene& scene, RenderOptions options, const std::wstring& title) {
    // 让 GDI 在物理像素上绘制，避免 Windows 把低分辨率客户区整体放大。
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"TinyRendererPreview";
    if (!RegisterClassW(&wc)) window_error("RegisterClassW");

    // 把期望的客户区尺寸换算为包含标题栏、边框的窗口尺寸。
    constexpr DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect{0, 0, options.width, options.height};
    if (!AdjustWindowRectExForDpi(&rect, style, FALSE, 0, GetDpiForSystem()))
        window_error("AdjustWindowRectExForDpi");
    WindowState state;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), style,
                                CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, &state);
    if (!hwnd) window_error("CreateWindowExW");

    // state 必须活到最后一条窗口消息处理完，包括渲染报错而提前退出的情况。
    try {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        MSG msg{};
        for (;;) {
            render_if_needed(hwnd, state, scene, options);
            // 空闲时阻塞等待。一次 WM_PAINT 只显示图像，不会触发新的渲染。
            const int status = GetMessageW(&msg, nullptr, 0, 0);
            if (status == -1) window_error("GetMessageW");
            if (status == 0) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        return static_cast<int>(msg.wParam);
    } catch (...) {
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        throw;
    }
}
