#include "pass_matrices.h"

#include <cmath>
#include <stdexcept>

namespace {
    // 只在构造一趟矩阵时校验，不给每个顶点增加检查。零向量直接归一化会污染后续整帧。
    vec3 camera_axis(const vec3& direction) {
        const double length = norm(direction);
        if (!(length > 0) || !std::isfinite(length))
            throw std::invalid_argument("Camera direction and up must be finite, nonzero and nonparallel");
        return direction / length;
    }

    mat<4, 4> finite_matrix(const mat<4, 4>& m) {
        for (const auto& row : m.rows)
            for (int i = 0; i < 4; ++i)
                if (!std::isfinite(row[i]))
                    throw std::invalid_argument("Non-finite camera or projection matrix");
        return m;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 观察矩阵
//
// 思路：先在世界空间里为相机建立一组标准正交基 (x, y, z)，其中 z 指向相机"背后"（因为约定相机沿 -z 看）。
// 这组基构成的旋转矩阵 R 能把世界方向转换到相机方向；由于 R 是正交矩阵，其逆等于转置，所以直接把基向量按行摆放就得到了 R⁻¹。再左乘一个把 eye 平移到原点的矩阵即可。
// ─────────────────────────────────────────────────────────────────────────────
mat<4, 4> lookat(const vec3& eye, const vec3& center, const vec3& up) {
    const vec3 z = camera_axis(eye - center); // 视线的反方向
    const vec3 right = cross(up, z);
    // 用夹角判断共线，避免把放大或缩小 up 误当作改变相机方向。
    if (!(norm(right) > 1e-12 * norm(up)))
        throw std::invalid_argument("Camera up is parallel to the viewing direction");
    const vec3 x = camera_axis(right);
    const vec3 y = camera_axis(cross(z, x));

    mat<4, 4> rotation_inv = mat<4, 4>::identity();
    mat<4, 4> translation  = mat<4, 4>::identity();
    for (int i = 0; i < 3; i++) {
        rotation_inv[0][i] = x[i];                 // 按行摆放 = 转置 = 求逆
        rotation_inv[1][i] = y[i];
        rotation_inv[2][i] = z[i];
        translation[i][3]  = -eye[i];              // 把相机位置搬到原点
    }
    return finite_matrix(rotation_inv * translation); // 先平移后旋转
}

// ─────────────────────────────────────────────────────────────────────────────
// 透视投影矩阵
//
// 关键在第四行 (0,0,-1,0)：它把观察空间的 -z（深度）搬进齐次坐标的 w 分量。
// 之后光栅化阶段做的"除以 w"，就等于"除以深度"，这正是近大远小的来源。
// 第三行则把 z 重新映射到 NDC 的 [-1,1]，好让深度缓冲有固定的取值范围。
// ─────────────────────────────────────────────────────────────────────────────
mat<4, 4> perspective(const double fov_deg, const double aspect,
                      const double znear, const double zfar) {
    if (!(fov_deg > 0 && fov_deg < 180 && aspect > 0 && std::isfinite(aspect) &&
          znear > 0 && zfar > znear && std::isfinite(zfar)))
        throw std::invalid_argument("Invalid perspective frustum");
    const double f = 1.0 / std::tan(fov_deg * 3.14159265358979323846 / 360.0); // cot(fov/2)

    mat<4, 4> p;                                   // 全零起步，只填非零项
    p[0][0] = f / aspect;
    p[1][1] = f;
    p[2][2] = (zfar + znear) / (znear - zfar);
    p[2][3] = 2.0 * zfar * znear / (znear - zfar);
    p[3][2] = -1.0;                                // w' = -z_view，即 w' = 到相机的距离
    return finite_matrix(p);
}

// ─────────────────────────────────────────────────────────────────────────────
// 正交投影矩阵
//
// 没有"除以深度"这一步（w 恒为 1），所以物体不会近大远小。
// 平行光的阴影贴图必须用它：平行光的光线本来就互相平行，没有汇聚点。
// ─────────────────────────────────────────────────────────────────────────────
mat<4, 4> orthographic(const double half_height, const double aspect,
                       const double znear, const double zfar) {
    if (!(half_height > 0 && aspect > 0 && std::isfinite(half_height * aspect) &&
          zfar > znear && std::isfinite(zfar - znear)))
        throw std::invalid_argument("Invalid orthographic frustum");
    mat<4, 4> p = mat<4, 4>::identity();
    p[0][0] = 1.0 / (half_height * aspect);
    p[1][1] = 1.0 / half_height;
    p[2][2] = -2.0 / (zfar - znear);
    p[2][3] = -(zfar + znear) / (zfar - znear);
    return finite_matrix(p);
}

// ─────────────────────────────────────────────────────────────────────────────
// 视口变换
//
// NDC 的 [-1,1] 是个"分辨率无关"的中间表示；这一步才把它落到具体像素上。
// z 分量顺带从 [-1,1] 压到 [0,1]，与深度缓冲的取值约定对齐。
// ─────────────────────────────────────────────────────────────────────────────
mat<4, 4> viewport(const int x, const int y, const int w, const int h) {
    if (w <= 0 || h <= 0) throw std::invalid_argument("Invalid viewport dimensions");
    mat<4, 4> m = mat<4, 4>::identity();
    m[0][0] = w / 2.0;  m[0][3] = x + w / 2.0;
    m[1][1] = h / 2.0;  m[1][3] = y + h / 2.0;
    m[2][2] = 0.5;      m[2][3] = 0.5;
    return m;
}
