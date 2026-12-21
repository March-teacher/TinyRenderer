#include "shaders.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace {
    constexpr vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};

    template<int N>
    mat<N, 3> triangle(vec<N> p0, vec<N> p1, vec<N> p2) {
        mat<N, 3> result;
        result.set_col(0, p0);
        result.set_col(1, p1);
        result.set_col(2, p2);
        return result;
    }

    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    void expect(const vec3& actual, const vec3& expected, const char* message) {
        // 正向比较也会拒绝 NaN。只检查 error > tolerance 会漏掉 NaN。
        check(norm(actual - expected) < 1e-10, message);
    }

    void check_directions() {
        const auto world = triangle<3>({}, x, y);
        const auto uv = triangle<2>({}, {1, 0}, {0, 1});
        const vec3 s = normalized(vec3{2, -3, 4});
        const auto frame = TangentFrame::prepare(world, uv);
        check(frame.valid(), "unit triangle rejected");
        expect(frame.to_world(z, s), s, "identity");
        expect(frame.to_world(z * -1, s), {s.x, s.y, -s.z}, "back-facing normal");

        const auto reversed = TangentFrame::prepare(triangle<3>({}, y, x), triangle<2>({}, {0, 1}, {1, 0}));
        expect(reversed.to_world(z, s), s, "reversed winding");
        const auto mirrored = TangentFrame::prepare(world, triangle<2>({}, {-1, 0}, {0, 1}));
        expect(mirrored.to_world(z, s), {-s.x, s.y, s.z}, "mirrored U");
        const auto flipped = TangentFrame::prepare(world, triangle<2>({}, {1, 0}, {0, -1}));
        expect(flipped.to_world(z, s), {s.x, -s.y, s.z}, "mirrored V");

        // u=x+y，v=y。两条梯度不正交，强行用 cross(n,t) 补第二列会改变结果。
        const auto shear = TangentFrame::prepare(world, triangle<2>({}, {1, 0}, {1, 1}));
        expect(shear.to_world(z, x), normalized(x + y), "sheared U");
        expect(shear.to_world(z, y), y, "sheared V");

        for (double size : {1e-180, 1e180}) {
            const auto scaled = TangentFrame::prepare(triangle<3>({}, x * size, y * size),
                                                       triangle<2>({}, {1 / size, 0}, {0, 1 / size}));
            expect(scaled.to_world(z, s), s, "world and UV unit changes");
        }
    }

    void check_fallbacks() {
        const auto world = triangle<3>({}, x, y);
        const auto uv = triangle<2>({}, {1, 0}, {0, 1});
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        const vec3 n = normalized(vec3{1, -2, 3});
        for (const auto& invalid : {
                 TangentFrame{},
                 TangentFrame::prepare({}, uv),
                 TangentFrame::prepare(triangle<3>({}, x, x + y * 1e-14), uv),
                 TangentFrame::prepare(triangle<3>({}, {inf, 0, 0}, y), uv),
                 TangentFrame::prepare(world, {}),
                 TangentFrame::prepare(world, triangle<2>({}, {-2, 1}, {-2, 1})),
                 TangentFrame::prepare(world, triangle<2>({}, {1, 1}, {2, 2})),
                 TangentFrame::prepare(world, triangle<2>({}, {1, 0}, {1, 1e-14})),
                 TangentFrame::prepare(world, triangle<2>({}, {nan, 1}, {1, 0}))}) {
            check(!invalid.valid(), "invalid triangle accepted");
            expect(invalid.to_world(n, x), n, "invalid frame changed normal");
        }
        const auto frame = TangentFrame::prepare(world, uv);
        expect(frame.to_world(x, y), x, "singular normal");
        const vec3 grazing = normalized(x + z * 1e-14);
        expect(frame.to_world(grazing, y), grazing, "near-singular normal");
        expect(frame.to_world(n, {}), n, "zero sample");
        expect(frame.to_world(n, {0, nan, 0}), n, "non-finite sample");
    }

    void check_against_inverse() {
        // 旧矩阵解只在测试中用作独立参考。限定条件良好的输入，退化策略单独验证。
        std::mt19937 rng(20261218);
        std::uniform_real_distribution<double> coordinate(-1, 1);
        auto random3 = [&] { return vec3{coordinate(rng), coordinate(rng), coordinate(rng)}; };
        auto random2 = [&] { return vec2{coordinate(rng), coordinate(rng)}; };
        int compared = 0;
        for (int i = 0; i < 256; ++i) {
            const auto world = triangle<3>(random3(), random3(), random3());
            const auto uv = triangle<2>(random2(), random2(), random2());
            const vec2 d1 = uv.col(1) - uv.col(0), d2 = uv.col(2) - uv.col(0);
            if (std::abs(d1.x * d2.y - d2.x * d1.y) < 0.05) continue;
            const auto frame = TangentFrame::prepare(world, uv);
            mat<3, 3> a;
            a[0] = world.col(1) - world.col(0);
            a[1] = world.col(2) - world.col(0);
            // 同一面改变片元的插值法线，能发现把完整 TBN 固定在面上的错误。
            for (int j = 0; j < 4; ++j) {
                const vec3 n = normalized(random3()), s = normalized(random3());
                a[2] = n;
                if (std::abs(a.det()) < 0.05) continue;
                const auto inverse = a.invert();
                const vec3 t = normalized(inverse * vec3{d1.x, d2.x, 0});
                const vec3 b = normalized(inverse * vec3{d1.y, d2.y, 0});
                expect(frame.to_world(n, s), normalized(t * s.x + b * s.y + n * s.z), "inverse mismatch");
                ++compared;
            }
        }
        check(compared >= 700, "too few regular samples");
        std::cout << compared << " normal transforms matched the inverse reference\n";
    }
}

int main() try {
    check_directions();
    check_fallbacks();
    check_against_inverse();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
