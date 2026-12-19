#include "PreviewFrame.h"
#include <iostream>

namespace {
    // 刻意让每一行、每一列和红蓝通道都不同，行错位和翻转就无法互相抵消。
    TGAColor pattern(int x, int y) {
        return {static_cast<std::uint8_t>(10 + x), static_cast<std::uint8_t>(50 + y),
                static_cast<std::uint8_t>(180 + x + y), 255};
    }

    bool check_frames(HDC dc) {
        PreviewFrame frame;
        constexpr int height = 5;
        // 依次覆盖行末补 1、2、3、0 字节以及两条存储路径间的来回切换。
        for (int width : {5, 6, 7, 8, 5, 4}) {
            TGAImage image(width, height, TGAImage::RGB);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                    image.set(x, y, pattern(x, y));
            frame.set(image);
            if (&frame.image() != &image) return false; // 对齐和补行两种路径都保留原图引用。
            // 截图依赖没有 GDI 行填充的原图。奇数宽度和对齐宽度都要保留。
            const auto& source = frame.image();
            if (source.pixels().size() != static_cast<size_t>(width * height * 3)) return false;
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                    for (int c = 0; c < 3; ++c)
                        if (source.get(x, y)[c] != pattern(x, y)[c]) return false;

            // 同一缓存重复重绘，分别检查原尺寸、上下留边和左右留边。
            for (const SIZE size : {SIZE{width, height}, SIZE{width, height + 4}, SIZE{width + 4, height}}) {
                PatBlt(dc, 0, 0, size.cx, size.cy, WHITENESS);
                frame.paint(dc, size.cx, size.cy);
                for (int y = 0; y < size.cy; ++y) {
                    for (int x = 0; x < size.cx; ++x) {
                        const int ix = x - (size.cx - width) / 2;
                        const int iy = height - 1 - (y - (size.cy - height) / 2);
                        COLORREF expected = RGB(0, 0, 0);
                        if (ix >= 0 && ix < width && iy >= 0 && iy < height) {
                            const auto c = pattern(ix, iy);
                            expected = RGB(c[2], c[1], c[0]);
                        }
                        if (GetPixel(dc, x, y) != expected) {
                            std::cerr << "Unexpected pixel at " << x << "," << y
                                      << " for source width " << width << '\n';
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }
}

int main() {
    // 用内存 DC 运行真实 GDI 路径，不用截桌面，也不依赖显示器缩放比例。
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return 1;
    HBITMAP bitmap = CreateBitmap(12, 9, 1, 32, nullptr);
    HGDIOBJ original = bitmap ? SelectObject(dc, bitmap) : nullptr;
    const bool passed = original && check_frames(dc);
    if (original) SelectObject(dc, original);
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(dc);
    return passed ? 0 : 1;
}
