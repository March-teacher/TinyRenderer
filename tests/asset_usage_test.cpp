#include "asset_loader.h"
#include "render_presets.h"
#include "scene.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
    void check(bool ok, const char* reason) {
        if (!ok) throw std::runtime_error(reason);
    }

    const std::string dir = "asset-usage-fixture/";
    const std::string vertices =
        "\xef\xbb\xbf\tv +0 0 0\r\nv 1e+0 0 0\nv 1 1 0\nv 0 1 0 # end\n"
        "vt 0\nvt +1.0 0\nvt 1 1\nvt 0 1\nvn 0 0 +2\n";
    const std::string face = "f 1/1 2/2 3/3\n";
    const vec3 red{1, 0, 0};
    const vec3 blue{0, 0, 1};

    void write(const std::string& name, const std::string& data) {
        std::ofstream out(dir + name, std::ios::binary);
        out << data;
        out.close();
        check(out.good(), "writing a fixture failed");
    }

    void map(const std::string& name, bool is_red = true) {
        TGAImage pixel(1, 1, TGAImage::RGB);
        pixel.set(0, 0, is_red ? TGAColor{0, 0, 255} : TGAColor{255, 0, 0});
        check(pixel.write_tga_file(dir + name, false, false), "writing a texture failed");
    }

    void check_binding() {
        // 故意把材质库放在 usemtl 和面之后。四边形的两个三角形都应绑定第一个同名材质。
        write("late.obj", vertices +
              "usemtl \"paint #1\"\n\tf\t-4/1/1 -3/2/1 -2/3/1 -1/4/1# quad\n"
              "usemtl second # inline\nf +1/1 2/2 3/3\nl -4 -3 -2\n"
              "mtllib \"sub\\color #1.mtl\" # library\n");
        write("sub/color #1.mtl",
              "\xef\xbb\xbfnewmtl \"paint #1\"\nKs .25 .5 .75\nNs +1.2e1\n"
              "map_Kd -s -0.5 2 1 \"red #1.tga\" # comment\n"
              "map_Ks -mm 0 1 \"./red #1.tga\"\nnorm -bm 1 \"red #1.tga\"\n"
              "newmtl second\nmap_Kd \"red #1.tga\"\nmap_Ks \"red #1.tga\"\nnorm \"red #1.tga\"\n"
              "newmtl \"paint #1\"\nmap_Kd blue.tga\nnewmtl unused\nbump missing.tga\n");
        map("sub/red #1.tga");
        map("sub/blue.tga", false);
        // 三个通道都有材质来源。目录里即使有同名约定贴图也不应多解码一张。
        for (const auto suffix : {"_diffuse", "_nm_tangent", "_spec"})
            map(std::string("late") + suffix + ".tga", false);

        AssetLoader loader;
        const auto model = loader.load_model(dir + "late.obj");
        check(model.valid() && model.nfaces() == 3 && model.nlines() == 2 &&
              model.nmaterials() == 4 && model.nnormals() == 1, "late material binding");
        check(model.vert(1, 1) == vec3{1, 1, 0} && model.linevert(1, 1) == model.vert(1, 1) &&
              norm(model.uv(0, 0)) == 0, "negative indices, fan or single-component vt");
        check(model.shininess(1) == 12 && model.spec_color(0) == vec3{.25, .5, .75} &&
              model.shininess(2) == 32 && model.diffuse(1, {}) == red, "material properties");
        check(model.has_normal_map(0) && model.normal_map(0).texture == model.normal_map(2).texture &&
              model.specular(2, {}) == 1, "shared pixels across map slots");
        // 同一组输入强制走逐行分支，比较面、折线与材质的结果。
        AssetLoader streaming(AssetLoadOptions{.max_obj_buffer_bytes = 0});
        const auto other = streaming.load_model(dir + "late.obj");
        check(other.valid() && other.nfaces() == model.nfaces() && other.nlines() == model.nlines() &&
              other.diffuse(2, {}) == red && other.vert(1, 1) == model.vert(1, 1) &&
              streaming.stats().texture_hits == 5, "streaming OBJ differs from buffered OBJ");
        const auto s = loader.stats();
        check(s.texture_decodes == 1 && s.texture_hits == 5 && s.skipped_maps == 2 &&
              !s.texture_failures && s.live_bytes == 3, "unused maps or redundant convention loads");
    }

    void check_usage() {
        const auto common = vertices + "mtllib selected.mtl\nusemtl a\n";
        write("selected.mtl", "newmtl a\nmap_Kd a.tga\nmap_Ks b.tga\nbump b.tga\n");
        map("a.tga");
        map("b.tga", false);
        write("full.obj", common + face);
        write("mixed.obj", common + face + "f 1/1 2 3/3\n");
        write("partial.obj", common + "f 1/1 2/99 3/3\n");
        AssetLoader loader;
        const auto full = loader.load_model(dir + "full.obj", true);
        check(full.valid() && full.has_normal_map(0) && full.specular(0, {}) == 0 &&
              loader.stats().skipped_maps == 1 && loader.stats().texture_decodes == 1,
              "checker should only skip the diffuse map");
        // 两个面使用同一材质。仅第一个面有完整 UV，第二个面仍会采样原始漫反射。
        const auto mixed = loader.load_model(dir + "mixed.obj", true);
        const vec2 uv{.125, .25};
        check(mixed.valid() && mixed.nfaces() == 2 && mixed.diffuse(0, uv) == full.diffuse(0, uv) &&
              mixed.diffuse(0, uv) != red && mixed.diffuse(1, uv) == red &&
              mixed.has_normal_map(0) && !mixed.has_normal_map(1) &&
              loader.stats().texture_decodes == 2, "mixed UV requirements");
        const auto partial = loader.load_model(dir + "partial.obj", true);
        check(partial.valid() && !partial.has_normal_map(0) && partial.diffuse(0, {}) == red &&
              loader.stats().skipped_maps == 2, "unused normal map");
        write("bare.obj", vertices + "mtllib selected.mtl\n" + face);
        const auto bare = loader.load_model(dir + "bare.obj");
        check(bare.valid() && bare.diffuse(0, uv) == full.diffuse(0, uv) &&
              loader.stats().skipped_maps == 5, "unused color should not suppress auto checker");
    }

    void check_validation() {
        Scene scene;
        const auto version = scene.geometry_version();
        const auto source = vertices + "mtllib selected.mtl\nusemtl a\n";
        for (const auto bad : {"f 1tail 2 3", "f 0 2 3", "f 1 2 -5", "l 1 5",
                               "v nan 0 0", "vt 0 +inf", "vn 0 1", "f 1 2 9999999999999999"}) {
            // 已有一个合法面也不能发布半个模型，或提前解码该面声明的贴图。
            write("bad.obj", source + face + bad);
            check(!scene.add_model(dir + "bad.obj"), "invalid geometry accepted");
        }
        check(scene.empty() && scene.geometry_version() == version &&
              !scene.asset_stats().texture_decodes && !scene.asset_stats().texture_failures,
              "failed import changed the scene or cache");
        write("lines.obj", source + "l 1/1 2/2 3/3\n");
        check(scene.add_model(dir + "lines.obj") && scene.models()[0].nlines() == 2 &&
              scene.models()[0].nmaterials() == 0 && !scene.asset_stats().texture_decodes,
              "line-only model loaded materials");
    }

    void check_retry() {
        write("retry.obj", vertices + "mtllib retry.mtl\nusemtl a\n" + face);
        write("retry.mtl", "newmtl a\nmap_Kd retry.tga\nmap_Ks retry.tga\n");
        write("retry.tga", "");
        write("retry_nm_tangent.tga", "");
        map("retry_nm.tga", false);
        AssetLoader loader;
        const auto first = loader.load_model(dir + "retry.obj");
        check(first.valid() && first.has_normal_map(0) && !first.normal_map(0).tangent_space &&
              loader.stats().texture_failures == 2 && loader.stats().cache_entries == 1,
              "failed paths should be coalesced only for one import");
        map("retry.tga");
        map("retry_nm_tangent.tga");
        const auto next = loader.load_model(dir + "retry.obj");
        const auto s = loader.stats();
        check(next.valid() && next.diffuse(0, {}) == red && next.has_normal_map(0) &&
              next.normal_map(0).tangent_space && s.texture_decodes == 3 && s.texture_hits == 1 &&
              s.texture_failures == 2 && s.live_bytes == 9, "repaired file not retried");
    }

    void check_budget() {
        // 一张 1×1 的 BGR 图需要 3 字节。低预算走材质常量，另一场景可按自己的预算加载。
        write("limit.obj", vertices + "mtllib limit.mtl\nusemtl a\n" + face);
        write("limit.mtl", "newmtl a\nKd 0 .5 0\nmap_Kd a.tga\n");
        Scene small(AssetLoadOptions{2});
        Scene exact(AssetLoadOptions{3});
        check(small.add_model(dir + "limit.obj") && small.asset_stats().texture_failures == 1 &&
              !small.asset_stats().cache_entries && small.models()[0].diffuse(0, {}) == vec3{0, .5, 0},
              "texture limit did not fall back to Kd");
        check(exact.add_model(dir + "limit.obj") && exact.asset_stats().live_bytes == 3 &&
              exact.models()[0].diffuse(0, {}) == red, "exact budget refused");
    }

    void check_lifetime() {
        write("keep.obj", vertices + face);
        map("keep_diffuse.tga");
        AssetLoader loader;
        {
            const auto keep = loader.load_model(dir + "keep.obj");
            check(keep.valid() && keep.diffuse(0, {}) == red, "lifetime fixture");
            map("keep_diffuse.tga", false);
            for (int i = 0; i < 64; ++i) {
                const auto stem = "temp" + std::to_string(i);
                write(stem + ".obj", vertices + face);
                map(stem + "_diffuse.tga");
                const auto temp = loader.load_model(dir + stem + ".obj");
                check(temp.valid() && temp.diffuse(0, {}) == red, "transient model");
            }
            const auto s = loader.stats();
            check(s.cache_entries < 65 && s.cache_entries > 1 && s.live_textures == 1 &&
                  s.live_bytes == 3 && s.texture_decodes == 65, "automatic pruning or live bytes");
            check(loader.prune_expired() == s.cache_entries - 1 && !loader.prune_expired(),
                  "explicit pruning must keep live entries");
            const auto hit = loader.load_model(dir + "keep.obj");
            check(hit.valid() && hit.diffuse(0, {}) == red && loader.stats().texture_hits == 1,
                  "evicted a live texture");
        }
        check(!loader.stats().live_bytes && loader.prune_expired() == 1 &&
              !loader.stats().cache_entries, "last owner release");
        const auto next = loader.load_model(dir + "keep.obj");
        check(next.valid() && next.diffuse(0, {}) == blue && loader.stats().texture_decodes == 66,
              "reload after release");
    }

    void check_sample() {
        Scene scene;
        check(scene.add_model(default_model_path), "default sample");
        const auto first = scene.asset_stats();
        check(first.texture_decodes == 3 && first.texture_hits == 24 && !first.texture_failures &&
              !first.skipped_maps && first.live_textures == 3 && first.live_bytes == 9 * 1024 * 1024,
              "expected three shared 1024x1024 BGR maps for 27 materials");
        check(scene.add_model(default_model_path), "second sample");
        const auto second = scene.asset_stats();
        check(second.texture_decodes == 3 && second.texture_hits == 51 &&
              second.live_bytes == first.live_bytes, "second model duplicated pixels");
        Scene checker;
        check(checker.add_model(default_model_path, true), "checker sample");
        const auto s = checker.asset_stats();
        check(!s.texture_decodes && !s.texture_hits && !s.texture_failures && !s.live_bytes &&
              !s.live_textures && s.skipped_maps == 27, "checker loaded unused file textures");
    }
}

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "sample") {
        check_sample();
        return 0;
    }
    std::filesystem::create_directories(dir + "sub");
    check_binding();
    check_usage();
    check_validation();
    check_retry();
    check_budget();
    check_lifetime();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
