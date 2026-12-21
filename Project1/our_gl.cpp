#include <cmath>
#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>
#include "our_gl.h"
#include "clip_space.h"

// ─────────────────────────────────────────────────────────────────────────────
// 渲染目标
// ─────────────────────────────────────────────────────────────────────────────
RenderTarget::RenderTarget(int width, int height, TGAColor background) {
    reset(width, height, background);
}

void RenderTarget::reset(int width, int height, TGAColor background) {
    color.reset_rgb(width, height, background);
    w = width;
    h = height;
    // resize(n, kFarDepth) 不会覆盖已有元素。每一帧都必须清掉上一帧的遮挡关系。
    depth.assign(static_cast<std::size_t>(w) * h, kFarDepth);
}

void RenderTarget::reset_depth_only(int width, int height) {
    if (width <= 0 || height <= 0 || static_cast<std::size_t>(width) > depth.max_size() / height)
        throw std::invalid_argument("Invalid depth target dimensions");
    color = {};
    w = width;
    h = height;
    depth.assign(static_cast<std::size_t>(w) * h, kFarDepth);
}

namespace {
    // 裁剪只插值位置和原三角形权重。UV、法线等 varying 留在着色器内，
    // 子三角形的片元最后再映回三个原始顶点，着色器无需知道裁出了几条边。
    struct ClipVertex {
        vec4 pos;
        vec3 bary;
    };

    // 凸多边形每裁一个半空间至多增加一个顶点。三角形依次过六面，最多九点。
    constexpr int max_vertices = 3 + static_cast<int>(clip_space::planes.size());
    using Polygon = std::array<ClipVertex, max_vertices>;

