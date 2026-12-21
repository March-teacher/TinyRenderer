#include <cmath>
#include <algorithm>
#include "shaders.h"

namespace {

    // sRGB 不是线性颜色空间：贴图里 0.5 的灰并不代表"一半亮度"。
    // 光照乘法如果直接在 sRGB 上做，会让中间调明显偏暗。
    // 因此：采样贴图后先转线性空间 → 做光照 → 写回图片前再转回 sRGB。
    double srgb_to_linear_channel(const double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    }

    // 线性亮度转回显示器常用的 sRGB 编码。最终 PNG/TGA 里保存的是这个编码值，
    // 普通图片查看器才能显示出符合预期的亮度。
    double linear_to_srgb_channel(const double c) {
        const double v = std::max(0.0, c);
        return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
    }

    vec3 srgb_to_linear(const vec3& c) {
        // RGB 三个通道独立转换。alpha 不参与本项目的光照流程。
        return { srgb_to_linear_channel(c.x),
                 srgb_to_linear_channel(c.y),
                 srgb_to_linear_channel(c.z) };
    }

    // 把 [0,1] RGB 打包成 TGAColor（内部为 BGRA 序），超范围的值做截断。
    TGAColor to_color(const vec3& rgb) {
        auto q = [](const double v) {
            return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255));
        };
        return TGAColor{ q(rgb.z), q(rgb.y), q(rgb.x), 255, 3 }; // B, G, R, A
    }

    // 漫反射贴图是 sRGB 颜色。光照必须在线性空间计算，写回显示图像时再编码为 sRGB。
    // 调试视图仍使用上面的 to_color，避免法线/UV 数值被显示变换扭曲。
    TGAColor to_srgb_color(const vec3& linear_rgb) {
        return to_color({ linear_to_srgb_channel(linear_rgb.x),
                          linear_to_srgb_channel(linear_rgb.y),
                          linear_to_srgb_channel(linear_rgb.z) });
    }

    // 顶点变换的公共部分：世界坐标 → 裁剪空间齐次坐标
    inline vec4 to_clip(const vec3& world) {
        return ProjectionMatrix * (ModelView * embed<4>(world, 1.0));
    }

    // ── 阴影查询
    // 原理：从光源视角先渲染一张深度图。着色时把当前像素的世界坐标变换到
    // 光源视角的屏幕空间，如果它的深度明显大于深度图里记录的值，
    // 就说明在它和光源之间还夹着别的东西 —— 也就是处在阴影里。
    //
    // 返回值是"直接光的可见比例"：1 表示完全被照亮，0 表示完全在阴影中。
    double shadow_factor(const Lighting& light, const vec3& world, const double n_dot_l) {
        if (!light.shadow_map) return 1.0;

        const vec4 sc = light.shadow_matrix * embed<4>(world, 1.0);
        if (std::abs(sc.w) < 1e-12) return 1.0;
        const vec3 sp = proj<3>(sc / sc.w);   // 阴影图的屏幕坐标 (x像素, y像素, [0,1]深度)

        const RenderTarget& sm = *light.shadow_map;
        const int cx = static_cast<int>(sp.x);
        const int cy = static_cast<int>(sp.y);
        // 落在阴影图之外的区域没有信息可用，按"被照亮"处理，
        // 否则模型周围会凭空多出一圈方形的暗块。
        if (cx < 1 || cy < 1 || cx >= sm.w - 1 || cy >= sm.h - 1) return 1.0;

        // ── 深度偏移（bias）──
        // 阴影图的分辨率有限，一个阴影纹素覆盖了表面上一小片区域，
        // 该区域内所有像素都拿同一个深度值去比较。表面越倾斜，这片区域在深度上
        // 的跨度越大，于是同一个面上就会有一部分"自己挡住自己"，
        // 渲染出成片的斑马纹（shadow acne）。
        // 解法是把比较阈值往光源方向挪一点，且倾斜得越厉害挪得越多。
        const double slope = std::clamp(1.0 - n_dot_l, 0.0, 1.0);
        const double bias  = light.shadow_bias * (1.0 + 8.0 * slope);

        // ── PCF（Percentage Closer Filtering）──
        // 不是只查一个纹素，而是查 3×3 邻域再取平均。
        // 这样阴影边缘会得到 0/1 之间的过渡值，硬边被柔化成几像素宽的软边。
        int lit = 0, total = 0;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                const double stored = sm.depth[static_cast<std::size_t>(cx + dx) +
                                               static_cast<std::size_t>(cy + dy) * sm.w];
                total++;
                // 深度图里是 +∞ 说明光源方向上这里根本没有遮挡物
                if (stored >= RenderTarget::kFarDepth || sp.z <= stored + bias) lit++;
            }
        }
        const double visible = static_cast<double>(lit) / total;

        // shadow_darkness 控制阴影有多黑：1 表示直接光被完全挡住
        return 1.0 - light.shadow_darkness * (1.0 - visible);
    }

    constexpr double frame_epsilon = 1e-12;

    // 两条边共用正比例因子，保留边长比和绕序。先缩放再算面积，阈值不依赖模型单位。
    template<int N>
    bool scale_edges(vec<N>& a, vec<N>& b) {
        double scale = 0;
        for (int i = 0; i < N; ++i) {
            if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return false;
            scale = std::max({scale, std::abs(a[i]), std::abs(b[i])});
        }
        if (scale == 0) return false;
        a = a / scale;
        b = b / scale;
        return true;
    }
} // namespace

