#include "scene.h"
#include "renderer.h"
#include <algorithm>
#include <array>
#include <barrier>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
    constexpr int steps = 32;
    constexpr int repeats = 4;
    struct Sample {
        FrameRequest request;
        TGAImage color, depth;
    };

    bool same(const TGAImage& a, const TGAImage& b) {
        return a.width() == b.width() && a.height() == b.height() &&
               a.bytespp() == b.bytespp() && std::ranges::equal(a.pixels(), b.pixels());
    }

    FrameRequest make_request(int session, int i) {
        // 两个会话错开模式。一个重建阴影时，另一个可能正在绘制线框或计算主相机深度。
        constexpr ShaderMode modes[] = {ShaderMode::Phong, ShaderMode::Phong, ShaderMode::Flat,
                                        ShaderMode::Wire, ShaderMode::Normal, ShaderMode::Depth,
                                        ShaderMode::UV, ShaderMode::Gouraud};
        FrameRequest opt;
        opt.width = (session ? 205 : 159) + 2 * (i / 8);
        opt.height = session ? 149 : 181;
        opt.ssaa = i % 3 ? 1 : 2;
        opt.mode = modes[(i + 3 * session) % 8];
        opt.eye.x = (session ? -1.2 : 0.9) + 0.022 * i;
        opt.light_dir = {session ? -0.6 : 0.8, 1, 1};
        opt.fov = session ? 56 : 34;
        return opt;
    }

    void compare_sessions(const Scene& scene) {
        std::array<std::array<Sample, steps>, 2> tracks;
        for (int s = 0; s < 2; ++s) {
            for (int i = 0; i < steps; ++i) {
                Sample& sample = tracks[s][i];
                sample.request = make_request(s, i);
                // 串行参考使用独立持有的结果，不能保存会被下一帧覆盖的借用引用。
                sample.color = Renderer::render(scene, sample.request, &sample.depth);
            }
        }

        std::barrier gate(2);
        std::array<std::exception_ptr, 2> errors{};
        const auto run = [&](int s) {
            try {
                // 两个会话共享只读场景，绝不共享可写目标、缓存和着色器的顶点暂存。
                RenderContext context;
                TGAImage depth;
                for (int r = 0; r < repeats; ++r) {
                    for (const Sample& sample : tracks[s]) {
                        gate.arrive_and_wait();
                        const auto& image = Renderer::render(scene, sample.request, context, &depth);
                        if (!same(image, sample.color) || !same(depth, sample.depth))
                            throw std::runtime_error("concurrent frame differs from serial reference");
                    }
                }
            } catch (...) {
                // 即使一个会话提前失败，也让另一侧能走完余下的同步点。
                errors[s] = std::current_exception();
                gate.arrive_and_drop();
            }
        };

        std::jthread worker(run, 0);
        run(1);
        worker.join();
        for (const auto& error : errors)
            if (error) std::rethrow_exception(error);
        std::cout << 2 * steps * repeats << " concurrent frames matched serial color and depth\n";
    }
}

int main() try {
    Scene scene;
    if (!scene.add_model("obj/african_head/african_head.obj"))
        throw std::runtime_error("head model missing");
    scene.prepare();
    compare_sessions(scene);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
