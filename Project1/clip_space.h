#pragma once

#include "geometry.h"
#include <algorithm>
#include <array>
#include <cmath>

// 实体和线框共享同一套齐次半空间。这里不做透视除法，允许输入点在相机后面。
namespace clip_space {
    struct Plane {
        int axis;   // x、y、z 分别对应 0、1、2
        int sign;   // 下界用 +1，上界用 -1

        double distance(const vec4& p) const {
            return p.w + sign * p[axis]; // d >= 0 保留，包括恰好落在面上的端点
        }
    };

    // -w <= x,y,z <= w。固定处理顺序，让同一条边在不同三角形中经历相同的运算。
    inline constexpr std::array<Plane, 6> planes{{
        {2, 1}, {2, -1},  // 近、远
        {0, 1}, {0, -1},  // 左、右
        {1, 1}, {1, -1}   // 下、上
    }};

    inline bool finite(const vec4& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w);
    }

    struct Intersection {
        vec4 pos;
        double inside_weight, outside_weight;
    };

    // 固定由内向外求交。相邻面反向遍历共享边时，端点顺序和舍入结果仍然相同。
    // 两个权重分别求值，避免 t 很接近 1 时用 1-t 丢掉较小的贡献。
    inline Intersection intersect(Plane plane, const vec4& inside, const vec4& outside,
                                  double d_in, double d_out) {
        const double scale = std::max(d_in, -d_out);
        const double a = -d_out / scale, b = d_in / scale;
        const double wa = a / (a + b), wb = b / (a + b);
        vec4 pos = inside * wa + outside * wb;
        // 交点精确贴回当前面，防止再次分类或透视除法时越过边界。
        pos[plane.axis] = -plane.sign * pos.w;
        return {pos, wa, wb};
    }
}
