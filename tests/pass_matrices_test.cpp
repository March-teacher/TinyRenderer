#include "shaders.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    void expect(const vec4& actual, const vec4& expected, const char* message) {
        check(norm(actual - expected) < 1e-10, message);
    }

    template<class F>
    void invalid(F make) {
        try {
            (void)make();
        } catch (const std::invalid_argument&) {
            return;
        }
        throw std::runtime_error("invalid transformation accepted");
    }

    void check_projection() {
        const PassMatrices camera{lookat({1, 2, 4}, {1, 2, 0}, {0, 1, 0}),
                                  perspective(90, 2, 1, 9), viewport(10, 20, 200, 100)};
        // 相机正对 -Z。近面右上角投影到视口的右上边界，远面中心深度为 1。
        expect(camera.view * vec4{1, 2, 4, 1}, {0, 0, 0, 1}, "eye must map to origin");
        const vec4 near_clip = camera.clip({3, 3, 3});
        expect(near_clip, {1, 1, -1, 1}, "near clip corner");
        expect(camera.viewport * (near_clip / near_clip.w), {210, 120, 0, 1}, "viewport corner");
        const vec4 far_clip = camera.clip({1, 2, -5});
        expect(far_clip, {0, 0, 9, 9}, "far clip center");
        expect(camera.viewport * (far_clip / far_clip.w), {110, 70, 1, 1}, "far depth");

        const PassMatrices sun{lookat({0, 4, 0}, {}, {0, 0, 1}),
                               orthographic(2, 1, 1, 7), viewport(0, 0, 64, 64)};
        expect(sun.clip({0, 3, 0}), {0, 0, -1, 1}, "orthographic near");
        expect(sun.clip({0, -3, 0}), {0, 0, 1, 1}, "orthographic far");
        // A、B、A 交错使用同一个着色器。第二次读取 A 不应依赖最近构造或使用了哪一趟。
        const Model plane = Model::make_background({}, 1, 2);
        DepthShader shader(plane);
        const auto a = shader.vertex(camera, 0, 0);
        const auto b = shader.vertex(sun, 0, 0);
        check(norm(a - b) > 1, "different passes should have different clip coordinates");
        expect(shader.vertex(camera, 0, 0), a, "camera overwritten by shadow pass");
        expect(a, camera.clip(plane.vert(0, 0)), "depth vertex ignored camera");

        // 同一组裁剪坐标交替进入两个不重叠的视口，深度也必须写在各自的区域中。
        const vec4 tri[] = {{-1, -1, 0, 1}, {1, -1, 0, 1}, {-1, 1, 0, 1}};
        PassMatrices left, right;
        left.viewport = viewport(0, 0, 8, 8);
        right.viewport = viewport(8, 0, 8, 8);
        RenderTarget target(16, 8);
        rasterize(left, tri, shader, target, false);
        check(target.covered(1, 1) && !target.covered(9, 1), "wrong left viewport");
        rasterize(right, tri, shader, target, false);
        check(target.covered(9, 1) && !target.covered(15, 7), "wrong right viewport");
    }

    void check_bad_inputs() {
        const double inf = std::numeric_limits<double>::infinity();
        const double nan = std::numeric_limits<double>::quiet_NaN();
        invalid([] { return lookat({}, {}, {0, 1, 0}); });
        invalid([] { return lookat({0, 1, 0}, {}, {0, 2, 0}); });
        invalid([] { return lookat({0, 1, 0}, {}, {}); });
        invalid([&] { return lookat({inf, 0, 0}, {}, {0, 1, 0}); });
        for (double fov : {0., 180., -1., nan, inf})
            invalid([&] { return perspective(fov, 1, 0.1, 10); });
        invalid([] { return perspective(60, 0, 0.1, 10); });
        invalid([] { return perspective(60, 1, 0, 10); });
        invalid([] { return perspective(60, 1, 10, 10); });
        invalid([] { return orthographic(0, 1, 1, 10); });
        invalid([] { return orthographic(1, 1, 10, 1); });
        invalid([&] { return orthographic(2, nan, 1, 10); });
        invalid([] { return viewport(0, 0, -1, 20); });
    }
}

int main() try {
    check_projection();
    check_bad_inputs();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
