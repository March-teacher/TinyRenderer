#include "renderer.h"
#include "scene.h"
#include "shaders.h"
#include "our_gl.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

PassMatrices Renderer::camera_matrices(const FrameRequest& opt, const int w, const int h) {
    if (w <= 0 || h <= 0) throw std::invalid_argument("Invalid camera dimensions");
    return {lookat(opt.eye, opt.center, opt.up),
            perspective(opt.fov, static_cast<double>(w) / h, 0.05, 100.0),
            viewport(0, 0, w, h)};
}

namespace {
    Lighting make_lighting(const FrameRequest& opt) {
        // 先按模式验证请求，避免无效枚举清掉已显示的图像。无光照视图无需合法光向。
        switch (opt.mode) {
        case ShaderMode::Wire:
        case ShaderMode::Normal:
        case ShaderMode::UV:
        case ShaderMode::Depth:
            return {};
        case ShaderMode::Flat:
        case ShaderMode::Gouraud:
        case ShaderMode::Phong: {
            const double length = norm(opt.light_dir);
            if (!(length > 0) || !std::isfinite(length))
                throw std::invalid_argument("Invalid light direction");
            Lighting light;
            light.light_dir = opt.light_dir / length;
            light.ambient = opt.ambient;
            light.eye = opt.eye;
            light.use_normal_map = opt.normal_map;
            light.use_spec = opt.spec;
            light.shininess_override = opt.shininess;
            return light;
        }
        }
        throw std::invalid_argument("Invalid shader mode");
    }

    // 把一个模型的所有三角形喂给光栅化器
    void draw_model(const PassMatrices& pass, const Model& model, IShader& shader,
                    RenderTarget& target, const bool cull) {
        for (int f = 0; f < model.nfaces(); f++) {
            vec4 clip[3];
            for (int v = 0; v < 3; v++)
                clip[v] = shader.vertex(pass, f, v);   // 顶点着色器：模型属性 → 裁剪空间坐标
            // rasterize 负责裁剪、透视除法、重心插值、深度测试和调用 fragment。
            rasterize(pass, clip, shader, target, cull);
        }
    }

    // 每个模型用自己的局部着色器保存三角形插值量，不跨模型或跨会话共享。
    void draw_main_pass(const Scene& scene, const PassMatrices& pass, const FrameRequest& opt,
                        const Lighting& light, RenderTarget& target) {
        for (const Model& model : scene.models()) {
            const auto draw = [&](IShader&& shader) {
                draw_model(pass, model, shader, target, opt.cull);
            };
            switch (opt.mode) {
            case ShaderMode::Flat:    draw(FlatShader(model, light)); break;
            case ShaderMode::Gouraud: draw(GouraudShader(model, light)); break;
            case ShaderMode::Phong:   draw(PhongShader(model, light)); break;
            case ShaderMode::Normal:  draw(DebugShader(model, DebugShader::Kind::Normal)); break;
            case ShaderMode::UV:      draw(DebugShader(model, DebugShader::Kind::UV)); break;
            case ShaderMode::Depth:   draw(DepthShader(model)); break;
            case ShaderMode::Wire:    throw std::logic_error("Wireframe has a separate pass");
            }
        }
    }
} // namespace

void Renderer::prepare_shadow(const Scene& scene, Lighting& light, int size, RenderContext& context) {
    auto& cache = context.shadow_;
    const auto geometry = scene.geometry_version();
    const vec3& d = light.light_dir;
    // 阴影相机只由几何包围盒、单位光向量和阴影图边长决定。
    // 主相机、材质、法线贴图和窗口宽高比变化时，仍可复用同一张光源深度图。
    const bool hit = cache.geometry && cache.geometry == geometry &&
                     cache.target.w == size && cache.direction == d;
    if (!hit) {
        // 先作废，全部画完再发布。分配或绘制中途失败时，不能把半张图当成有效缓存。
        cache.geometry.reset();
        // 阴影贴图本质上是一张"从光源看过去的深度图"。
        // 主渲染时，只要某个像素比这张图里记录的最近深度更远，就说明它被遮住了。
        vec3 vmin, vmax;
        scene.bbox(vmin, vmax);
        const vec3 center = (vmin + vmax) * 0.5;
        // 场景包围球半径：用对角线长度的一半，保证整个场景都装得下
        const double radius = std::max(1e-3, norm(vmax - vmin) * 0.5);

        // 把"相机"放到光源方向上足够远处，正对场景中心
        const double distance = radius * 3.0;
        const vec3 light_eye = center + light.light_dir * distance;

        // up 不能与视线方向平行，否则叉乘退化成零向量。
        // 光从正上方打下来时（light_dir ≈ (0,1,0)）就会撞上这种情况。
        const vec3 up = (std::abs(light.light_dir.y) > 0.99) ? vec3{ 0, 0, 1 } : vec3{ 0, 1, 0 };

        cache.target.reset_depth_only(size, size);
        // 平行光使用正交投影。光源与主相机各有一份矩阵，后续无需恢复隐式状态。
        const PassMatrices pass{
            lookat(light_eye, center, up),
            orthographic(radius * 1.05, 1.0, std::max(1e-3, distance - radius * 1.5),
                         distance + radius * 1.5),
            viewport(0, 0, size, size)
        };
        cache.matrix = pass.viewport * pass.projection * pass.view;

        for (const Model& m : scene.models()) {
            DepthShader depth_shader(m);
            // 阴影趟必须关闭背面剔除：物体的背面同样会挡光，
            // 剔掉它们会让薄壁物体（比如地板下方）漏光。
            draw_model(pass, m, depth_shader, cache.target, false);
        }
        cache.direction = d;
        cache.geometry = geometry;
    }

    // 阴影图和投影到这张图的矩阵始终成对交给当前帧。
    light.shadow_matrix = cache.matrix;
    light.shadow_map = &cache.target;
    context.stats_.shadow = hit ? ShadowStatus::Reused : ShadowStatus::Rebuilt;
    context.stats_.shadow_size = size;
}

