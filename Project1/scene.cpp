#include "scene.h"
#include <algorithm>
#include <utility>

bool Scene::add_model(const std::string& path, const bool force_checker) {
    // Model 构造函数负责真正的 OBJ/MTL/贴图加载。
    // Scene 这里只做"是否接受进场景"这一层判断，避免半加载失败的模型污染后续流程。
    Model m(path, force_checker);
    if (!m.valid()) return false;
    geometry_changed();
    models_.push_back(std::move(m));
    return true;
}

void Scene::bbox(vec3& vmin, vec3& vmax) const {
    if (models_.empty()) { vmin = vmax = vec3{}; return; }

    // 多模型场景要合并每个模型自己的 AABB。
    // first 用来处理"第一个有效模型"：不能把 vmin/vmax 初始化成 0，
    // 否则全在正坐标或全在负坐标的模型会被原点错误地撑大包围盒。
    bool first = true;
    for (const Model& m : models_) {
        if (m.nverts() == 0) continue;
        vec3 lo, hi;
        m.bbox(lo, hi);
        if (first) { vmin = lo; vmax = hi; first = false; continue; }
        for (const int i : {0, 1, 2}) {
            vmin[i] = std::min(vmin[i], lo[i]);
            vmax[i] = std::max(vmax[i], hi[i]);
        }
    }
    if (first) vmin = vmax = vec3{};
}

void Scene::fit_to_unit_cube() {
    if (models_.empty()) return;

    // 归一化发生在 Scene 层，而不是 Model 层。
    // 这样多个 OBJ（例如头、眼睛、附件）会一起缩放和平移，彼此的相对位置不会变。
    vec3 vmin, vmax;
    bbox(vmin, vmax);

    const vec3 center = (vmin + vmax) * 0.5;

    // 用最长边的一半作为缩放基准，保证三个轴都落进 [-1,1]。
    // 用最长边而非各轴分别缩放，是为了不破坏模型的长宽比。
    double half = 0;
    for (const int i : {0, 1, 2}) half = std::max(half, (vmax[i] - vmin[i]) * 0.5);
    if (half < 1e-12) half = 1.0;  // 退化场景（所有点重合）防除零

    // 先平移到原点，再等比缩放。矩阵按"从右往左作用"读：S · T
    mat<4, 4> T = mat<4, 4>::identity();
    for (const int i : {0, 1, 2}) T[i][3] = -center[i];
    mat<4, 4> S = mat<4, 4>::identity();
    for (const int i : {0, 1, 2}) S[i][i] = 1.0 / half;

    const mat<4, 4> M = S * T;
    geometry_changed();
    for (Model& m : models_) m.transform(M);
}

void Scene::add_floor() {
    vec3 vmin, vmax;
    bbox(vmin, vmax);

    // 地板铺在场景底部，稍微下沉一点点，避免与贴地的模型面重合导致 z-fighting
    const double y = vmin.y - (vmax.y - vmin.y) * 0.002 - 1e-4;
    const vec3 c{ (vmin.x + vmax.x) * 0.5, y, (vmin.z + vmax.z) * 0.5 };

    // 地板尺寸取场景水平跨度的 2.5 倍，既能接住阴影又不会大到抢镜
    const double span = std::max({ vmax.x - vmin.x, vmax.z - vmin.z, 1e-3 });
    geometry_changed();
    models_.push_back(Model::make_background(c, span * 1.25, 10));
}

void Scene::prepare(const SceneBuildOptions& opt) {
    // 预处理顺序很重要：先把模型 fit 到标准空间，再按标准空间的尺寸添加地板。
    // 反过来会把地板也一起参与 fit，导致主体模型在画面里变小。
    if (opt.fit)   fit_to_unit_cube();
    if (opt.floor) add_floor();
}
