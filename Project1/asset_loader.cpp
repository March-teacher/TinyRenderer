#include "asset_loader.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {
    namespace fs = std::filesystem;

    // 指向临时读入的 OBJ 文本，只在当前导入过程中有效。
    std::string_view take_line(std::string_view& text) {
        const auto end = text.find('\n');
        const auto line = text.substr(0, end);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        return line;
    }

    // 一行只分词，不为每个顶点、斜杠或索引创建字符串。视图在下一次读取前用完。
    std::string_view trim(std::string_view s) {
        constexpr auto space = " \t\r\n";
        const auto start = s.find_first_not_of(space);
        if (start == s.npos) return {};
        return s.substr(start, s.find_last_not_of(space) - start + 1);
    }

    std::string_view take_word(std::string_view& rest) {
        const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
        while (!rest.empty() && space(rest.front())) rest.remove_prefix(1);
        // 不提前截断整行，带引号的材质名和文件名中允许出现井号。
        std::size_t n = 0;
        while (n < rest.size() && !space(rest[n]) && rest[n] != '#') ++n;
        const auto word = rest.substr(0, n);
        rest.remove_prefix(n);
        return word;
    }

    // from_chars 不依赖当前区域设置，也不会用异常报告坏索引。显式兼容 OBJ 的前导加号。
    template<class T>
    bool parse_number(std::string_view s, T& value) {
        if (s.starts_with('+')) {
            s.remove_prefix(1);
            if (s.starts_with('-')) return false;
        }
        if (s.empty()) return false;
        const auto end = s.data() + s.size();
        const auto result = std::from_chars(s.data(), end, value);
        return result.ec == std::errc{} && result.ptr == end && std::isfinite(value);
    }

    // 正索引从 1 开始，负索引相对于当前行之前的属性数量。位置非法时丢弃模型，
    // 可选的 UV 和法线用 -1 表示缺失，保留 Model 的逐面回退规则。
    int parse_index(std::string_view s, int count) {
        int index = 0;
        if (!parse_number(s, index) || index == 0) return -1;
        index = index > 0 ? index - 1 : count + index;
        return (index >= 0 && index < count) ? index : -1;
    }

    struct Corner {
        int position = -1;
        int uv = -1;
        int normal = -1;
    };

    // 支持 v、v/vt、v//vn 和 v/vt/vn，三组索引独立解析。
    Corner parse_face_token(std::string_view token, const Model& model) {
        const auto first = token.find('/');
        Corner c;
        c.position = parse_index(token.substr(0, first), model.nverts());
        if (first == token.npos) return c;
        token.remove_prefix(first + 1);
        const auto second = token.find('/');
        c.uv = parse_index(token.substr(0, second), model.ntexcoords());
        if (second != token.npos)
            c.normal = parse_index(token.substr(second + 1), model.nnormals());
        return c;
    }

    fs::path native_path(const std::string& utf8) {
        return fs::path(std::u8string(utf8.begin(), utf8.end()));
    }

    // OBJ 的 mtllib 相对 OBJ，map_* 相对实际打开的 MTL。路径中的反斜杠也视作分隔符。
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
        return fs::is_regular_file(native_path(path), ec);
    }

    // 文件名和材质名允许空格。双引号内的 # 属于名字，其他位置的 # 开始行内注释。
    std::string filename_text(std::string_view text) {
        const auto name = trim(text);
        if (name.starts_with('"')) {
            const auto end = name.find('"', 1);
            return end == name.npos ? std::string{} : std::string(name.substr(1, end - 1));
        }
        return std::string(trim(name.substr(0, name.find('#'))));
    }

    // 这里只跳过常见参数，不改变 UV 采样规则。-s/-o/-t 最多读三个数字。
    std::string map_filename(std::string_view args) {
        args = trim(args);
        while (args.starts_with('-')) {
            const auto option = take_word(args);
            if (option == "-o" || option == "-s" || option == "-t") {
                for (int i = 0; i < 3; ++i) {
                    auto remaining = args;
                    double value;
                    if (!parse_number(take_word(remaining), value)) break;
                    args = remaining;
                }
            } else {
                take_word(args);
                if (option == "-mm") take_word(args);
            }
            args = trim(args);
        }
        return filename_text(args);
    }

    // 一个材质可以只被没有 UV 的面使用。普通颜色、高光仍沿用原有采样回退，
    // 法线图只对 UV 完整的面有意义，强制棋盘格也只覆盖这样的面。
    struct MapUsage {
        bool diffuse = false;
        bool specular = false;
        bool normal = false;

        void include(bool valid_uv, bool force_checker) {
            diffuse |= !force_checker || !valid_uv;
            specular = true;
            normal |= valid_uv;
        }
    };

    struct MaterialMaps {
        std::string diffuse, specular, normal;
        MapUsage needed;
    };
}

