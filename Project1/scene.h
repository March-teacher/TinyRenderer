#pragma once

#include <memory>
#include <string>
#include <vector>
#include "asset_loader.h"
#include "render_context.h"
#include "render_options.h"

// 只用对象身份区分几何版本。复制场景时可以共享标记，修改任一副本后各自换新。
struct SceneGeometryVersion {};

// Scene 管理世界空间下的几何和材质。先在单线程内完成场景组装，渲染期间只读。
// 多个会话可读取同一份 Scene，每个并发调用必须有自己的 RenderContext。
class Scene {
    AssetLoader loader_; // 同一场景的不同模型共享已解码的贴图。
    std::vector<Model> models_;
    std::shared_ptr<const SceneGeometryVersion> geometry_ = std::make_shared<SceneGeometryVersion>();
    void geometry_changed() { geometry_ = std::make_shared<SceneGeometryVersion>(); }

public:
    Scene() = default;
    explicit Scene(AssetLoadOptions options) : loader_(options) {}

    // 返回独立持有的版本快照，改变场景后旧版本仍可安全比较。
    std::shared_ptr<const SceneGeometryVersion> geometry_version() const { return geometry_; }

    // 加载一个模型；返回是否成功。失败时不会把模型加进场景。
    bool add_model(const std::string& path, bool force_checker = false);

    const std::vector<Model>& models() const { return models_; }
    bool empty() const { return models_.empty(); }
    // 只在诊断或测量加载时读取。像素按文件去重，场景副本可能共享同一批贴图。
    [[nodiscard]] AssetLoadStats asset_stats() const { return loader_.stats(); }

    // 场景整体的轴对齐包围盒
    void bbox(vec3& vmin, vec3& vmax) const;

    // 把 **整个场景** 平移到原点并等比缩放到 [-1,1]³。
    // 关键点是所有模型共用一次变换：如果各自归一化，
    // 人头和眼球就会被缩放到不同比例，五官全部错位。
    void fit_to_unit_cube();

    // 在场景底部加一块程序化地板。必须在 fit 之后调用，
    // 这样地板的尺寸才能按最终的场景大小来定。
    void add_floor();

    // 所有模型加载后调用一次。先整体归一化，再按最终尺寸添加地板。
    void prepare(const SceneBuildOptions& opt = {});

    // 保留原有调用方式，两个重载都委托给 Renderer，场景本身不维护绘制状态。
    // depth_out 非空时额外写入主趟深度可视化图。线框模式将 *depth_out 置为空图。
    TGAImage render(const RenderOptions& opt, TGAImage* depth_out = nullptr) const;

    // 持续预览借用工作区的图像，有效期到下次渲染或工作区销毁。需要快照时显式复制。
    const TGAImage& render(const RenderOptions& opt, RenderContext& context,
                           TGAImage* depth_out = nullptr) const;
};
