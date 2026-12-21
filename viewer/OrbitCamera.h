#pragma once

#include "geometry.h"

// 与 Renderer::camera_matrices 共用右手系和世界 +Y 上方向。输入单位是客户区像素，
// 与窗口系统、内部渲染分辨率无关。初始视线不能和 +Y 平行。
class OrbitCamera {
public:
    OrbitCamera(vec3 eye, vec3 center, double vertical_fov_degrees);

    const vec3& eye() const { return eye_; }
    const vec3& center() const { return center_; }

    void rotate(double dx, double dy, int client_height);
    void pan(double dx, double dy, int client_height);
    void zoom(double wheel_steps);
    void reset();

private:
    const vec3 initial_eye_;
    const vec3 initial_center_;
    const double tan_half_fov_;
    vec3 eye_;
    vec3 center_;
};