AssetLoadStats AssetLoader::stats() const {
    AssetLoadStats result = stats_;
    result.cache_entries = textures_.size();
    for (const auto& [path, weak] : textures_) {
        if (const auto texture = weak.lock()) {
            ++result.live_textures;
            result.live_bytes += texture->pixel_bytes();
        }
    }
    return result;
}

std::size_t AssetLoader::prune_expired() {
    const auto removed = std::erase_if(textures_, [](const auto& entry) {
        return entry.second.expired();
    });
    // 活跃集合较大时按几何级数增加下次清理阈值，避免每新增一张贴图都扫描整个表。
    next_prune_ = std::max<std::size_t>(32, textures_.size() * 2);
    return removed;
}

TextureHandle AssetLoader::load_texture(const std::string& filename) {
    // 合并相对路径、点段和符号链接，保留文件系统返回的大小写。
    std::error_code ec;
    const auto path = fs::canonical(native_path(filename), ec);
    if (ec) {
        std::cerr << "  [警告] 找不到贴图 " << filename << '\n';
        ++stats_.texture_failures;
        return {};
    }
    const auto utf8 = path.generic_u8string();
    const std::string key(utf8.begin(), utf8.end());
    if (const auto it = textures_.find(key); it != textures_.end()) {
        if (auto existing = it->second.lock()) {
            ++stats_.texture_hits;
            return existing;
        }
    }

    auto texture = std::make_shared<Texture>();
    if (!texture->load(key, options_.max_texture_bytes)) {
        std::cerr << "  [警告] 无法读取贴图 " << filename << '\n';
        ++stats_.texture_failures;
        return {};
    }
    if (textures_.size() >= next_prune_) prune_expired();
    textures_.insert_or_assign(key, texture);
    ++stats_.texture_decodes;
    return texture;
}

TextureHandle AssetLoader::checker_texture() {
    if (auto existing = checker_.lock()) return existing;
    auto checker = std::make_shared<Texture>();
    checker->make_checker(512, 16, vec3{0.85, 0.85, 0.85}, vec3{0.30, 0.35, 0.45});
    checker_ = checker;
    return checker;
}

// 暂存的路径、材质名和分组只在本次导入有效。先验证几何，再解析材质，
// 最后一次性绑定贴图。渲染过程中既没有磁盘 I/O，也不需要在片元里查缓存。
struct AssetLoader::Import {
    AssetLoader& loader;
    Model model;
    struct Group {
        int first_face;
        std::string name;
    };
    std::vector<Group> groups;
    std::vector<std::string> libraries;
    std::unordered_map<std::string, int> material_ids;
    std::vector<MaterialMaps> maps;
    // 同一 OBJ 内完全相同的路径只做一次文件系统查询。失败也只保留到本次返回。
    std::unordered_map<std::string, TextureHandle> resolved;

    explicit Import(AssetLoader& owner) : loader(owner) {}

