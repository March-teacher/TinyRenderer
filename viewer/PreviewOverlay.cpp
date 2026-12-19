#include "PreviewOverlay.h"
#include "PreviewWindow.h"
#include <array>
#include <cwchar>
#include <iterator>

namespace {
    constexpr COLORREF ink = RGB(15, 20, 26);
    constexpr COLORREF panel = RGB(26, 33, 41);
    constexpr COLORREF line = RGB(52, 62, 72);
    constexpr COLORREF text = RGB(235, 241, 247);
    constexpr COLORREF muted = RGB(164, 179, 193);
    constexpr COLORREF mint = RGB(99, 226, 193);
    constexpr COLORREF selected = RGB(25, 59, 57);

    std::wstring wide(const char* utf8) {
        const int size = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
        if (!size) return {};
        std::wstring out(size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out.data(), size);
        out.pop_back();
        return out;
    }

    std::wstring decimal(double value) {
        wchar_t str[40]{};
        std::swprintf(str, std::size(str), L"%.1f", value);
        return str;
    }

    // 所有尺寸使用同一套逻辑坐标。窗口较小时优先折叠次要信息。
    class Canvas {
        HDC dc;
        std::vector<std::pair<RECT, unsigned>>& buttons;
        double scale;
        HFONT regular, bold, small;
        int saved;
        HFONT font(int height, int weight) const {
            return CreateFontW(-px(height), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH, L"Microsoft YaHei UI");
        }

    public:
        int px(int x) const { return static_cast<int>(std::lround(x * scale)); }
        int w, h;