TGAImage Renderer::render(const Scene& scene, const FrameRequest& opt, TGAImage* depth_out) {
    // 只在临时工作区即将销毁时移出图像，持续预览保留其分配容量。
    RenderContext context;
    return std::move(render_frame(scene, opt, context, depth_out));
}

const TGAImage& Renderer::render(const Scene& scene, const FrameRequest& opt,
                                 RenderContext& context, TGAImage* depth_out) {
    return render_frame(scene, opt, context, depth_out);
}

TGAImage& Renderer::render_frame(const Scene& scene, const FrameRequest& opt,
                                 RenderContext& context, TGAImage* depth_out) {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    const auto start = Clock::now();
    const int ss = std::clamp(opt.ssaa, 1, 4);
    const int limit = std::numeric_limits<int>::max() / ss;
    if (opt.width <= 0 || opt.height <= 0 || opt.width > limit || opt.height > limit)
        throw std::invalid_argument("Invalid render dimensions");
    const int w = opt.width * ss, h = opt.height * ss;
    const bool wire = opt.mode == ShaderMode::Wire;
    // 写入工作区前先验证相机和光源。无效相机不能提前触发一次阴影重建。
    const auto pass = camera_matrices(opt, w, h);
    const auto camera_ready = Clock::now();
    auto light = make_lighting(opt);
    auto& stats = context.stats_;
    stats = {};
    if (opt.shadow && opt.mode == ShaderMode::Phong) {
        prepare_shadow(scene, light, std::max({1024, w, h}), context);
        // 保持原分项口径。阴影包含光照准备，主趟包含相机设置。
        stats.shadow_ms = Milliseconds(Clock::now() - camera_ready).count();
    }

    auto& target = context.main_;
    if (wire) {
        target.color.reset_rgb(w, h, opt.background);
        render_wireframe(scene, pass, target.color);
    } else {
        target.reset(w, h, opt.background);
        draw_main_pass(scene, pass, opt, light, target);
    }

    const auto post_start = Clock::now();
    stats.main_ms = Milliseconds(post_start - start).count() - stats.shadow_ms;
    TGAImage& result = post_process(opt.mode, ss, context, depth_out);
    stats.post_ms = Milliseconds(Clock::now() - post_start).count();
    return result;
}

TGAImage& Renderer::post_process(const ShaderMode mode, int ss, RenderContext& context, TGAImage* depth_out) {
    auto& target = context.main_;
    const bool depth_view = mode == ShaderMode::Depth;
    // 深度视图可直接覆盖主趟的白色占位图。普通颜色视图另存深度时才需要临时图。
    if (mode == ShaderMode::Wire) {
        if (depth_out) *depth_out = {};
    } else if (depth_view) {
        depth_to_image(target, target.color);
    } else if (depth_out) {
        if (ss == 1) depth_to_image(target, *depth_out);
        else {
            depth_to_image(target, context.depth_rgb_);
            downsample(context.depth_rgb_, ss, *depth_out);
        }
    }
    if (ss > 1) downsample(target.color, ss, context.resolved_);
    TGAImage& result = ss == 1 ? target.color : context.resolved_;
    if (depth_view && depth_out) *depth_out = result;
    return result;
}

// 旧接口只做参数转发。保留这两处定义，原有的调用程序可逐步迁移。
TGAImage Scene::render(const RenderOptions& opt, TGAImage* depth_out) const {
    return Renderer::render(*this, opt, depth_out);
}

const TGAImage& Scene::render(const RenderOptions& opt, RenderContext& context, TGAImage* depth_out) const {
    return Renderer::render(*this, opt, context, depth_out);
}
