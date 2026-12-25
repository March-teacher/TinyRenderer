#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <utility>
#include "tgaimage.h"

namespace {
    // 老式 TGA 没有尾部。带 2.0 签名时，像素最晚在扩展区、开发者区或尾部之前结束。
    // 否则截断的最后一个数据包可能把尾部的零字节当成缺失的颜色。
    std::streamoff pixel_end(std::ifstream& in, std::streamoff length) {
        constexpr char signature[] = "TRUEVISION-XFILE.";
        constexpr std::streamoff footer_size = 8 + sizeof(signature);
        if (length < footer_size) return length;
        auto end = length - footer_size;
        std::uint32_t offsets[2];
        char tag[sizeof(signature)];
        if (!in.seekg(end) || !in.read(reinterpret_cast<char*>(offsets), sizeof(offsets)) ||
            !in.read(tag, sizeof(tag))) return -1;
        if (std::memcmp(tag, signature, sizeof(tag))) return length;
        for (const auto offset : offsets) {
            if (offset > length - footer_size) return -1;
            if (offset != 0 && offset < end) end = offset;
        }
        return end;
    }
}

TGAImage::TGAImage(const int w, const int h, const int bpp, TGAColor c) {
    // 先验证格式和乘积，再转成字节数。空图请用默认构造函数。
    if (w <= 0 || h <= 0 || (bpp != GRAYSCALE && bpp != RGB && bpp != RGBA) ||
        static_cast<std::size_t>(w) > data.max_size() / bpp / h)
        throw std::invalid_argument("Invalid image dimensions or format");
    this->w = w;
    this->h = h;
    this->bpp = static_cast<std::uint8_t>(bpp);
    data.resize(static_cast<std::size_t>(w) * h * bpp);
    if (std::any_of(c.bgra, c.bgra + bpp, [](auto v) { return v != 0; })) {
        for (std::size_t i = 0; i < data.size(); i += bpp)
            std::memcpy(data.data() + i, c.bgra, bpp);
    }
}

void TGAImage::reset_rgb(int width, int height, TGAColor background) {
    if (width <= 0 || height <= 0 ||
        static_cast<std::size_t>(width) > data.max_size() / RGB / height)
        throw std::invalid_argument("Invalid RGB frame dimensions");
    const std::size_t row = static_cast<std::size_t>(width) * RGB;
    data.resize(row * height);
    w = width;
    h = height;
    bpp = RGB;

    // 先造一行，再按行复制。避免逐像素调用 set 的边界检查，也支持非灰色背景。
    for (std::size_t i = 0; i < row; i += RGB)
        std::memcpy(data.data() + i, background.bgra, RGB);
    for (int y = 1; y < height; ++y)
        std::memcpy(data.data() + y * row, data.data(), row);
}

