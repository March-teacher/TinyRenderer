#pragma once

#include "render_options.h"

// 两个入口共用默认素材和材质预设，分辨率与采样倍率由各自的输出方式决定。
inline constexpr char default_model_path[] = "obj/luotianyi/luotianyi.obj";

inline void apply_mmd_preset(FrameRequest& opt) {
    // OBJ 无法保留 MMD 的 Toon 材质。提高环境光并显示双面薄片，保留发片和飘带。
    opt.ambient = 0.62;
    opt.spec    = false;
    opt.shadow  = false;
    opt.cull    = false;
}
