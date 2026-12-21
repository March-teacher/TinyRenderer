#pragma once

#include <string>

class Scene;
struct FrameRequest;

// 命令行和窗口内的 F1 面板共用按键说明。
struct Shortcut { const char* keys; const char* action; };
inline constexpr Shortcut preview_help[] = {
    {"W / S  ·  + / -", "推近 / 拉远，也可滚动滚轮"},
    {"A / D  ·  Q / E", "左右横移 / 下降上升，右键拖动平移"},
    {"方向键", "环绕观察，或按住左键拖动"},
    {"Shift  ·  R", "按住加速 / 恢复初始机位"},
    {"Space", "自动环绕或暂停，手动操作接管相机"},
    {"1 / 2 / 3 / 4", "线框 / Flat / Gouraud / Phong，也可点击视图"},
    {"5 / 6 / 7", "深度 / UV / 世界法线，U 和 V 可切回基础视图"},
    {"N / L", "Phong 法线贴图 / 阴影，纯线段仅支持线框"},
    {"P / H", "分项计时 / 显示或隐藏操作栏"},
    {"F11 / F12", "全屏 / 保存纯渲染图到 captures 目录"},
    {"F1 / Esc", "切换帮助 / 关闭帮助、离开全屏或退出"}
};

// 调用方持有已 prepare 的场景。函数在窗口关闭后返回，期间不转移场景所有权。
int run_preview(const Scene& scene, const FrameRequest& options, const std::wstring& model_name);
