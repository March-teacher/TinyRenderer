#include "PreviewOverlay.h"
#include <iostream>
#include <stdexcept>

namespace {
    void check(bool ok, const char* what) {
        if (!ok) throw std::runtime_error(what);
    }

    void check_overlay(HDC dc) {
        Scene scene;
        check(scene.add_model("obj/african_head/african_head.obj"), "load head");
        const RenderOptions options{};
        RenderDebug debug(scene, options);
        const CameraInput input;
        const RenderStats stats{};
        const std::wstring model = L"test.obj", notice;
        OverlayInfo info{model, debug, input, stats, notice, 0, 0, true, true, false};
        const TGAImage image(960, 640, TGAImage::RGB);
        PreviewFrame frame;
        frame.set(image);
        PreviewOverlay overlay;

        // 高 DPI 下的点击坐标取客户区物理像素。检查按钮中心和可拖动的空白区。
        overlay.paint(dc, 960, 640, 144, frame, info);
        const int centers[] = {80, 116, 154, 190, 237, 274, 310};
        for (int i = 0; i < 7; ++i)
            check(overlay.hit_test({60, centers[i]}) == '1' + i, "vertical view button");
        check(overlay.hit_test({60, 358}) == 'N' && overlay.hit_test({60, 392}) == 'L', "Phong switches");
        check(overlay.hit_test({480, 320}) == 0, "camera drag blocked");
        check(GetPixel(dc, 60, 190) != RGB(0, 0, 0), "toolbar missing");
        check(GetPixel(dc, 480, 594) == RGB(0, 0, 0), "footer covers model");

        debug.key('5');
        overlay.paint(dc, 960, 640, 144, frame, info);
        check(overlay.hit_test({60, 358}) == 0, "stale Phong switch");
        info.help = true;
        overlay.paint(dc, 960, 640, 144, frame, info);
        check(!overlay.hit_test({60, 190}), "click through help");
        info.help = false;
        info.visible = false;
        overlay.paint(dc, 960, 640, 144, frame, info);
        check(!overlay.hit_test({60, 190}) && GetPixel(dc, 60, 190) == RGB(0, 0, 0),
              "hidden toolbar still active or pixels modified");

        // 改为横排后不应再命中上一帧的竖排按钮。
        info.visible = true;
        overlay.paint(dc, 438, 284, 96, frame, info);
        check(!overlay.hit_test({60, 190}), "stale vertical button");
        for (int i = 0; i < 7; ++i)
            check(overlay.hit_test({(2 * i + 1) * 438 / 14, 275}) == '1' + i, "compact view button");
    }
}

int main() {
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return 1;
    HBITMAP bitmap = CreateBitmap(960, 640, 1, 32, nullptr);
    HGDIOBJ original = bitmap ? SelectObject(dc, bitmap) : nullptr;
    int result = 0;
    try {
        check(original != nullptr, "memory bitmap");
        check_overlay(dc);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    if (original) SelectObject(dc, original);
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(dc);
    return result;
}
