#include "asset_loader.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>
#include <vector>

namespace {
    // 将 OBJ 索引字符串（可正可负，1-based）转换为 0-based 数组下标。
    // OBJ 规范：正数从 1 开始，负数表示从末尾倒数；0 为非法值。
    // 若字符串为空、非法或越界则返回 -1。
    int parse_index(const std::string& s, const int count) {
        if (s.empty()) return -1;
        int idx = 0;
        try { idx = std::stoi(s); } catch (...) { return -1; }
        if      (idx > 0) idx--;           // 转为 0-based
        else if (idx < 0) idx = count + idx; // 负数相对索引
        else return -1;                    // 0 在 OBJ 中非法
        return (idx >= 0 && idx < count) ? idx : -1;
    }

    // 解析 OBJ 面顶点 token，格式为 "v[/vt[/vn]]" 或 "v[//vn]"。
    // 将三个属性的 0-based 下标写入 out_v / out_vt / out_vn。
    // 缺失或非法的属性写 -1。
    void parse_face_token(const std::string& token,
                          const int nv, const int nvt, const int nvn,
                          int& out_v, int& out_vt, int& out_vn) {
        const std::size_t s1 = token.find('/');         // 找到第一个 / 位置
        const std::size_t s2 = (s1 == std::string::npos) ? std::string::npos
                                                          : token.find('/', s1 + 1);

        // 第一段：顶点坐标索引（斜杠之前）
        out_v  = parse_index(token.substr(0, s1), nv);

        // 第二段：纹理坐标索引（两斜杠之间，可为空如 "v//vn"）
        if (s1 == std::string::npos) {
            out_vt = -1; // 没有斜杠，无纹理坐标
        } else {
            const std::size_t len = (s2 == std::string::npos) ? std::string::npos
                                                               : s2 - s1 - 1;
            out_vt = parse_index(token.substr(s1 + 1, len), nvt);
        }

        // 第三段：法线索引（第二个斜杠之后）
        out_vn = (s2 == std::string::npos) ? -1
                                           : parse_index(token.substr(s2 + 1), nvn);
    }

    // 外部参数统一用 UTF-8。MTL 中常有 Windows 反斜杠，读入时统一成斜杠。
    std::filesystem::path native_path(const std::string& utf8) {
        return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
    }

    // OBJ 的 mtllib 相对 OBJ，map_* 相对实际打开的 MTL。绝对路径不拼接父目录。
    std::string resolve_relative(const std::string& parent, std::string name) {
        if (name.empty()) return {};
        std::replace(name.begin(), name.end(), '\\', '/');
        const auto path = (native_path(parent).parent_path() / native_path(name)).generic_u8string();
        return {path.begin(), path.end()};
    }

    std::string strip_extension(const std::string& filename) {
        const auto base = native_path(filename).replace_extension().u8string();
        return {base.begin(), base.end()};
    }

    bool file_exists(const std::string& path) {
        std::error_code ec;
        return std::filesystem::is_regular_file(native_path(path), ec);
    }

