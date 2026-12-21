#pragma once

#include <memory>
#include "geometry.h"
#include "render_target.h"

struct SceneGeometryVersion;

enum class ShadowStatus { Disabled, Rebuilt, Reused };

// 分段计时只覆盖 CPU 渲染。窗口补行和 GDI 提交由显示层单独测量。
struct RenderStats {
    ShadowStatus shadow = ShadowStatus::Disabled;
    int shadow_size = 0;
    double shadow_ms = 0;
    double main_ms = 0;
    double post_ms = 0;
    double total_ms() const { return shadow_ms + main_ms + post_ms; }
};

// 一个连续渲染会话持有一份工作区。同一工作区不可并发写入，也不可在写入时读旧帧。
// 相机和光源的目标各自保留峰值容量，下一帧会覆盖借出的像素。
// 场景版本只标识几何，不持有模型。即使在同一地址构造另一个 Scene 也不会误命中。
class RenderContext {
    friend class Renderer;
    struct ShadowCache {
        std::shared_ptr<const SceneGeometryVersion> geometry;
        vec3 direction;
        mat<4, 4> matrix;
        RenderTarget target;
    } shadow_;
    RenderTarget main_;
    TGAImage resolved_;   // SSAA 降采样后的最终帧
    TGAImage depth_rgb_;  // 请求额外深度图时的临时图
    RenderStats stats_;

public:
    RenderContext() = default;
    RenderContext(const RenderContext&) = delete;
    RenderContext& operator=(const RenderContext&) = delete;
    const RenderStats& stats() const { return stats_; }
};
