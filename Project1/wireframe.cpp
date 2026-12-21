#include "renderer.h"
#include "scene.h"
#include <algorithm>
#include <cmath>

namespace {
    // 线框只显示拓扑。三角形边为红色，OBJ 的 l 线段为黄色，均不做深度测试。
    constexpr TGAColor red{0, 0, 255, 255};
    constexpr TGAColor yellow{0, 200, 255, 255};

    // 在主轴上每次前进一个像素，累计整数误差决定何时跨到下一行。
    void line(int ax, int ay, int bx, int by, TGAImage& image, TGAColor color) {
        const bool steep = std::abs(ax - bx) < std::abs(ay - by);
        if (steep) {
            std::swap(ax, ay);
            std::swap(bx, by);
        }
        if (ax > bx) {
            std::swap(ax, bx);
            std::swap(ay, by);
        }
        const int dx = bx - ax;
        const int dy = std::abs(by - ay);
        const int step = by > ay ? 1 : -1;
        int error = 0;
        for (int x = ax, y = ay; x <= bx; ++x) {
            if (steep) image.set(y, x, color);
            else image.set(x, y, color);
            error += 2 * dy;
            if (error > dx) {
                y += step;
                error -= 2 * dx;
            }
        }
    }

    // 齐次裁剪空间中线段为 a + t(b-a)。每个半空间保留一段 t 区间。
    // 在透视除法前裁剪，否则相机贴近网格时 w 接近 0，画线循环可能跑到屏幕外很远。
    bool clip_segment(vec4& a, vec4& b) {
        double first = 0.0, last = 1.0;
        for (int axis = 0; axis < 3; ++axis) {
            for (int sign : {-1, 1}) {
                const double da = a.w + sign * a[axis];
                const double db = b.w + sign * b[axis];
                if (da < 0 && db < 0) return false;
                if ((da < 0) == (db < 0)) continue;
                const double t = da / (da - db);
                if (da < 0) first = std::max(first, t);
                else last = std::min(last, t);
                if (first > last) return false;
            }
        }
        const vec4 delta = b - a;
        if (last < 1) b = a + delta * last;
        if (first > 0) a = a + delta * first;
        return a.w > 0 && b.w > 0;
    }

    void draw_edge(const PassMatrices& pass, vec4 a, vec4 b, TGAImage& image, TGAColor color) {
        if (!clip_segment(a, b)) return;
        const auto p = pass.viewport * (a / a.w);
        const auto q = pass.viewport * (b / b.w);
        line(static_cast<int>(std::lround(p.x)), static_cast<int>(std::lround(p.y)),
             static_cast<int>(std::lround(q.x)), static_cast<int>(std::lround(q.y)), image, color);
    }
}

// 相机、清屏和降采样由 render_frame 统一处理，这里只向已有颜色图画边。
void Renderer::render_wireframe(const Scene& scene, const PassMatrices& pass, TGAImage& image) {
    for (const Model& model : scene.models()) {
        for (int f = 0; f < model.nfaces(); ++f) {
            vec4 p[3];
            for (int v = 0; v < 3; ++v) p[v] = pass.clip(model.vert(f, v));
            // 只画原有边的可见部分，避免在裁剪面上凭空连出一条边。
            for (int v = 0; v < 3; ++v) draw_edge(pass, p[v], p[(v + 1) % 3], image, red);
        }
        for (int i = 0; i < model.nlines(); ++i)
            draw_edge(pass, pass.clip(model.linevert(i, 0)), pass.clip(model.linevert(i, 1)),
                      image, yellow);
    }
}