    // 两块存储都由 rasterize 持有，返回视图只借用最终有效的顶点。
    // Sutherland–Hodgman。全内时原地跳过，部分相交才写另一块缓冲并交换指针。
    std::span<const ClipVertex> clip_to_frustum(Polygon& input, Polygon& scratch) {
        auto* src = input.data();
        auto* dst = scratch.data();
        std::size_t n = 3;
        for (const auto plane : clip_space::planes) {
            double distance[max_vertices];
            std::size_t outside = 0;
            for (std::size_t i = 0; i < n; ++i) {
                distance[i] = plane.distance(src[i].pos);
                outside += distance[i] < 0;
            }
            if (!outside) continue;
            if (outside == n) return {};

            std::size_t count = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const auto j = (i + 1) % n;
                if (distance[i] >= 0) {
                    if (count == max_vertices) return {};
                    dst[count++] = src[i];
                }
                // 恰在面上的顶点已由上面的保留规则处理。只对严格异号的边求交，
                // 避免重复顶点造成退化扇形，或多次命中数组容量上限。
                if (distance[i] == 0 || distance[j] == 0 || (distance[i] < 0) == (distance[j] < 0))
                    continue;
                const auto in = distance[i] > 0 ? i : j;
                const auto out = in == i ? j : i;
                const auto& a = src[in];
                const auto& b = src[out];
                const auto hit = clip_space::intersect(plane, a.pos, b.pos, distance[in], distance[out]);
                if (count == max_vertices || !clip_space::finite(hit.pos)) return {};
                dst[count++] = {hit.pos, a.bary * hit.inside_weight + b.bary * hit.outside_weight};
            }
            if (count < 3) return {};
            std::swap(src, dst);
            n = count;
        }
        return {src, n};
    }

    struct ScreenVertex {
        vec3 pos;    // x、y 为屏幕连续坐标，z 为映射到 [0,1] 的 z/w
        double w;    // 裁剪空间的 w，只给透视校正使用
        vec3 bary;   // 仍相对于原三角形
    };

    double signed_area2(const vec3& a, const vec3& b, const vec3& p) {
        return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
    }

    // 正面已统一成逆时针，屏幕 Y 向上。沿边走时内部在左边，所以左边向下、上边向左。
    // 共享边两侧从相同端点计算同一行列式，只翻转符号。若各自以起点做减法，
    // 浮点舍入可能把同一个中心判在两侧。零只归左边或上边，不加重叠的 epsilon 带。
    struct Edge {
        bool inclusive;
        const vec3& a;
        const vec3& b;

        Edge(const vec3& from, const vec3& to)
            : inclusive(from.y > to.y || (from.y == to.y && from.x > to.x)),
              a(inclusive ? from : to), b(inclusive ? to : from) {}

        double evaluate(const vec3& p) const {
            const double area = signed_area2(a, b, p);
            return inclusive ? area : -area;
        }

        bool covers(double value) const {
            return value > 0 || (inclusive && value == 0);
        }
    };

    void rasterize_sub_triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c,
                                IShader& shader, RenderTarget& target, bool backface_cull) {
        const double area = signed_area2(a.pos, b.pos, c.pos);
        if (area == 0 || !std::isfinite(area) || (backface_cull && area < 0)) return;
        // 只交换完整顶点的引用。关闭剔除时背面同样遵守左上规则，属性顺序也跟着交换。
        const ScreenVertex& v1 = area > 0 ? b : c;
        const ScreenVertex& v2 = area > 0 ? c : b;
        const vec3& p0 = a.pos;
        const vec3& p1 = v1.pos;
        const vec3& p2 = v2.pos;
        const Edge e0(p1, p2), e1(p2, p0), e2(p0, p1);

        // 只枚举可能命中的像素中心。先用浮点与画布相交，再转 int，
        // 支持偏移视口，也避免把完全在画布外的巨大坐标直接转成整数。
        const double left   = std::max(0.0, std::min({p0.x, p1.x, p2.x}) - 0.5);
        const double right  = std::min(target.w - 1.0, std::max({p0.x, p1.x, p2.x}) - 0.5);
        const double bottom = std::max(0.0, std::min({p0.y, p1.y, p2.y}) - 0.5);
        const double top    = std::min(target.h - 1.0, std::max({p0.y, p1.y, p2.y}) - 0.5);
        if (left > right || bottom > top) return;
        const int xmin = static_cast<int>(std::ceil(left)), xmax = static_cast<int>(right);
        const int ymin = static_cast<int>(std::ceil(bottom)), ymax = static_cast<int>(top);

        // 权重同时乘最小 w，归一化后它会约掉。这样既避免 1/w 溢出，
        // 也不会因齐次坐标整体缩放而把合法的可见三角形当成零。
        const double scale = std::min({a.w, v1.w, v2.w});
        const vec3 reciprocal{scale / a.w, scale / v1.w, scale / v2.w};
        const bool write_color = !target.color.pixels().empty();
        for (int y = ymin; y <= ymax; ++y) {
            for (int x = xmin; x <= xmax; ++x) {
                const vec3 p{x + 0.5, y + 0.5, 0};
                const double u = e0.evaluate(p), v = e1.evaluate(p), w = e2.evaluate(p);
                if (!e0.covers(u) || !e1.covers(v) || !e2.covers(w)) continue;

                // 三个对边面积归一化就是屏幕重心。深度已做过透视除法，只线性插值一次。
                const double z = (u * p0.z + v * p1.z + w * p2.z) / (u + v + w);
                const auto idx = static_cast<std::size_t>(y) * target.w + x;
                if (!(z < target.depth[idx])) continue;

                // 属性先按屏幕权重 / w 校正，再将子三角形权重映回原始顶点。
                // 面积的公共分母在归一化时消去，无需先做三次除法。
                const vec3 weights{u * reciprocal.x, v * reciprocal.y, w * reciprocal.z};
                const double sum = weights.x + weights.y + weights.z;
                if (!(sum > 0)) continue;
                const vec3 bc = weights / sum;
                const vec3 bar = a.bary * bc.x + v1.bary * bc.y + v2.bary * bc.z;

                TGAColor color;
                if (!shader.fragment(bar, color)) continue; // 丢弃时颜色和深度都不写
                target.depth[idx] = z;
                if (write_color) target.color.set(x, y, color); // 阴影趟没有颜色附件
            }
        }
    }
} // namespace