TangentFrame TangentFrame::prepare(const mat<3, 3>& world, const mat<2, 3>& uv) {
    vec3 e1 = world.col(1) - world.col(0), e2 = world.col(2) - world.col(0);
    vec2 d1 = uv.col(1) - uv.col(0), d2 = uv.col(2) - uv.col(0);
    if (!scale_edges(e1, e2) || !scale_edges(d1, d2)) return {};

    const vec3 face = cross(e1, e2);
    const double area = norm(face);
    // 镜像 UV 有负的有向面积，仍是有效映射。只有面积接近零才放弃扰动。
    if (area <= frame_epsilon || std::abs(d1.x * d2.y - d2.x * d1.y) <= frame_epsilon)
        return {};

    // 保持原来的 UV 梯度定义：e1·t = du1，e2·t = du2，n·t = 0。
    // 展开逆矩阵可得 t = cross(e2*du1 - e1*du2, n) / dot(cross(e1,e2), n)。
    // b 将 du 换成 dv。只保存与片元法线 n 无关的三项，剪裁生成的子三角形也能复用。
    TangentFrame frame;
    frame.u_edge_ = e2 * d1.x - e1 * d2.x;
    frame.v_edge_ = e2 * d1.y - e1 * d2.y;
    frame.face_normal_ = face / area;
    return frame;
}

vec3 TangentFrame::to_world(const vec3& n, const vec3& sample) const {
    // n 近乎平行于三角形平面时方程病态。未初始化或退化的标架也会在这里返回。
    const double facing = face_normal_ * n;
    if (!(std::abs(facing) > frame_epsilon)) return n;
    const vec3 t = cross(u_edge_, n), b = cross(v_edge_, n);
    const double lt = norm(t), lb = norm(b);
    if (!(lt > 0 && lb > 0)) return n;

    // 两列分别单位化后，分母只剩符号。不能用 cross(n,t) 代替 b，否则会丢失 UV 剪切和镜像。
    const double sign = std::copysign(1.0, facing);
    const vec3 world = n * sample.z + b * (sign * sample.y / lb) + t * (sign * sample.x / lt);
    const double length = norm(world);
    return length > frame_epsilon && std::isfinite(length) ? world / length : n;
}

// ─────────────────────────────────────────────────────────────────────────────
// DepthShader
// ─────────────────────────────────────────────────────────────────────────────
vec4 DepthShader::vertex(const int iface, const int nthvert) {
    return to_clip(model.vert(iface, nthvert));
}

