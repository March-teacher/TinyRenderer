#include "asset_loader.h"
#include "render_presets.h"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
    using Clock = std::chrono::steady_clock;
    constexpr int samples = 21;

    struct Group {
        std::vector<double> times;
        AssetLoadStats stats;

        void measure(const std::string& path, AssetLoader& loader, bool checker, bool warmup) {
            const auto before = loader.stats();
            const auto start = Clock::now();
            const Model model = loader.load_model(path, checker);
            const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start);
            if (!model.valid()) throw std::runtime_error("could not load " + path);

            // 仅计入本次请求的增量。活跃字节数在模型仍持有像素时读取。
            stats = loader.stats();
            stats.texture_decodes -= before.texture_decodes;
            stats.texture_hits -= before.texture_hits;
            stats.skipped_maps -= before.skipped_maps;
            if (stats.texture_failures) throw std::runtime_error("failed texture for " + path);
            if (!warmup) times.push_back(elapsed.count());
        }

        void report(const std::string& path, const char* mode) {
            std::sort(times.begin(), times.end());
            const auto p95 = (95 * times.size() + 99) / 100 - 1;
            std::cout << path << ',' << mode << ',' << times.size() << ','
                      << times[times.size() / 2] << ',' << times[p95] << ','
                      << stats.texture_decodes << ',' << stats.texture_hits << ','
                      << stats.skipped_maps << ',' << stats.live_bytes << '\n';
        }
    };

    void measure(const std::string& path) {
        // 让一个模型持续持有像素，以测出同一加载器第二次导入的成本。
        // 所有组都重新解析几何，不清空操作系统文件缓存。每轮轮换测量顺序。
        AssetLoader shared;
        const auto keep = shared.load_model(path);
        if (!keep.valid()) throw std::runtime_error("could not load " + path);
        Group fresh, reused, checker;
        for (int i = 0; i <= samples; ++i) {
            for (int j = 0; j < 3; ++j) {
                AssetLoader empty;
                switch ((i + j) % 3) {
                case 0: fresh.measure(path, empty, false, i == 0); break;
                case 1: reused.measure(path, shared, false, i == 0); break;
                case 2: checker.measure(path, empty, true, i == 0); break;
                }
            }
        }
        fresh.report(path, "fresh");
        reused.report(path, "reused");
        checker.report(path, "checker");
    }
}

int main() try {
    std::cout << std::fixed << std::setprecision(3)
              << "path,mode,samples,median_ms,p95_ms,decodes,hits,skipped,live_bytes\n";
    measure("obj/african_head/african_head.obj");
    measure("obj/diablo3_pose/diablo3_pose.obj");
    measure(default_model_path);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