void rasterize(const PassMatrices& pass, const vec4 clip[3], IShader& shader,
               RenderTarget& target, const bool backface_cull) {
    Polygon input, scratch;
    for (int i = 0; i < 3; ++i) {
        if (!clip_space::finite(clip[i])) return;
        input[i].pos = clip[i];
        input[i].bary[i] = 1; // 三个原始顶点的重心基向量
    }
    const auto polygon = clip_to_frustum(input, scratch);
    if (polygon.empty()) return;

    ScreenVertex screen[max_vertices];
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto& vertex = polygon[i];
        const double w = vertex.pos.w;
        if (!(w > 0)) return; // 齐次原点没有可定义的投影
        const vec4 p = pass.viewport * (vertex.pos / w);
        if (!clip_space::finite(p)) return;
        // 六面裁剪已决定可见性。仅在视口变换后消除边界处的末位舍入。
        screen[i] = {{p.x, p.y, std::clamp(p.z, 0.0, 1.0)}, w, vertex.bary};
    }

    // 凸多边形按原绕序拆成扇形。内部对角线也由左上规则分配给一个子三角形。
    for (std::size_t i = 1; i + 1 < polygon.size(); ++i)
        rasterize_sub_triangle(screen[0], screen[i], screen[i + 1], shader, target, backface_cull);
}

// ─────────────────────────────────────────────────────────────────────────────
// 深度缓冲可视化
// ─────────────────────────────────────────────────────────────────────────────
TGAImage depth_to_image(const RenderTarget& target) {
    TGAImage out;
    depth_to_image(target, out);
    return out;
}

void depth_to_image(const RenderTarget& target, TGAImage& out) {
    // 用 RGB 而非灰度存放，这样它能和普通渲染结果走完全相同的降采样与保存路径
    out.reset_rgb(target.w, target.h);

    // 先统计有几何的像素的深度范围。直接按 [0,1] 映射的话，模型往往只占其中很窄的一段，出来的图几乎是纯色，看不出层次。
    double dmin = RenderTarget::kFarDepth, dmax = -RenderTarget::kFarDepth;
    for (const double d : target.depth) {
        if (d >= RenderTarget::kFarDepth) continue;
        dmin = std::min(dmin, d);
        dmax = std::max(dmax, d);
    }
    if (dmin > dmax) return; // 整张图都是背景

    const double range = std::max(1e-9, dmax - dmin);
    for (int y = 0; y < target.h; y++) {
        for (int x = 0; x < target.w; x++) {
            const double d = target.depth[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * target.w];
            if (d >= RenderTarget::kFarDepth) continue;        // 背景保持黑色
            // 反转一下：近处亮、远处暗，更符合"离得近就更显眼"的直觉
            const double t = 1.0 - (d - dmin) / range;
			// lround 标准四舍五入 避免static_cast截断误差
            const auto g = static_cast<std::uint8_t>(std::lround(std::clamp(t, 0.0, 1.0) * 255));
            out.set(x, y, TGAColor{ g, g, g, 255, 3 });
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 超采样降采样（SSAA 的第二步）
//
// 抗锯齿的本质是：一个像素本来就该是它覆盖范围内颜色的平均值，
// 而单点采样只取了中心那一个样本。SSAA 的做法很直接——
// 先按 factor² 倍的采样密度渲染，再把每个 factor×factor 的块求平均。
// 它无差别地作用于几何边缘、贴图细节和高光，缺点只有一个：慢 factor² 倍。
// ─────────────────────────────────────────────────────────────────────────────
TGAImage downsample(const TGAImage& src, const int factor) {
    TGAImage out;
    downsample(src, factor, out);
    return out;
}

void downsample(const TGAImage& src, int factor, TGAImage& out) {
    if (&src == &out) throw std::invalid_argument("Downsample needs a separate output");
    if (factor <= 1) { out = src; return; }

    const int w = src.width() / factor;
    const int h = src.height() / factor;
    out.reset_rgb(w, h);

    const int samples = factor * factor;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int acc[3] = { 0, 0, 0 };
            for (int dy = 0; dy < factor; dy++)
                for (int dx = 0; dx < factor; dx++) {
                    const TGAColor c = src.get(x * factor + dx, y * factor + dy);
                    acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2];
                }
            out.set(x, y, TGAColor{
                static_cast<std::uint8_t>(acc[0] / samples),
                static_cast<std::uint8_t>(acc[1] / samples),
                static_cast<std::uint8_t>(acc[2] / samples),
                255, 3 });
        }
    }
}
