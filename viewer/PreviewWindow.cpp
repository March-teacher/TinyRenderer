#include "PreviewWindow.h"
#include "OrbitCamera.h"
#include "PreviewOverlay.h"
#include "image_io.h"
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <system_error>
#include <windowsx.h>

namespace {
    enum class Drag { None, Orbit, Pan };
    constexpr UINT_PTR wheel_timer = 1;
    constexpr UINT_PTR idle_timer = 2;
    constexpr UINT_PTR camera_timer = 3;
    constexpr UINT_PTR notice_timer = 4;
    constexpr UINT wheel_idle_ms = 150;
    constexpr UINT stats_idle_ms = 1000;
    using Clock = std::chrono::steady_clock;

    struct WindowState {
        OrbitCamera camera;
        RenderDebug debug;
        RenderContext context;
        PreviewFrame frame;
        CameraInput input;
        PreviewOverlay overlay;
        FrameRate rate;
        std::wstring model_name;
        double display_ms = 0;
        bool show_profile = false;
        std::wstring notice;
        bool save_requested = false;
        bool title_dirty = false;
        bool help = false;
        bool hud = true;
        bool fullscreen = false;
        WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
        Drag drag = Drag::None;
        POINT last{};
        bool scrolling = false;
        bool resizing = false;
        bool dirty = true;
    };

    void update_title(HWND hwnd, const WindowState& state) {
        const auto settings = state.debug.settings();
        std::wostringstream title;
        title << L"TinyRenderer | ";
        if (!state.notice.empty()) title << state.notice << L" | ";
        title << state.debug.name();
        if (settings.mode == ShaderMode::Phong) {
            title << L"  N:" << (!state.debug.has_normal_map() ? L"无贴图" : settings.normal_map ? L"开" : L"关")
                  << L" L:" << (settings.shadow ? L"开" : L"关");
        }
        const auto& stats = state.context.stats();
        title << std::fixed << std::setprecision(1);
        if (state.show_profile) {
            title << L" | 阴影";
            if (stats.shadow == ShadowStatus::Disabled) title << L"关闭";
            else title << (stats.shadow == ShadowStatus::Reused ? L"命中 " : L"重建 ")
                       << stats.shadow_size << L" " << stats.shadow_ms;
            title << L"  主趟 " << stats.main_ms << L"  后处理 " << stats.post_ms
                  << L"  显示 " << state.display_ms << L" ms";
        }
        title << L" | " << state.frame.width() << L"×" << state.frame.height()
              << L"  " << stats.total_ms() << L" ms  ";
        if (state.rate.fps() > 0) title << state.rate.fps();
        else title << L"--";
        title << L" FPS  " << state.debug.triangles() << L" tris | ";
        if (state.help) title << L"快捷键 | ";
        if (state.input.automatic()) title << L"自动环绕 | ";
        if (!state.hud) title << L"H 显示 | ";
        title << L"P 计时  F1 帮助 | " << state.model_name;
        SetWindowTextW(hwnd, title.str().c_str());
    }

