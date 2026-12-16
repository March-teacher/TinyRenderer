#include "OrbitCamera.h"
#include "scene.h"
#include <cmath>
#include <iostream>

namespace {
    // 不使用 assert，保证 Release 也会执行全部检查。
    int failures = 0;
    void check(bool ok, const char* message) {
        if (!ok) {
            std::cerr << message << '\n';
            ++failures;
        }
    }

    bool close(double a, double b) { return std::abs(a - b) < 1e-9; }

    void check_orbit() {
        const vec3 center{1, 2, -3};
        const vec3 eye{1, 2, 1};
        OrbitCamera camera(eye, center, 40);
        camera.rotate(300, 0, 600);
        check(close(norm(camera.eye() - vec3{5, 2, -3}), 0), "quarter turn about +Y");
        check(close(norm(camera.center() - center), 0), "orbit changed target");

        for (int dy : {-10000, 10000}) {
            camera.rotate(0, dy, 600);
            const vec3 delta = camera.eye() - center;
            check(close(norm(delta), 4), "orbit changed radius");
            check(delta.y * dy < 0, "vertical drag direction");
            check(norm(cross(vec3{0, 1, 0}, normalized(delta))) > 0.01, "singular lookat basis");
        }
        camera.reset();
        camera.rotate(3, 4, 0);
        camera.pan(-30, 5, 0);
        check(norm(camera.eye() - eye) == 0 && norm(camera.center() - center) == 0,
              "reset or zero height changed the starting pose");
    }

    void check_zoom() {
        OrbitCamera camera({0, 0, 4}, {}, 45);
        camera.zoom(0.5);
        check(close(camera.eye().z, 4 * std::exp(-0.05)), "fractional wheel input");
        camera.zoom(0.5);
        camera.zoom(-1);
        check(close(camera.eye().z, 4), "inverse zoom");
        camera.zoom(200);
        check(close(camera.eye().z, 0.2), "near zoom limit");
        camera.zoom(-200);
        check(close(camera.eye().z, 50), "far zoom limit");
    }

    void check_pan(int height, double fov) {
        RenderOptions opt;
        opt.fov = fov;
        OrbitCamera camera(opt.eye, opt.center, fov);
        camera.rotate(115, -24, height);
        camera.zoom(2);
        const vec3 target = camera.center();
        const vec3 offset = camera.eye() - target;
        camera.pan(37, -19, height);
        check(close(norm(camera.eye() - camera.center() - offset), 0), "pan changed view direction");

        // 用真实观察、透视、视口矩阵检查原目标点的新位置，不在测试里重写平移公式。
        const int width = 961;
        opt.eye = camera.eye();
        opt.center = camera.center();
        Scene{}.setup_camera(opt, width, height);
        const vec4 clip = ProjectionMatrix * (ModelView * embed<4>(target));
        const vec4 screen = ViewportMatrix * (clip / clip.w);
        check(close(screen.x, width / 2.0 + 37) && close(screen.y, height / 2.0 + 19),
              "pan did not follow the cursor at target depth");
    }
}

int main() {
    check_orbit();
    check_zoom();
    check_pan(640, 40);
    check_pan(1201, 65);
    return failures != 0;
}