bool DepthShader::fragment(const vec3&, TGAColor& color) {
    // 颜色无意义，写白色只是为了让阴影图本身也能被可视化查看
    color = TGAColor{ 255, 255, 255, 255, 3 };
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// FlatShader
// ─────────────────────────────────────────────────────────────────────────────
vec4 FlatShader::vertex(const int iface, const int nthvert) {
    cur_face = iface;
    const vec3 world = model.vert(iface, nthvert);
    varying_world.set_col(nthvert, world);
    varying_uv.set_col(nthvert, model.uv(iface, nthvert));
    return to_clip(world);
}

bool FlatShader::fragment(const vec3& bar, TGAColor& color) {
    // 面法线由三角形自身的两条边叉乘得到 —— 整个面共用一个法线，
    // 这正是平直着色能看出"棱面"的原因。
    const vec3 e1 = varying_world.col(1) - varying_world.col(0);
    const vec3 e2 = varying_world.col(2) - varying_world.col(0);
    vec3 n = cross(e1, e2);
    const double len = norm(n);
    if (len < 1e-12) return false;
    n = n / len;

    const double diff = std::max(0.0, n * light.light_dir);   // 兰伯特余弦项
    const vec2 uv = varying_uv * bar;
    const vec3 albedo = srgb_to_linear(model.diffuse(cur_face, uv));

    color = to_srgb_color(albedo * (light.ambient + (1.0 - light.ambient) * diff));
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// GouraudShader
// ─────────────────────────────────────────────────────────────────────────────
vec4 GouraudShader::vertex(const int iface, const int nthvert) {
    cur_face = iface;
    // 光照在 **顶点** 上就算完了，片元阶段只剩一次插值
    varying_intensity[nthvert] = std::max(0.0, model.normal(iface, nthvert) * light.light_dir);
    varying_uv.set_col(nthvert, model.uv(iface, nthvert));
    return to_clip(model.vert(iface, nthvert));
}

bool GouraudShader::fragment(const vec3& bar, TGAColor& color) {
    const double diff = varying_intensity * bar;              // 三个顶点光强的加权平均
    const vec2 uv = varying_uv * bar;
    const vec3 albedo = srgb_to_linear(model.diffuse(cur_face, uv));

    color = to_srgb_color(albedo * (light.ambient + (1.0 - light.ambient) * diff));
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// PhongShader
// ─────────────────────────────────────────────────────────────────────────────
vec4 PhongShader::vertex(const int iface, const int nthvert) {
    cur_face = iface;
    face_dirty_ = true;
    const vec3 world = model.vert(iface, nthvert);
    varying_world .set_col(nthvert, world);
    varying_normal.set_col(nthvert, model.normal(iface, nthvert));
    varying_uv    .set_col(nthvert, model.uv(iface, nthvert));
    return to_clip(world);
}

bool PhongShader::fragment(const vec3& bar, TGAColor& color) {
    const vec2 uv    = varying_uv * bar;
    const vec3 world = varying_world * bar;

    // ── 法线 ──
    // 插值三个顶点的法线。注意插值会让长度缩短（两个单位向量的中点长度 < 1），
    // 所以必须重新归一化，否则光强会莫名其妙地偏暗。
    vec3 n = varying_normal * bar;
    const double len = norm(n);
    if (!std::isfinite(len) || len < 1e-12) return false;
    n = n / len;

    // ── 法线贴图 ──
    // 用贴图记录的高频细节去扰动几何法线，让低面数模型也能有毛孔、皱纹、铆钉。
    // 几何本身没变，变的只是光照计算时用的法线方向。
    if (face_dirty_) {
        // 同一个 shader 顺序绘制多个面。每个面重新选择贴图，避免沿用上一个面的材质。
        face_dirty_ = false;
        normal_map_ = light.use_normal_map ? model.normal_map(cur_face) : Model::NormalMapView{};
        if (normal_map_.texture && normal_map_.tangent_space) {
            frame_ = TangentFrame::prepare(varying_world, varying_uv);
            if (!frame_.valid()) normal_map_ = {};
        }
    }
    if (normal_map_.texture) {
        const vec3 tex_n = normal_map_.texture->sample_normal(uv);
        n = normal_map_.tangent_space ? frame_.to_world(n, tex_n) : tex_n;
    }

    const vec3& l = light.light_dir;                       // 表面 → 光源
    const double n_dot_l = n * l;
    const double diff = std::max(0.0, n_dot_l);            // 漫反射：兰伯特余弦定律

    // ── 高光（Blinn-Phong）──
    // 用"半程向量" h = normalize(l + v) 与法线的夹角来衡量高光强度，
    // 而不是原始 Phong 的"反射向量 r 与视线 v 的夹角"。
    // 两者视觉效果接近，但半程向量少算一次反射，且在掠射角下表现更稳定。
    double spec = 0.0;
    if (light.use_spec && diff > 0.0) {
        const vec3 v = normalized(light.eye - world);      // 表面 → 相机
        const vec3 h = normalized(l + v);
        const double shininess = (light.shininess_override > 0)
                               ? light.shininess_override
                               : model.shininess(cur_face);
        spec = std::pow(std::max(0.0, n * h), shininess)   // 指数越大，高光斑越小越锐
             * model.specular(cur_face, uv);               // 高光贴图逐像素调制强度
    }

    // ── 阴影 ──
    const double vis = shadow_factor(light, world, n_dot_l);

    // ── 合成 ──
    // 环境光不受阴影影响（它代表来自各个方向的间接光），
    // 漫反射和高光则要乘上可见度。
    const vec3 albedo = srgb_to_linear(model.diffuse(cur_face, uv));
    const vec3 ks     = model.spec_color(cur_face);
    const vec3 lit    = albedo * (light.ambient + (1.0 - light.ambient) * diff * vis)
                      + ks * (spec * vis);

    color = to_srgb_color({ lit.x * light.light_color.x,
                            lit.y * light.light_color.y,
                            lit.z * light.light_color.z });
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// DebugShader
// ─────────────────────────────────────────────────────────────────────────────
vec4 DebugShader::vertex(const int iface, const int nthvert) {
    cur_face = iface;
    varying_normal.set_col(nthvert, model.normal(iface, nthvert));
    varying_uv    .set_col(nthvert, model.uv(iface, nthvert));
    return to_clip(model.vert(iface, nthvert));
}

bool DebugShader::fragment(const vec3& bar, TGAColor& color) {
    if (kind == Kind::Normal) {
        vec3 n = varying_normal * bar;
        const double len = norm(n);
        if (len < 1e-12) return false;
        n = n / len;
        // 法线分量的范围是 [-1,1]，颜色是 [0,1]，所以做 (n+1)/2 的映射。
        // 于是 +X 偏红、+Y 偏绿、+Z 偏蓝，朝向相机的面呈淡蓝紫色。
        color = to_color((n + vec3{ 1, 1, 1 }) * 0.5);
    } else {
        const vec2 uv = varying_uv * bar;
        // u → 红，v → 绿。贴图坐标越界时会看到颜色回绕，接缝一目了然。
        color = to_color({ uv.x, uv.y, 0.25 });
    }
    return true;
}
