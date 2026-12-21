#pragma once

#include "geometry.h"

// 一趟绘制只读一份变换。主相机和光源可以同时存在，创建其中一份不会改变另一份。
// 顶点阶段保留齐次 w，裁剪完成后才由实体或线框管线做透视除法和视口变换。
struct PassMatrices {
    mat<4, 4> view       = mat<4, 4>::identity(); // 世界 → 观察
    mat<4, 4> projection = mat<4, 4>::identity(); // 观察 → 裁剪
    mat<4, 4> viewport   = mat<4, 4>::identity(); // NDC → 屏幕

    vec4 clip(const vec3& world) const {
        // 保留两次矩阵乘向量的求值顺序，避免预乘矩阵改变边界像素的舍入。
        return projection * (view * embed<4>(world, 1.0));
    }
};

// 以下函数只返回矩阵值。无法定义坐标系或投影范围时抛出 std::invalid_argument。
// 构造观察矩阵：把相机搬到原点、让它沿 -z 方向看向 center。
// up 只用来确定"哪边是上"，不需要严格垂直于视线方向。
[[nodiscard]] mat<4, 4> lookat(const vec3& eye, const vec3& center, const vec3& up);

// 透视投影：近大远小。fov_deg 是垂直视场角（度），aspect = 宽/高。
// znear/zfar 是近远裁剪面到相机的距离，均取正值。
[[nodiscard]] mat<4, 4> perspective(double fov_deg, double aspect, double znear, double zfar);

// 正交投影：平行光没有"投影中心"，做阴影贴图时必须用它，
// 否则阴影会像被一个点光源投出来一样发散。
// half_height 是可视范围的半高，可视半宽 = half_height * aspect。
[[nodiscard]] mat<4, 4> orthographic(double half_height, double aspect, double znear, double zfar);

// 视口变换：把 NDC 的 [-1,1]² 映射到 [x, x+w] × [y, y+h] 像素范围，
// 同时把 NDC 的 z ∈ [-1,1] 映射到深度缓冲惯用的 [0,1]。
[[nodiscard]] mat<4, 4> viewport(int x, int y, int w, int h);
