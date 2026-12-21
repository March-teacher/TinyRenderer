#include "RenderDebug.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    bool same(const TGAImage& a, const TGAImage& b) {
        return std::ranges::equal(a.pixels(), b.pixels());
    }

    void check_views() {
        Scene scene;
        check(scene.add_model("obj/african_head/african_head.obj"), "head model");
        RenderOptions opt;
        opt.width = 161;
        opt.height = 119;
        opt.ssaa = 1;
        opt.shadow = false;
        scene.prepare(opt);
        RenderDebug debug(scene, opt);
        check(debug.triangles() == scene.models().front().nfaces(), "triangle count");
        check(debug.has_normal_map() && !debug.key('4'), "initial Phong settings");

        // 键盘映射与实际输出都要验证，防止两个模式误用同一着色器。
        constexpr std::array modes{ShaderMode::Wire, ShaderMode::Flat, ShaderMode::Gouraud,
                                   ShaderMode::Phong, ShaderMode::Normal, ShaderMode::UV, ShaderMode::Depth};
        constexpr char keys[] = "1234765";
        std::array<TGAImage, modes.size()> frames;
        TGAImage depth;
        for (size_t i = 0; i < modes.size(); ++i) {
            check(debug.key(keys[i]), "key should invalidate frame");
            debug.settings().apply(opt);
            check(opt.mode == modes[i], "wrong shader mode");
            frames[i] = scene.render(opt, opt.mode == ShaderMode::Phong ? &depth : nullptr);
            const auto& image = frames[i];
            check(image.width() == opt.width && image.height() == opt.height, "image dimensions");
            bool visible = false;
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    const auto c = image.get(x, y);
                    if (opt.mode == ShaderMode::Depth) {
                        check(c[0] == c[1] && c[1] == c[2], "depth should be grayscale");
                        visible |= c[0] != 0;
                    } else if (c[0] != opt.background[0] || c[1] != opt.background[1] ||
                               c[2] != opt.background[2]) {
                        visible = true;
                        if (opt.mode == ShaderMode::Wire)
                            check(c[0] == 0 && c[1] == 0 && c[2] == 255, "wire color");
                    }
                }
            }
            check(visible, "empty view");
            for (size_t j = 0; j < i; ++j) check(!same(image, frames[j]), "duplicate views");
        }
        check(same(frames.back(), depth), "depth view disagrees with Phong depth buffer");
        check(!debug.key('L') && !debug.key('N'), "inactive controls in depth mode");
        check(!debug.key('5') && !debug.key('D') && !debug.key('S'), "view keys conflict with movement");
        check(debug.key('4') && debug.settings().mode == ShaderMode::Phong, "return to Phong");
        check(debug.key('N') && !debug.settings().normal_map, "toggle normal map");
        debug.settings().apply(opt);
        const auto plain = scene.render(opt);
        check(!same(plain, frames[3]), "normal map has no effect");
        check(debug.key('L') && debug.settings().shadow, "enable shadows");
        debug.settings().apply(opt);
        check(!same(plain, scene.render(opt)), "shadow toggle has no effect");
        check(debug.key('2') && !debug.settings().shadow, "Flat should skip shadow pass");
        check(debug.key('U') && debug.key('U') && debug.settings().mode == ShaderMode::Flat, "return to Flat");
        check(debug.key('4') && debug.settings().shadow && !debug.settings().normal_map, "lost Phong choices");
    }

    void check_lines() {
        Scene scene;
        check(scene.add_model("tests/fixtures/clip-lines.obj"), "line fixture");
        RenderOptions opt;
        opt.width = opt.height = 81;
        opt.eye = {};
        opt.center = {0, 0, -1};
        opt.ssaa = 1;
        RenderDebug debug(scene, opt);
        check(!debug.triangles() && !debug.key('4'), "line-only scene should stay in Wire");
        debug.settings().apply(opt);
        TGAImage depth(1, 1, TGAImage::RGB);
        const auto image = scene.render(opt, &depth);
        check(depth.pixels().empty(), "stale depth in Wire");
        // 穿过近平面的边仍应穿过画面中心。相机后方、过近、过远的线段都不能出现。
        check(image.get(40, 41)[1] == 200, "clipped edge missing");
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (y != 41) check(image.get(x, y)[1] == opt.background[1], "line outside frustum");
    }

    void check_rate() {
        using namespace std::chrono_literals;
        FrameRate rate;
        const auto start = std::chrono::steady_clock::time_point{};
        rate.presented(start);
        check(rate.fps() == 0, "one frame has no interval");
        rate.presented(start + 100ms);
        rate.presented(start + 200ms);
        check(std::abs(rate.fps() - 10.0) < 1e-6, "count intervals, not frames");
        rate.presented(start + 1200ms);
        check(rate.fps() == 1, "old frame intervals not discarded");
        rate.reset();
        check(rate.fps() == 0, "old FPS after reset");
    }
}

int main() try {
    check_views();
    check_lines();
    check_rate();
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
