#include "OrbitCamera.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
    constexpr double pi = std::numbers::pi;
    // 距离采用 Scene::prepare 归一化后的世界单位。允许进入模型内部观察细节。
    constexpr double min_radius = 0.2;
    constexpr double max_radius = 50.0;
    constexpr double max_pitch = 89.0 * pi / 180.0;
}

OrbitCamera::OrbitCamera(vec3 eye, vec3 center, double vertical_fov_degrees)
    : initial_eye_(eye), initial_center_(center),
      tan_half_fov_(std::tan(vertical_fov_degrees * pi / 360.0)),
      eye_(eye), center_(center) {}

void OrbitCamera::rotate(double dx, double dy, int client_height) {
    if (client_height <= 0 || (dx == 0 && dy == 0)) return;

    // 仅在环绕时转成球坐标。偏航从 +Z 向 +X 量，向上拖动时屏幕 dy 为负。
    const vec3 offset = eye_ - center_;
    const double radius = norm(offset);
    const double radians_per_pixel = pi / client_height;
    const double yaw = std::atan2(offset.x, offset.z) + dx * radians_per_pixel;
    const double pitch = std::atan2(offset.y, std::hypot(offset.x, offset.z));
    // 极点处 lookat 的 cross(up, z) 会退化，保留 1 度余量。
    const double next_pitch = std::clamp(pitch - dy * radians_per_pixel, -max_pitch, max_pitch);
    const double horizontal = radius * std::cos(next_pitch);
    eye_ = center_ + vec3{horizontal * std::sin(yaw), radius * std::sin(next_pitch),
                          horizontal * std::cos(yaw)};
}

void OrbitCamera::pan(double dx, double dy, int client_height) {
    if (client_height <= 0 || (dx == 0 && dy == 0)) return;

    // 与 lookat 的基向量一致。通过目标点的平面在视锥内高 2r·tan(fov/2)。
    // 让画面跟着鼠标走，因此相机向左、向上分别对应鼠标向右、向下。
    const vec3 offset = eye_ - center_;
    const vec3 right = normalized(cross(vec3{0, 1, 0}, offset));
    const vec3 up = normalized(cross(offset, right));
    const double units_per_pixel = 2.0 * norm(offset) * tan_half_fov_ / client_height;
    const vec3 shift = (up * dy - right * dx) * units_per_pixel;
    eye_ = eye_ + shift;
    center_ = center_ + shift;
}

void OrbitCamera::zoom(double wheel_steps) {
    if (wheel_steps == 0) return;
    // 每格按比例改变距离，两个半格和一个整格等效。保留视场角与观察目标。
    const vec3 offset = eye_ - center_;
    const double radius = norm(offset);
    const double next = std::clamp(radius * std::exp(-0.1 * wheel_steps), min_radius, max_radius);
    if (next != radius) eye_ = center_ + offset * (next / radius);
}

void OrbitCamera::reset() {
    // 直接恢复输入向量，避免球坐标往返的舍入误差改变初始帧的边缘像素。
    eye_ = initial_eye_;
    center_ = initial_center_;
}
