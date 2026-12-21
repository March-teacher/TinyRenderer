#include "asset_loader.h"
#include "scene.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
    void check(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }

    void write_file(const std::string& name, const std::string& text) {
        std::ofstream stream(std::filesystem::path(std::u8string(name.begin(), name.end())));
        stream << text;
        stream.close();
        check(stream.good(), "fixture write failed");
    }

    void write_map(const std::string& name, TGAColor color) {
        TGAImage map(1, 1, TGAImage::RGB);
        map.set(0, 0, color);
        check(map.write_tga_file(name, false, false), "fixture map write failed");
    }

    const std::string triangle =
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\n"
        "usemtl painted\nf 1/1 2/2 3/3\n";
    const std::string mesh = "asset-fixture/mesh.obj";
    const std::string red = "asset-fixture/materials/红 色.tga";

    void make_fixture() {
        std::filesystem::create_directories("asset-fixture/materials");
        write_map(red, {0, 0, 255, 255, 3});
        // OBJ 目录下放一份同名绿色贴图，错误的基准目录也能读到文件，但颜色不同。
        write_map("asset-fixture/红 色.tga", {0, 255, 0, 255, 3});
        write_file("asset-fixture/materials/scene lib.mtl",
                   "newmtl painted\nmap_Kd -s 1 1 1 红 色.tga # spaced filename\n"
                   "map_Ks -clamp on \"./红 色.tga\"\n"
                   "norm -bm 1 ..\\materials\\红 色.tga\n"
                   "newmtl green\nmap_Kd ../红 色.tga\n");
        write_file(mesh, "mtllib \"materials/scene lib.mtl\"\n" + triangle +
                         "usemtl green\nf -3/1 -2/2 -1/3\n");
        write_file("asset-fixture/bad.obj", triangle + "f 1 2 99\n");
    }

    void check_sharing() {
        AssetLoader loader;
        {
            const Model first = loader.load_model(mesh);
            check(first.valid() && first.nmaterials() == 2 && first.nfaces() == 2, "OBJ/MTL");
            check(first.diffuse(0, {}) == vec3{1, 0, 0} && first.diffuse(1, {}) == vec3{0, 1, 0},
                  "MTL-relative paths with distinct parents");
            check(first.specular(0, {}) == 1 && first.has_normal_map(0), "shared map semantics");
            check(loader.stats().texture_decodes == 2 && loader.stats().texture_hits == 2, "path aliases");

            const Model second = loader.load_model("asset-fixture/./mesh.obj");
            check(loader.stats().texture_decodes == 2 && loader.stats().texture_hits == 6, "second load");
            check(first.normal_map(0).texture == second.normal_map(0).texture, "cross-model identity");
            const Model separate(mesh);
            check(separate.normal_map(0).texture != first.normal_map(0).texture, "global cache");
            check(separate.diffuse(0, {}) == vec3{1, 0, 0}, "texture lost with temporary loader");
        }

        // 销毁所有引用后替换文件。若加载器强持有旧图，重载就会继续读到红色。
        write_map(red, {255, 0, 0, 255, 3});
        const auto next = loader.load_model(mesh);
        check(next.diffuse(0, {}) == vec3{0, 0, 1} && loader.stats().texture_decodes == 4, "expired entry");
    }

    void check_recovery() {
        // 空文件只触发 TGA 头部读取失败。修复同一路径后应重新尝试解码。
        const std::string file = "asset-fixture/retry.obj";
        write_file(file, "mtllib retry.mtl\n" + triangle);
        write_file("asset-fixture/retry.mtl", "newmtl painted\nKd 0.5 0 0\nmap_Kd retry.tga\n");
        write_file("asset-fixture/retry.tga", "");
        AssetLoader loader;
        const Model missing = loader.load_model(file);
        check(missing.valid() && missing.diffuse(0, {}) == vec3{0.5, 0, 0}, "material fallback");
        write_map("asset-fixture/retry.tga", {0, 255, 0, 255, 3});
        const auto repaired = loader.load_model(file);
        check(repaired.diffuse(0, {}) == vec3{0, 1, 0} && loader.stats().texture_decodes == 1 &&
              loader.stats().texture_hits == 0, "failed decode cached");

        Scene scene;
        check(scene.add_model(mesh) && scene.add_model(mesh), "scene loading");
        const auto version = scene.geometry_version();
        check(!scene.add_model("asset-fixture/bad.obj") && scene.models().size() == 2 &&
              version == scene.geometry_version(), "failed model changed geometry");
        check(scene.models()[0].normal_map(0).texture == scene.models()[1].normal_map(0).texture,
              "scene did not reuse loader");
        Scene unrelated;
        check(unrelated.add_model(mesh) &&
              unrelated.models()[0].normal_map(0).texture != scene.models()[0].normal_map(0).texture,
              "fresh scenes shared a global texture cache");
    }
}

int main() try {
    make_fixture();
    check_sharing();
    check_recovery();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