    void refresh_ui(HWND hwnd, WindowState& state) {
        state.title_dirty = true;
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void notify(HWND hwnd, WindowState& state, const std::wstring& message) {
        state.notice = message;
        SetTimer(hwnd, notice_timer, 2200, nullptr);
        refresh_ui(hwnd, state);
    }

    // 文件名只用 ASCII，工作目录中的中文不经过窄字符串转码。
    // 进程号与序号区分并行窗口和连续截图，已存在的名称一律跳过。
    void save_frame(HWND hwnd, WindowState& state) {
        namespace fs = std::filesystem;
        std::error_code error;
        fs::create_directories("captures", error);
        static unsigned sequence = 0;
        std::string path;
        while (!error) {
            path = "captures/frame-" + std::to_string(GetCurrentProcessId()) + "-" +
                   std::to_string(++sequence) + ".png";
            if (!fs::exists(path, error)) break;
        }
        if (!error && write_png_file(state.frame.image(), path)) {
            notify(hwnd, state, L"已保存 " + fs::path(path).wstring());
            std::cout << "已保存 " << path << std::endl;
        } else {
            notify(hwnd, state, L"截图失败，请检查 captures 目录");
            std::cerr << "截图失败，请检查 captures 目录和写入权限。\n";
        }
    }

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

    using Key = CameraInput::Key;
    Key camera_key(WPARAM code) {
        switch (code) {
        case VK_LEFT:  return Key::Left;
        case VK_RIGHT: return Key::Right;
        case VK_UP:    return Key::Up;
        case VK_DOWN:  return Key::Down;
        case 'A': return Key::A;
        case 'D': return Key::D;
        case 'Q': return Key::Q;
        case 'E': return Key::E;
        case 'W': return Key::W;
        case 'S': return Key::S;
        case VK_ADD: case VK_OEM_PLUS: return Key::Plus;
        case VK_SUBTRACT: case VK_OEM_MINUS: return Key::Minus;
        default: return Key::Count;
        }
    }

    int client_height(HWND hwnd) {
        RECT client{};
        GetClientRect(hwnd, &client);
        return client.bottom;
    }

    void sync_motion(HWND hwnd, WindowState& state) {
        // 计时器只负责唤醒消息循环。多个 WM_TIMER 可以合并，运动量按实际时间计算。
        if (state.input.active()) {
            if (!SetTimer(hwnd, camera_timer, 16, nullptr)) state.input.stop();
        } else KillTimer(hwnd, camera_timer);
        state.dirty = true;
        refresh_ui(hwnd, state);
    }

    void stop_motion(HWND hwnd, WindowState& state) {
        if (!state.input.active()) return;
        state.input.stop();
        sync_motion(hwnd, state);
    }

    void toggle_fullscreen(HWND hwnd, WindowState& state) {
        // 保存普通窗口的位置和最大化状态。全屏使用当前显示器的物理像素范围。
        constexpr UINT flags = SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOZORDER | SWP_NOACTIVATE;
        if (!state.fullscreen) {
            MONITORINFO monitor{sizeof(MONITORINFO)};
            if (!GetWindowPlacement(hwnd, &state.placement) ||
                !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return;
            const RECT& r = monitor.rcMonitor;
            SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_OVERLAPPEDWINDOW);
            SetWindowPlacement(hwnd, &state.placement);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE);
        }
        state.fullscreen = !state.fullscreen;
    }