        Canvas(HDC target, int width, int height, double factor,
               std::vector<std::pair<RECT, unsigned>>& controls)
            : dc(target), buttons(controls), scale(factor), regular(font(13, FW_NORMAL)),
              bold(font(14, FW_SEMIBOLD)), small(font(12, FW_NORMAL)),
              saved(SaveDC(target)), w(static_cast<int>(width / factor)), h(static_cast<int>(height / factor)) {
            SetBkMode(dc, TRANSPARENT);
        }
        ~Canvas() {
            RestoreDC(dc, saved);
            DeleteObject(regular);
            DeleteObject(bold);
            DeleteObject(small);
        }
        enum Style { Body, Emphasis, Fine };
        void button(int x, int y, int width, int height, unsigned key) {
            buttons.emplace_back(RECT{px(x), px(y), px(x + width), px(y + height)}, key);
        }
        void label(int x, int y, int width, int height, const std::wstring& value,
                   COLORREF color = text, Style style = Body, UINT align = DT_LEFT) {
            if (width <= 0 || height <= 0) return;
            RECT rect{px(x), px(y), px(x + width), px(y + height)};
            SelectObject(dc, style == Emphasis ? bold : style == Fine ? small : regular);
            SetTextColor(dc, color);
            DrawTextW(dc, value.c_str(), -1, &rect, align | DT_SINGLELINE | DT_VCENTER |
                      DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        void box(int x, int y, int width, int height, COLORREF color) const {
            RECT rect{px(x), px(y), px(x + width), px(y + height)};
            SetDCBrushColor(dc, color);
            FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        void key(int x, int y, int width, const std::wstring& value, bool on = false) {
            box(x, y, width, 20, on ? mint : line);
            label(x, y, width, 20, value, on ? ink : text, Fine, DT_CENTER);
        }
        void logo(int x, int y) const {
            // 等轴测小立方体作为预览器标识。
            POINT points[] = {{0,5},{9,0},{18,5},{18,15},{9,20},{0,15},{0,5},
                              {9,10},{18,5},{9,10},{9,20}};
            for (POINT& p : points) { p.x = px(x + p.x); p.y = px(y + p.y); }
            SelectObject(dc, GetStockObject(DC_PEN));
            SetDCPenColor(dc, mint);
            Polyline(dc, points, static_cast<int>(std::size(points)));
        }
    };

    void help_panel(Canvas& c) {
        const int width = std::min(504, c.w - 24);
        const int row = std::min(31, (c.h - 80) / static_cast<int>(std::size(preview_help)));
        const int height = row * static_cast<int>(std::size(preview_help)) + 56;
        const int left = (c.w - width) / 2, top = (c.h - height) / 2;
        c.box(left - 1, top - 1, width + 2, height + 2, line);
        c.box(left, top, width, height, ink);
        c.box(left, top, width, 2, mint);
        c.label(left + 16, top, width - 120, 44, L"键盘与鼠标", mint, Canvas::Emphasis);
        c.label(left, top, width - 16, 44, L"F1 / Esc  收起", muted, Canvas::Fine, DT_RIGHT);
        int y = top + 44;
        for (const auto& item : preview_help) {
            const int column = std::min(131, width / 3);
            c.box(left + 12, y, width - 24, 1, line);
            c.label(left + 16, y, column - 12, row, wide(item.keys), mint, Canvas::Fine);
            c.label(left + column + 6, y, width - column - 18, row, wide(item.action), text,
                    width >= 460 ? Canvas::Body : Canvas::Fine);
            y += row;
        }
    }

    std::wstring motion(const CameraInput& input) {
        using Key = CameraInput::Key;
        if (input.automatic()) return L"自动环绕   ·   Space 暂停";
        if (!input.active()) return {};
        std::wstring keys = input.accelerated() ? L"Shift  " : L"";
        constexpr std::array labels{L"←", L"→", L"↑", L"↓", L"A", L"D", L"Q", L"E",
                                    L"W", L"S", L"+", L"−"};
        static_assert(labels.size() == static_cast<unsigned>(Key::Count));
        for (unsigned i = 0; i < labels.size(); ++i)
            if (input.pressed(static_cast<Key>(i))) keys += std::wstring(labels[i]) + L"  ";
        return keys + (input.accelerated() ? L"·  加速" : L"·  移动中");
    }

    void header(Canvas& c, const PreviewFrame& frame, const OverlayInfo& info) {
        const int height = std::clamp(c.h * 7 / 100, 23, 39);
        c.box(0, 0, c.w + 1, height, ink);
        c.box(0, height - 1, c.w + 1, 1, line);
        c.logo(15, (height - 20) / 2);
        c.label(43, 0, 112, height, L"TinyRenderer", text, Canvas::Emphasis);
        const std::wstring metrics = decimal(info.stats.total_ms()) + L" ms    " +
            (info.fps > 0 ? decimal(info.fps) : L"—") + L" FPS";
        if (c.w >= 410) c.label(c.w - 185, 0, 169, height, metrics, mint, Canvas::Body, DT_RIGHT);
        const int end = c.w >= 410 ? c.w - 179 : c.w - 12;
        if (c.w >= 680) {
            const auto resolution = std::to_wstring(frame.width()) + L" × " + std::to_wstring(frame.height());
            c.label(end - 228, 0, 225, height, std::to_wstring(info.debug.triangles()) +
                    L" tris     " + resolution, muted, Canvas::Fine, DT_RIGHT);
        }
        c.label(160, 0, end - 160 - (c.w >= 680 ? 245 : 0), height, info.model, muted);
        if (info.profile && c.h >= 280 && c.w >= 375) {
            const int x = c.w - 205;
            c.box(x, 53, 191, 136, panel);
            const auto& s = info.stats;
            std::wstring shadow = L"阴影关闭";
            if (s.shadow != ShadowStatus::Disabled)
                shadow = std::wstring(s.shadow == ShadowStatus::Reused ? L"命中  " : L"重建  ") +
                         std::to_wstring(s.shadow_size) + L"²";
            c.label(x + 12, 57, 72, 31, L"耗时 / ms", muted, Canvas::Fine);
            c.label(x + 82, 57, 97, 31, shadow, mint, Canvas::Fine, DT_RIGHT);
            c.box(x + 12, 87, 167, 1, line);
            const double values[] = {s.shadow_ms, s.main_ms, s.post_ms, info.display_ms};
            const wchar_t* labels[] = {L"阴影", L"主趟", L"后处理", L"显示"};
            const double total = s.total_ms() + info.display_ms;
            for (int i = 0; i < 4; ++i) {
                const int y = 92 + 23 * i;
                c.label(x + 12, y, 46, 22, labels[i], muted, Canvas::Fine);
                c.box(x + 60, y + 10, 62, 3, line);
                if (total > 0) c.box(x + 60, y + 10, static_cast<int>(62 * values[i] / total), 3, mint);
                c.label(x + 123, y, 56, 22, decimal(values[i]), text, Canvas::Fine, DT_RIGHT);
            }
        }
    }

    void toolbar(Canvas& c, const OverlayInfo& info) {
        constexpr ShaderMode modes[] = {ShaderMode::Wire, ShaderMode::Flat, ShaderMode::Gouraud,
            ShaderMode::Phong, ShaderMode::Depth, ShaderMode::UV, ShaderMode::Normal};
        constexpr const wchar_t* names[] = {L"线框", L"Flat", L"Gouraud", L"Phong", L"深度", L"UV", L"法线"};
        const auto settings = info.debug.settings();
        // 竖排为画面中央留出完整高度。小窗口改为单行标签，保留全部视图入口。
        const bool vertical = c.w >= 620 && c.h >= 410;
        const int footer_height = std::clamp(c.h / 16, 20, 34);
        const int footer = c.h - footer_height;
        c.box(0, footer, c.w + 1, footer_height + 1, ink);
        c.box(0, footer, c.w + 1, 1, line);
        if (vertical) {
            c.box(14, 53, 128, 7 * 32 + 8, panel);
            c.box(25, 53 + 4 * 32 + 4, 106, 1, line);
        }
        for (int i = 0; i < 7; ++i) {
            const int x = vertical ? 14 : i * c.w / 7;
            const int y = vertical ? 53 + i * 32 + (i >= 4 ? 8 : 0) : footer;
            const int width = vertical ? 128 : (i + 1) * c.w / 7 - x;
            const int height = vertical ? 32 : footer_height;
            const bool on = modes[i] == settings.mode;
            c.button(x, y, width, height, '1' + i);
            if (on) {
                c.box(x, y, width, height, selected);
                c.box(x, y, vertical ? 3 : width, vertical ? height : 2, mint);
            }
            const auto key = std::to_wstring(i + 1);
            if (width >= 98) {
                const int start = vertical ? x + 12 : x + (width - 82) / 2;
                c.key(start, y + (height - 20) / 2, 21, key, on);
                c.label(start + 30, y, 64, height, names[i],
                        on ? mint : info.debug.triangles() ? text : muted);
            } else {
                c.label(x, y, width, height, width >= 67 ? key + L" " + names[i] : key,
                        on ? mint : muted, Canvas::Fine, DT_CENTER);
            }
        }
        if (settings.mode == ShaderMode::Phong && c.h >= 280) {
            const int y = vertical ? 295 : 53;
            c.box(14, y, 128, 62, panel);
            c.button(14, y, 128, 31, 'N');
            c.button(14, y + 31, 128, 31, 'L');
            c.key(26, y + 6, 21, L"N", settings.normal_map);
            c.key(26, y + 37, 21, L"L", settings.shadow);
            c.label(56, y + 6, 84, 20, !info.debug.has_normal_map() ? L"无贴图" :
                    settings.normal_map ? L"法线贴图 开" : L"法线贴图 关",
                    settings.normal_map ? text : muted, Canvas::Fine);
            c.label(56, y + 37, 84, 20, settings.shadow ? L"阴影 开" : L"阴影 关",
                    settings.shadow ? text : muted, Canvas::Fine);
        }
        if (!vertical) return;
        const auto moving = motion(info.input);
        const auto guide = c.w >= 760 ? L"W S  推拉     A D  横移     Q E  升降     方向键  环绕     Space  自动环绕"
                                     : L"WASD  移动     方向键  环绕     Space  自动环绕";
        c.label(16, footer, c.w - 256, footer_height, moving.empty() ? guide : moving,
                moving.empty() ? muted : mint, Canvas::Fine);
        c.label(0, footer, c.w - 16, footer_height, L"R  复位     P  计时     H  隐藏     F1  帮助", muted, Canvas::Fine, DT_RIGHT);
    }
}

void PreviewOverlay::release() {
    if (previous_) SelectObject(buffer_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (buffer_) DeleteDC(buffer_);
    previous_ = nullptr;
    bitmap_ = nullptr;
    buffer_ = nullptr;
}

unsigned PreviewOverlay::hit_test(POINT point) const {
    for (const auto& [bounds, key] : buttons_)
        if (PtInRect(&bounds, point)) return key;
    return 0;
}

void PreviewOverlay::paint(HDC dc, int w, int h, UINT dpi, const PreviewFrame& frame, const OverlayInfo& info) {
    buttons_.clear();
    if (w <= 0 || h <= 0) return;
    if ((!info.visible && !info.help) || w < 220 || h < 135 || !frame.width()) {
        frame.paint(dc, w, h);
        return;
    }
    // 先在内存 DC 合成，再一次性提交。补画操作栏时不会把没有文字的底图闪给用户。
    if (!buffer_ || w != width_ || h != height_) {
        release();
        buffer_ = CreateCompatibleDC(dc);
        if (buffer_) bitmap_ = CreateCompatibleBitmap(dc, w, h);
        if (bitmap_) previous_ = SelectObject(buffer_, bitmap_);
        if (!previous_) {
            release();
            frame.paint(dc, w, h);
            return;
        }
        width_ = w;
        height_ = h;
    }
    frame.paint(buffer_, w, h);
    const double factor = std::clamp(std::min({dpi / 96.0, w / 820.0, h / 555.0}), 0.85, 2.0);
    {
        Canvas canvas(buffer_, w, h, factor, buttons_);
        if (info.visible && !info.help) {
            header(canvas, frame, info);
            toolbar(canvas, info);
        }
        if (info.help) help_panel(canvas);
        else if (!info.notice.empty()) {
            const int width = std::min(canvas.w - 20, 380);
            const int x = (canvas.w - width) / 2, y = canvas.h - 78;
            canvas.box(x, y, width, 32, panel);
            canvas.box(x, y, 3, 32, mint);
            canvas.label(x + 8, y, width - 16, 32, info.notice, text, Canvas::Body, DT_CENTER);
        }
    }
    BitBlt(dc, 0, 0, w, h, buffer_, 0, 0, SRCCOPY);
}
