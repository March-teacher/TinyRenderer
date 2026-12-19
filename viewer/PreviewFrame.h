#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>
#include "tgaimage.h"

// Scene 输出的 RGB 图实际按 B、G、R 排列，首行在底部，与正高度的 24 位 DIB 一致。
// WindowState 先构造 RenderContext 再构造 PreviewFrame。单线程渲染完成后立即更新此视图，
// WM_PAINT 与 F12 只在两次渲染之间读图。不要把这种借用方式直接搬到异步渲染线程。
class PreviewFrame {
    BITMAPINFO bitmap_{};
    const TGAImage* image_ = nullptr;
    std::vector<std::uint8_t> padded_;

public:
    int width() const { return bitmap_.bmiHeader.biWidth; }
    int height() const { return bitmap_.bmiHeader.biHeight; }
    // 截图直接借用原始 BGR 帧。GDI 所需的行填充和缩放留边都不写入 PNG。
    const TGAImage& image() const {
        if (!image_) throw std::logic_error("No frame available");
        return *image_;
    }

    void set(const TGAImage&&) = delete; // 拒绝临时图，调用方必须保证原图存活。
    void set(const TGAImage& image) {
        if (image.bytespp() != TGAImage::RGB || image.width() <= 0 || image.height() <= 0)
            throw std::invalid_argument("Expected a non-empty BGR24 frame");

        auto& header = bitmap_.bmiHeader;
        header.biSize = sizeof(BITMAPINFOHEADER);
        header.biWidth = image.width();
        header.biHeight = image.height();
        header.biPlanes = 1;
        header.biBitCount = 24;
        header.biCompression = BI_RGB;

        // DIB 的每一行必须从 4 字节边界开始。例如 801 像素占 2403 字节，需补 1 字节。
        const size_t row = static_cast<size_t>(width()) * 3;
        const size_t stride = (row + 3) & ~size_t{3};
        image_ = &image;
        if (stride == row) {
            padded_.clear();
            return;
        }
        padded_.resize(stride * height());
        const auto src = image.pixels();
        for (int y = 0; y < height(); ++y) {
            auto* dest = padded_.data() + y * stride;
            std::memcpy(dest, src.data() + y * row, row);
            std::memset(dest + row, 0, stride - row);
        }
    }

    // 拖动边框时等比缩放上一帧，四周留黑边，避免把模型拉扁。
    void paint(HDC dc, int w, int h) const {
        if (w <= 0 || h <= 0) return;
        if (width() == 0) {
            PatBlt(dc, 0, 0, w, h, BLACKNESS);
            return;
        }
        const double scale = std::min(double(w) / width(), double(h) / height());
        const int dw = std::max(1L, std::lround(width() * scale));
        const int dh = std::max(1L, std::lround(height() * scale));
        const int x = (w - dw) / 2;
        const int y = (h - dh) / 2;
        if (dw < w) {
            PatBlt(dc, 0, 0, x, h, BLACKNESS);
            PatBlt(dc, x + dw, 0, w - x - dw, h, BLACKNESS);
        }
        if (dh < h) {
            PatBlt(dc, 0, 0, w, y, BLACKNESS);
            PatBlt(dc, 0, y + dh, w, h - y - dh, BLACKNESS);
        }
        const auto* pixels = padded_.empty() ? image().pixels().data() : padded_.data();
        StretchDIBits(dc, x, y, dw, dh, 0, 0, width(), height(),
                      pixels, &bitmap_, DIB_RGB_COLORS, SRCCOPY);
    }
};
