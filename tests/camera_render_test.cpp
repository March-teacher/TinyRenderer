#include "OrbitCamera.h"
#include "scene.h"
#include "renderer.h"
#include <algorithm>
#include <iostream>

int main() {
    FrameRequest opt;
    opt.width = 161;
    opt.height = 119;
    opt.ssaa = 1;
    opt.shadow = false;
    Scene scene;
    if (!scene.add_model("obj/african_head/african_head.obj")) {
        std::cerr << "Cannot load camera test model\n";
        return 1;
    }
    scene.prepare();
    const auto initial = Renderer::render(scene, opt);
    OrbitCamera camera(opt.eye, opt.center, opt.fov);

    // 以本次进程直接渲染的首帧为基准。比较未压缩的 BGR 字节，排除编码器差异。
    auto matches_initial = [&] {
        opt.eye = camera.eye();
        opt.center = camera.center();
        const auto frame = Renderer::render(scene, opt);
        return std::ranges::equal(initial.pixels(), frame.pixels());
    };
    if (!matches_initial()) {
        std::cerr << "Camera changed the starting frame\n";
        return 1;
    }
    camera.rotate(27, -6, opt.height);
    if (matches_initial()) {
        std::cerr << "Orbit did not change the frame\n";
        return 1;
    }
    camera.pan(9, -3, opt.height);
    camera.zoom(1.5);
    camera.reset();
    if (!matches_initial()) {
        std::cerr << "Reset did not restore every pixel\n";
        return 1;
    }
    return 0;
}
