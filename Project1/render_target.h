#pragma once

#include <vector>
#include "tgaimage.h"

// ─────────────────────────────────────────────────────────────────────────────
// 渲染目标：颜色缓冲 + 深度缓冲
//
// 深度约定：值越小越靠近相机；初值 kFarDepth（1e30）表示"什么都没画"。
// ─────────────────────────────────────────────────────────────────────────────
struct RenderTarget {
    static constexpr double kFarDepth = 1e30;

    TGAImage            color;
    std::vector<double> depth;
    int w = 0, h = 0;

    RenderTarget() = default;
    RenderTarget(int width, int height, TGAColor background = {});
    // 主相机每帧清颜色和深度。光源只需要深度，不分配或写入颜色附件。
    void reset(int width, int height, TGAColor background = {});
    void reset_depth_only(int width, int height);

    // 深度缓冲是否被写过（用于判断像素是背景还是几何体）
    bool covered(int x, int y) const {
        return depth[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * w] < kFarDepth;
    }
};
