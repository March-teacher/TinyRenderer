#include "scene.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    bool same(const TGAImage& a, const TGAImage& b) {
        return a.width() == b.width() && a.height() == b.height() &&
               a.bytespp() == b.bytespp() && std::ranges::equal(a.pixels(), b.pixels());
    }

    void check_storage() {
        RenderTarget target(91, 65);
        const auto* pixels = target.color.pixels().data();
        const auto* z = target.depth.data();
        target.depth[0] = 0;
        target.color.set(0, 0, {1, 1, 1, 1});
        for (const int width : {91, 45, 91}) {
            target.reset(width, 65, {11, 33, 55, 255});
            check(pixels == target.color.pixels().data() && z == target.depth.data(), "buffers reallocated");
            check(target.depth.size() == static_cast<std::size_t>(width * 65), "wrong depth length");
            for (int y = 0; y < 65; ++y)
                for (int x = 0; x < width; ++x) {
                    const auto c = target.color.get(x, y);
                    check(c[0] == 11 && c[1] == 33 && c[2] == 55 && !target.covered(x, y), "stale pixel");
                }
        }
        target.reset_depth_only(32, 32);
        check(target.color.pixels().empty() && target.depth.size() == 1024, "shadow has a color buffer");
        target.depth[7] = 0.25;
        target.reset_depth_only(32, 32);
        check(!target.covered(7, 0), "stale light depth");
    }

    void check_context() {
        Scene scene;
        check(scene.add_model("obj/african_head/african_head.obj"), "load head");
        RenderOptions opt;
        opt.width = 161;
        opt.height = 119;
        opt.ssaa = 1;
        opt.shadow = true;
        scene.prepare(opt);
        RenderContext ctx;
        TGAImage depth;
        // 每次用独立工作区重新计算参考图，确保命中缓存时不会沿用错误的矩阵或像素。
        const auto verify = [&](ShadowStatus expected) -> const TGAImage& {
            TGAImage ref_depth;
            const auto reference = scene.render(opt, &ref_depth);
            const auto& image = scene.render(opt, ctx, &depth);
            const auto& stats = ctx.stats();
            check(stats.shadow == expected, "shadow cache state");
            const int side = expected == ShadowStatus::Disabled ? 0 :
                             std::max({1024, opt.width * opt.ssaa, opt.height * opt.ssaa});
            check(stats.shadow_size == side, "wrong shadow resolution");
            check(stats.shadow_ms >= 0 && stats.main_ms >= 0 && stats.post_ms >= 0 &&
                  std::isfinite(stats.total_ms()), "invalid timing");
            if (expected == ShadowStatus::Disabled) check(stats.shadow_ms == 0, "old shadow time");
            check(same(image, reference) && same(depth, ref_depth), "cached and fresh pixels differ");
            if (opt.mode == ShaderMode::Depth) check(same(image, depth), "depth view mismatch");
            if (opt.mode == ShaderMode::Wire) check(depth.pixels().empty(), "unexpected wire depth");
            return image;
        };
        constexpr auto rebuild = ShadowStatus::Rebuilt;
        constexpr auto hit = ShadowStatus::Reused;
        constexpr auto off = ShadowStatus::Disabled;
        const auto& first = verify(rebuild);
        const auto* rgb = first.pixels().data();
        const auto snapshot = first;
        opt.eye.x = -0.7;
        const auto& moved = verify(hit);
        check(!same(snapshot, moved) && rgb == moved.pixels().data(), "camera must redraw in place");
        opt.normal_map = false;
        opt.ambient = 0.32;
        opt.background = {45, 13, 23, 255};
        opt.fov = 46;
        verify(hit);
        opt.shadow = false;
        verify(off);
        opt.shadow = true;
        for (const auto mode : {ShaderMode::Wire, ShaderMode::Flat, ShaderMode::Gouraud,
                                ShaderMode::Normal, ShaderMode::UV, ShaderMode::Depth}) {
            opt.mode = mode;
            check(verify(off).pixels().data() == rgb, "view switch lost color storage");
        }
        opt.mode = ShaderMode::Phong;
        opt.width = 127;
        verify(hit);
        opt.light_dir = {-1, 2, 1};
        verify(rebuild);
        opt.light_dir = {-2, 4, 2};
        verify(hit);
        opt.width = 513;
        opt.ssaa = 2; // 1026 跨过原有的 1024 阴影图下限。
        const auto* resolved = verify(rebuild).pixels().data();
        opt.height = 101;
        check(verify(hit).pixels().data() == resolved, "SSAA output reallocated");
        opt.mode = ShaderMode::Depth;
        verify(off);
        opt.mode = ShaderMode::Wire;
        verify(off);
        opt.mode = ShaderMode::Phong;
        opt.ssaa = 1;
        opt.width = 127;
        verify(rebuild);
        scene.add_floor();
        verify(rebuild);
        scene.fit_to_unit_cube();
        verify(rebuild);
        check(scene.add_model("obj/african_head/african_head_eye_inner.obj"), "load eyes");
        verify(rebuild);
        // 在同一地址换场景，检查缓存身份与对象地址相互独立。
        scene = Scene{};
        const auto& empty = verify(rebuild);
        check(empty.get(0, 0)[0] == opt.background[0], "empty background");
        opt.mode = ShaderMode::Depth;
        check(std::ranges::all_of(verify(off).pixels(), [](auto c) { return c == 0; }), "stale depth image");
    }
}

int main() try {
    check_storage();
    check_context();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
