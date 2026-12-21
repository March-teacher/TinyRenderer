#pragma once
#include "CameraInput.h"
#include "PreviewFrame.h"
#include "RenderDebug.h"
#include "render_context.h"
#include <string>
#include <utility>
#include <vector>

// 只借用窗口和渲染器的状态。显示层不修改渲染目标，F12 始终能取得原始像素。
struct OverlayInfo {
    const std::wstring& model;
    const RenderDebug& debug;
    const CameraInput& input;
    const RenderStats& stats;
    const std::wstring& notice;
    double fps, display_ms;
    bool visible, profile, help;
};

class PreviewOverlay {
    HDC buffer_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_ = nullptr;
    int width_ = 0, height_ = 0;
    // 缓存上一次实际画出的按钮，避免命中测试重复推算 DPI 和窄窗口布局。
    std::vector<std::pair<RECT, unsigned>> buttons_;
    void release();
public:
    PreviewOverlay() = default;
    ~PreviewOverlay() { release(); }
    PreviewOverlay(const PreviewOverlay&) = delete;
    PreviewOverlay& operator=(const PreviewOverlay&) = delete;

    void paint(HDC dc, int w, int h, UINT dpi, const PreviewFrame& frame, const OverlayInfo& info);
    unsigned hit_test(POINT point) const;
};
