#pragma once

#include "geometry.h"
#include "tgaimage.h"

// 命令行 --shader 选项对应的着色模式
enum class ShaderMode {
    Wire,     // 线框：不走光栅化，直接画三角形的边
    Flat,     // 平直着色
    Gouraud,  // 逐顶点光照
    Phong,    // 逐像素光照（默认）
    Normal,   // 调试：把法线方向可视化成颜色
    UV,       // 调试：把纹理坐标可视化成颜色
    Depth,    // 调试：输出深度缓冲
};

// 只在组装场景时使用。归一化会改写顶点，地板也只能在确定场景尺度后添加。
struct SceneBuildOptions {
    bool fit   = true;
    bool floor = false;
};

// 一帧的输入快照。Renderer 在调用期间只读，不会把相机或开关保存在工作区里。
struct FrameRequest {
    int  width  = 1920;
    int  height = 1080;
    int  ssaa   = 2;                       // 超采样倍率（1 = 关闭抗锯齿）

    ShaderMode mode = ShaderMode::Phong;

    // 相机
    // 默认取一个略偏右上的四分之三视角：正面视角看不出立体感，
    // 侧光加上这个角度才能把鼻梁、眼窝的起伏和投影一起交代清楚。
    // 距离留了一点余量，保证归一化到 [-1,1]³ 的模型不会被画幅切到。
    vec3   eye    = { 1.0, 0.55, 3.2 };
    vec3   center = { 0.0, 0.0, 0.0 };
    vec3   up     = { 0.0, 1.0, 0.0 };
    double fov    = 40.0;                  // 垂直视场角（度）

    // 光照
    vec3   light_dir = normalized(vec3{ 1.0, 1.0, 1.0 }); // 由表面指向光源
    double ambient   = 0.18;
    bool   normal_map = true;
    bool   spec       = true;
    double shininess  = 0;                 // >0 时覆盖材质的 Ns

    // 开关
    bool shadow = true;
    bool cull   = true;                    // 背面剔除

    TGAColor background = { 28, 22, 18, 255 }; // BGRA：一点暖调的深色背景

    // 预览器比较完整的帧请求。新增字段会自动参与比较，避免遗漏某个光照或相机参数。
    bool operator==(const FrameRequest&) const = default;
};

// 兼容原有 opt.fit / opt.width 等调用。新代码分别传递场景构建选项和帧请求。
struct RenderOptions : FrameRequest, SceneBuildOptions {};