    TextureHandle request(const std::string& filename) {
        if (filename.empty()) return {};
        auto [it, inserted] = resolved.try_emplace(filename);
        if (inserted) it->second = loader.load_texture(filename);
        else if (it->second) ++loader.stats_.texture_hits;
        return it->second;
    }

    void load_material_lib(const std::string& path) {
        std::ifstream in(native_path(path));
        if (!in) {
            std::cerr << "  [警告] 打不开材质库 " << path << '\n';
            return;
        }

        std::string line;
        Material* current = nullptr;
        while (std::getline(in, line)) {
            std::string_view rest = line;
            if (rest.starts_with("\xEF\xBB\xBF")) rest.remove_prefix(3);
            const auto key = take_word(rest);
            if (key == "newmtl") {
                const auto name = filename_text(rest);
                // 同名材质仍按首次声明绑定，模型保留所有声明供统计和调试。
                material_ids.try_emplace(name, model.nmaterials());
                current = &model.materials.emplace_back();
                current->name = name;
                maps.emplace_back();
            } else if (!current) {
                continue;
            } else if (key == "Kd" || key == "Ks") {
                vec3 color;
                if (parse_number(take_word(rest), color.x) && parse_number(take_word(rest), color.y) &&
                    parse_number(take_word(rest), color.z)) {
                    (key == "Kd" ? current->Kd : current->Ks) = color;
                }
            } else if (key == "Ns") {
                double value;
                if (parse_number(take_word(rest), value)) current->Ns = value;
            } else if (key == "map_Kd") {
                maps.back().diffuse = resolve_relative(path, map_filename(rest));
            } else if (key == "map_Ks") {
                maps.back().specular = resolve_relative(path, map_filename(rest));
            } else if (key == "map_Bump" || key == "map_bump" || key == "bump" || key == "norm") {
                maps.back().normal = resolve_relative(path, map_filename(rest));
            }
        }
    }

    void bind_materials(const std::string& filename) {
        for (const auto& name : libraries) {
            auto path = resolve_relative(filename, name);
            if (!file_exists(path)) {
                // OBJ 改名后可能仍引用旧材质库，沿用同名 .mtl 兜底。
                path = strip_extension(filename) + ".mtl";
                if (!file_exists(path)) {
                    std::cerr << "  [警告] 找不到材质库 " << name << '\n';
                    continue;
                }
                std::cerr << "  [提示] 找不到 " << name << "，改用同名材质库 " << path << '\n';
            }
            load_material_lib(path);
        }

        // usemtl 可以出现在 mtllib 之前。用三角化后的面区间绑定，避免逐面复制材质名。
        model.face_mtl.assign(model.nfaces(), -1);
        for (std::size_t i = 0; i < groups.size(); ++i) {
            const auto& group = groups[i];
            const auto it = material_ids.find(group.name);
            if (it == material_ids.end()) {
                if (!model.materials.empty())
                    std::cerr << "  [警告] 材质库中找不到材质: " << group.name << '\n';
                continue;
            }
            const auto end = i + 1 < groups.size() ? groups[i + 1].first_face : model.nfaces();
            std::fill(model.face_mtl.begin() + group.first_face, model.face_mtl.begin() + end, it->second);
        }
    }

    void discover_textures_by_convention(const std::string& filename, const MapUsage& missing) {
        const auto base = strip_extension(filename);
        const auto by_suffix = [&](const char* suffix) -> TextureHandle {
            const auto candidate = base + suffix;
            return file_exists(candidate) ? request(candidate) : nullptr;
        };
        if (missing.diffuse) model.map_diffuse = by_suffix("_diffuse.tga");
        if (missing.specular) model.map_spec = by_suffix("_spec.tga");
        if (missing.normal) {
            // 优先局部切线空间。文件损坏时仍可回落到有效的物体空间贴图。
            model.map_normal = by_suffix("_nm_tangent.tga");
            if (!model.map_normal) {
                model.map_normal = by_suffix("_nm.tga");
                if (model.map_normal) model.normal_map_is_tangent = false;
            }
        }
    }

