#include "scene.h"
#include "renderer.h"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    constexpr int samples = 31;

    void report(const char* label, std::vector<double> times) {
        std::sort(times.begin(), times.end());
        // 最近秩法，31 个样本的 P95 为排好序后的第 30 个值。
        const auto p95 = (95 * times.size() + 99) / 100 - 1;
        std::cout << "  " << label << " median=" << times[times.size() / 2]
                  << " ms p95=" << times[p95] << " ms\n";
    }

    void measure(const Scene& scene, FrameRequest opt) {
        RenderContext persistent;
        std::vector<double> fresh_times, reused_times;
        const vec3 eye = opt.eye;
        // 预热后沿同一条相机路径交替改变两组的执行顺序，模型加载和像素校验均不计时。
        for (int i = -2; i < samples; ++i) {
            opt.eye.x = eye.x + i * 0.015;
            TGAImage reference;
            const TGAImage* frame = nullptr;
            const auto fresh = [&] {
                const auto start = Clock::now();
                reference = Renderer::render(scene, opt);
                const double ms = Milliseconds(Clock::now() - start).count();
                if (i >= 0) fresh_times.push_back(ms);
            };
            const auto reused = [&] {
                const auto start = Clock::now();
                frame = &Renderer::render(scene, opt, persistent);
                const double ms = Milliseconds(Clock::now() - start).count();
                if (i >= 0) reused_times.push_back(ms);
            };
            if (i % 2 == 0) { fresh(); reused(); }
            else { reused(); fresh(); }
            if (!std::ranges::equal(reference.pixels(), frame->pixels()))
                throw std::runtime_error("different RGB output");
            if (opt.shadow && i >= 0 && persistent.stats().shadow != ShadowStatus::Reused)
                throw std::runtime_error("unexpected shadow rebuild");
        }
        std::cout << "Phong " << opt.width << "x" << opt.height << " shadow="
                  << (opt.shadow ? "on" : "off") << " samples=" << samples << " RGB matched\n";
        report("fresh", fresh_times);
        report("reuse", reused_times);
    }
}

int main() try {
    std::cout << std::fixed << std::setprecision(2);
    Scene scene;
    if (!scene.add_model("obj/african_head/african_head.obj"))
        throw std::runtime_error("Run from the repository root");
    FrameRequest opt;
    opt.width = 640;
    opt.height = 427;
    opt.ssaa = 1;
    scene.prepare();
    for (const bool shadow : {false, true}) {
        opt.shadow = shadow;
        measure(scene, opt);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
