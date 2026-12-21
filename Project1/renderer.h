#pragma once

#include "pass_matrices.h"
#include "render_context.h"
#include "render_options.h"

class Scene;
struct Lighting;

// 无实例状态。Scene 和 FrameRequest 是输入，所有跨帧可写数据归调用方的工作区所有。
class Renderer {
public:
    // 离线输出按值返回，图像寿命独立于场景和临时工作区。
    [[nodiscard]] static TGAImage render(const Scene& scene, const FrameRequest& request,
                                         TGAImage* depth_out = nullptr);

    // 预览借用图像，直到同一工作区下次渲染或销毁。保留快照时请显式复制。
    // 两个入口的 depth_out 都由调用方持有。线框没有深度，传入时会被清空。
    [[nodiscard]] static const TGAImage& render(const Scene& scene, const FrameRequest& request,
                                                RenderContext& context, TGAImage* depth_out = nullptr);

    // w、h 是实际光栅化尺寸（已计入 SSAA）。线框与实体使用同一套观察和投影约定。
    [[nodiscard]] static PassMatrices camera_matrices(const FrameRequest& request, int w, int h);

private:
    static TGAImage& render_frame(const Scene& scene, const FrameRequest& request,
                                  RenderContext& context, TGAImage* depth_out);
    static void prepare_shadow(const Scene& scene, Lighting& light, int size, RenderContext& context);
    static void render_wireframe(const Scene& scene, const PassMatrices& pass, TGAImage& image);
    static TGAImage& post_process(ShaderMode mode, int ss, RenderContext& context, TGAImage* depth_out);
};