    void bind_textures(const std::string& filename, bool force_checker) {
        MapUsage missing;
        bool any_uv = false;
        for (int face = 0; face < model.nfaces(); ++face) {
            const int id = model.face_mtl[face];
            const bool valid_uv = model.has_valid_uv(face);
            any_uv |= valid_uv;
            (id < 0 ? missing : maps[id].needed).include(valid_uv, force_checker);
        }

        // 只加载实际用到的材质槽。多个面共用一个材质时，对每种用途取需求并集。
        const auto bind = [&](const std::string& path, bool needed) -> TextureHandle {
            if (needed) return request(path);
            if (!path.empty()) ++loader.stats_.skipped_maps;
            return {};
        };
        bool has_color = false;
        for (std::size_t i = 0; i < maps.size(); ++i) {
            const auto& slot = maps[i];
            const auto& need = slot.needed;
            auto& material = model.materials[i];
            material.map_Kd = bind(slot.diffuse, need.diffuse);
            material.map_Ks = bind(slot.specular, need.specular);
            material.map_bump = bind(slot.normal, need.normal);
            missing.diffuse |= need.diffuse && !material.map_Kd;
            missing.specular |= need.specular && !material.map_Ks;
            missing.normal |= need.normal && !material.map_bump;
            if (need.diffuse && (material.map_Kd || norm(material.Kd - vec3{1, 1, 1}) > 1e-3))
                has_color = true;
        }

        discover_textures_by_convention(filename, missing);
        // 保留模型级的自动棋盘格策略，但未使用的材质不应阻止兜底。
        if (any_uv && (force_checker || (!has_color && !model.map_diffuse)))
            model.checker = loader.checker_texture();
    }

    // 只计数，不提前解析索引。按文件顺序解析时，负索引仍相对于已经读到的属性。
    void reserve_geometry(std::string_view text) {
        std::size_t v = 0, vt = 0, vn = 0, faces = 0;
        while (!text.empty()) {
            auto line = take_line(text);
            if (line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);
            const auto key = take_word(line);
            if (key == "v") ++v;
            else if (key == "vt") ++vt;
            else if (key == "vn") ++vn;
            else if (key == "f") ++faces;
        }
        model.verts.reserve(v);
        model.tex_coords.reserve(vt);
        model.normals.reserve(vn);
        // 每个 f 先按三角形估算，多边形产生的额外三角形仍由 vector 自动扩容。
        model.face_vrt.reserve(faces * 3);
        model.face_tex.reserve(faces * 3);
        model.face_nrm.reserve(faces * 3);
    }

