#pragma once

#include "model.h"
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>

struct AssetLoadStats {
    std::size_t texture_decodes = 0; // 成功读取的文件数，包含已释放后重新读取的情况
    std::size_t texture_hits = 0;    // 复用已有像素的引用次数
};

// 一组模型共用一个加载器。缓存只在组装场景时访问，渲染线程不查询路径或修改缓存。
// 材质持有只读贴图，缓存只持有弱引用。模型离开加载器后仍可独立使用。
class AssetLoader {
public:
    [[nodiscard]] Model load_model(const std::string& filename, bool force_checker = false);
    AssetLoadStats stats() const { return stats_; }

private:
    std::unordered_map<std::string, std::weak_ptr<const Texture>> textures_;
    AssetLoadStats stats_;

    TextureHandle load_texture(const std::string& filename);
    void load_material_lib(Model& model, const std::string& mtl_path);
    void discover_textures_by_convention(Model& model, const std::string& obj_path);
};
