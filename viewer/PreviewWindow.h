#pragma once

#include <string>

class Scene;
struct RenderOptions;

// 命令行帮助与 F1 使用同一份操作说明。
inline constexpr char preview_help[] =
    "左键环绕，右键平移，滚轮缩放，R 恢复相机。\n"
    "1 线框   2 Flat   3 Gouraud   4 Phong\n"
    "D 深度   U 纹理坐标   V 世界法线。再按一次返回基础模式。\n"
    "Phong 模式下，N 开关法线贴图，S 开关阴影。\n"
    "纯线段模型仅支持线框。F12 将当前渲染帧保存到工作目录的 captures 文件夹。\n"
    "标题显示内部尺寸、渲染耗时、连续出帧 FPS 和输入三角形数。\n"
    "P 切换阴影缓存状态和分项耗时（毫秒）。渲染总耗时不含显示。\n"
    "F1 帮助，Esc 退出。";

// 调用方持有已 prepare 的场景。函数在窗口关闭后返回，期间不转移场景所有权。
int run_preview(const Scene& scene, RenderOptions options, const std::wstring& model_name);
