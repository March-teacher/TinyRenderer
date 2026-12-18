#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>
#include "tgaimage.h"

// Scene 输出的 RGB 图实际按 B、G、R 排列，首行在底部，与正高度的 24 位 DIB 一致。
// 窗口持有最近一帧，不让 WM_PAINT 借用已经销毁的渲染临时对象。
class PreviewFrame {
    BITMAPINFO bitmap_{};
    TGAImage image_;
    std::vector<std::uint8_t> padded_;

public:
    int width() const { return bitmap_.bmiHeader.biWidth; }
    int height() const { return bitmap_.bmiHeader.biHeight; }
    // 截图直接借用原始 BGR 帧。GDI 所需的行填充和缩放留边都不写入 PNG。
    const TGAImage& image() const { return image_; }

    void set(TGAImage image) {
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
        image_ = std::move(image);
        if (stride == row) {
            padded_.clear();
            return;
        }
        padded_.assign(stride * height(), 0);
        const auto src = image_.pixels();
        for (int y = 0; y < height(); ++y)
            std::memcpy(padded_.data() + y * stride, src.data() + y * row, row);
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
        const auto* pixels = padded_.empty() ? image_.pixels().data() : padded_.data();
        StretchDIBits(dc, x, y, dw, dh, 0, 0, width(), height(),
                      pixels, &bitmap_, DIB_RGB_COLORS, SRCCOPY);
    }
};
