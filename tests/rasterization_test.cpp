#include "our_gl.h"
#include "renderer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
    using Triangle = std::array<vec4, 3>;

    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    // 直接给管线提供 clip 坐标。通过片元回调记录原三角形权重，避免颜色量化掩盖误差。
    struct Probe final : IShader {
        int calls = 0;
        vec3 last{};
        bool discard = false;
        bool encode_weights = false;
        TGAColor ink{0, 0, 255, 255, 3};

        vec4 vertex(const PassMatrices&, int, int) override { return {}; }
        bool fragment(const vec3& bar, TGAColor& color) override {
            ++calls;
            last = bar;
            check(std::abs(bar.x + bar.y + bar.z - 1) < 1e-11 &&
                  std::min({bar.x, bar.y, bar.z}) >= -1e-12, "invalid original barycentrics");
            color = ink;
            if (encode_weights)
                for (int i = 0; i < 3; ++i)
                    color[i] = static_cast<std::uint8_t>(std::lround(bar[i] * 255));
            return !discard;
        }
    };

    PassMatrices screen(int size, int offset = 0) {
        PassMatrices pass;
        pass.viewport = viewport(offset, offset, size, size);
        return pass;
    }

    int count(const RenderTarget& target) {
        int result = 0;
        for (double z : target.depth) {
            if (z == RenderTarget::kFarDepth) continue;
            check(z >= 0 && z <= 1, "wrote depth outside [0,1]");
            ++result;
        }
        return result;
    }

    void check_nine_vertices() {
        // 三角形所在平面 z = -x-y。按近、远、左、右、下、上的顺序各增加一个顶点。
        // 选奇数边长，使像素中心不在三条原始边或深度裁面上，可直接用不等式作独立参考。
        constexpr int size = 31;
        const Triangle tri{{{1.5, 0, -1.5, 1}, {-1.5, 1.5, 0, 1}, {0, -1.5, 1.5, 1}}};
        RenderTarget target(size, size);
        Probe shader;
        rasterize(screen(size), tri.data(), shader, target, true);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const double X = (2.0 * x + 1) / size - 1, Y = (2.0 * y + 1) / size - 1;
                const double z = -X - Y;
                const bool inside = std::abs(z) < 1 && X - Y < 1.5 &&
                                    X + 2 * Y < 1.5 && -2 * X - Y < 1.5;
                check(target.covered(x, y) == inside, "six cuts changed coverage");
                if (inside)
                    check(std::abs(target.depth[y * size + x] - (z + 1) / 2) < 1e-12, "six cuts changed depth");
            }
        }
        check(count(target) == 637, "nine-vertex polygon area");
        shader.calls = 0;
        shader.discard = true;
        target.reset_depth_only(size, size);
        rasterize(screen(size), tri.data(), shader, target, true);
        check(shader.calls == 637 && !count(target), "fan overlap or discard in depth-only pass");
    }

    void check_frustum() {
        FrameRequest opt;
        opt.eye = {};
        opt.center = {0, 0, -1};
        const auto camera = Renderer::camera_matrices(opt, 128, 128);
        const Triangle far{{camera.clip({-16, -16, -120}), camera.clip({16, -16, -120}),
                            camera.clip({0, 16, -120})}};
        Probe shader;
        RenderTarget target(128, 128);
        rasterize(camera, far.data(), shader, target, true);
        std::cout << "far-plane fragments = " << shader.calls << '\n';
        check(!shader.calls && !count(target), "triangle beyond camera far plane survived");
        check_nine_vertices();

        // 视口故意比目标小。只对画布做包围盒限界时，侧面外的像素会落进外围 8 像素。
        const auto pass = screen(16, 8);
        for (int axis = 0; axis < 3; ++axis) {
            for (double sign : {-1., 1.}) {
                Triangle tri{{{-0.75, -0.75, 0, 1}, {0.75, -0.75, 0, 1}, {0, 0.75, 0, 1}}};
                // 保留一定屏幕面积，确保全外测试不会被退化判断代替。
                for (auto& v : tri) v[axis] = sign * 1.5 + v[axis] * 0.5;
                target.reset(32, 32);
                rasterize(pass, tri.data(), shader, target, false);
                check(!count(target) && !shader.calls, "outside a single plane");

                // 一个顶点越界。用另一个轴指定底边，保证六种情况均有可见面积。
                tri = {{{-0.75, -0.75, 0, 1}, {0.75, -0.75, 0, 1}, {0, 0.75, 0, 1}}};
                if (axis == 0) for (auto& v : tri) std::swap(v.x, v.y);
                if (axis != 2) tri[0][axis] = tri[1][axis] = -0.75 * sign;
                tri[2][axis] = sign * 2;
                Probe partial;
                rasterize(pass, tri.data(), partial, target, false);
                check(count(target) > 0, "lost triangle crossing a plane");
                for (int y = 0; y < 32; ++y)
                    for (int x = 0; x < 32; ++x)
                        if (target.covered(x, y))
                            check(x >= 8 && x < 24 && y >= 8 && y < 24, "escaped viewport");

                if (axis == 2) {
                    // 深度平面切掉原三角形上半部，不能靠把越界的 z 饱和到 [0,1] 蒙混过关。
                    check(target.covered(15, 11) && !target.covered(15, 17), "wrong near/far cut");
                    for (auto& v : tri) v.z = sign;
                    target.reset_depth_only(32, 32);
                    rasterize(pass, tri.data(), partial, target, false);
                    check(count(target) == 72 && target.color.pixels().empty(), "on-plane depth only");
                    check(target.depth[11 * 32 + 15] == (sign + 1) * 0.5, "boundary depth");
                }
            }
        }

        // 真实的正交光源投影，三角形从可见区跨过光源远平面。
        const PassMatrices sun{mat<4, 4>::identity(), orthographic(1, 1, 1, 5), viewport(0, 0, 16, 16)};
        const Triangle shadow{{sun.clip({-1, -1, -3}), sun.clip({1, -1, -3}), sun.clip({0, 1, -7})}};
        target.reset_depth_only(16, 16);
        rasterize(sun, shadow.data(), shader, target, false);
        check(count(target) == 96 && target.covered(8, 7) && !target.covered(8, 8), "shadow far cut");

        // 三个原始顶点都在视锥外，裁剪后视口仍应全部覆盖。
        const Triangle enclosing{{{-4, -3, 0, 1}, {4, -3, 0, 1}, {0, 5, 0, 1}}};
        target.reset(32, 32);
        rasterize(pass, enclosing.data(), shader, target, true);
        check(count(target) == 256, "multi-plane clip with no original vertex inside");

        const Triangle crossingEye{{camera.clip({-0.3, -0.3, -1}), camera.clip({0.3, -0.3, -1}),
                                    camera.clip({0, 0.5, 0.1})}};
        target.reset(128, 128);
        rasterize(camera, crossingEye.data(), shader, target, false);
        check(count(target) > 0 && target.covered(64, 64), "visible part across eye plane lost");

        // 只有一条线或一个点落在近面上时，没有能产生片元的面积。
        for (double z : {-1., -2.}) {
            const Triangle touching{{{-1, -1, -1, 1}, {1, -1, z, 1}, {0, 1, -2, 1}}};
            target.reset(16, 16);
            Probe touch;
            rasterize(screen(16), touching.data(), touch, target, false);
            check(!touch.calls && !count(target), "tangent contact created area");
        }

        for (double invalid : {std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity()}) {
            auto bad = enclosing;
            bad[0].x = invalid;
            target.reset(16, 16);
            Probe reject;
            rasterize(screen(16), bad.data(), reject, target, false);
            check(!reject.calls && !count(target), "non-finite coordinates reached rasterizer");
        }
    }

    // 独立画两个遮罩，才能区分真正的唯一归属和相等深度时先写入者获胜。
    void check_pair(Triangle a, Triangle b, int size, bool reverse, bool cull) {
        if (reverse) {
            std::swap(a[1], a[2]);
            std::swap(b[1], b[2]);
        }
        const auto pass = screen(size);
        Probe red, blue;
        blue.ink = {255, 0, 0, 255, 3};
        RenderTarget ab(size, size), ba(size, size);
        rasterize(pass, a.data(), red, ab, cull);
        rasterize(pass, b.data(), blue, ba, cull);
        if (cull && reverse) {
            check(!count(ab) && !count(ba), "back-facing pair survived culling");
            return;
        }
        int overlap = 0, cracks = 0;
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const bool u = ab.covered(x, y), v = ba.covered(x, y);
                overlap += u && v;
                cracks += !u && !v;
            }
        }
        rasterize(pass, b.data(), blue, ab, cull);
        rasterize(pass, a.data(), red, ba, cull);
        int changed = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                changed += ab.color.get(x, y) != ba.color.get(x, y);
        std::cout << "coverage = " << count(ab) << ", overlap = " << overlap
                  << ", cracks = " << cracks << ", changed = " << changed << '\n';
        check(!cracks && !overlap && !changed && ab.depth == ba.depth, "shared edge order dependence");
    }

    void check_shared_depth_cut() {
        // 透视除法后的正方形满足 z = 2x。近、远面分别截到 x = -0.5 和 0.5，
        // 共享对角线的两个端点都被替换。四个不同的 w 使齐次求交不能直接用屏幕比例。
        constexpr int size = 64;
        const vec4 a{-1, -1, -2, 1}, b{2, -2, 4, 2}, c{3, 3, 6, 3}, d{-4, 4, -8, 4};
        const Triangle abc{a, b, c}, acd{a, c, d};
        const auto pass = screen(size);
        Probe shader;
        RenderTarget lower(size, size), upper(size, size);
        rasterize(pass, abc.data(), shader, lower, true);
        rasterize(pass, acd.data(), shader, upper, true);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                // 中间 32 列可见，恰在 y=x 上的 32 个中心全部归右下三角形。
                const bool visible = x >= 16 && x < 48;
                check(lower.covered(x, y) == (visible && y <= x) &&
                      upper.covered(x, y) == (visible && y > x), "shared edge across near and far");
                if (!visible) continue;
                const double depth = (y <= x ? lower : upper).depth[y * size + x];
                const double expected = (x + 0.5) / 32 - 0.5;
                check(std::abs(depth - expected) < 1e-12, "depth across clipped shared edge");
            }
        }
    }

    void check_coverage() {
        check_shared_depth_cut();
        for (double extent : {1.0, 2.75}) {
            const vec4 a{-extent, -extent, 0, 1}, b{extent, -extent, 0, 1};
            const vec4 c{extent, extent, 0, 1}, d{-extent, extent, 0, 1};
            for (bool reverse : {false, true}) {
                check_pair({a, b, c}, {a, c, d}, 64, reverse, true);
                check_pair({a, b, d}, {b, c, d}, 63, reverse, false);
                check_pair({a, b, c}, {a, c, d}, 63, reverse, false);
            }
        }

        // 这些端点在除法后落在同一条对角线上，但两端的 w 不同，且原边跨越四个侧面。
        // 交点若依赖遍历方向，两个遮罩就可能在中心附近出现空洞或双重命中。
        const vec4 a{-2.3, -2.3, 0, 1}, b{3.7, -3.7, 0, 2};
        const vec4 c{5.7, 5.7, 0, 3}, d{-9.1, 9.1, 0, 4};
        check_pair({a, b, c}, {a, c, d}, 47, false, true);
        check_pair({a, b, c}, {a, c, d}, 47, true, false);

        // 5×5 的中心落在 x=0、y=0。Y 向上，包含左边和上边，排除右边和下边。
        const auto center = [](vec4 a, vec4 b, vec4 c) {
            RenderTarget t(5, 5);
            Probe shader;
            const vec4 tri[]{a, b, c};
            rasterize(screen(5), tri, shader, t, false);
            return t.covered(2, 2);
        };
        const vec4 left{-1, 0, 0, 1}, right{1, 0, 0, 1}, up{0, 1, 0, 1}, down{0, -1, 0, 1};
        check(center(right, left, down) && !center(left, right, up), "wrong horizontal edge owner");
        check(center(up, down, right) && !center(down, up, left), "wrong vertical edge owner");
        check(!center(left, right, left) && !center(left, right, {0, 0, 0, 1}), "degenerate triangle");

        // 关闭深度提交后，扇形内部的对角线也只能触发一次回调。
        Probe discarded;
        discarded.discard = true;
        RenderTarget target(64, 64);
        const Triangle quad{{{-4, -3, 0, 1}, {4, -3, 0, 1}, {0, 5, 0, 1}}};
        rasterize(screen(64), quad.data(), discarded, target, true);
        check(discarded.calls == 4096 && !count(target) && target.color.get(0, 0)[2] == 0,
              "duplicate fan seam or discard wrote an attachment");
    }

    // 参考解直接用原顶点求权重，不复用待测的裁剪、分扇或边函数。
    // 设像素中心为 NDC (X,Y)，原三角形权重同时垂直于 (x_i-Xw_i) 和 (y_i-Yw_i)。
    void check_projective_reference(const Triangle& tri) {
        constexpr int size = 23;
        RenderTarget target(size, size);
        Probe shader;
        shader.encode_weights = true;
        rasterize(screen(size), tri.data(), shader, target, false);
        int visible = 0;
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const double X = (2.0 * x + 1) / size - 1, Y = (2.0 * y + 1) / size - 1;
                vec3 a, b;
                for (int i = 0; i < 3; ++i) {
                    a[i] = tri[i].x - X * tri[i].w;
                    b[i] = tri[i].y - Y * tri[i].w;
                }
                const vec3 h = cross(a, b);
                const double sum = h.x + h.y + h.z;
                if (std::abs(sum) < 1e-10) continue;
                const vec3 bar = h / sum;
                const vec4 p = tri[0] * bar.x + tri[1] * bar.y + tri[2] * bar.z;
                const double minimum = std::min({bar.x, bar.y, bar.z});
                // 贴边点由单独的左上规则测试判定，这里只考察明确在内或在外的点。
                if (std::abs(minimum) < 1e-10 || std::abs(p.w - std::abs(p.z)) < 1e-10) continue;
                const bool inside = minimum > 0 && p.w > std::abs(p.z);
                check(target.covered(x, y) == inside, "projective reference coverage");
                if (!inside) continue;
                ++visible;
                check(std::abs(target.depth[y * size + x] - (p.z / p.w + 1) / 2) < 1e-10,
                      "projective reference depth");
                const auto pixel = target.color.get(x, y);
                for (int i = 0; i < 3; ++i)
                    check(std::abs(pixel[i] - 255 * bar[i]) <= 0.5000001, "original varying mismatch");
            }
        }
        check(visible > 20, "insufficient reference coverage");
    }

    void check_interpolation() {
        check_projective_reference({{{-2, -1, -2, 1}, {4, -2, 3, 2}, {0, 8, 2, 4}}});
        check_projective_reference({{{-0.9, -0.8, 0.1, 1}, {1.1, -0.7, 0.4, 2}, {0.1, 1.5, -0.4, -0.5}}});
        // 唯一像素的中心在 NDC (0,0)。原投影顶点为 (-2,-1)、(2,-1)、(0,2)，
        // 所以屏幕权重各 1/3。裁剪后仍须返回 (1,1/2,1/4) 归一化的原始属性权重。
        const Triangle tri{{{-2, -1, -0.75, 1}, {4, -2, 0.5, 2}, {0, 8, 2, 4}}};
        const auto pass = screen(1);
        for (double scale : {1.0, 1e-16, 1e16}) {
            Triangle input = tri;
            for (vec4& v : input) v = v * scale;
            for (bool reverse : {false, true}) {
                if (reverse) std::swap(input[1], input[2]);
                Probe shader;
                RenderTarget target(1, 1);
                rasterize(pass, input.data(), shader, target, false);
                check(shader.calls == 1 && count(target) == 1, "homogeneous scale or winding");
                const vec3 expected = reverse ? vec3{4, 1, 2} : vec3{4, 2, 1};
                check(norm(shader.last - expected / 7.0) < 1e-12, "wrong original attribute weights");
                check(std::abs(target.depth[0] - 0.5) < 1e-12, "depth corrected twice");
            }
        }

        // 三角形完全重叠时仍按严格小于比较。左上规则只决定边界采样点。
        Probe shader;
        RenderTarget target(1, 1);
        Triangle base{{{-1, -1, 0, 1}, {1, -1, 0, 1}, {0, 1, 0, 1}}};
        for (double z : {0.0, 0.0, 0.75, -0.5}) {
            for (auto& v : base) v.z = z;
            rasterize(pass, base.data(), shader, target, true);
        }
        check(shader.calls == 2 && target.depth[0] == 0.25, "early depth or equal-depth rule");
    }
}

int main(int argc, char** argv) try {
    const std::string_view group = argc == 2 ? argv[1] : "";
    if (group == "frustum") check_frustum();
    else if (group == "coverage") check_coverage();
    else if (group == "interpolation") check_interpolation();
    else throw std::runtime_error("expected frustum, coverage or interpolation");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
