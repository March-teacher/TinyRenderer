// ─────────────────────────────────────────────────────────────────────────────
// main —— 离线渲染入口。解析命令行、准备场景、保存图像。
// line1 到 line3 保留画线算法的推导过程。最终的整数 Bresenham 在 wireframe.cpp，
// 命令行与预览窗口都通过 Renderer::render 选择线框或实体管线。
// ─────────────────────────────────────────────────────────────────────────────
#include <cmath>
#include <cwchar>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>   // 仅用于把控制台输出代码页切到 UTF-8
#endif

#include "tgaimage.h"
#include "geometry.h"
#include "renderer.h"
#include "scene.h"
#include "image_io.h"
#include "render_presets.h"

void line1(int ax, int ay, int bx, int by, TGAImage& framebuffer, TGAColor color) {
    // 直接用参数方程方法画 两个问题 参数细致度须于像素点数匹配 点的传入顺序会影响着色顺序（造成覆盖问题）
	for (float t = 0; t < 1; t+=.02) {
		int x = std::round(ax + (bx - ax) * t);
		int y = std::round(ay + (by - ay) * t);
		framebuffer.set(x, y, color);
	}
}

void line2(int ax, int ay, int bx, int by, TGAImage& framebuffer, TGAColor color) {
	// 以x为参数进行优化 像素数量会随着长度动态调整
	// 需要修复 只有按x值从小到大传的线段才能绘制且对于x变化率低y变化率高（斜率大）的线段会出现断点
	for (int x = ax; x <= bx; x++) {
		float t = (x - ax) / static_cast<float>(bx - ax);
		int y = std::round(ay + (by - ay) * t);
		framebuffer.set(x, y, color);
	}
}

void line3(int ax, int ay, int bx, int by, TGAImage& framebuffer, TGAColor color) {
	// 针对line2的缺陷进行修复
	// 通过交换x,y值保证采样轴x变化率大于y变化率（避免断点）
	bool steep = std::abs(ax - bx) < std::abs(ay - by);
	if (steep) {
		std::swap(ax, ay);
		std::swap(bx, by);
	}

	// 通过交换点位置保证从左到右绘制
	if (ax > bx) {
		std::swap(ax, bx);
		std::swap(ay, by);
	}
	for (int x = ax; x <= bx; x++) {
		float t = (x - ax) / static_cast<float>(bx - ax);
		int y = std::round(ay + (by - ay) * t);
		if (steep) framebuffer.set(y, x, color);
		else framebuffer.set(x, y, color);
	}
}

// ─────────────────────────────────────────────────────────────────────────────
// 命令行解析
// ─────────────────────────────────────────────────────────────────────────────
namespace {

    // 用固定的程序名而不是 argv[0]：argv[0] 是操作系统按本地代码页给的字节串，
    // 而我们已经把控制台切到 UTF-8，直接打印含中文路径的 argv[0] 会显示成乱码。
    void print_usage() {
        const char* exe = "renderer";
        const FrameRequest defaults; // 帮助和实际渲染从同一处读取默认尺寸与采样倍率。
        std::cout <<
            "TinyRenderer —— 从零实现的软件光栅化渲染器\n"
            "\n"
            "用法:\n"
            "  " << exe << "                         渲染默认洛天依素材\n"
            "  " << exe << " [选项] <模型.obj> [更多模型.obj ...]\n"
            "\n"
            "输出:\n"
            "  -o, --output <文件>     输出图片，按后缀选择 .png 或 .tga（默认 output.png）\n"
            "  -w, --width  <像素>     图像宽度（默认 " << defaults.width << "）\n"
            "  -H, --height <像素>     图像高度（默认 " << defaults.height << "）\n"
            "      --ssaa <1..4>       超采样抗锯齿倍率（默认 " << defaults.ssaa << "，设为 1 即关闭）\n"
            "      --dump-depth <文件> 额外输出一张深度缓冲可视化图\n"
            "\n"
            "着色:\n"
            "  -s, --shader <模式>     wire | flat | gouraud | phong | normal | uv | depth\n"
            "                          （默认 phong）\n"
            "      --no-normal-map     关闭法线贴图（用于对比法线贴图带来的细节）\n"
            "      --no-spec           关闭高光\n"
            "      --shininess <值>    覆盖材质的高光指数 Ns\n"
            "      --asset-stats       打印贴图解码、命中、跳过、失败和活跃像素字节数\n"
            "      --checker           强制使用程序化棋盘格作为漫反射贴图\n"
            "      --mmd               MMD 材质兼容预设：柔和环境光、无写实高光/阴影、双面显示\n"
            "\n"
            "相机:\n"
            "      --eye    x,y,z      相机位置（默认 1,0.55,3.2）\n"
            "      --center x,y,z      观察目标（默认 0,0,0）\n"
            "      --up     x,y,z      上方向（默认 0,1,0）\n"
            "      --fov <角度>        垂直视场角（默认 40）\n"
            "\n"
            "光照与阴影:\n"
            "      --light x,y,z       平行光方向，由表面指向光源（默认 1,1,1）\n"
            "      --ambient <0..1>    环境光强度（默认 0.18）\n"
            "      --no-shadow         关闭阴影贴图\n"
            "\n"
            "场景:\n"
            "      --floor             添加一块程序化棋盘格地板（便于展示阴影）\n"
            "      --no-cull           关闭背面剔除\n"
            "      --no-fit            不把场景归一化到单位立方体\n"
            "\n"
            "示例:\n"
            "  " << exe << "\n"
            "  " << exe << " obj/luotianyi/luotianyi.obj --mmd -o luotianyi.png\n"
            "  " << exe << " obj/african_head/african_head.obj --floor -o head.png\n"
            "  " << exe << " obj/african_head/african_head.obj \\\n"
            "      obj/african_head/african_head_eye_inner.obj \\\n"
            "      obj/african_head/african_head_eye_outer.obj --floor -o head_full.png\n"
            "  " << exe << " obj/diablo3_pose/diablo3_pose.obj -s wire -o wire.png\n"
            << std::endl;
    }

