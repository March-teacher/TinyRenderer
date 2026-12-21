#pragma once

#include "render_options.h"
#include <algorithm>
#include <cmath>
#include <optional>

// 调试按键只覆盖这三个字段，其他参数沿用启动时的场景预设。
struct RenderSettings {
    ShaderMode mode;
    bool normal_map;
    bool shadow;

    bool operator==(const RenderSettings&) const = default;
    void apply(FrameRequest& opt) const {
        opt.mode = mode;
        opt.normal_map = normal_map;
        opt.shadow = shadow;
    }
};

// 窗口层已过滤最小化和零尺寸。按长边限制分辨率，小窗口保持原尺寸。
// 每帧从相同的启动参数出发，交互降采样和调试视图都不会污染下一帧的默认值。
inline FrameRequest make_preview_request(FrameRequest defaults, const RenderSettings& settings,
                                         const vec3& eye, const vec3& center, int w, int h, bool interacting) {
    const double limit = interacting ? 640.0 : 1600.0;
    const double scale = std::min(1.0, limit / std::max(w, h));
    defaults.width = static_cast<int>(std::max(1L, std::lround(w * scale)));
    defaults.height = static_cast<int>(std::max(1L, std::lround(h * scale)));
    settings.apply(defaults);
    defaults.eye = eye;
    defaults.center = center;
    return defaults;
}

enum class FrameChange { Reuse, CameraMotion, ResetStats };

// 一次预览会话使用固定场景。只有与已显示帧完全相同的请求才允许跳过渲染。
// 连续移动相机时保留帧率窗口。分辨率、视图或光照条件变化时重新开始统计。
inline FrameChange compare_preview_request(const std::optional<FrameRequest>& displayed,
                                           const FrameRequest& next) {
    if (!displayed) return FrameChange::ResetStats;
    if (*displayed == next) return FrameChange::Reuse;
    auto moved = *displayed;
    moved.eye = next.eye;
    moved.center = next.center;
    return moved == next ? FrameChange::CameraMotion : FrameChange::ResetStats;
}
