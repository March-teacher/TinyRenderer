#include "model.h"
#include "asset_loader.h"
#include <algorithm>
#include <cmath>
#include <utility>

// 兼容直接从文件构造单个模型的调用。贴图由模型持有，临时加载器可以立即销毁。
Model::Model(const std::string& filename, const bool force_checker)
    : Model(AssetLoader{}.load_model(filename, force_checker)) {}

// ─────────────────────────────────────────────────────────────────────────────
// 缺失法线时生成平滑顶点法线
//
// 做法：把每个三角形的面法线累加到它的三个顶点上，最后归一化。
// 这里刻意 **不** 对叉乘结果做归一化——叉乘的模长恰好等于三角形面积的两倍，
// 于是大三角形自然获得更大权重，得到的是"面积加权平均法线"，
// 比等权平均更贴近真实曲面。
// ─────────────────────────────────────────────────────────────────────────────
void Model::generate_smooth_normals() {
    normals.assign(verts.size(), vec3{ 0, 0, 0 });

    for (int f = 0; f < nfaces(); f++) {
		// 得到三个顶点的坐标索引，计算叉积得到面法线（未归一化）
        const int ia = face_vrt[f * 3 + 0];
        const int ib = face_vrt[f * 3 + 1];
        const int ic = face_vrt[f * 3 + 2];
        const vec3 n = cross(verts[ib] - verts[ia], verts[ic] - verts[ia]); // 模长 = 2×面积
        normals[ia] = normals[ia] + n;
        normals[ib] = normals[ib] + n;
        normals[ic] = normals[ic] + n;
    }

    for (vec3& n : normals) {
        const double len = norm(n);
        n = (len > 1e-12) ? n / len : vec3{ 0, 0, 1 }; // 孤立顶点给个任意方向，避免 NaN
    }

    // 顶点法线与顶点一一对应，所以法线索引可以直接复用顶点索引
    face_nrm = face_vrt;
}

// ─────────────────────────────────────────────────────────────────────────────
// 程序化背景
//
// 一块朝上（法线 +Y）的正方形，由两个三角形拼成。它有两个作用：
//   1. 承接阴影 —— 没有接受体的话，阴影贴图算得再准也看不见；
//   2. 提供空间参照 —— 棋盘格向远处的收缩能直观体现"这是透视投影不是正交投影"。
// ─────────────────────────────────────────────────────────────────────────────
Model Model::make_background(const vec3 center, const double half_size, const int checker_squares) {
    Model m;
    m.model_name = "background";

    // 四个角，从上往下看呈逆时针排列，使叉乘得到的面法线朝上（+Y）
    m.verts = {
        { center.x - half_size, center.y, center.z + half_size },
        { center.x + half_size, center.y, center.z + half_size },
        { center.x + half_size, center.y, center.z - half_size },
        { center.x - half_size, center.y, center.z - half_size },
    };
    m.tex_coords = { {0, 0}, {1, 0}, {1, 1}, {0, 1} };
    m.normals    = { {0, 1, 0} };

    // 两个三角形：(0,1,2) 和 (0,2,3)
    const int tri[2][3] = { {0, 1, 2}, {0, 2, 3} };
    for (const auto& t : tri) {
        for (const int k : t) {
            m.face_vrt.push_back(k);
            m.face_tex.push_back(k);
            m.face_nrm.push_back(0);
        }
        m.face_mtl.push_back(-1);
    }

    // 地板用低饱和度的冷灰棋盘格，避免抢模型的视觉重点
    auto checker = std::make_shared<Texture>();
    checker->make_checker(512, checker_squares,
                          vec3{ 0.62, 0.63, 0.66 }, vec3{ 0.38, 0.40, 0.44 });
    m.map_diffuse = std::move(checker);
    m.ok = true;
    return m;
}

// ─────────────────────────────────────────────────────────────────────────────
// 数量查询
// ─────────────────────────────────────────────────────────────────────────────
int Model::nverts()     const { return (int)verts.size(); }
int Model::ntexcoords() const { return (int)tex_coords.size(); }
int Model::nnormals()   const { return (int)normals.size(); }
int Model::nfaces()     const { return (int)face_vrt.size() / 3; }
int Model::nlines()     const { return (int)line_vrt.size() / 2; }
int Model::nmaterials() const { return (int)materials.size(); }

// ─────────────────────────────────────────────────────────────────────────────
// 顶点属性访问
// ─────────────────────────────────────────────────────────────────────────────

// 按全局下标获取顶点坐标
vec3 Model::vert(const int i) const {
    return verts[i];
}

// 按面序号 + 面内顶点序号获取顶点坐标
vec3 Model::vert(const int iface, const int nthvert) const {
    return verts[face_vrt[iface * 3 + nthvert]];
}

// 按面序号 + 面内顶点序号获取纹理坐标；若该顶点无纹理坐标则返回零向量
vec2 Model::uv(const int iface, const int nthvert) const {
    const int idx = face_tex[iface * 3 + nthvert];
    return (idx >= 0) ? tex_coords[idx] : vec2{};
}

// 三角形的几何面法线：两条边叉乘再归一化。
// 顶点绕序（OBJ 约定为逆时针）决定它朝向物体外侧还是内侧。
vec3 Model::face_normal(const int iface) const {
    const vec3 a = vert(iface, 0), b = vert(iface, 1), c = vert(iface, 2);
    const vec3 n = cross(b - a, c - a);
    const double len = norm(n);
    return (len > 1e-12) ? n / len : vec3{ 0, 0, 1 };
}