    // 解析 "x,y,z" 形式的向量；也接受用空格分隔。失败时返回 false 并保持 out 不变。
    bool parse_vec3(const std::string& s, vec3& out) {
        std::string tmp = s;
        for (char& c : tmp) if (c == ',' || c == ';') c = ' ';
        std::istringstream iss(tmp);
        vec3 v;
        if (!(iss >> v.x >> v.y >> v.z)) return false;
        out = v;
        return true;
    }

    bool parse_shader_mode(const std::string& s, ShaderMode& out) {
        if (s == "wire")    { out = ShaderMode::Wire;    return true; }
        if (s == "flat")    { out = ShaderMode::Flat;    return true; }
        if (s == "gouraud") { out = ShaderMode::Gouraud; return true; }
        if (s == "phong")   { out = ShaderMode::Phong;   return true; }
        if (s == "normal")  { out = ShaderMode::Normal;  return true; }
        if (s == "uv")      { out = ShaderMode::UV;      return true; }
        if (s == "depth")   { out = ShaderMode::Depth;   return true; }
        return false;
    }

} // namespace

static int renderer_main(int argc, char** argv) try {
#ifdef _WIN32
    // 源码和字符串常量都是 UTF-8（编译时带 /utf-8），而 Windows 控制台默认是
    // 本地代码页（简体中文环境下是 GBK），不改的话所有中文提示都会变成乱码。
    SetConsoleOutputCP(CP_UTF8);
#endif

    SceneBuildOptions build;
    FrameRequest opt;
    std::string output = "output.png";
    std::string depth_output;
    std::vector<std::string> model_paths;
    bool force_checker = false;
    bool show_assets = false;

    // 取下一个参数作为选项的值；缺失时报错退出
    auto need_value = [&](int& i, const char* flag) -> const char* {
        if (i + 1 >= argc) {
            std::cerr << "[错误] 选项 " << flag << " 缺少参数" << std::endl;
            std::exit(1);
        }
        return argv[++i];
    };

    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];

        if (a == "-h" || a == "--help") { print_usage(); return 0; }
        else if (a == "-o" || a == "--output")   output = need_value(i, "--output");
        else if (a == "-w" || a == "--width")    opt.width  = std::atoi(need_value(i, "--width"));
        else if (a == "-H" || a == "--height")   opt.height = std::atoi(need_value(i, "--height"));
        else if (a == "--ssaa")                  opt.ssaa   = std::atoi(need_value(i, "--ssaa"));
        else if (a == "--dump-depth")            depth_output = need_value(i, "--dump-depth");
        else if (a == "-s" || a == "--shader") {
            const std::string v = need_value(i, "--shader");
            if (!parse_shader_mode(v, opt.mode)) {
                std::cerr << "[错误] 未知的着色模式: " << v << std::endl;
                return 1;
            }
        }
        else if (a == "--no-normal-map") opt.normal_map = false;
        else if (a == "--no-spec")       opt.spec = false;
        else if (a == "--shininess")     opt.shininess = std::atof(need_value(i, "--shininess"));
        else if (a == "--asset-stats") show_assets = true;
        else if (a == "--checker")       force_checker = true;
        else if (a == "--mmd")           apply_mmd_preset(opt);
        else if (a == "--eye")    { if (!parse_vec3(need_value(i, "--eye"),    opt.eye))    { std::cerr << "[错误] --eye 格式应为 x,y,z" << std::endl; return 1; } }
        else if (a == "--center") { if (!parse_vec3(need_value(i, "--center"), opt.center)) { std::cerr << "[错误] --center 格式应为 x,y,z" << std::endl; return 1; } }
        else if (a == "--up")     { if (!parse_vec3(need_value(i, "--up"),     opt.up))     { std::cerr << "[错误] --up 格式应为 x,y,z" << std::endl; return 1; } }
        else if (a == "--light")  { if (!parse_vec3(need_value(i, "--light"),  opt.light_dir)) { std::cerr << "[错误] --light 格式应为 x,y,z" << std::endl; return 1; } }
        else if (a == "--fov")     opt.fov     = std::atof(need_value(i, "--fov"));
        else if (a == "--ambient") opt.ambient = std::atof(need_value(i, "--ambient"));
        else if (a == "--no-shadow") opt.shadow = false;
        else if (a == "--floor")     build.floor  = true;
        else if (a == "--no-cull")   opt.cull   = false;
        else if (a == "--no-fit")    build.fit    = false;
        else if (!a.empty() && a[0] == '-') {
            std::cerr << "[错误] 未知选项: " << a << "（用 --help 查看用法）" << std::endl;
            return 1;
        }
        else model_paths.push_back(a);
    }

    if (model_paths.empty() && (argc == 1 || (argc == 2 && show_assets))) {
        model_paths.push_back(default_model_path);
        apply_mmd_preset(opt);
    }

    // ── 参数合法性检查 ────────────────────────────────────────────────────
    if (model_paths.empty()) {
        std::cerr << "[错误] 没有指定任何模型文件" << std::endl;
        print_usage();
        return 1;
    }
    if (opt.width < 1 || opt.height < 1) {
        std::cerr << "[错误] 图像尺寸必须为正数" << std::endl;
        return 1;
    }
    if (opt.ssaa < 1 || opt.ssaa > 4) {
        std::cerr << "[警告] --ssaa 超出 1..4，已截断" << std::endl;
        opt.ssaa = (opt.ssaa < 1) ? 1 : 4;
    }
    if (norm(opt.light_dir) < 1e-9) {
        std::cerr << "[错误] 光照方向不能是零向量" << std::endl;
        return 1;
    }
    opt.light_dir = normalized(opt.light_dir);

    // ── 加载场景 ──────────────────────────────────────────────────────────
    std::cerr << "正在加载模型..." << std::endl;
    Scene scene;
    for (const std::string& p : model_paths)
        if (!scene.add_model(p, force_checker))
            std::cerr << "[警告] 跳过无法加载的模型: " << p << std::endl;

    if (scene.empty()) {
        std::cerr << "[错误] 没有成功加载任何模型，无法渲染" << std::endl;
        return 1;
    }

    if (show_assets) {
        // 统计整个场景的文件贴图。程序化棋盘格、地板和渲染工作区都不计入像素字节数。
        const auto assets = scene.asset_stats();
        std::cerr << "[assets] decodes=" << assets.texture_decodes
                  << " hits=" << assets.texture_hits << " skipped=" << assets.skipped_maps
                  << " failures=" << assets.texture_failures << " live=" << assets.live_textures
                  << " bytes=" << assets.live_bytes << '\n';
    }
    scene.prepare(build);

    // ── 渲染 ──────────────────────────────────────────────────────────────
    std::cerr << "正在渲染 " << opt.width << "x" << opt.height
              << "（超采样 " << opt.ssaa << "x）..." << std::endl;

    if (opt.mode == ShaderMode::Wire && opt.shadow)
        std::cerr << "[提示] 线框模式不参与光照，已忽略阴影设置" << std::endl;
    TGAImage depth_image;
    const TGAImage result = Renderer::render(scene, opt, depth_output.empty() ? nullptr : &depth_image);

    // ── 写出 ──────────────────────────────────────────────────────────────
    if (!save_image(result, output)) {
        std::cerr << "[错误] 保存失败: " << output << std::endl;
        return 1;
    }
    std::cerr << "已输出: " << output << std::endl;

    if (!depth_output.empty()) {
        if (opt.mode == ShaderMode::Wire)
            std::cerr << "[提示] 线框模式没有深度缓冲，跳过 --dump-depth" << std::endl;
        else if (save_image(depth_image, depth_output))
            std::cerr << "已输出深度图: " << depth_output << std::endl;
    }

    return 0;
} catch (const std::exception& e) {
    std::cerr << "[错误] 渲染失败 " << e.what() << '\n';
    return 1;
}

#ifdef _WIN32
namespace {
    std::string wide_to_utf8(const wchar_t* value) {
        if (!value) return {};
        const int wide_length = static_cast<int>(std::wcslen(value));
        if (wide_length == 0) return {};

        const int byte_count = WideCharToMultiByte(
            CP_UTF8, WC_ERR_INVALID_CHARS, value, wide_length, nullptr, 0, nullptr, nullptr);
        if (byte_count <= 0) return {};

        std::string result(static_cast<std::size_t>(byte_count), '\0');
        WideCharToMultiByte(
            CP_UTF8, WC_ERR_INVALID_CHARS, value, wide_length,
            result.data(), byte_count, nullptr, nullptr);
        return result;
    }
}

int wmain(int argc, wchar_t** wide_argv) {
    std::vector<std::string> utf8_args;
    utf8_args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; i++)
        utf8_args.push_back(wide_to_utf8(wide_argv[i]));

    std::vector<char*> argv;
    argv.reserve(utf8_args.size());
    for (std::string& arg : utf8_args)
        argv.push_back(arg.data());

    return renderer_main(argc, argv.data());
}
#else
int main(int argc, char** argv) {
    return renderer_main(argc, argv);
}
#endif