    bool read_geometry(std::istream& in, const std::string& filename) {
        // 普通文件一次读入并按行切视图。大文件走 getline，二者共用下面的解析逻辑。
        // 在函数返回时释放文本缓冲，再分配贴图像素，避免两块临时内存同时存活。
        std::string storage;
        std::string_view text;
        const std::streamoff size = in.tellg();
        if (size < 0 || !in.seekg(0)) return false;
        const bool buffered = size > 0 && static_cast<std::uint64_t>(size) <= loader.options_.max_obj_buffer_bytes;
        if (buffered) {
            storage.resize(static_cast<std::size_t>(size));
            if (!in.read(storage.data(), static_cast<std::streamsize>(size))) {
                std::cerr << "[错误] 读取 OBJ 失败 " << filename << '\n';
                return false;
            }
            text = storage;
            reserve_geometry(text);
        }
        std::size_t line_number = 0;
        const auto fail = [&](const char* reason) {
            std::cerr << "[错误] " << filename << ':' << line_number << ' ' << reason << '\n';
            return false;
        };

        while (buffered ? !text.empty() : static_cast<bool>(std::getline(in, storage))) {
            ++line_number;
            std::string_view rest = buffered ? take_line(text) : std::string_view(storage);
            if (line_number == 1 && rest.starts_with("\xEF\xBB\xBF")) rest.remove_prefix(3);
            const auto key = take_word(rest);

            if (key == "v" || key == "vn") {
                vec3 v;
                if (!parse_number(take_word(rest), v.x) || !parse_number(take_word(rest), v.y) ||
                    !parse_number(take_word(rest), v.z)) return fail("顶点或法线坐标无效");
                (key == "v" ? model.verts : model.normals).push_back(v);
            } else if (key == "vt") {
                vec2 uv;
                if (!parse_number(take_word(rest), uv.x)) return fail("纹理坐标无效");
                const auto v = take_word(rest);
                if (!v.empty() && !parse_number(v, uv.y)) return fail("纹理坐标无效");
                model.tex_coords.push_back(uv);
            } else if (key == "f" || key == "l") {
                // 三角扇只需保留首点和上一个点。折线则每读到一点就连接前一段。
                // 当前模型尚未对外发布，遇到非法位置索引可直接丢弃整个局部对象。
                Corner first, previous;
                int count = 0;
                for (auto word = take_word(rest); !word.empty(); word = take_word(rest)) {
                    const Corner c = parse_face_token(word, model);
                    if (c.position < 0) return fail("OBJ 位置索引无效");
                    if (count == 0) {
                        first = c;
                    } else if (key == "l") {
                        model.line_vrt.push_back(previous.position);
                        model.line_vrt.push_back(c.position);
                    } else if (count >= 2) {
                        for (const auto& corner : {first, previous, c}) {
                            model.face_vrt.push_back(corner.position);
                            model.face_tex.push_back(corner.uv);
                            model.face_nrm.push_back(corner.normal);
                        }
                    }
                    previous = c;
                    ++count;
                }
                if (key == "f" && count < 3)
                    std::cerr << "  [警告] 跳过顶点数不足 3 的面\n";
            } else if (key == "mtllib") {
                auto name = filename_text(rest);
                if (!name.empty()) libraries.push_back(std::move(name));
            } else if (key == "usemtl") {
                groups.push_back({model.nfaces(), filename_text(rest)});
            }
        }
        if (in.bad()) return fail("读取 OBJ 失败");
        if (!model.nfaces() && !model.nlines()) return fail("没有可绘制的面或线");
        return true;
    }
};

Model AssetLoader::load_model(const std::string& filename, const bool force_checker) {
    const auto path = native_path(filename);
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "[错误] 打不开模型文件: " << filename << '\n';
        return {};
    }

    Import pending(*this);
    if (!pending.read_geometry(in, filename)) return {};

    auto& model = pending.model;
    const auto stem = path.stem().u8string();
    model.model_name.assign(stem.begin(), stem.end());
    // 完全没有法线索引时统一生成面积加权法线。局部缺失仍由 Model::normal 回退。
    if (model.nfaces() > 0) {
        if (std::none_of(model.face_nrm.begin(), model.face_nrm.end(), [](int i) { return i >= 0; }))
            model.generate_smooth_normals();
        pending.bind_materials(filename);
        pending.bind_textures(filename, force_checker);
    }
    model.ok = true;

    std::cerr << "  " << model.model_name
              << ": v=" << model.nverts()
              << " vt=" << model.ntexcoords()
              << " vn=" << model.nnormals()
              << " f=" << model.nfaces()
              << " l=" << model.nlines()
              << " mtl=" << model.nmaterials()
              << " [漫反射:" << (model.checker ? "棋盘格" : model.map_diffuse ? "贴图" :
                                 model.materials.empty() ? "默认色" : "材质")
              << " 模型法线:" << (model.map_normal ? (model.normal_map_is_tangent ? "切线空间" : "物体空间") : "无")
              << " 模型高光:" << (model.map_spec ? "贴图" : "无")
              << "]\n";
    return std::move(model);
}