    // 键盘和操作栏共用一条视图切换路径。重复选择当前视图不触发渲染。
    bool select_view(HWND hwnd, WindowState& state, unsigned code) {
        if ((code < '1' || code > '7') && code != 'U' && code != 'V' &&
            code != 'N' && code != 'L') return false;
        if (state.debug.key(code)) {
            state.dirty = true;
        } else if (!state.debug.triangles() && code != '1') {
            notify(hwnd, state, L"当前模型只有线段，使用线框视图");
            return true;
        } else if (code == 'N' || code == 'L') {
            notify(hwnd, state, state.debug.settings().mode == ShaderMode::Phong
                ? L"当前模型没有法线贴图" : L"请先按 4 切换到 Phong 视图");
            return true;
        }
        if (!state.notice.empty()) {
            state.notice.clear();
            KillTimer(hwnd, notice_timer);
        }
        refresh_ui(hwnd, state);
        return true;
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
        case WM_GETMINMAXINFO: {
            // 缩到紧凑布局后，仍给 F1 帮助保留完整的按键说明。
            auto* size = reinterpret_cast<MINMAXINFO*>(lp);
            size->ptMinTrackSize = {450, 340};
            return 0;
        }
        case WM_SETCURSOR: {
            POINT point{};
            if (LOWORD(lp) == HTCLIENT && state->hud && !state->help &&
                GetCursorPos(&point) && ScreenToClient(hwnd, &point) && state->overlay.hit_test(point)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
            if (state->help) return 0;
            if (msg == WM_LBUTTONDOWN && state->hud && state->drag == Drag::None &&
                select_view(hwnd, *state, state->overlay.hit_test(client_point(lp)))) return 0;
            stop_motion(hwnd, *state);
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
            state->input.shift(false);
            stop_motion(hwnd, *state);
            end_drag(hwnd, *state);
            end_scroll(hwnd, *state);
            break;
        case WM_MOUSEWHEEL:
            if (state->help) return 0;
            stop_motion(hwnd, *state);
            // 高精度滚轮可以一次不足一格。连续滚动会重启同一个计时器。
            if (GET_WHEEL_DELTA_WPARAM(wp) == 0) return 0;
            state->camera.zoom(double(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
            state->scrolling = SetTimer(hwnd, wheel_timer, wheel_idle_ms, nullptr) != 0;
            state->dirty = true;
            return 0;
        case WM_TIMER:
            if (wp == camera_timer) {
                if (state->input.active()) {
                    state->input.tick(Clock::now(), state->camera, client_height(hwnd));
                    state->dirty = true;
                }
                return 0;
            }
            if (wp == notice_timer) {
                KillTimer(hwnd, notice_timer);
                state->notice.clear();
                refresh_ui(hwnd, *state);
                return 0;
            }
            if (wp == idle_timer) {
                // 停止交互后只刷新标题和操作栏，不为统计额外渲染。
                KillTimer(hwnd, idle_timer);
                state->rate.reset();
                refresh_ui(hwnd, *state);
                return 0;
            }
            if (wp == wheel_timer) {
                end_scroll(hwnd, *state);
                return 0;
            }
            break;
        case WM_ENTERSIZEMOVE:
            stop_motion(hwnd, *state);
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
            if (wp == SIZE_MINIMIZED) stop_motion(hwnd, *state);
            state->dirty = wp != SIZE_MINIMIZED;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client{};
            GetClientRect(hwnd, &client);
            if (!IsRectEmpty(&ps.rcPaint)) {
                const OverlayInfo info{state->model_name, state->debug, state->input,
                    state->context.stats(), state->notice, state->rate.fps(), state->display_ms,
                    state->hud, state->show_profile, state->help};
                state->overlay.paint(dc, client.right, client.bottom, GetDpiForWindow(hwnd), state->frame, info);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_KEYUP: {
            if (wp == VK_SHIFT) {
                state->input.shift(false);
                if (state->input.active()) refresh_ui(hwnd, *state);
                return 0;
            }
            const Key key = camera_key(wp);
            if (state->input.pressed(key)) {
                state->input.up(key);
                sync_motion(hwnd, *state);
                return 0;
            }
            break;
        }
        case WM_KEYDOWN: {
            // 第 30 位表示按键原本已按下。跳过自动重复，避免开关抖动和连续写盘。
            if (lp & (1L << 30)) return 0;
            if (wp == VK_SHIFT) {
                state->input.shift(true);
                if (state->input.active()) refresh_ui(hwnd, *state);
                return 0;
            }
            if (wp == VK_F1 || (wp == VK_ESCAPE && state->help)) {
                end_drag(hwnd, *state);
                end_scroll(hwnd, *state);
                stop_motion(hwnd, *state);
                state->help = !state->help;
                refresh_ui(hwnd, *state);
                return 0;
            }
            if (state->help) return 0;
            if (wp == VK_F11 || (wp == VK_ESCAPE && state->fullscreen)) {
                toggle_fullscreen(hwnd, *state);
                return 0;
            }
            if (wp == VK_F12) {
                state->save_requested = true;
                return 0;
            }
            if (wp == 'P' || wp == 'H') {
                // 只刷新显示层，切换帮助、统计和纯画面都不需要重新绘制场景。
                if (wp == 'P') state->show_profile = !state->show_profile;
                else state->hud = !state->hud;
                refresh_ui(hwnd, *state);
                return 0;
            }
            if (wp == VK_SPACE) {
                end_drag(hwnd, *state);
                end_scroll(hwnd, *state);
                state->input.toggle_auto(Clock::now());
                sync_motion(hwnd, *state);
                return 0;
            }
            const Key key = camera_key(wp);
            if (key != Key::Count) {
                state->input.down(key, Clock::now(), state->camera, client_height(hwnd));
                sync_motion(hwnd, *state);
                return 0;
            }
            const unsigned code = static_cast<unsigned>(wp >= VK_NUMPAD1 && wp <= VK_NUMPAD7
                ? '1' + wp - VK_NUMPAD1 : wp);
            if (select_view(hwnd, *state, code)) return 0;
            if (wp == 'R') {
                stop_motion(hwnd, *state);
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
        }
        case WM_DESTROY:
            KillTimer(hwnd, idle_timer);
            KillTimer(hwnd, camera_timer);
            KillTimer(hwnd, notice_timer);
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

        // 拖动、滚动、按键和自动环绕共用低分辨率预览。停止后补一帧清晰图。
        const bool interacting = state.drag != Drag::None || state.scrolling || state.input.active();
        const double limit = interacting ? 640.0 : 1600.0;
        const double scale = std::min(1.0, limit / std::max(w, h));
        opt.width = std::max(1L, std::lround(w * scale));
        opt.height = std::max(1L, std::lround(h * scale));

        // opt 的模式和相机仍对应上一帧。先比较，再写回，避免把新模式误判为缓存命中。
        const RenderSettings settings = state.debug.settings();
        const bool same_pass = settings == RenderSettings{opt.mode, opt.normal_map, opt.shadow} &&
            opt.width == state.frame.width() && opt.height == state.frame.height();
        if (same_pass &&
            same_point(opt.eye, state.camera.eye()) && same_point(opt.center, state.camera.center()))
            return;
        if (!same_pass) state.rate.reset();
        settings.apply(opt);
        opt.eye = state.camera.eye();
        opt.center = state.camera.center();
        // 工作区里的图像原地更新。必须用引用接收，按值接收会复制整张图。
        const auto& image = scene.render(opt, state.context);
        const auto display_start = Clock::now();
        state.frame.set(image);
        InvalidateRect(hwnd, nullptr, FALSE);
        UpdateWindow(hwnd); // 持续移动时及时显示本帧，避免 WM_PAINT 一直排在输入之后。
        // 显示计时包含行补齐和同步 GDI 提交，不含截图写盘、等待输入或显示器扫描。
        const auto presented = Clock::now();
        state.display_ms = std::chrono::duration<double, std::milli>(presented - display_start).count();
        state.rate.presented(presented);
        if (!SetTimer(hwnd, idle_timer, stats_idle_ms, nullptr)) state.rate.reset();
        state.title_dirty = true;
    }

    [[noreturn]] void window_error(const char* function) {
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), function);
    }
}

int run_preview(const Scene& scene, RenderOptions options, const std::wstring& model_name) {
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
    WindowState state{OrbitCamera(options.eye, options.center, options.fov), RenderDebug(scene, options)};
    state.model_name = model_name;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"TinyRenderer", style,
                                CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, &state);
    if (!hwnd) window_error("CreateWindowExW");

    // state 必须活到最后一条窗口消息处理完，包括渲染报错而提前退出的情况。
    try {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        MSG msg{};
        while (msg.message != WM_QUIT) {
            render_if_needed(hwnd, state, scene, options);
            // 同一批输入里可以先切换视图再截图。先交付目标帧，再处理文件。
            if (state.save_requested && state.frame.width() > 0 && !state.dirty) {
                state.save_requested = false;
                save_frame(hwnd, state);
            }
            if (state.title_dirty) {
                state.title_dirty = false;
                update_title(hwnd, state);
            }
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
                if (state.save_requested || count == max_batch ||
                    !PeekMessageW(&next, nullptr, 0, 0, PM_REMOVE)) break;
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
