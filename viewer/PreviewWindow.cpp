#include "PreviewWindow.h"
#include "OrbitCamera.h"
#include "PreviewFrame.h"
#include "scene.h"
#include <system_error>
#include <windowsx.h>

namespace {
    enum class Drag { None, Orbit, Pan };
    constexpr UINT_PTR wheel_timer = 1;
    constexpr UINT wheel_idle_ms = 150;

    struct WindowState {
        OrbitCamera camera;
        PreviewFrame frame;
        Drag drag = Drag::None;
        POINT last{};
        bool scrolling = false;
        bool resizing = false;
        bool dirty = true;
    };

    // 捕获后，即使指针移出客户区也会收到移动和松键消息。此时坐标可能为负。
    POINT client_point(LPARAM lp) {
        return {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    }

    void move_camera(HWND hwnd, WindowState& state, POINT point) {
        const int dx = point.x - state.last.x;
        const int dy = point.y - state.last.y;
        state.last = point;
        if (dx == 0 && dy == 0) return;
        RECT client{};
        GetClientRect(hwnd, &client);
        if (state.drag == Drag::Orbit)
            state.camera.rotate(dx, dy, client.bottom);
        else
            state.camera.pan(dx, dy, client.bottom);
        state.dirty = true;
    }

    void end_drag(HWND hwnd, WindowState& state) {
        if (state.drag == Drag::None) return;
        // ReleaseCapture 可能同步触发 WM_CAPTURECHANGED，先清状态以免重入。
        state.drag = Drag::None;
        state.dirty = true;
        if (GetCapture() == hwnd) ReleaseCapture();
    }

    void end_scroll(HWND hwnd, WindowState& state) {
        if (!state.scrolling) return;
        KillTimer(hwnd, wheel_timer);
        state.scrolling = false;
        state.dirty = true;
    }

    // CreateWindowExW 在返回 HWND 前就会发送消息，因此从 WM_NCCREATE 开始绑定状态。
    LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!state) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
            // 同时按两键时由先按下的键控制，避免中途跳到另一种操作。
            if (state->drag == Drag::None) {
                SetCapture(hwnd);
                if (GetCapture() == hwnd) {
                    state->drag = msg == WM_LBUTTONDOWN ? Drag::Orbit : Drag::Pan;
                    state->last = client_point(lp);
                }
            }
            return 0;
        case WM_MOUSEMOVE:
            if (state->drag != Drag::None) move_camera(hwnd, *state, client_point(lp));
            return 0;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if ((msg == WM_LBUTTONUP && state->drag == Drag::Orbit) ||
                (msg == WM_RBUTTONUP && state->drag == Drag::Pan)) {
                // 快速甩动可能只收到末尾的松键坐标。
                move_camera(hwnd, *state, client_point(lp));
                end_drag(hwnd, *state);
            }
            return 0;
        case WM_CAPTURECHANGED:
            end_drag(hwnd, *state);
            return 0;
        case WM_CANCELMODE:
        case WM_KILLFOCUS:
            end_drag(hwnd, *state);
            end_scroll(hwnd, *state);
            break;
        case WM_MOUSEWHEEL:
            // 高精度滚轮可以一次不足一格。连续滚动会重启同一个计时器。
            if (GET_WHEEL_DELTA_WPARAM(wp) == 0) return 0;
            state->camera.zoom(double(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
            state->scrolling = SetTimer(hwnd, wheel_timer, wheel_idle_ms, nullptr) != 0;
            state->dirty = true;
            return 0;
        case WM_TIMER:
            if (wp == wheel_timer) {
                end_scroll(hwnd, *state);
                return 0;
            }
            break;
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
            if (wp == 'R') {
                end_drag(hwnd, *state);
                end_scroll(hwnd, *state);
                state->camera.reset();
                state->dirty = true;
                return 0;
            }
            if (wp == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_DESTROY:
            end_drag(hwnd, *state);
            end_scroll(hwnd, *state);
            state->dirty = false;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    bool same_point(const vec3& a, const vec3& b) {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }

    void render_if_needed(HWND hwnd, WindowState& state, const Scene& scene, RenderOptions& opt) {
        if (!state.dirty || state.resizing || IsIconic(hwnd)) return;
        RECT client{};
        GetClientRect(hwnd, &client);
        const int w = client.right, h = client.bottom;
        if (w <= 0 || h <= 0) return;
        state.dirty = false;

        // 拖动和滚动时先渲染小图。松键或滚轮停下时，按最终姿态补一帧清晰图。
        const bool interacting = state.drag != Drag::None || state.scrolling;
        const double limit = interacting ? 640.0 : 1600.0;
        const double scale = std::min(1.0, limit / std::max(w, h));
        opt.width = std::max(1L, std::lround(w * scale));
        opt.height = std::max(1L, std::lround(h * scale));

        // opt 的相机仍对应上一帧。同尺寸下也要比较相机，否则连续旋转只会刷新第一帧。
        if (opt.width == state.frame.width() && opt.height == state.frame.height() &&
            same_point(opt.eye, state.camera.eye()) && same_point(opt.center, state.camera.center()))
            return;
        opt.eye = state.camera.eye();
        opt.center = state.camera.center();
        state.frame.set(scene.render(opt));
        InvalidateRect(hwnd, nullptr, FALSE);
        UpdateWindow(hwnd); // 持续移动时及时显示本帧，避免 WM_PAINT 一直排在输入之后。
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
    WindowState state{OrbitCamera(options.eye, options.center, options.fov)};
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), style,
                                CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, &state);
    if (!hwnd) window_error("CreateWindowExW");

    // state 必须活到最后一条窗口消息处理完，包括渲染报错而提前退出的情况。
    try {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        MSG msg{};
        while (msg.message != WM_QUIT) {
            render_if_needed(hwnd, state, scene, options);
            // 空闲时阻塞等待。一次 WM_PAINT 只显示图像，不会触发新的渲染。
            const int status = GetMessageW(&msg, nullptr, 0, 0);
            if (status == -1) window_error("GetMessageW");
            if (status == 0) break;
            // 每批最多处理 32 条积压消息，再按最新相机渲染一次。只取有限条，
            // 避免连续输入使渲染一直等不到空队列。两种取消息方式都可能收到 WM_QUIT。
            constexpr int max_batch = 32;
            for (int count = 1; msg.message != WM_QUIT; ++count) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                MSG next{};
                if (count == max_batch || !PeekMessageW(&next, nullptr, 0, 0, PM_REMOVE)) break;
                msg = next;
            }
        }
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        return static_cast<int>(msg.wParam);
    } catch (...) {
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        throw;
    }
}