// 按面序号 + 面内顶点序号获取顶点法线。
// 该顶点没有法线数据时回落到面法线——这样至少能得到平直着色的效果，
// 而不是返回零向量导致光照全黑。
vec3 Model::normal(const int iface, const int nthvert) const {
    const int idx = face_nrm[iface * 3 + nthvert];
    if (idx < 0) return face_normal(iface);
    const vec3 n = normals[idx];
    const double len = norm(n);
    return (len > 1e-12) ? n / len : face_normal(iface);
}

// 按线段序号 + 端点序号（0/1）获取顶点坐标
vec3 Model::linevert(const int iline, const int nthvert) const {
    return verts[line_vrt[iline * 2 + nthvert]];
}

// ─────────────────────────────────────────────────────────────────────────────
// 材质与贴图查询
//
// 漫反射先检查棋盘格覆盖，常规回退顺序为材质贴图 → 模型级约定贴图 → 材质常量 → 默认值。
// 把这套优先级收敛在这里，着色器就只管"要颜色"，不必知道贴图究竟从哪来。
// ─────────────────────────────────────────────────────────────────────────────
vec3 Model::diffuse(const int iface, const vec2& uv) const {
    // 必须先于 map_Kd 判断，否则有 MTL 漫反射贴图的面无法观察 UV 棋盘格。
    if (checker && has_valid_uv(iface)) return checker->sample(uv);
    const int mi = face_mtl.empty() ? -1 : face_mtl[iface];
    if (mi >= 0) {
        const Material& m = materials[mi];
        if (m.map_Kd) return m.map_Kd->sample(uv);
        if (map_diffuse) return map_diffuse->sample(uv);
        return m.Kd;                        // 纯 MTL 模型走这条路径：用材质基色
    }
    if (map_diffuse) return map_diffuse->sample(uv);
    return { 0.75, 0.75, 0.75 };
}

double Model::specular(const int iface, const vec2& uv) const {
    const int mi = face_mtl.empty() ? -1 : face_mtl[iface];
    if (mi >= 0 && materials[mi].map_Ks) return materials[mi].map_Ks->sample_gray(uv);
    if (map_spec) return map_spec->sample_gray(uv);
    return 1.0; // 无高光贴图时不做逐像素调制，强度完全交给 Ks / Ns 控制
}

vec3 Model::spec_color(const int iface) const {
    const int mi = face_mtl.empty() ? -1 : face_mtl[iface];
    return (mi >= 0) ? materials[mi].Ks : vec3{ 0.30, 0.30, 0.30 };
}

double Model::shininess(const int iface) const {
    const int mi = face_mtl.empty() ? -1 : face_mtl[iface];
    return (mi >= 0) ? std::max(1.0, materials[mi].Ns) : 32.0;
}

bool Model::has_valid_uv(const int iface) const {
    // uv() 会将缺失值补为 (0,0)，这里要区分真实的原点和不完整的 UV 三角形。
    const int first = 3 * iface;
    for (int i = 0; i < 3; ++i) {
        const int index = face_tex[first + i];
        if (index < 0) return false;
        const vec2& uv = tex_coords[index];
        if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) return false;
    }
    return true;
}

Model::NormalMapView Model::normal_map(const int iface) const {
    const int mi = face_mtl.empty() ? -1 : face_mtl[iface];
    // MTL 的向量法线贴图按切线空间处理，即使同一个模型还有物体空间的 _nm.tga。
    const bool material_map = mi >= 0 && materials[mi].map_bump;
    if ((!material_map && !map_normal) || !has_valid_uv(iface)) return {};
    if (material_map) return { materials[mi].map_bump.get(), true };
    return { map_normal.get(), normal_map_is_tangent };
}

vec3 Model::sample_normal_map(const int iface, const vec2& uv) const {
    const auto map = normal_map(iface);
    return map.texture ? map.texture->sample_normal(uv) : vec3{ 0, 0, 1 };
}

// ─────────────────────────────────────────────────────────────────────────────
// 空间变换
// ─────────────────────────────────────────────────────────────────────────────
// 包围盒计算
void Model::bbox(vec3& vmin, vec3& vmax) const {
    if (verts.empty()) { vmin = vmax = vec3{}; return; }
    vmin = vmax = verts[0];
    for (const vec3& v : verts)
        for (const int i : {0, 1, 2}) {
            if (v[i] < vmin[i]) vmin[i] = v[i];
            if (v[i] > vmax[i]) vmax[i] = v[i];
        }
}

void Model::transform(const mat<4, 4>& M) {
    // 顶点是"点"，取 w=1，因此会参与平移
    for (vec3& v : verts)
        v = proj<3>(M * embed<4>(v, 1.0));

    // 法线不能直接乘 M！
    // 反例：把球体沿 x 方向压扁，表面变陡，法线应当朝 x 方向"张开"；
    // 但直接乘 M 会把法线也一起压扁，方向恰好错反。
    // 正确做法是乘 M 的逆转置矩阵，它保证变换后的法线仍垂直于变换后的切平面。
    // （只有当 M 是正交变换（纯旋转）时，两者才恰好相等。）
    const mat<4, 4> N = M.invert_transpose();
    for (vec3& n : normals) {
        // 取 w=0：法线是方向而非位置，不应受平移影响
        const vec3 t = proj<3>(N * embed<4>(n, 0.0));
        const double len = norm(t);
        if (len > 1e-12) n = t / len;
    }
}