bool TGAImage::read_tga_file(const std::string& filename, std::size_t max_bytes) {
    // 先核对头部和文件长度，再按解码后的像素数分配。ID 位于 18 字节头部之后。
    std::ifstream in(std::filesystem::path(std::u8string(filename.begin(), filename.end())),
                     std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "can't open file " << filename << '\n';
        return false;
    }
    const std::streamoff length = in.tellg();
    TGAHeader header{};
    if (!in.seekg(0) || !in.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
    const bool gray = header.datatypecode == 3 || header.datatypecode == 11;
    const bool color = header.datatypecode == 2 || header.datatypecode == 10;
    const bool rle = header.datatypecode == 10 || header.datatypecode == 11;
    if (header.colormaptype != 0 || (header.imagedescriptor & 0xc0) != 0 ||
        !header.width || !header.height || (!gray && !color) ||
        (gray && header.bitsperpixel != 8) ||
        (color && header.bitsperpixel != 24 && header.bitsperpixel != 32)) return false;

    TGAImage next;
    next.w = header.width;
    next.h = header.height;
    next.bpp = header.bitsperpixel / 8;
    const std::size_t pixels = static_cast<std::size_t>(next.w) * next.h;
    if (pixels > std::min(max_bytes, next.data.max_size()) / next.bpp) {
        std::cerr << "  [警告] 贴图解码超过单图字节预算 " << max_bytes << " " << filename << '\n';
        return false;
    }
    const std::size_t bytes = pixels * next.bpp;
    // 即使每个包都重复 128 次，也至少需要一个包头和一个像素。拒绝明显截断的输入。
    const std::streamoff start = sizeof(header) + header.idlength;
    const auto minimum = rle ? ((pixels - 1) / 128 + 1) * (next.bpp + 1) : bytes;
    const auto end = pixel_end(in, length);
    if (end < start || static_cast<std::uint64_t>(end - start) < minimum || !in.seekg(start))
        return false;

    next.data.resize(bytes);
    if (rle) {
        if (!next.load_rle_data(in, end - start)) return false;
    } else if (!in.read(reinterpret_cast<char*>(next.data.data()), static_cast<std::streamsize>(bytes))) {
        return false;
    }

    // 文件原点可能在任意角。统一为第 0 行在顶部、第 0 列在左侧后才替换旧图。
    if (!(header.imagedescriptor & 0x20)) next.flip_vertically();
    if (header.imagedescriptor & 0x10) next.flip_horizontally();
    *this = std::move(next);
    std::cerr << w << "x" << h << "/" << bpp * 8 << "\n";
    return true;
}

bool TGAImage::load_rle_data(std::ifstream& in, std::streamoff available) {
    // 包最多包含 128 个四通道像素。跨块时只搬动当前包的尾部，无需缓存整个压缩文件。
    std::array<std::uint8_t, 64 * 1024> buffer;
    std::size_t begin = 0, end = 0;
    const auto take = [&](std::size_t count) -> const std::uint8_t* {
        if (end - begin < count) {
            const std::size_t tail = end - begin;
            if (tail) std::memmove(buffer.data(), buffer.data() + begin, tail);
            const auto chunk = std::min<std::streamoff>(available, buffer.size() - tail);
            if (chunk <= 0 || !in.read(reinterpret_cast<char*>(buffer.data() + tail), chunk))
                return nullptr;
            available -= chunk;
            begin = 0;
            end = tail + static_cast<std::size_t>(chunk);
            if (end < count) return nullptr;
        }
        const auto* bytes = buffer.data() + begin;
        begin += count;
        return bytes;
    };

    std::size_t written = 0;
    while (written < data.size()) {
        const auto* tag = take(1);
        if (!tag) return false;
        const bool repeat = (*tag & 0x80) != 0;
        const std::size_t bytes = ((*tag & 0x7f) + 1) * bpp;
        // 在写入之前核对剩余容量，不能让超长包越过图像末尾。
        if (bytes > data.size() - written) return false;
        const auto* source = take(repeat ? bpp : bytes);
        if (!source) return false;
        auto* out = data.data() + written;
        if (!repeat) {
            std::memcpy(out, source, bytes);
        } else {
            for (std::size_t i = 0; i < bytes; i += bpp)
                std::memcpy(out + i, source, bpp);
        }
        written += bytes;
    }
    return true;
}

bool TGAImage::write_tga_file(const std::string filename, const bool vflip, const bool rle) const {
    // 文件头只有 16 位宽高，在打开输出文件前拒绝不能表示的尺寸。
    if (data.empty() || w > 65535 || h > 65535) return false;
    // 这三个区域是 TGA 2.0 的尾部信息。本项目不使用开发者区/扩展区，
    // 但写入标准 footer 能让部分查看器更稳妥地识别文件。
    constexpr std::uint8_t developer_area_ref[4] = { 0, 0, 0, 0 };
    constexpr std::uint8_t extension_area_ref[4] = { 0, 0, 0, 0 };
    constexpr std::uint8_t footer[18] = { 'T','R','U','E','V','I','S','I','O','N','-','X','F','I','L','E','.','\0' };

    std::ofstream out;
    out.open(std::filesystem::path(std::u8string(filename.begin(), filename.end())),
             std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "can't open file " << filename << "\n";
        return false;
    }
    TGAHeader header = {};
    header.bitsperpixel = static_cast<std::uint8_t>(bpp << 3);
    header.width = static_cast<std::uint16_t>(w);
    header.height = static_cast<std::uint16_t>(h);
    header.datatypecode = (bpp == GRAYSCALE ? (rle ? 11 : 3) : (rle ? 10 : 2));
    // vflip=true 时写成左下原点，兼容 tinyrenderer 原始习惯；
    // vflip=false 时写成左上原点，更接近常见 UI/图片坐标。
    header.imagedescriptor = vflip ? 0x00 : 0x20; // top-left or bottom-left origin
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    if (!out.good()) goto err;
    if (!rle) {
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out.good()) goto err;
    }
    else if (!unload_rle_data(out)) goto err;
    out.write(reinterpret_cast<const char*>(developer_area_ref), sizeof(developer_area_ref));
    if (!out.good()) goto err;
    out.write(reinterpret_cast<const char*>(extension_area_ref), sizeof(extension_area_ref));
    if (!out.good()) goto err;
    out.write(reinterpret_cast<const char*>(footer), sizeof(footer));
    if (!out.good()) goto err;
    return true;
err:
    std::cerr << "can't dump the tga file\n";
    return false;
}

