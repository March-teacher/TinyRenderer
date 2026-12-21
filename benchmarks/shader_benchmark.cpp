#include "scene.h"
#include "renderer.h"
#include "render_presets.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
    namespace fs = std::filesystem;
    constexpr int samples = 31;
    enum class Mode { Time, Write, Compare };

    struct Case {
        int width, height, ssaa;
        bool shadow;
    };

    struct Difference {
        std::uint64_t bytes = 0, changed = 0;
        int frames = 0, maximum = 0;

        void compare(const TGAImage& frame, std::ifstream& reference) {
            const auto pixels = frame.pixels();
            buffer.resize(pixels.size());
            if (!reference.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size())))
                throw std::runtime_error("Missing or incomplete reference frame");
            bytes += pixels.size();
            if (std::ranges::equal(buffer, pixels)) return;
            ++frames;
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                const int error = std::abs(int(pixels[i]) - int(buffer[i]));
                if (error) ++changed;
                maximum = std::max(maximum, error);
            }
        }
    private:
        std::vector<std::uint8_t> buffer;
    };

    bool measure(const Scene& scene, const std::string& name, FrameRequest opt,
                 Case config, Mode mode, const fs::path& dir) {
        opt.width = config.width;
        opt.height = config.height;
        opt.ssaa = config.ssaa;
        opt.shadow = config.shadow;
        const auto path = dir / (name + "-" + std::to_string(opt.width) + "x" + std::to_string(opt.height)
                               + "-ss" + std::to_string(opt.ssaa) + (opt.shadow ? "-shadow.bgr" : ".bgr"));
        std::ofstream output;
        std::ifstream input;
        if (mode == Mode::Write) {
            output.exceptions(std::ios::failbit | std::ios::badbit);
            output.open(path, std::ios::binary);
        } else if (mode == Mode::Compare) {
            input.open(path, std::ios::binary);
            if (!input) throw std::runtime_error("Cannot read " + path.string());
        }

        RenderContext context;
        Difference diff;
        std::vector<double> times;
        // 每组单独预热两帧，随后只移动相机。计时不含模型加载、磁盘 I/O 和像素校验。
        for (int i = -2; i < samples; ++i) {
            opt.eye.x = 1 + i * 0.015;
            opt.eye.y = 0.55 + 0.4 * std::sin(0.25 * i);
            const auto& frame = Renderer::render(scene, opt, context);
            if (i < 0) continue;
            if (opt.shadow && context.stats().shadow != ShadowStatus::Reused)
                throw std::runtime_error("Expected a warm shadow cache");
            times.push_back(context.stats().total_ms());

            // render 返回借用引用，下一帧会复用它的内存，必须在本轮消费完。
            if (mode == Mode::Write) {
                const auto pixels = frame.pixels();
                output.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
            } else if (mode == Mode::Compare) {
                diff.compare(frame, input);
            }
        }
        if (mode == Mode::Write) output.close();
        if (mode == Mode::Compare && (input.peek() != std::ifstream::traits_type::eof() || input.bad()))
            throw std::runtime_error("Invalid reference length or read error in " + path.string());

        std::sort(times.begin(), times.end());
        const auto p95 = (95 * times.size() + 99) / 100 - 1;
        std::cout << name << ',' << opt.width << ',' << opt.height << ',' << opt.ssaa << ',' << opt.shadow
                  << ',' << samples << ',' << times[samples / 2] << ',' << times[p95] << ',' << diff.bytes
                  << ',' << diff.frames << ',' << diff.changed << ',' << diff.maximum << '\n';
        return diff.changed == 0;
    }
}

int main(int argc, char** argv) try {
    Mode mode = Mode::Time;
    fs::path dir;
    if (argc == 3 && std::string_view(argv[1]) == "--write") {
        mode = Mode::Write;
        dir = argv[2];
        if (!fs::create_directories(dir)) throw std::runtime_error("Choose a new reference directory");
    } else if (argc == 3 && std::string_view(argv[1]) == "--compare") {
        mode = Mode::Compare;
        dir = argv[2];
    } else if (argc != 1) {
        throw std::runtime_error("Usage: shader_benchmark [--write NEW_DIR | --compare DIR]");
    }

    std::cout << std::fixed << std::setprecision(4)
              << "scene,width,height,ssaa,shadow,frames,p50_ms,p95_ms,compared_bytes,"
                 "changed_frames,changed_bytes,max_error\n";
    bool matched = true;
    for (const std::string name : {"african_head", "diablo3_pose", "luotianyi"}) {
        Scene scene;
        if (!scene.add_model("obj/" + name + "/" + name + ".obj"))
            throw std::runtime_error("Run from the repository root with all three sample models");
        FrameRequest opt;
        const bool mmd = name == "luotianyi";
        // OBJ 缺图时仍可加载。确认本次确实走到了计划测量的贴图路径。
        const Model& model = scene.models().front();
        bool mapped = false;
        for (int i = 0; i < model.nfaces() && !mapped; ++i) mapped = model.has_normal_map(i);
        const bool expect_map = !mmd;
        if (mapped != expect_map || (mapped && !model.normal_map_tangent_space()))
            throw std::runtime_error("Unexpected normal map setup for " + name);
        if (mmd) apply_mmd_preset(opt);
        scene.prepare();
        for (const Case config : {Case{640, 427, 1, false}, Case{321, 239, 2, true}, Case{960, 640, 1, false}}) {
            if (!measure(scene, name, opt, config, mode, dir)) matched = false;
            if (mmd) break; // 默认角色没有切线空间法线贴图，保留一组对照。
        }
    }
    return matched ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
