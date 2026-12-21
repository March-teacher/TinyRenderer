#include "shaders.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    void make_map(const char* name, TGAColor color) {
        TGAImage map(1, 1, TGAImage::RGB);
        map.set(0, 0, color);
        check(map.write_tga_file(name, false, false), "could not write TGA fixture");
    }

    void make_fixture() {
        std::filesystem::create_directories("phong-fixture");
        // TGAColor 按 BGR 排列。让材质贴图指向局部 +X，模型级贴图指向物体 +Y。
        make_map("phong-fixture/local.tga",    {128, 128, 255, 255, 3});
        make_map("phong-fixture/mixed_nm.tga", {128, 255, 128, 255, 3});
        std::ofstream mtl("phong-fixture/mixed.mtl");
        mtl << "newmtl local\nKd 0.8 0.8 0.8\nnorm local.tga\n"
               "newmtl global\nKd 0.8 0.8 0.8\n";
        mtl.close();
        check(mtl.good(), "could not write MTL fixture");

        // 同一几何反复切换材质和 UV。面 2 的缺失坐标补零后恰好能构成有效三角形。
        std::ofstream obj("phong-fixture/mixed.obj");
        obj << "mtllib mixed.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\n"
               "vt 0 0\nvt -1 0\nvt 0 1\nvt 1 0\nvn 0 0 1\nvn 1 0 0\n"
               "usemtl local\nf 1/1/1 2/2/1 3/3/1\n"      // 0 镜像 U
               "usemtl global\nf 1/1/1 2/3/1 3/4/1\n"     // 1 交换 UV 轴
               "usemtl local\nf 1//1 2/4/1 3/3/1\n"       // 2 首个 vt 缺失
               "f 1/1/1 2/1/1 3/1/1\n"                   // 3 UV 全重合
               "f 1/1/2 2/4/2 3/3/2\n"                   // 4 法线位于面内
               "f 1/1/1 2/4/1 3/3/1\n"                   // 5 正常 U
               "usemtl global\nf 1/1/1 2/1/1 3/1/1\n"     // 6 物体空间不需要切线
               "usemtl local\nf 1/1/2 2/2/1 3/3/1\n";     // 7 只有第一个顶点的法线在面内
        obj.close();
        check(obj.good(), "could not write OBJ fixture");
    }

    void check_shading() {
        const Model model("phong-fixture/mixed.obj");
        check(model.valid() && model.nfaces() == 8 && model.nmaterials() == 2, "fixture load");
        check(model.has_normal_map(0) && model.normal_map(0).tangent_space, "material space");
        check(model.has_normal_map(1) && !model.normal_map(1).tangent_space, "object space");
        check(!model.has_normal_map(2), "missing vt should disable mapping");
        check(norm(model.sample_normal_map(0, {}) - vec3{1, 0, 0}) < 0.01, "material precedence");
        check(norm(model.sample_normal_map(1, {}) - vec3{0, 1, 0}) < 0.01, "model fallback");

        Lighting light;
        light.use_spec = false;
        light.ambient = 0;
        PhongShader shader(model, light);
        const PassMatrices pass{}; // 本测试直接指定重心坐标，不依赖相机投影。
        const auto shade = [&](int face, vec3 direction) {
            light.light_dir = direction;
            // 同一实例交替绘制多个面，且不依赖哪个顶点最后提交。
            for (int corner : {2, 0, 1}) shader.vertex(pass, face, corner);
            TGAColor first, next;
            check(shader.fragment({0.2, 0.3, 0.5}, first), "discarded fragment");
            check(shader.fragment({0.5, 0.4, 0.1}, next), "discarded next fragment");
            check(first[2] == next[2], "constant map changed within face");
            return first[2];
        };
        // Kd = 0.8、零环境光、无高光，法线对准光源时应接近 0.8 * 255 = 204。
        check(shade(0, {-1, 0, 0}) == 204, "mirrored local map");
        check(shade(1, {0, 1, 0}) == 204, "object map must bypass UV rotation");
        check(shade(2, {0, 0, 1}) == 204, "missing UV");
        check(shade(3, {0, 0, 1}) == 204, "degenerate UV");
        check(shade(4, {1, 0, 0}) == 204, "singular tangent frame");
        check(shade(5, {1, 0, 0}) == 204, "valid frame after fallback");
        check(shade(6, {0, 1, 0}) == 204, "object map on constant UV");
        light.use_normal_map = false;
        check(shade(0, {-1, 0, 0}) == 0 && shade(1, {0, 0, 1}) == 204, "disabled maps");
        light.use_normal_map = true;
        check(shade(0, {-1, 0, 0}) == 204, "maps not restored");

        // 同一面的首个片元方程奇异，回退只对该片元生效。下一个片元仍须应用镜像 U。
        light.light_dir = {-1, 0, 0};
        for (int corner : {0, 1, 2}) shader.vertex(pass, 7, corner);
        TGAColor color;
        check(shader.fragment({1, 0, 0}, color) && color[2] == 0, "grazing fragment");
        check(shader.fragment({0, 0.5, 0.5}, color) && color[2] == 204, "per-fragment recovery");

        const Model floor = Model::make_background({}, 1, 2);
        check(!floor.has_normal_map(0), "checker is not a normal map");
    }

    void check_repeat() {
        Texture tex;
        tex.make_checker(2, 2, {1, 0, 0}, {0, 1, 0});
        check(norm(tex.sample({-0.75, 1.75}) - tex.sample({0.25, 0.75})) < 1e-12, "repeat");
        check(norm(tex.sample({1e200, -1e200}) - tex.sample({0, 0})) < 1e-12, "large UV");
        const double inf = std::numeric_limits<double>::infinity();
        check(norm(tex.sample({inf, 0}) - vec3{1, 0, 1}) < 1e-12, "invalid UV");
    }
}

int main() try {
    make_fixture();
    check_shading();
    check_repeat();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