    std::string trim(const std::string& text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    // 路径可带空格和双引号，保留引号内的 #。路径后的行内注释不参与查找。
    std::string filename_text(const std::string& text) {
        const auto name = trim(text);
        if (name.starts_with('"')) {
            const auto end = name.find('"', 1);
            return end == std::string::npos ? std::string{} : name.substr(1, end - 1);
        }
        return trim(name.substr(0, name.find('#')));
    }

    // 识别常见 map_* 选项的参数个数，只提取路径。采样仍沿用现有 UV 规则。
    // -s/-o/-t 接受 1~3 个数，不能把后面包含空格的文件名也当成选项值吃掉。
    std::string map_filename(std::string args) {
        args = trim(args);
        auto take = [&] {
            const auto end = args.find_first_of(" \t");
            const auto word = args.substr(0, end);
            args = end == std::string::npos ? std::string{} : trim(args.substr(end));
            return word;
        };
        while (args.starts_with('-')) {
            const auto option = take();
            if (option == "-o" || option == "-s" || option == "-t") {
                for (int i = 0; i < 3; ++i) {
                    const auto word = args.substr(0, args.find_first_of(" \t"));
                    char* end = nullptr;
                    std::strtod(word.c_str(), &end);
                    if (word.empty() || *end != '\0') break;
                    take();
                }
            } else {
                // -mm 接受 base 和 gain。-bm、-clamp、-type 等各带一个参数。
                take();
                if (option == "-mm") take();
            }
        }
        return filename_text(args);
    }
} // namespace

TextureHandle AssetLoader::load_texture(const std::string& filename) {
    if (filename.empty()) return {};
    // 用真实路径合并相对路径、.. 和符号链接。保留大小写以兼容大小写敏感的文件系统。
    std::error_code ec;
    const auto path = std::filesystem::canonical(native_path(filename), ec);
    if (ec) {
        std::cerr << "  [警告] 找不到贴图 " << filename << '\n';
        return {};
    }
    const auto utf8 = path.generic_u8string();
    const std::string key(utf8.begin(), utf8.end());
    if (auto it = textures_.find(key); it != textures_.end()) {
        if (auto existing = it->second.lock()) {
            ++stats_.texture_hits;
            return existing;
        }
    }

    // 成功解码后才发布，缺失或读取失败的贴图仍允许后续加载重试。
    auto texture = std::make_shared<Texture>();
    if (!texture->load(filename)) return {};
    ++stats_.texture_decodes;
    textures_.insert_or_assign(key, texture);
    return texture;
}

void AssetLoader::load_material_lib(Model& model, const std::string& mtl_path) {
    std::ifstream in(native_path(mtl_path));
    if (!in) {
        std::cerr << "  [警告] 打不开材质库 " << mtl_path << "，将使用默认材质\n";
        return;
    }

    Material* cur = nullptr;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        std::string key, rest;
        if (!(iss >> key) || key.starts_with('#')) continue;
        const auto texture = [&] {
            std::getline(iss, rest);
            return load_texture(resolve_relative(mtl_path, map_filename(rest)));
        };
        if (key == "newmtl") {
            std::getline(iss, rest);
            cur = &model.materials.emplace_back();
            cur->name = trim(rest);
        } else if (!cur) {
            continue;
        } else if (key == "Kd") {
            iss >> cur->Kd.x >> cur->Kd.y >> cur->Kd.z;
        } else if (key == "Ks") {
            iss >> cur->Ks.x >> cur->Ks.y >> cur->Ks.z;
        } else if (key == "Ns") {
            iss >> cur->Ns;
        } else if (key == "map_Kd") {
            cur->map_Kd = texture();
        } else if (key == "map_Ks") {
            cur->map_Ks = texture();
        } else if (key == "map_Bump" || key == "map_bump" || key == "bump" || key == "norm") {
            cur->map_bump = texture();
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 按命名约定寻找模型级贴图
//
// tinyrenderer 素材集（african_head / diablo3_pose）不带 MTL，而是把贴图放在
// 模型同目录、用固定后缀命名。这里按约定探测，找不到就安静跳过。
// ─────────────────────────────────────────────────────────────────────────────
void AssetLoader::discover_textures_by_convention(Model& model, const std::string& obj_path) {
    const std::string base = strip_extension(obj_path);

    if (file_exists(base + "_diffuse.tga"))
        model.map_diffuse = load_texture(base + "_diffuse.tga");

    // 优先切线空间法线贴图（_nm_tangent）：它记录的是相对于表面局部标架的扰动，
    // 与模型如何旋转、缩放无关，因此可以复用到形变后的模型上。
    // 退而求其次才用物体空间法线贴图（_nm），后者存的直接就是物体空间方向。
    if (file_exists(base + "_nm_tangent.tga")) {
        model.map_normal = load_texture(base + "_nm_tangent.tga");
        model.normal_map_is_tangent = true;
    } else if (file_exists(base + "_nm.tga")) {
        model.map_normal = load_texture(base + "_nm.tga");
        model.normal_map_is_tangent = false;
    }

    if (file_exists(base + "_spec.tga"))
        model.map_spec = load_texture(base + "_spec.tga");
}

// 每次调用先构造局部模型。遇到非法索引时直接丢弃半成品，场景只接收有效几何。
Model AssetLoader::load_model(const std::string& filename, const bool force_checker) {
    Model model;
    const auto stem = native_path(filename).stem().u8string();
    model.model_name.assign(stem.begin(), stem.end());

    std::ifstream in(native_path(filename));
    if (in.fail()) {
        std::cerr << "[错误] 打不开模型文件: " << filename << std::endl;
        return {};
    }

    int current_material = -1;   // usemtl 设定的"当前材质"，之后解析出的面都归它
    bool any_face_has_normal = false;       // OBJ 文件里是否有任何面带法线索引

    // 逐行解析 OBJ 文件
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream iss(line);   // 行内解析
        char trash;         // 用于丢弃不需要的字符（例如 "v"、"vt"、"vn"、"f" 等关键字）

        if (!line.compare(0, 2, "v ")) {
            // ── 顶点坐标（格式：v x y z [w]）：读取 x y z，忽略可选的第四分量 w ──
            iss >> trash;
            vec3 v;
            for (int i : {0, 1, 2}) iss >> v[i];
            model.verts.push_back(v);

        } else if (!line.compare(0, 3, "vt ")) {
            // ── 纹理坐标（格式：vt u v [w]）：读取 u v，忽略可选的第三分量 w ──
            iss >> trash >> trash; // 跳过 "vt"
            vec2 uv;
            for (int i : {0, 1}) iss >> uv[i];
            model.tex_coords.push_back(uv);

        } else if (!line.compare(0, 3, "vn ")) {
            // ── 顶点法线（格式：vn x y z）：读取 x y z；OBJ 不保证法线已归一化 ──
            iss >> trash >> trash; // 跳过 "vn"
            vec3 n;
            for (int i : {0, 1, 2}) iss >> n[i];
            model.normals.push_back(n);

        } else if (!line.compare(0, 2, "f ")) {
            // ── 面：每个 token 格式为 v[/vt[/vn]] ──
            // 三个属性索引分别存入并行数组，缺失时填 -1
            iss >> trash;
            std::string token;
            std::vector<int> fv, ft, fn;
            while (iss >> token) {
                if (token[0] == '#') break; // 行内注释
                int iv, ivt, ivn;
                parse_face_token(token, model.nverts(), model.ntexcoords(), model.nnormals(), iv, ivt, ivn);
                if (iv == -1) {
                    std::cerr << "[错误] 非法的 obj 面索引: " << token << std::endl;
                    return {};
                }
                fv.push_back(iv);
                ft.push_back(ivt);
                fn.push_back(ivn);
            }
            if (fv.size() < 3) {
                std::cerr << "[警告] 跳过顶点数不足 3 的面" << std::endl;
                continue;
            }
            // ── 扇形三角化 ──
            // OBJ 允许任意多边形面（四边形尤其常见），而光栅化只认三角形。
            // 这里以第 0 个顶点为轴心拆成 (v0, vi, vi+1) 的三角形扇。
            // 对凸多边形完全正确；凹多边形会有轻微偏差，但导出器基本都输出凸面。
            for (std::size_t i = 1; i + 1 < fv.size(); i++) {
                const std::size_t idx[3] = { 0, i, i + 1 };
                for (const std::size_t k : idx) {
                    model.face_vrt.push_back(fv[k]);
                    model.face_tex.push_back(ft[k]);
                    model.face_nrm.push_back(fn[k]);
                    if (fn[k] >= 0) any_face_has_normal = true;
                }
                model.face_mtl.push_back(current_material);
            }

        } else if (!line.compare(0, 2, "l ")) {
            // ── 折线：将多段折线拆分为若干条独立线段 ──
            // "l" 的 token 同样可能带有 /vt//vn 后缀，只取顶点坐标索引
            iss >> trash;
            std::string token;
            std::vector<int> polyline;
            while (iss >> token) {
                if (token[0] == '#') break;
                int iv, ivt, ivn;
                parse_face_token(token, model.nverts(), model.ntexcoords(), model.nnormals(), iv, ivt, ivn);
                if (iv == -1) {
                    std::cerr << "[错误] 非法的 obj 线段索引: " << token << std::endl;
                    return {};
                }
                polyline.push_back(iv);
            }
            // 将折线转换为相邻端点对
            for (std::size_t i = 1; i < polyline.size(); ++i) {
                model.line_vrt.push_back(polyline[i - 1]);
                model.line_vrt.push_back(polyline[i]);
            }

        } else if (!line.compare(0, 7, "mtllib ")) {
            // ── 材质库：路径相对于 obj 文件所在目录 ──
            const std::string mtl = filename_text(line.substr(7));
            if (mtl.empty()) continue;
            const std::string mtl_path = resolve_relative(filename, mtl);
            if (file_exists(mtl_path)) {
                load_material_lib(model, mtl_path);
            } else {
                // 常见情况：导出后 obj 被改名，而 mtllib 里仍写着旧名字
                //（或者反过来）。这时按"同名 .mtl"再试一次，成功率相当高。
                const std::string guess = strip_extension(filename) + ".mtl";
                if (file_exists(guess)) {
                    std::cerr << "  [提示] 找不到 " << mtl << "，改用同名材质库 "
                              << guess << std::endl;
                    load_material_lib(model, guess);
                } else {
                    std::cerr << "  [警告] 找不到材质库 " << mtl << "，将使用默认材质" << std::endl;
                }
            }

        } else if (!line.compare(0, 7, "usemtl ")) {
            // ── 切换当前材质：之后解析出的面都归属于它 ──
            const std::string want = trim(line.substr(7));
            current_material = -1;
            for (int i = 0; i < model.nmaterials(); i++)
                if (model.materials[i].name == want) { current_material = i; break; }
            if (current_material == -1 && !model.materials.empty())
                std::cerr << "  [警告] 材质库中找不到材质: " << want << std::endl;
        }
    }

    // ── 补齐缺失数据 ──────────────────────────────────────────────────────
    if (!any_face_has_normal && !model.verts.empty() && model.nfaces() > 0) {
        // 模型完全没提供法线，自己算一套平滑法线，否则光照无从谈起
        model.generate_smooth_normals();
    }

    discover_textures_by_convention(model, filename);

    // ── 漫反射兜底 ────────────────────────────────────────────────────────
    // 判断模型到底有没有提供"基色信息"：贴图算，非白色的 Kd 也算。
    // 很多从建模软件直接导出的模型两样都没有（所有材质的 Kd 都是纯白），
    // 这种模型渲染出来会是一片惨白，只剩轮廓；棋盘格能让表面起伏和 uv 走向
    // 一目了然，代价只是颜色不真实——而它本来也没有真实颜色可言。
    bool has_color_info = model.map_diffuse != nullptr;
    for (const Material& m : model.materials)
        if (m.map_Kd || norm(m.Kd - vec3{ 1, 1, 1 }) > 1e-3) {
            has_color_info = true;
            break;
        }
    // 把调试覆盖保存在当前模型，不改写材质或原图。缺少 UV 的面仍可回退至原基色。
    if (model.ntexcoords() > 0 && (force_checker || !has_color_info)) {
        auto checker = std::make_shared<Texture>();
        checker->make_checker(512, 16, vec3{ 0.85, 0.85, 0.85 }, vec3{ 0.30, 0.35, 0.45 });
        model.checker = std::move(checker);
    }

    model.ok = (model.nfaces() > 0 || model.nlines() > 0);

    // ── 加载摘要 ──────────────────────────────────────────────────────────
    std::cerr << "  " << model.model_name
              << ": v=" << model.nverts()
              << " vt=" << model.ntexcoords()
              << " vn=" << model.nnormals()
              << " f="  << model.nfaces()
              << " l="  << model.nlines()
              << " mtl=" << model.nmaterials()
              << " [漫反射:" << (model.checker ? "棋盘格" : model.map_diffuse ? "贴图" :
                                 model.materials.empty() ? "默认色" : "材质")
              << " 法线:"   << (model.map_normal ? (model.normal_map_is_tangent ? "切线空间" : "物体空间") : "无")
              << " 高光:"   << (model.map_spec ? "贴图" : "无")
              << "]" << std::endl;
    return model;
}
