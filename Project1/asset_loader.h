#pragma once

#include "model.h"
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>

// 单张贴图的解码上限在像素分配前检查。它不限制几何、程序化贴图或整个场景的内存。
struct AssetLoadOptions {
    std::size_t max_texture_bytes = TGAImage::default_decode_limit;
    // 超过阈值逐行解析 OBJ，设为 0 可强制流式读取。几何数组和单行字符串另占内存。
    std::size_t max_obj_buffer_bytes = 16 * 1024 * 1024;
};

// 前四项从加载器创建起累计。后三项只描述查询时的文件贴图，不含程序化棋盘格。
struct AssetLoadStats {
    std::size_t texture_decodes = 0;   // 成功解码次数，释放后重读也算一次
    std::size_t texture_hits = 0;      // 在本模型或之前的模型中复用已加载像素的次数
    std::size_t texture_failures = 0;  // 请求的路径不存在或解码失败
    std::size_t skipped_maps = 0;      // 已声明但没有面需要的 MTL 贴图槽位
    std::size_t cache_entries = 0;     // 弱引用索引中的路径数，可能含已失效条目
    std::size_t live_textures = 0;
    std::size_t live_bytes = 0;        // 可通过索引访问的唯一贴图像素字节数
};

// 一个场景在组装时使用一个加载器。只在加载线程操作索引，渲染时不查路径。
// 材质持有只读贴图，索引仅持有弱引用。加载器销毁后模型仍然可以独立使用。
class AssetLoader {
public:
    AssetLoader() = default;
    explicit AssetLoader(AssetLoadOptions options) : options_(options) {}
    [[nodiscard]] Model load_model(const std::string& filename, bool force_checker = false);
    // 诊断时按需统计，不在片元或逐帧路径中扫描缓存。
    [[nodiscard]] AssetLoadStats stats() const;
    // 立即回收失效的路径和控制块，返回清理数量。仍在使用的像素不受影响。
    std::size_t prune_expired();

private:
    struct Import; // 一次 OBJ 导入的临时路径、材质绑定和解析状态
    std::unordered_map<std::string, std::weak_ptr<const Texture>> textures_;
    std::weak_ptr<const Texture> checker_;
    AssetLoadOptions options_;
    AssetLoadStats stats_;
    std::size_t next_prune_ = 32;

    TextureHandle load_texture(const std::string& filename);
    TextureHandle checker_texture();
};
