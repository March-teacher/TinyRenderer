#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <vector>
#include "PreviewWindow.h"
#include "render_presets.h"

namespace fs = std::filesystem;

namespace {
    // 从生成目录双击启动时，工作目录可能是 build/cmake-vs/Release。
    // 只为内置示例沿可执行文件的父目录查找，用户传入的相对路径始终相对当前目录。
    fs::path default_model() {
        if (fs::is_regular_file(default_model_path)) return default_model_path;
        std::wstring exe(32768, L'\0');
        const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (size && size < exe.size()) {
            exe.resize(size);
            auto dir = fs::path(exe).parent_path();
            while (dir.has_relative_path()) {
                if (fs::is_regular_file(dir / default_model_path)) return dir / default_model_path;
                dir = dir.parent_path();
            }
        }
        return default_model_path;
    }
}

int wmain(int argc, wchar_t** argv) try {
    SetConsoleOutputCP(CP_UTF8);
    RenderOptions options;
    options.width = 960;
    options.height = 640;
    options.ssaa = 1;
    options.shadow = false;

    std::vector<fs::path> paths;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        if (arg == L"--help" || arg == L"-h") {
            std::cout << "用法: viewer.exe [--mmd] [模型.obj ...]\n"
                         "无参数时预览洛天依。左键拖动环绕，右键拖动平移，滚轮拉近或拉远。\n"
                         "R 恢复初始相机，缩放窗口可调整画幅，Esc 退出。\n";
            return 0;
        }
        if (arg == L"--mmd") {
            apply_mmd_preset(options);
        } else if (arg.starts_with(L'-')) {
            std::cerr << "未知的预览选项，请用 viewer.exe --help 查看用法。\n";
            return 1;
        } else {
            paths.emplace_back(arg);
        }
    }
    if (paths.empty()) {
        paths.push_back(default_model());
        apply_mmd_preset(options);
    }

    // Windows 参数为 UTF-16，Model 接收 UTF-8。保留宽字符文件名用于窗口标题。
    Scene scene;
    for (const auto& path : paths) {
        const auto utf8 = path.u8string();
        if (!scene.add_model(std::string(utf8.begin(), utf8.end()))) {
            std::cerr << "预览失败，请检查 OBJ 路径及模型内容。\n";
            return 1;
        }
    }
    if (std::none_of(scene.models().begin(), scene.models().end(),
                     [](const Model& m) { return m.nfaces() > 0; })) {
        std::cerr << "预览需要包含面的模型。纯线段请使用 renderer.exe -s wire。\n";
        return 1;
    }

    // prepare 会直接变换模型顶点。场景只准备一次，交互期间只更新相机和画幅。
    scene.prepare(options);
    return run_preview(scene, options, L"TinyRenderer | " + paths.front().filename().wstring() +
                       L"  ·  左键环绕   右键平移   滚轮缩放   R 复位   Esc 退出");
} catch (const std::exception& error) {
    std::cerr << "预览失败: " << error.what() << '\n';
    return 1;
}