bool TGAImage::unload_rle_data(std::ofstream& out) const {
    const std::uint8_t max_chunk_length = 128;
    const std::size_t npixels = static_cast<std::size_t>(w) * h;
    std::size_t curpix = 0;
    while (curpix < npixels) {
        std::size_t chunkstart = curpix * bpp;
        std::size_t curbyte = curpix * bpp;
        std::uint8_t run_length = 1;
        bool raw = true;
        // 尝试从当前位置向后看，判断这一段更适合写成 raw packet 还是 run-length packet。
        // TGA RLE 单个 packet 最多 128 个像素，所以 run_length 也不能超过 128。
        while (curpix + run_length < npixels && run_length < max_chunk_length) {
            bool succ_eq = true;
            for (int t = 0; succ_eq && t < bpp; t++)
                succ_eq = (data[curbyte + t] == data[curbyte + t + bpp]);
            curbyte += bpp;
            if (1 == run_length)
                raw = !succ_eq;
            if (raw && succ_eq) {
                run_length--;
                break;
            }
            if (!raw && !succ_eq)
                break;
            run_length++;
        }
        curpix += run_length;
        // packet header 的最高位区分类型：
        //   0xxxxxxx 表示 raw，低 7 位 + 1 是像素数；
        //   1xxxxxxx 表示 run-length，低 7 位 + 1 是重复次数。
        out.put(raw ? run_length - 1 : run_length + 127);
        if (!out.good()) return false;
        out.write(reinterpret_cast<const char*>(data.data() + chunkstart), (raw ? run_length * bpp : bpp));
        if (!out.good()) return false;
    }
    return true;
}

TGAColor TGAImage::get(const int x, const int y) const {
    if (!data.size() || x < 0 || y < 0 || x >= w || y >= h) return {};
    TGAColor ret = { 0, 0, 0, 0, bpp };
    // 每个像素占 bpp 个字节，整张图按行连续存储。
    const std::uint8_t* p = data.data() + (x + static_cast<std::size_t>(y) * w) * bpp;
    for (int i = bpp; i--; ret.bgra[i] = p[i]);
    return ret;
}

void TGAImage::set(int x, int y, const TGAColor& c) {
    if (!data.size() || x < 0 || y < 0 || x >= w || y >= h) return;
    // 只复制当前图像格式需要的 bpp 个字节；RGB 图不会写 alpha。
    memcpy(data.data() + (x + static_cast<std::size_t>(y) * w) * bpp, c.bgra, bpp);
}

void TGAImage::flip_horizontally() {
    const std::size_t stride = static_cast<std::size_t>(w) * bpp;
    for (int y = 0; y < h; ++y) {
        auto* row = data.data() + y * stride;
        for (int x = 0; x < w / 2; ++x) {
            auto* left = row + x * bpp;
            auto* right = row + stride - (x + 1) * bpp;
            std::swap_ranges(left, left + bpp, right);
        }
    }
}

void TGAImage::flip_vertically() {
    // 一次交换两条连续扫描行，避免逐列访问时每个像素都跨过整行。
    const std::size_t stride = static_cast<std::size_t>(w) * bpp;
    for (int y = 0; y < h / 2; ++y) {
        auto* top = data.data() + y * stride;
        auto* bottom = data.data() + (h - 1 - y) * stride;
        std::swap_ranges(top, top + stride, bottom);
    }
}

int TGAImage::width() const {
    return w;
}

int TGAImage::height() const {
    return h;
}

int TGAImage::bytespp() const {
    return bpp;
}
