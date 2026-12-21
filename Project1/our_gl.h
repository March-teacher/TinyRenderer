#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// our_gl —— 渲染管线核心（相当于一块"软件 GPU"）
//
// 它复刻了固定管线中不可编程的那几级，把可编程的两级留给 IShader：
//
//   世界空间 ──pass.view──> 观察空间 ──pass.projection──> 裁剪空间
//        │                                              │
//        └─────────── 由 IShader::vertex() 负责 ─────────┘
//                                                        │
//                        近平面裁剪 → 透视除法 → 视口变换 → 光栅化
//                                                        │
//                                          深度测试 → IShader::fragment()
//                                                        │
//                                              通过着色后写入帧缓冲
//
// 坐标空间速查：
//   模型空间  obj 文件里的原始坐标
//   世界空间  各模型摆放到一起之后的公共坐标系（本项目在加载后就烘焙好了）
//   观察空间  以相机为原点，相机朝 -z 方向看
//   裁剪空间  乘上投影矩阵之后、做透视除法之前的齐次坐标 (x,y,z,w)
//   NDC       裁剪空间除以 w 之后的结果，可见范围是 [-1,1]³
//   屏幕空间  x,y 是像素坐标，z 是 [0,1] 的深度值
// ─────────────────────────────────────────────────────────────────────────────
#include <vector>
#include "geometry.h"
#include "pass_matrices.h"
#include "tgaimage.h"

// ─────────────────────────────────────────────────────────────────────────────
// 可编程着色器接口
//
// 与 GLSL 的对应关系：
//   uniform —— 派生类的成员变量（整趟渲染不变，如光照方向、各种矩阵）
//   attribute —— 通过 (iface, nthvert) 从 Model 现取
//   varying —— 派生类里按列存放三个顶点属性的小矩阵，由管线插值后交给 fragment
// ─────────────────────────────────────────────────────────────────────────────
struct IShader {
    virtual ~IShader() = default;

    // 顶点着色器：处理三角形 iface 的第 nthvert(0/1/2) 个顶点，
    // 顺便把需要插值的属性写进自己的 varying 成员。
    // 返回值必须是 **裁剪空间** 的齐次坐标（还没做透视除法）。
    // pass 只在本次调用内借用。五种着色器共享同一条坐标变换路径。
    virtual vec4 vertex(const PassMatrices& pass, int iface, int nthvert) = 0;

    // 片元着色器：bar 是该像素相对于当前三角形三个顶点的重心坐标
    //（已做透视校正，三个分量之和为 1）。
    // 返回 false 表示丢弃该片元（不写颜色也不写深度）。
    virtual bool fragment(const vec3& bar, TGAColor& color) = 0;
};

// ─────────────────────────────────────────────────────────────────────────────
// 渲染目标：颜色缓冲 + 深度缓冲
//
// 深度约定：值越小越靠近相机；初值为 +∞（kFarDepth）表示"什么都没画"。
// ─────────────────────────────────────────────────────────────────────────────
struct RenderTarget {
    static constexpr double kFarDepth = 1e30;

    TGAImage            color;
    std::vector<double> depth;
    int w = 0, h = 0;

    RenderTarget() = default;
    RenderTarget(int width, int height, TGAColor background = {});
    // 主相机每帧清颜色和深度。光源只需要深度，不分配或写入颜色附件。
    void reset(int width, int height, TGAColor background = {});
    void reset_depth_only(int width, int height);

    // 深度缓冲是否被写过（用于判断像素是背景还是几何体）
    bool covered(int x, int y) const { return depth[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * w] < kFarDepth; }
};

// 光栅化一个三角形。clip 是三个顶点在 **裁剪空间** 的齐次坐标，
// 必须与调用 shader.vertex() 的顺序一致（片元里的重心坐标依此为准）。
// backface_cull 为 true 时丢弃背向相机的三角形。
void rasterize(const PassMatrices& pass, const vec4 clip[3], IShader& shader,
               RenderTarget& target, bool backface_cull);

// 把深度缓冲可视化成灰度图：近处亮、远处暗，未覆盖的像素为黑。
// 只在有几何的像素范围内做归一化，否则整张图会被 +∞ 压成全黑。
TGAImage depth_to_image(const RenderTarget& target);
void depth_to_image(const RenderTarget& target, TGAImage& out);

// 把高分辨率图像做盒式降采样（超采样抗锯齿 SSAA 的第二步）。
// factor 为 1 时直接返回原图。
TGAImage downsample(const TGAImage& src, int factor);
// 供连续渲染复用输出内存。源和目标必须是不同对象。
void downsample(const TGAImage& src, int factor, TGAImage& out);
