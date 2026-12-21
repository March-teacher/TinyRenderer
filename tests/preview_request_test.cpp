#include "PreviewRequest.h"
#include <iostream>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }
}

int main() try {
    const FrameRequest defaults;
    const RenderSettings debug{ShaderMode::UV, false, false};
    const vec3 eye{2, 0, 1}, center{0.5, 0, 0};
    const auto frame = [&](int w, int h, bool moving) {
        return make_preview_request(defaults, debug, eye, center, w, h, moving);
    };
    const auto full = frame(2400, 1200, false);
    const auto drag = frame(2400, 1200, true);
    check(full.width == 1600 && full.height == 800, "stationary resolution");
    check(drag.width == 640 && drag.height == 320, "interactive resolution");
    check(frame(1, 7200, true).width == 1 && frame(1, 7200, true).height == 640, "portrait");
    check(frame(321, 123, true).width == 321 && frame(321, 123, true).height == 123, "small client");
    check(full.eye == eye && full.center == center && full.mode == ShaderMode::UV &&
          !full.normal_map && !full.shadow && full.ssaa == defaults.ssaa, "request assembly");
    check(defaults == FrameRequest{}, "mutated startup defaults");
    check(compare_preview_request(std::nullopt, full) == FrameChange::ResetStats, "first frame");
    const std::optional<FrameRequest> displayed = full;
    check(compare_preview_request(displayed, full) == FrameChange::Reuse, "identical frame");
    check(compare_preview_request(displayed, drag) == FrameChange::ResetStats, "resolution change");

    // 即使相机也在移动，着色条件改变时仍要重置统计。单独测试每个帧参数。
    const auto expect = [&](auto edit, const char* field, FrameChange expected = FrameChange::ResetStats) {
        auto next = full;
        edit(next);
        check(compare_preview_request(displayed, next) == expected, field);
        if (expected == FrameChange::ResetStats) {
            next.eye.x += 1;
            check(compare_preview_request(displayed, next) == expected, field);
        }
    };
    expect([](auto& r) { r.eye.z += 1; }, "eye", FrameChange::CameraMotion);
    expect([](auto& r) { r.center.x += 1; }, "center", FrameChange::CameraMotion);
    expect([](auto& r) { ++r.width; }, "width");
    expect([](auto& r) { ++r.height; }, "height");
    expect([](auto& r) { ++r.ssaa; }, "ssaa");
    expect([](auto& r) { r.mode = ShaderMode::Phong; }, "mode");
    expect([](auto& r) { r.up.z += 0.1; }, "up");
    expect([](auto& r) { r.fov += 1; }, "fov");
    expect([](auto& r) { r.light_dir.x += 1; }, "light");
    expect([](auto& r) { r.ambient += 0.01; }, "ambient");
    expect([](auto& r) { r.normal_map = true; }, "normal_map");
    expect([](auto& r) { r.spec = !r.spec; }, "spec");
    expect([](auto& r) { r.shininess += 2; }, "shininess");
    expect([](auto& r) { r.shadow = true; }, "shadow");
    expect([](auto& r) { r.cull = !r.cull; }, "cull");
    expect([](auto& r) { ++r.background[0]; }, "background");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
