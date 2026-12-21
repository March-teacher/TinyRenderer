#include "renderer.h"
#include "scene.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    bool same(const TGAImage& a, const TGAImage& b) {
        return a.width() == b.width() && a.height() == b.height() &&
               a.bytespp() == b.bytespp() && std::ranges::equal(a.pixels(), b.pixels());
    }

    void compare_entries(const Scene& scene) {
        RenderOptions legacy;
        legacy.width = 93;
        legacy.height = 67;
        legacy.ssaa = 2;
        RenderContext context;
        for (const auto mode : {ShaderMode::Phong, ShaderMode::Depth, ShaderMode::Wire,
                                ShaderMode::Normal, ShaderMode::UV, ShaderMode::Gouraud, ShaderMode::Flat}) {
            legacy.mode = mode;
            const FrameRequest request = legacy;
            TGAImage depth, other;
            const auto owned = Renderer::render(scene, request, &depth);
            const auto& borrowed = scene.render(legacy, context, &other);
            check(same(owned, borrowed) && same(depth, other), "legacy preview");
            check(owned.pixels().data() != borrowed.pixels().data(), "owned frame aliases preview");

            const auto compat = scene.render(legacy, &other);
            const auto& view = Renderer::render(scene, request, context, &depth);
            check(same(owned, compat) && same(view, compat) && same(depth, other), "legacy offline");
            check(request == legacy, "modified frame request");
        }
    }

    void check_cache(const Scene& scene) {
        FrameRequest opt;
        opt.width = 97;
        opt.height = 79;
        opt.ssaa = 1;
        RenderContext context;
        const auto initial = Renderer::render(scene, opt, context); // 显式复制，跨帧持有
        const auto version = scene.geometry_version();
        Scene copy = scene;
        const auto& shared = Renderer::render(copy, opt, context);
        check(context.stats().shadow == ShadowStatus::Reused && same(initial, shared), "identical copy");
        copy.add_floor();
        check(version == scene.geometry_version() && version != copy.geometry_version(), "version snapshot");
        const auto& changed = Renderer::render(copy, opt, context);
        check(context.stats().shadow == ShadowStatus::Rebuilt && !same(initial, changed), "copy isolation");
        const auto& restored = Renderer::render(scene, opt, context);
        check(context.stats().shadow == ShadowStatus::Rebuilt && same(initial, restored), "scene restore");

        // 让坏请求带上不同光向，验证失败时既不改写主图，也不覆盖已配对的阴影图和矩阵。
        const auto reject = [&](auto edit) {
            const auto& last = Renderer::render(scene, opt, context);
            auto bad = opt;
            bad.light_dir = {-1, 2, 1};
            edit(bad);
            try {
                (void)Renderer::render(scene, bad, context);
                throw std::runtime_error("accepted invalid frame");
            } catch (const std::invalid_argument&) {
                check(same(initial, last), "invalid request overwrote image");
                const auto& next = Renderer::render(scene, opt, context);
                check(context.stats().shadow == ShadowStatus::Reused && same(initial, next),
                      "invalid request displaced shadow cache");
            }
        };
        reject([](auto& r) { r.width = 0; });
        reject([](auto& r) { r.mode = static_cast<ShaderMode>(-1); });
        reject([](auto& r) { r.height = std::numeric_limits<int>::max(); r.ssaa = 4; });
        reject([](auto& r) { r.center = r.eye; });
        reject([](auto& r) { r.up = {}; });
        reject([](auto& r) { r.fov = 180; });
        reject([](auto& r) { r.light_dir = {}; });
        reject([](auto& r) { r.light_dir.z = std::numeric_limits<double>::infinity(); });

        // 不使用光照的视图只依赖相机。零光向不能让这些调试入口不可用。
        opt.light_dir = {};
        for (auto mode : {ShaderMode::Wire, ShaderMode::Normal, ShaderMode::UV, ShaderMode::Depth}) {
            opt.mode = mode;
            const auto& image = Renderer::render(scene, opt, context);
            check(image.width() == opt.width && context.stats().shadow == ShadowStatus::Disabled,
                  "unlit mode required lighting");
        }
    }
}

int main() try {
    static_assert(!std::is_copy_constructible_v<RenderContext>);
    static_assert(!std::is_convertible_v<SceneBuildOptions, FrameRequest>);
    Scene scene;
    check(scene.add_model("obj/african_head/african_head.obj"), "head load");
    scene.prepare();
    compare_entries(scene);
    check_cache(scene);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
