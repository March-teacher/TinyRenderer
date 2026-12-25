# TinyRenderer

一个用 C++20 编写的 CPU 软件光栅化渲染器，支持 OBJ / MTL、透视校正插值、Blinn-Phong、法线贴图、阴影与 SSAA。离线程序导出 PNG 或 TGA，Windows 预览器用 GDI 显示 CPU 生成的像素。渲染过程不依赖第三方渲染库。

**第四阶段 · [资源管理与加载优化](docs/asset-management.md)**　按面和材质选择贴图，场景内共享已解码的像素。离线运行时加 `--asset-stats` 可查看解码次数和文件贴图占用。

[构建与运行](#快速开始) · [窗口操作](#窗口预览) · [分支迭代](#架构与渲染迭代) · [共享边对照](#验证共享边和裁剪) · [仓库首页](https://github.com/March-teacher/TinyRenderer)

![渲染效果](docs/hero_diablo.png)

我希望通过这个项目理解“一个三维模型如何变成二维图像”，同时练习 C++ 的数据组织、
接口设计和模块拆分。下面介绍已实现的功能、运行方法，以及实现过程中几个值得说明的设计。

---

## 目录

- [项目展示与实现范围](#项目展示与实现范围)
- [仓库迭代记录](#仓库迭代记录)
  - [架构与渲染迭代](#架构与渲染迭代)
  - [预览器与交互](#预览器与交互)
  - [离线渲染与工程化](#离线渲染与工程化)
- [功能特性](#功能特性)
- [效果展示](#效果展示)
- [快速开始](#快速开始)
  - [窗口预览](#窗口预览)
  - [验证资源加载](#验证资源加载)
  - [验证共享边和裁剪](#验证共享边和裁剪)
- [命令行参数](#命令行参数)
- [渲染管线原理](#渲染管线原理)
- [代码结构](#代码结构)
  - [在代码中渲染一帧](#在代码中渲染一帧)
- [素材来源与署名](#素材来源与署名)
- [已知简化与可扩展方向](#已知简化与可扩展方向)

---

## 项目展示与实现范围

如果是第一次查看这个项目，可以先看效果图，再按照[演示步骤](docs/demo.md)构建和运行。
想了解代码组织，可以阅读[类图与职责说明](docs/TinyRenderer详细类图与职责说明.md)；
公式和常见问题整理在[技术复盘笔记](docs/TinyRenderer项目技术点与面试准备.md)中。

本项目沿用 [ssloy/tinyrenderer](https://github.com/ssloy/tinyrenderer) 的教学思路，几何模板与 TGA 读写沿用了原项目的部分实现。
仓库中整理和扩展的工作主要包括：

| 工作内容 | 代码入口 | 展示时可以验证的结果 |
|---|---|---|
| OBJ / MTL 加载与多模型场景组织 | `asset_loader.cpp`、`model.cpp`、`scene.cpp` | 头部和眼球保持相对位置，不同面使用对应材质 |
| 光栅化与着色器接口组织 | `our_gl.cpp`、`shaders.cpp` | 切换着色模式，观察深度、UV 和法线 |
| 阴影与抗锯齿接入 | `renderer.cpp`、`shaders.cpp` | 对比阴影开关与不同 SSAA 倍率 |
| 角色素材适配与问题修复 | `texture.cpp`、`shaders.cpp`、`main.cpp` | 修正纹理 V 方向、光照颜色空间，并提供 MMD 参数预设 |
| 构建和使用说明整理 | `CMakeLists.txt`、`build.bat`、`docs/` | 从源码构建并复现示例图片 |
| CPU 帧缓冲预览 | `viewer/`、`tests/viewer_frame_test.cpp` | 调整窗口尺寸，检查画面比例和像素行对齐 |
| 轨道相机 | `viewer/OrbitCamera.*`、`viewer/PreviewWindow.cpp` | 环绕观察、平移和缩放，再复位并与首帧逐像素比较 |
| 键鼠交互 | `viewer/CameraInput.h`、`viewer/PreviewOverlay.cpp` | 手动接管自动环绕，点击切换视图，隐藏操作栏后全屏展示 |
| 渲染调试 | `viewer/RenderDebug.h`、`Project1/wireframe.cpp` | 固定机位切换着色、深度、法线与 UV，保存当前帧与离线输出对照 |
| 交互渲染性能 | `Project1/renderer.cpp`、`benchmarks/render_benchmark.cpp` | 观察阴影图复用，比较同一相机路径下的渲染耗时与像素 |
| 法线贴图优化 | `Project1/shaders.cpp`、`benchmarks/shader_benchmark.cpp` | 从逐片元求逆推导出按面复用的计算，检查镜像 UV、退化回退和跨版本图像差异 |

这些内容是当前代码的实现范围，不代表实现了完整游戏引擎或 MMD 渲染系统。
我更希望通过演示说明数据如何流动，以及遇到贴图错位、画面偏暗等问题时如何定位原因。

### 当前角色演示

![当前版本的洛天依渲染结果](docs/demo-luotianyi.png)

示例图使用 `-w 800 -H 800 --ssaa 2 --mmd` 生成。直接运行 `renderer` 时，离线输出为 1920×1080。
模型与贴图为第三方素材，来源状态见下方素材说明；角色模型制作不计入项目代码工作。

## 仓库迭代记录

离线版与各演示版本均保留在原分支。日期按提交时区 UTC+8 记录。下面先列出工程改动，再列出预览器和离线渲染的历史版本。

### 架构与渲染迭代

更新于 2026-12-25。下表从键鼠交互版开始，按提交顺序列出各版本。序号表示提交顺序，架构路线中的第四阶段对应资源管理与加载优化。测试数为各版本在 Windows x64 Release 下通过的 CTest 用例数。

| 顺序 | 版本 | 分支或提交 | 本次新增 | 测试 | 改动对照 |
|---:|---|---|---|---:|---|
| 1 | 工程基础 | [`feature/engineering-foundation`](https://github.com/March-teacher/TinyRenderer/tree/feature/engineering-foundation) | Windows 命令行支持中文路径，统一 OBJ、MTL、TGA 和 PNG 文件访问。离线默认输出和帮助同步为 1920×1080。 | 7/7 | [差异](https://github.com/March-teacher/TinyRenderer/compare/feature/viewer-controls...feature/engineering-foundation) |
| 2 | 着色优化 | [`perf/shader-optimization`](https://github.com/March-teacher/TinyRenderer/tree/perf/shader-optimization) | 按三角形复用切线空间计算，保留镜像 UV 的方向，退化时回退到插值法线。增加材质测试和固定轨迹基准。 | 9/9 | [差异](https://github.com/March-teacher/TinyRenderer/compare/feature/engineering-foundation...perf/shader-optimization) |
| 3 | 渲染管线重构 | [`refactor/render-pipeline`](https://github.com/March-teacher/TinyRenderer/tree/refactor/render-pipeline) | 按绘制阶段传递矩阵，拆分场景、帧请求、渲染器与工作区。两个并发会话共 256 帧颜色和深度匹配串行参考。 | 13/13 | [差异](https://github.com/March-teacher/TinyRenderer/compare/perf/shader-optimization...refactor/render-pipeline) |
| 4 | 资源管理 | [`215a4c6`](https://github.com/March-teacher/TinyRenderer/tree/215a4c6cbef5be0c24f59b7e1bc077d4a3be4d22) | 独立解析 OBJ 和 MTL，按规范路径共享只读贴图。洛天依的 27 份材质复用 3 张纹理，解码次数从 27 降到 3。 | 14/14 | [差异](https://github.com/March-teacher/TinyRenderer/compare/646fc0cae08fbed4b26e94c4ae97127402cfe32f...215a4c6cbef5be0c24f59b7e1bc077d4a3be4d22) |
| 5 | 光栅化正确性 | [`fix/rasterization-correctness`](https://github.com/March-teacher/TinyRenderer/tree/fix/rasterization-correctness) | 实体、阴影与线框统一六面裁剪。共享边按左上规则归属，修复棋盘格被材质贴图覆盖的问题。 | 17/17 | [差异](https://github.com/March-teacher/TinyRenderer/compare/215a4c6cbef5be0c24f59b7e1bc077d4a3be4d22...153d055b139601fc1d6e4a0a822aeb347fa96ecb) |
| 6 | 加载优化 | [`feature/asset-management`](https://github.com/March-teacher/TinyRenderer/tree/feature/asset-management) | 按需绑定贴图，回收失效索引，优化 OBJ 读取和 TGA 解码。新增 `--asset-stats` 统计、加载基准和 3 个测试。 | 20/20 | [差异](https://github.com/March-teacher/TinyRenderer/compare/153d055b139601fc1d6e4a0a822aeb347fa96ecb...feature/asset-management) |

本机 Windows x64 Release 下，洛天依单次加载的中位耗时从 578.92 ms 降至 131.98 ms。数据仅覆盖资源加载阶段。[查看测量方法、缓存行为与限制](docs/asset-management.md)

`feature/async-rendering` 仅预留分支。当前窗口按需同步渲染，单帧内部仍按顺序绘制。多会话测试验证了独立工作区可以并发使用。

### 预览器与交互

| 日期 | 迭代 | 分支 | 主要变化 | 提交 |
|---|---|---|---|---|
| 2026-12-14 | 第一阶段 · 窗口预览 | [`feature/realtime-viewer`](https://github.com/March-teacher/TinyRenderer/tree/feature/realtime-viewer) | Win32 / GDI 直接显示 CPU 帧缓冲，支持窗口缩放，加入像素布局测试。 | [2c3e7b2](https://github.com/March-teacher/TinyRenderer/commit/2c3e7b2dc2ade3fee6d5cf336d08a9b7833c3e05) |
| 2026-12-16 | 第二阶段 · 轨道相机 | [`feature/orbit-camera`](https://github.com/March-teacher/TinyRenderer/tree/feature/orbit-camera) | 加入鼠标环绕、平移、滚轮缩放、相机复位和交互降分辨率。 | [3a43f64](https://github.com/March-teacher/TinyRenderer/commit/3a43f649085d8bf81a1ef4457a8944967036be94) |
| 2026-12-18 | 第三阶段 · 渲染调试 | [`feature/render-debug`](https://github.com/March-teacher/TinyRenderer/tree/feature/render-debug) | 切换七种视图，查看 FPS 与三角形数，切换法线贴图和阴影，用 `F12` 保存原始帧。 | [cc217c0](https://github.com/March-teacher/TinyRenderer/commit/cc217c023110f39ffdf1772f040a1d3da323499b) |
| 2026-12-19 | 第四阶段 · 渲染性能 | [`feature/render-performance`](https://github.com/March-teacher/TinyRenderer/tree/feature/render-performance) | 复用颜色和深度缓冲，缓存光源深度图，加入 `P` 分项计时、缓存测试与对照基准。 | [05dba9e](https://github.com/March-teacher/TinyRenderer/commit/05dba9e59ec37efae1d04c8f02ba898cc5554702) |
| 2026-12-20 | 键鼠交互 | [`feature/viewer-controls`](https://github.com/March-teacher/TinyRenderer/tree/feature/viewer-controls) | 支持连续移动、自动环绕与手动接管，加入可点击操作栏、全屏、帮助和纯画面模式。 | [9309548](https://github.com/March-teacher/TinyRenderer/commit/93095482d0bf5f7b779a9c4ead340033b0ee9156) |

**键位迁移**　从第四阶段切换到键鼠版后，`S` 改为拉远相机，阴影开关改用 `L`。`D` 改为向右平移，深度视图改用 `5`。按 `F1` 查看全部键位。

[键鼠操作演示](https://github.com/March-teacher/TinyRenderer/blob/feature/viewer-controls/docs/demo.md#窗口演示) · [第四阶段至键鼠版的完整差异](https://github.com/March-teacher/TinyRenderer/compare/05dba9e59ec37efae1d04c8f02ba898cc5554702...feature/viewer-controls)

### 离线渲染与工程化

初始工程之后有两条并行开发线。`prepare` 上的完整渲染器继续演进为 CMake 版本。另一条线按数学、资源、光栅化、着色和文档逐步拆分。两条线在 9 月 18 日合入 `master`。

| 日期 | 迭代 | 分支 | 主要变化 | 提交 |
|---|---|---|---|---|
| 2026-08-20 | 仓库初始化 | 初始提交 | 配置 Git 文本属性和 Visual Studio 构建产物的忽略规则。 | [99287be](https://github.com/March-teacher/TinyRenderer/commit/99287be3fa0174899cab9010f2eb0f8a65492b66) |
| 2026-08-20 | 工程骨架 | 初始提交 | 加入 `TinyRenderer.slnx`、C++ 工程和程序入口文件。 | [7218554](https://github.com/March-teacher/TinyRenderer/commit/72185543e9de3317a52b8be20341e0c3767c8162) |
| 2026-08-21 | 离线渲染器 | [`prepare`](https://github.com/March-teacher/TinyRenderer/tree/prepare) | 从线框扩展到 OBJ / MTL、深度测试、透视校正、Phong、阴影与 SSAA，支持 PNG 和 TGA 输出。 | [af768ec](https://github.com/March-teacher/TinyRenderer/commit/af768ec9111fd15602b400af85ba5e6b501dc835) |
| 2026-09-05 | 数学与图像 | [`core-math-image`](https://github.com/March-teacher/TinyRenderer/tree/core-math-image) | 拆出向量、矩阵、TGA 读写和 PNG 编码。 | [095daa4](https://github.com/March-teacher/TinyRenderer/commit/095daa40bdd4118b4a2db8c0c7ee04e1d17f6646) |
| 2026-09-05 | 模型与材质 | [`resource-loading`](https://github.com/March-teacher/TinyRenderer/tree/resource-loading) | 整理 OBJ / MTL 加载、纹理采样和演示模型。 | [5932832](https://github.com/March-teacher/TinyRenderer/commit/5932832c1f988404f81aeb79e5356114920117ef) |
| 2026-09-05 | 光栅化管线 | [`rasterization-pipeline`](https://github.com/March-teacher/TinyRenderer/tree/rasterization-pipeline) | 拆出坐标变换、近平面裁剪、重心插值和深度测试。 | [f50d6d1](https://github.com/March-teacher/TinyRenderer/commit/f50d6d15ef479f52df9341408c152621a816194e) |
| 2026-09-05 | 着色与场景 | [`shading-scene`](https://github.com/March-teacher/TinyRenderer/tree/shading-scene) | 串联着色器、场景、命令行入口和 `build.bat`。 | [1ba9588](https://github.com/March-teacher/TinyRenderer/commit/1ba9588ee7f776fa02e3580cf65de84873b59b9d) |
| 2026-09-05 | 效果展示 | [`docs-showcase`](https://github.com/March-teacher/TinyRenderer/tree/docs-showcase) | 加入 README 和线框、着色、法线、UV、深度对照图。 | [7612e9f](https://github.com/March-teacher/TinyRenderer/commit/7612e9f318bd50c9761ced5b6e3575346fef8acf) |
| 2026-09-06 | CMake 构建 | [`build/cmake-support`](https://github.com/March-teacher/TinyRenderer/tree/build/cmake-support) | 分离渲染核心库和命令行程序，保留原有 VS 构建入口。 | [d0c05cd](https://github.com/March-teacher/TinyRenderer/commit/d0c05cda1850fd8dee8e9b1bba5745f6fb5d7f50) |
| 2026-09-06 | 贴图与光照 | [`build/cmake-support`](https://github.com/March-teacher/TinyRenderer/tree/build/cmake-support) | 修正纹理 V 方向，在线性空间计算光照，增加 [`--mmd` 预设](docs/update-2026-09-06.md)。 | [19b154d](https://github.com/March-teacher/TinyRenderer/commit/19b154d4637bbd05db368c7c7e89f372f4f6f48a) |
| 2026-09-06 | 默认场景 | [`build/cmake-support`](https://github.com/March-teacher/TinyRenderer/tree/build/cmake-support) | 加入洛天依素材，统一无参数运行和 VS 调试的默认模型。 | [56ae1f5](https://github.com/March-teacher/TinyRenderer/commit/56ae1f57b2cc2037f9b177efeb4b847dcf4bf583) |
| 2026-09-16 | 演示与文档 | [`build/cmake-support`](https://github.com/March-teacher/TinyRenderer/tree/build/cmake-support) | 补充中文注释、类图、技术复盘和[演示步骤](docs/update-2026-09-16.md)。 | [c39544d](https://github.com/March-teacher/TinyRenderer/commit/c39544de3155646896a560e053c9f843a1b180ea) |
| 2026-09-18 | 主分支整合 | [`master`](https://github.com/March-teacher/TinyRenderer/tree/master) | 合并模块拆分与 CMake 开发线，形成预览器各阶段共用的离线版本。 | [9eda7df](https://github.com/March-teacher/TinyRenderer/commit/9eda7dff031cc5c6ff48f3908a26854cdc46fb2e) |

## 功能特性

**几何与资源**

- OBJ 解析：顶点 / 纹理坐标 / 法线 / 面 / 折线，支持负数索引与 `v//vn` 缺省写法
- 多边形面的扇形三角化；凹多边形可能处理不正确，建议导出模型时先三角化
- MTL 材质库：`Kd` / `Ks` / `Ns` / `map_Kd` / `map_Ks` / `map_Bump`，逐面材质归属
- 贴图按命名约定自动发现（`*_diffuse.tga` / `*_nm_tangent.tga` / `*_nm.tga` / `*_spec.tga`）
- 对实际使用的材质按通道加载贴图，同一场景共享只读像素。默认单张文件贴图展开上限 256 MiB，可用 `AssetLoadOptions` 调整
- 模型缺少法线时自动生成**面积加权平滑法线**
- **多模型场景**：整体统一归一化，保持模型之间的相对位置

**变换与光栅化**

- 坐标变换流程：模型 → 世界 → 观察 → 裁剪 → NDC → 屏幕
- 透视 / 正交两套投影矩阵
- 六面齐次裁剪（Sutherland–Hodgman），主相机、阴影与线框共用视锥判定
- 像素中心采样、左上规则（Top-left rule）、重心插值与 **z-buffer 深度测试**
- **透视校正插值**（顶点属性除以 w 再归一化）
- 根据屏幕空间有向面积进行背面剔除

**着色**

- 顶点与片元着色器接口（`vertex()` / `fragment()`），便于复用光栅化流程
- 线框、Flat、Gouraud、Phong，以及法线、UV、深度调试视图
- Blinn-Phong 光照：环境光 + 漫反射 + 高光
- **切线空间法线贴图**（Darboux 标架，无需预计算逐顶点切线）
- 漫反射贴图 / 高光贴图 / **双线性纹理采样**
- 光照计算前将漫反射颜色从 sRGB 转为线性值，输出前再转回 sRGB
- MMD 显示预设：提高环境光，关闭高光、阴影和背面剔除，便于展示当前角色素材

**阴影、抗锯齿与输出**

- **阴影贴图**（两趟渲染 + 斜率相关 bias + 3×3 PCF 软化）
- **SSAA 超采样抗锯齿**（1×～4×）
- 输出 TGA（RLE 压缩）或 **PNG**（自带零依赖编码器）
- 深度缓冲可视化输出

---

## 效果展示

下面的图片用于展示不同功能，使用的模型和参数不一定与当前默认运行配置相同。

### 着色模型对比

使用同一模型对比面法线、顶点光照插值和逐像素光照的差别。

| Flat（平直） | Gouraud（逐顶点） | Phong（逐像素） |
|:---:|:---:|:---:|
| ![flat](docs/shading_flat.png) | ![gouraud](docs/shading_gouraud.png) | ![phong](docs/shading_phong.png) |
| 每个三角形使用面法线，棱面较明显 | 在顶点计算漫反射强度，再进行插值 | 插值法线后计算光照，支持高光和法线贴图 |

### 法线贴图

法线贴图改变光照计算使用的法线方向，可以表现皱纹等表面细节，
但不会改变模型轮廓或增加几何面数。

| 关闭法线贴图 | 开启法线贴图 |
|:---:|:---:|
| ![off](docs/nm_off.png) | ![on](docs/nm_on.png) |

### 阴影贴图与多模型场景

头部、眼球、程序化地板是三个独立模型，被统一归一化后摆进同一个场景；
地板的作用就是把阴影"接住"，同时用棋盘格向远处的收缩体现透视投影。

![head](docs/head.png)

### 调试视图

调试视图用于观察中间数据，帮助排查网格、纹理坐标和深度问题。

| 线框 | 纹理坐标 | 深度缓冲 |
|:---:|:---:|:---:|
| ![wire](docs/debug_wire.png) | ![uv](docs/debug_uv.png) | ![depth](docs/debug_depth.png) |
| 没有深度测试，背面的边直接透出来——正好说明 z-buffer 解决了什么 | u→红、v→绿，能一眼看出 uv 的走向和接缝 | 近处亮、远处暗，伸出的左手最近 |

---

## 快速开始

### 环境要求

- Windows + Visual Studio（需勾选“使用 C++ 的桌面开发”）
- 支持 C++20 的 MSVC
- 使用 CMake 构建时，需要 CMake 3.20 或更新版本
- 无任何第三方依赖

### 构建

**方式一：Visual Studio**

使用支持 `.slnx` 格式的 Visual Studio 打开 `TinyRenderer.slnx`，选择 `Release | x64` 后生成。
若当前版本无法打开该格式，可以使用下方的 CMake 方式生成解决方案。

VS 调试启动已默认使用 `obj\luotianyi\luotianyi.obj --mmd`，工作目录为仓库根目录，按 F5 可以直接渲染仓库内的洛天依素材。

**方式二：命令行**

```bat
build.bat            :: Release 构建（/O2）
build.bat debug      :: Debug 构建（/Od /Zi）
```

`build.bat` 会自动通过 `vswhere` 定位 MSVC 环境，产物是仓库根目录下的 `renderer.exe`。

**方式三：CMake**

```bat
cmake -S . -B build\cmake-vs -A x64 -DBUILD_TESTING=ON
cmake --build build\cmake-vs --config Release
ctest --test-dir build\cmake-vs -C Release --output-on-failure
```

`renderer` 和 Windows 下的 `viewer` 共享核心库 `tinyrenderer_lib`。
CMake 生成的 Visual Studio 工程中，`renderer` 使用默认调试参数 `obj\luotianyi\luotianyi.obj --mmd`，两个程序的调试工作目录均为仓库根目录。

上述命令适用于 Visual Studio 生成器。构建后可从仓库根目录运行
`build\cmake-vs\Release\renderer.exe`。

如果 `cmake` 不在 `PATH` 中，可以使用 Visual Studio 自带的 CMake，或将其所在目录加入 `PATH`。

### 窗口预览

预览器使用 Win32 和 GDI，建议在 Windows 10 1703 或更新系统上运行。请用上述 CMake 方式构建，原有 `TinyRenderer.slnx` 和 `build.bat` 仍用于离线渲染。在仓库根目录运行以下任一示例。

```powershell
.\build\cmake-vs\Release\viewer.exe
.\build\cmake-vs\Release\viewer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj
.\build\cmake-vs\Release\viewer.exe obj\luotianyi\luotianyi.obj --mmd
```

无参数时加载洛天依并应用 MMD 预设。预览默认采用 Phong、1 倍采样并关闭阴影，初始客户区为 960×640。只有 OBJ 线段的场景自动使用线框。

![默认预览窗口中的模型、视图按钮和快捷键提示](docs/viewer.png)

第一次演示可以按 `Space` 自动环绕，按方向键接管，按 `R` 复位，再点左侧视图比较同一角度的渲染结果。小窗口会将七个视图排在底部。按 `F1` 或运行 `viewer.exe --help` 查看键位。

| 操作 | 效果 |
|---|---|
| `W` / `S`、`+` / `-` 或滚轮 | 推近 / 拉远，保持垂直视场角不变 |
| `A` / `D`、`Q` / `E` | 相机在观察平面内左移 / 右移、下降 / 上升，目标同步平移。右键拖动则让画面跟随鼠标 |
| 方向键或左键拖动画面 | 环绕当前目标，俯仰限制在 ±89° |
| `Shift` / `R` | 按住 Shift 让键盘移动加速一倍。R 恢复初始机位，保留视图和光照设置 |
| `Space` | 开始或暂停自动环绕。手动移动、失焦、最小化或打开帮助会停止环绕 |
| `1` / `2` / `3` / `4` | 线框 / Flat / Gouraud / Phong，设为基础视图 |
| `5` / `6` / `7` | 深度 / UV / 世界空间插值法线。数字键直接选择，重复按保持当前视图 |
| `U` / `V` | 在 UV / 法线和上次选择的基础视图之间切换 |
| `N` / `L` | Phong 下切换法线贴图 / 阴影，也可点击对应按钮。切换视图后保留设置 |
| `P` / `H` | 展开分项计时 / 隐藏或恢复整个操作栏 |
| `F11` / `F12` | 切换全屏 / 保存当前渲染帧到工作目录下的 `captures/` |
| `F1` / `Esc` | 打开或收起帮助。Esc 依次收起帮助、退出全屏、关闭窗口 |

默认洛天依素材没有法线贴图。要对照贴图细节，使用上面的头部模型，在 Phong 下按 `N`。按 `V` 看到的是几何法线插值，不含法线贴图扰动。深度视图按本帧有效深度范围映射，近亮远暗，背景为黑色。

点按移动键微调，长按连续移动。鼠标拖动、滚轮缩放、按键移动和自动环绕时，内部图像长边最多 640 像素。松键、暂停或停止滚动约 150 毫秒后，上限恢复到 1600 像素。拖动窗口边框时等比显示缓存帧，松开后按新画幅渲染。F12 保存内部尺寸的原图，操作栏、计时和留边均不会写入 PNG。需要清晰截图时先暂停并等待尺寸恢复。

标题中的 `ms` 只计最近一次 `Renderer::render` 耗时。`FPS` 取最近约一秒新帧交付的实际间隔，重绘缓存不计数。模式、渲染选项或尺寸改变后重新采样，样本不足或空闲约一秒时显示 `-- FPS`。`tris` 是场景输入三角形总数，包含背面和画面外的三角形。

按 `4`、`P`、`L` 后拖动相机。第一次开启阴影时会看到“重建”，后续在几何、单位光向和阴影图边长都相同时显示“命中”。边长取内部宽、高和 1024 的最大值。关闭阴影或切换到调试视图会暂停使用缓存，返回后再次检查。每个窗口只保留最近一张阴影图。

分项时间均为毫秒。阴影包含光照参数准备和缓存检查或重建，主趟含相机设置、清屏和绘制，后处理含深度可视化和降采样。前三项合计为渲染耗时。显示单列统计补行、操作栏合成和 GDI 提交。按 `P` 或 `H` 只更新界面，不触发场景渲染。

在仓库根目录运行 `ctest --test-dir build\cmake-vs -C Release --output-on-failure`。Windows 下共有 20 项测试，无需打开交互窗口。其中两个 GDI 测试只在 Windows 构建。

- `viewer.orbit_camera` 验证相机旋转、极点保护、缩放和通过真实投影矩阵得到的平移像素数。
- `viewer.camera_input` 重放点按、长按、反向组合键、加速、自动环绕和手动接管，检查长帧位移上限。
- `viewer.camera_render` 加载固定头部模型，检查旋转能改变画面，复位后与同次运行的首帧逐字节一致。
- `viewer.preview_request` 检查交互与静止分辨率、首帧、完整请求比较和帧率统计重置条件。
- `viewer.render_debug` 对比七种渲染输出，检查视图切换、法线贴图、阴影、深度一致性、线段裁剪和帧率计算。
- `viewer.frame` 在 Windows 上用 GDI 内存位图检查行对齐、颜色、方向和留边。
- `viewer.overlay` 用内存位图检查高 DPI 与紧凑布局的按钮命中、帮助遮挡和隐藏后的纯画面。
- `renderer.context` 检查跨帧容量复用、清屏、阴影图失效及各视图与独立渲染的逐字节一致性。
- `renderer.frustum` 验证近、远与四个侧面，检查偏移视口、相机后方顶点、正交阴影、九顶点裁剪和退化接触。
- `renderer.coverage` 对比相邻三角形的独立遮罩和两种提交顺序。64×64 的方形应覆盖 4,096 个像素，重叠、漏绘和变色均为 0。近、远面同时截断共享边时，另按列核对遮罩和深度。
- `renderer.interpolation` 直接用原始齐次坐标反求像素权重，核对深度、属性和缩放不变性。
- `renderer.pass_matrices` 用已知坐标检验两种投影、视口、非法输入与相机和光源交错调用。
- `renderer.sessions` 在同一只读场景上并行运行两个会话，逐字节对照串行生成的 256 帧颜色和附加深度结果。
- `renderer.api` 对照七种模式的新旧入口，验证图像所有权、场景副本和非法相机请求对缓存的影响。
- `renderer.asset_loader` 用小型自制素材验证相对路径、贴图共享、引用释放、失败重试、场景隔离和强制棋盘格。
- `renderer.asset_usage` 验证两种 OBJ 读法、材质后声明、混合 UV、损坏贴图回退、预算和弱引用清理。
- `renderer.asset_sample` 用洛天依核对首次加载、第二个模型复用和强制棋盘格的解码次数与字节数。
- `renderer.tga_loader` 使用手工构造的字节流，覆盖四种原点、跨块数据包、截断文件和重载失败后旧像素的有效性。
- `renderer.tangent_frame` 用已知方向和独立的矩阵求逆解检查切线标架，覆盖镜像、剪切、绕序、尺度变化与退化回退。
- `renderer.phong_normals` 生成小型 OBJ、MTL 和 TGA，检查同一着色器切换材质、贴图空间、缺失 UV 和法线贴图开关时的光照结果。

在键鼠交互版本中，Windows 的 Debug 和 Release 均通过 7 项测试。实际窗口另检查了自动环绕接管、按钮点选、鼠标拖动、全屏与帮助的退出顺序。26 张固定机位截图与同参数的命令行 PNG 逐字节一致，复现方法见[截图对照](docs/demo.md#对照预览截图与命令行结果)。

### 验证资源加载

在仓库根目录使用上面 CMake 生成的程序。`--asset-stats` 将文件贴图统计写入标准错误流。

```powershell
$exe = ".\build\cmake-vs\Release\renderer.exe"
$obj = "obj/luotianyi/luotianyi.obj"
& $exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats -o build/plain.png
& $exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats --checker -o build/checker.png
cmake --build build/cmake-vs --config Release --target asset_benchmark
.\build\cmake-vs\Release\asset_benchmark.exe 2> build/asset-load.log
```

普通模式下，27 份材质共享 3 张贴图，成功解码 3 次、复用 24 次，文件像素共 9 MiB。棋盘格模式下，27 个漫反射槽都可以跳过，文件贴图解码为 0。程序化图案另占内存。查看[两层缓存、单图预算与基准结果](docs/asset-management.md)。

### 验证共享边和裁剪

在 Windows 的开发者 PowerShell 里完成上面的 CMake 构建后，在仓库根目录运行以下命令。几何用例直接提交齐次坐标，无需下载素材或参考图。

```powershell
ctest --test-dir build/cmake-vs -C Release -R "renderer[.](frustum|coverage|interpolation|asset_loader)|viewer[.]render_debug" --output-on-failure
```

[裁剪与覆盖测试](tests/rasterization_test.cpp) 把 64×64 的方形分为两个等深异色三角形。下图每排从左到右依次为先红后蓝、先蓝后红、两张图的像素差异，黄色代表颜色有变化。

**修复前**，对角线上的 64 个像素取决于提交顺序。

![修复前共享边上的黄色差异线](docs/coverage-before.png)

**修复后**，换序差异为 0。再单独检查遮罩并集和交集，可以同时排除裂缝和重复命中。

![修复后换序差异为零](docs/coverage-after.png)

对于位于远面 100 之外的三角形，128×128 的 Flat 输出从 1,058 个非背景像素降到 0，与线框一致。用 256×192 的洛天依模型和 `--mmd --ssaa 1` 检查 `--checker`，开启后有 3,662 个颜色像素变化，深度图保持一致。详见[复现步骤](docs/demo.md#光栅化回归)。

### 复测渲染性能

在已配置 CMake 的仓库根目录执行，构建目录按实际情况替换。

```powershell
cmake --build build/cmake-vs --config Release --target render_benchmark
.\build\cmake-vs\Release\render_benchmark.exe
```

同一程序分别测量每帧创建工作区（fresh）和跨帧保留工作区（reuse）。固定头部模型、Phong、640×427、SSAA 1，分别关闭和开启阴影。每组预热 2 帧，沿同一路径采样 31 帧，交替执行顺序并逐帧比较 RGB。输出中位数和 P95。模型加载、像素校验及窗口显示不计时。程序单独构建，耗时不参与 CTest 判定。

### 跨版本比较 Phong 着色

在仓库根目录构建独立的 [shader_benchmark](benchmarks/shader_benchmark.cpp)。不带参数时只计时。做像素回归时，先用基准版本执行 `--write`，再用待测版本执行 `--compare`。两个版本应使用同一份基准程序源码、编译配置和素材。

```powershell
cmake --build build/cmake-vs --config Release --target shader_benchmark
$bench = '.\build\cmake-vs\Release\shader_benchmark.exe'
& $bench
& $bench --write build/phong-reference
# 切换到待测实现并重新构建后执行
cmake --build build/cmake-vs --config Release --target shader_benchmark
& $bench --compare build/phong-reference
```

- 头部和 Diablo 各测三组，分别是 640×427、321×239 开启 SSAA 2 和阴影、960×640。另测一组无切线空间法线贴图的洛天依。每组预热 2 帧，沿固定相机轨迹采样 31 帧。阴影组检查缓存命中。
- CSV 的 `p50_ms` 和 `p95_ms` 取自 CPU 渲染分项之和。建议交替运行两个版本多轮，单独看不带参数的耗时。采样不包含模型加载、窗口显示和文件读写。
- `--write` 只接受新目录，保存 217 帧连续的 BGR 数据，约 195 MiB。`--compare` 逐字节核对，报告比较字节数、变化帧数、变化字节数和最大通道误差。参考数据不完整或任何字节不同都会返回非零。改变退化处理等规则时，需单独核查差异来源。

### 运行

以下示例使用 `build.bat` 生成的程序，请在仓库根目录执行，以便找到相对路径下的素材。

```bat
:: 默认渲染仓库内的洛天依素材
renderer.exe

:: 显式指定洛天依素材，使用 MMD 兼容预设
renderer.exe obj\luotianyi\luotianyi.obj --mmd -o luotianyi.png

:: 最简单的一次渲染
renderer.exe obj\african_head\african_head.obj -o head.png

:: 加上眼球和地板，看阴影
renderer.exe obj\african_head\african_head.obj ^
             obj\african_head\african_head_eye_inner.obj ^
             --floor -o head.png

:: 换个模型，提高抗锯齿倍率
renderer.exe obj\diablo3_pose\diablo3_pose.obj --floor --ssaa 3 -o diablo.png

:: 线框模式
renderer.exe obj\diablo3_pose\diablo3_pose.obj -s wire -o wire.png

:: 对比法线贴图的效果
renderer.exe obj\african_head\african_head.obj --no-normal-map -o off.png
renderer.exe obj\african_head\african_head.obj                 -o on.png
```

完全不传参数时，渲染器会默认加载 `obj\luotianyi\luotianyi.obj` 并应用 `--mmd` 预设。
指定输出路径或其他参数时，请同时传入 OBJ 路径。默认图片保存到当前工作目录。

渲染自己的素材时，需要准备 OBJ、对应的 MTL 和 TGA 贴图，并检查材质名称、贴图路径和 UV。
程序不能直接读取 PMX，也不会导入 Blender 的节点材质、骨骼或动画。
`--mmd` 只是现有渲染流程的一组参数，不包含完整的 MMD 材质或 Toon 着色系统，
因此渲染结果与原模型软件中的效果仍会有差别。

---

## 命令行参数

```
renderer [选项] <模型.obj> [更多模型.obj ...]
renderer
```

### 输出

以下表格列出普通配置的默认值。无参数启动会应用 MMD 预设，覆盖环境光、高光、阴影和背面剔除设置。

| 选项 | 说明 | 默认 |
|---|---|---|
| `-o, --output <文件>` | 输出图片，按后缀选 `.png` 或 `.tga` | `output.png` |
| `-w, --width <像素>` | 图像宽度 | `1920` |
| `-H, --height <像素>` | 图像高度 | `1080` |
| `--ssaa <1..4>` | 超采样抗锯齿倍率，`1` 即关闭 | `2` |
| `--dump-depth <文件>` | 额外输出一张深度缓冲可视化图 | 关 |

### 着色

| 选项 | 说明 | 默认 |
|---|---|---|
| `-s, --shader <模式>` | `wire`/`flat`/`gouraud`/`phong`/`normal`/`uv`/`depth` | `phong` |
| `--no-normal-map` | 关闭法线贴图 | 开启 |
| `--no-spec` | 关闭高光 | 开启 |
| `--shininess <值>` | 覆盖材质的高光指数 `Ns` | 用材质值 |
| `--asset-stats` | 输出解码、复用、跳过、失败、活跃文件贴图数与像素字节数。单独传入时使用默认模型和 MMD 预设 | 关 |
| `--checker` | 给 UV 完整的面强制使用棋盘格，覆盖材质和模型漫反射贴图，保留法线与高光 | 关 |
| `--mmd` | 环境光设为 `0.62`，关闭高光、阴影和背面剔除 | 无参数运行时启用 |

### 相机

| 选项 | 说明 | 默认 |
|---|---|---|
| `--eye x,y,z` | 相机位置 | `1,0.55,3.2` |
| `--center x,y,z` | 观察目标 | `0,0,0` |
| `--up x,y,z` | 上方向 | `0,1,0` |
| `--fov <角度>` | 垂直视场角 | `40` |

### 光照与场景

| 选项 | 说明 | 默认 |
|---|---|---|
| `--light x,y,z` | 平行光方向（**由表面指向光源**） | `1,1,1` |
| `--ambient <0..1>` | 环境光强度 | `0.18` |
| `--no-shadow` | 关闭阴影贴图 | 开启 |
| `--floor` | 添加程序化棋盘格地板 | 关 |
| `--no-cull` | 关闭背面剔除 | 开启 |
| `--no-fit` | 不把场景归一化到单位立方体 | 开启归一化 |

---

## 渲染管线原理

这一节按数据流介绍主要实现，方便结合源码理解。项目按资源加载、光栅化、着色器和场景管理
拆分模块，让不同着色方式复用相同的三角形填充流程。线框模式则单独绘制边线。

### 0. 坐标空间速查

| 空间 | 含义 |
|---|---|
| 模型空间 | OBJ 文件里的原始坐标 |
| 世界空间 | 多个模型摆到一起后的公共坐标系（本项目在加载后一次性烘焙好） |
| 观察空间 | 以相机为原点，相机沿 **-z** 方向看 |
| 裁剪空间 | 乘上投影矩阵之后、做透视除法之前的齐次坐标 `(x,y,z,w)` |
| NDC | 裁剪空间除以 `w` 的结果，可见范围是 `[-1,1]³` |
| 屏幕空间 | `x,y` 是像素坐标，`z` 是 `[0,1]` 的深度值 |

### 1. 场景归一化 —— `scene.cpp: fit_to_unit_cube()`

不同来源的模型尺度可以差几个数量级。加载后先把**整个场景**（而不是每个模型各自）
平移到原点、按最长边等比缩放进 `[-1,1]³`。

必须整体做的原因很实际：`african_head` 和它的眼球是两个独立 OBJ，
如果各自归一化，眼球会被放大到和脑袋一样大。

### 2. 观察变换 —— `pass_matrices.cpp: lookat()`

为相机建立一组标准正交基 `(x, y, z)`，其中 `z` 指向相机背后（约定相机沿 -z 看）。
将相机基向量按列排列得到相机方向到世界方向的旋转矩阵 `R`。因为 `R` 是正交矩阵，
其逆等于转置，所以把基向量按行排列就得到世界方向到相机方向的变换 `R⁻¹`，
再与将 `eye` 移到原点的平移变换组合；对顶点而言，先平移，再变换到相机基底。

### 3. 投影变换 —— `pass_matrices.cpp: perspective()`

```
| f/aspect   0            0                    0          |
|    0       f            0                    0          |
|    0       0   (zfar+znear)/(znear-zfar)   2·zfar·znear/(znear-zfar) |
|    0       0           -1                    0          |
```

关键在最后一行 `(0,0,-1,0)`：它把观察空间的 `-z`（也就是到相机的距离）搬进了 `w` 分量。
后面光栅化阶段做的"除以 `w`"，实际就是"除以深度"——**近大远小正是从这里来的**。
第三行则把 `z` 重新映射到 NDC 的 `[-1,1]`，好让深度缓冲有固定取值范围。

平行光的阴影贴图必须换用正交投影：平行光的光线本来就互相平行，没有汇聚中心，
用透视投影会让阴影像点光源打出来的一样发散。

### 4. 顶点着色器 —— `shaders.cpp`

对三角形的各个顶点调用顶点着色器，输出裁剪空间坐标，并保存需要插值的属性
（UV、法线、世界坐标等）。这个接口借鉴了图形管线中顶点与片元处理分离的思路。

法线有个坑：**法线不能直接乘变换矩阵 `M`，要乘 `M` 的逆转置矩阵**。
反例很直观——把球体沿 x 方向压扁，表面变陡，法线应当朝 x 方向"张开"；
但直接乘 `M` 会把法线也一起压扁，方向恰好错反。只有 `M` 是正交变换（纯旋转）时两者才相等。
（见 `model.cpp: transform()`，复用了 `geometry.h` 里的 `invert_transpose()`。）

### 5. 六面齐次裁剪 —— `clip_to_frustum()`

透视除法前，[clip_space.h](Project1/clip_space.h) 用 `w ± z`、`w ± x`、`w ± y` 六个值判断可见性。
每一项都应非负。以远面为例，`w - z < 0` 表示顶点太远，即使它投影在画面中心也应裁掉。

[实体管线](Project1/our_gl.cpp) 依次用六个面裁凸多边形。面上的点只保留一次，边两端严格异号时才求交。
每次最多多出一个顶点，因此两个固定长度的数组各容纳 9 个顶点即可。最后用三角扇拆成至多 7 个三角形。

裁剪会产生新顶点，因此还需要保留属性插值所需的信息。本项目为新顶点保存其在原三角形中的
重心坐标，光栅化时再将权重换算回原三角形。这样，着色器可以继续使用原来的顶点属性，
裁剪模块也不必逐一处理不同着色器的属性类型。

### 6. 透视除法与视口变换

裁剪空间坐标除以 `w` 得到 NDC，再乘视口矩阵映射到像素坐标，
同时把 `z` 从 `[-1,1]` 压到 `[0,1]`。

### 7. 光栅化 —— `our_gl.cpp: rasterize_sub_triangle()`

包围盒与画布相交后，遍历候选像素中心 `(x+0.5, y+0.5)`。三条有向边的面积都为正时，点在内部。
点恰好落在边上时用**左上规则**决定归属。屏幕 Y 向上，按逆时针看，向下的边和向左的水平边包含边界。
相邻三角形对共享边采用同一端点顺序求值，再按方向取符号，确保只有一侧接收边上的样本。

**背面剔除**：屏幕空间有向面积为负即视为背面。对封闭模型来说背面本来就会被正面挡住，
提前剔除可以减少后续计算，实际收益取决于模型和观察方向。

**深度测试**只让 z 严格更小的片元进入着色。`fragment` 接受后才写深度和可用的颜色附件。完全重合的等深面仍保留先写者。

### 8. 透视校正插值

顶点属性（uv、法线……）在**三维空间**里线性变化，但投影是非线性的，
所以它们在屏幕上不再线性。正确的插值权重是

```
bc_clip[i] = (bc_screen[i] / w[i]) / Σⱼ (bc_screen[j] / w[j])
```

少了这一步，斜置平面上的贴图会明显扭曲——就是经典的"仿射贴图"瑕疵。

反过来，**深度插值恰恰要用未经校正的 `bc_screen`**：
屏幕空间中真正随 `x,y` 线性变化的量是 `z/w`，而 `screen[i].z` 已经是除过 `w` 的结果。

### 9. 片元着色器 —— `shaders.cpp: PhongShader::fragment()`

逐像素依次完成：

1. **法线插值** —— 插值会让向量长度缩短（两个单位向量的中点长度 < 1），必须重新归一化，
   否则光强会莫名偏暗。
2. **切线空间法线贴图** —— 见下一节。
3. **漫反射** —— 兰伯特余弦定律 `max(0, n·l)`。
4. **高光** —— Blinn-Phong：用半程向量 `h = normalize(l + v)` 与法线的夹角衡量高光，
   而不是原始 Phong 的"反射向量与视线夹角"。少算一次反射，掠射角下也更稳定。
5. **阴影查询** —— 见后。
6. **合成** —— 环境光不受阴影影响（它代表来自四面八方的间接光），漫反射和高光才乘可见度。

### 10. 切线空间与 Darboux 标架

切线空间法线贴图记录相对于表面局部坐标系的方向。已知片元的单位插值法线 `n`，还需要切线 `t` 和副切线 `b`。

`t` 的定义是"沿着 `u` 增长最快的方向"。设三角形两条边为 `e₁`、`e₂`，
对应的 uv 差为 `du₁`、`du₂`，则

```
e₁ · t = du₁
e₂ · t = du₂
n  · t = 0
```

把方程的解按叉积展开，可得 `t = ((du₁ e₂ − du₂ e₁) × n) / ((e₁ × e₂) · n)`，把 `du` 换成 `dv` 即得 `b`。两列各自单位化后，分母只需要保留符号。

[TangentFrame](Project1/shaders.cpp) 在每个原始三角形首次需要切线空间贴图时，保存两组边的线性组合和几何单位法线。后续片元继续用各自的 `n` 求两条方向，省去逐片元构造和求逆 3×3 矩阵。这里沿用 UV 梯度定义。剪切 UV 下两列可以不正交，镜像 UV 也应保留各自的方向。

`Model::normal_map` 按面同时选择贴图和坐标空间。材质的向量法线贴图优先，其次使用模型的 `_nm_tangent.tga` 或 `_nm.tga`。后者沿用当前物体空间直读路径。没有完整 UV 或关闭法线贴图时直接使用插值法线。切线空间遇到退化几何、退化 UV 或近乎平行于三角形平面的插值法线时也保留原法线。

### 11. 阴影贴图 —— `renderer.cpp` + `shaders.cpp: shadow_factor()`

**第一趟**：把相机搬到光源位置，用正交投影渲染一张深度图，
记下完整的变换链 `M_shadow = pass.viewport · pass.projection · pass.view`。

**第二趟**：着色时把像素的世界坐标用 `M_shadow` 变换到光源视角的屏幕空间，
如果它的深度明显大于深度图里记录的值，说明它和光源之间还夹着别的东西——处在阴影里。

两个必须处理的细节：

- **shadow acne（自遮蔽条纹）**：阴影图分辨率有限，一个阴影纹素覆盖了表面上一小片区域，
  该区域内所有像素都拿同一个深度值去比较。表面越倾斜，这片区域在深度上跨度越大，
  于是同一个面上会有一部分"自己挡住自己"，渲染出成片的斑马纹。
  解法是把比较阈值往光源方向挪一点，且**倾斜得越厉害挪得越多**（斜率相关 bias）。
- **PCF 软化**：只查一个纹素会得到非黑即白的硬边。改查 3×3 邻域再取平均，
  阴影边缘就得到 0～1 之间的过渡值，硬边被柔化成几像素宽的软边。

本项目在阴影趟关闭背面剔除，让背面也参与深度图生成，以适应包含薄片的演示模型。

### 12. 抗锯齿 —— `our_gl.cpp: downsample()`

一个像素本来就该是它覆盖范围内颜色的平均值，而单点采样只取了中心那一个样本，
于是几何边缘出现台阶。SSAA 的做法很直接：**先按 `factor²` 倍的采样密度渲染，
再把每个 `factor×factor` 的块求平均**。

它可以改善几何边缘和部分着色细节的锯齿，但中间图像的像素数会增加到 `factor²` 倍，
相应增加内存和计算开销；实际耗时还取决于场景。

---

## 代码结构

```
Project1/
├── geometry.h      向量 / 矩阵模板库：点积、叉乘、行列式、求逆、逆转置、齐次坐标升降维
├── tgaimage.h/cpp  TGA 图像的读写（含 RLE 编解码）
├── image_io.h/cpp  按后缀分发的图像保存；内含零依赖 PNG 编码器
├── texture.h/cpp   贴图采样：双线性插值、repeat 环绕、法线贴图解码、程序化棋盘格
├── asset_loader.*  校验 OBJ、绑定 MTL，按需解码并复用只读贴图
├── model.h/cpp     网格与材质查询、法线生成、包围盒与变换
├── scene.h/cpp     管理模型集合和几何版本，整体归一化，按需添加地板
├── render_options.h   SceneBuildOptions、FrameRequest、ShaderMode 和兼容参数
├── renderer.h/cpp  编排阴影、实体或线框绘制、深度输出与降采样
├── render_context.h   单会话的工作区、阴影缓存和分项计时
├── render_target.h    颜色与深度附件，成员函数实现在 our_gl.cpp
├── pass_matrices.* 观察、投影与视口矩阵的构造和逐趟传递
├── clip_space.h    主相机、阴影和线框共用的六面判定与边求交
├── our_gl.h/cpp    IShader、多边形裁剪、光栅化、深度测试与图像处理
├── shaders.h/cpp   具体着色器 Depth / Flat / Gouraud / Phong / Debug
├── wireframe.cpp   线段齐次裁剪、屏幕投影与整数 Bresenham 画线
└── main.cpp        命令行解析、离线导出和早期画线示例

viewer/
├── viewer_main.cpp    解析模型路径、加载和准备场景
├── OrbitCamera.*      环绕、平移、缩放和复位
├── CameraInput.h      按键状态、按时间移动和自动环绕
├── PreviewRequest.h   帧请求组装、交互分辨率与重复帧判断
├── RenderDebug.h      视图状态、光照开关与帧率统计
├── PreviewWindow.*    Win32 输入、消息循环与按需渲染
├── PreviewOverlay.*   操作栏、帮助、分项计时与按钮命中
└── PreviewFrame.h     管理缓存帧、行对齐和 GDI 显示
```

### 在代码中渲染一帧

离线导出和窗口预览都把准备好的 `Scene` 与一份 `FrameRequest` 交给 [Renderer](Project1/renderer.h)。场景组装期间调用一次 `prepare`，相机移动只改变下一帧的请求。

```cpp
#include "scene.h"
#include "renderer.h"

int main() {
    Scene scene;
    if (!scene.add_model("obj/african_head/african_head.obj")) return 1;
    SceneBuildOptions build;
    build.floor = true;
    scene.prepare(build);

    FrameRequest frame;
    frame.width = 640;
    frame.height = 427;
    frame.ssaa = 1;
    TGAImage depth;
    const auto snapshot = Renderer::render(scene, frame, &depth);

    RenderContext context;
    frame.eye.x += 0.2;
    const auto& preview = Renderer::render(scene, frame, context);
    return snapshot.width() == preview.width() && depth.height() == frame.height ? 0 : 1;
}
```

- `snapshot` 和 `depth` 由调用方持有。`preview` 借用工作区，下一次使用同一工作区渲染前要保留的图像需先复制。线框传入 `depth_out` 时得到空图。
- 相机和光源分别创建 [PassMatrices](Project1/pass_matrices.h)。顶点和线框调用 `pass.clip(world)`，实体裁剪后由 `rasterize` 读取同一份视口。主相机无需恢复任何全局状态。
- 多个会话可以并发读取已准备好的场景。各自使用独立的工作区、请求和深度输出，绘制期间保持几何与材质不变。窗口仍同步按需绘制，单帧内部仍按顺序提交三角形。
- 同一场景的 [AssetLoader](Project1/asset_loader.h) 复用活跃的只读贴图。`mtllib` 相对 OBJ 查找，`map_*` 相对实际打开的 MTL 查找。洛天依模型的 27 份材质共用 3 张贴图。一次导入内合并重复失败请求，下次导入可重试。场景内的弱引用不会延长像素寿命。模型仍持有贴图时替换磁盘文件，请重新加载到一个新场景中。
- 原有 `RenderOptions` 和两种 `Scene::render` 调用仍可使用。旧式矩阵全局量已移除，自定义着色器需要实现 `vertex(const PassMatrices&, int, int)`。

`main.cpp` 保留了 `line1`、`line2`、`line3` 三个教学版本，依次演示固定步长采样、以 x 为参数和交换主轴。
离线程序与预览器都经 `Renderer::render` 调用 `wireframe.cpp` 中的整数 Bresenham 实现。
线框和实体使用相同的六个齐次裁剪面。线框只缩短原始边，裁剪产生的切口和三角扇对角线不会被画出来。

---

## 素材来源与署名

`obj/` 下的 `african_head` 和 `diablo3_pose` 来自 [ssloy/tinyrenderer](https://github.com/ssloy/tinyrenderer) 的素材集：

- **african_head** — © 2007 Vidar Rapp（<http://vidarrapp.se/>），作者已授权用于渲染器示例
- **diablo3_pose** — © Samuel (arshlevon) Sharit，作者已授权使用

两份素材各自的 `readme.txt` 保留了原始授权邮件，请遵循其中的条款。

几何模板库与 TGA 读写在 tinyrenderer 的公开教学代码基础上改写，项目在学习过程中扩展了
材质加载、场景组织、渲染选项和图片输出等功能。

`obj/luotianyi/` 是从 MMD 模型转换得到的 OBJ、MTL 和 TGA 演示素材，模型与贴图并非本人制作。
其作者、来源链接和具体授权信息仍需补充；本项目的代码说明不代表对该素材的授权。

---

## 已知简化与可扩展方向

目前项目以基础功能的学习与演示为主，仍有一些简化和未完成的部分。
下表列出它们对结果的影响，以及可能的改进方式；这些方向不代表已经实现。

| 简化 | 影响 | 如果要补 |
|---|---|---|
| 颜色过滤仍在 sRGB 数值上进行 | 双线性采样与 SSAA 的边缘混色不是严格线性的 | 后续可将纹理过滤和降采样也移入线性空间 |
| 纹理无 mipmap | 远处高频贴图容易出现锯齿和摩尔纹 | 预生成 mip 链并选择合适层级 |
| 单帧仍由一个线程绘制 | 大模型和高倍 SSAA 较慢 | 按互斥区域分块，验证深度写入和每线程着色器的隔离 |
| 只支持单个平行光 | 无法做多光源、点光源、聚光灯 | 光源列表 + 每个光源一张阴影图（点光源用立方体贴图） |
| 不支持透明 / alpha 混合 | `african_head_eye_outer`（角膜）会渲染成不透明白球 | 按深度排序 + 混合，或改用 alpha test |
| 凹多边形按扇形三角化 | 可能产生错误的三角形覆盖 | 导出前先三角化，或改用耳切法 |
| PNG 采用未压缩的 deflate 块 | 输出文件较大 | 需要更小的文件时可在导出后无损压缩 |
| TGA 的 RLE 数据包可能跨行 | 部分解码器会报错 | 跨工具查看建议导出 PNG，后续可按扫描行分包 |
| 无 SSAO / 全局光照 | 凹陷处缺少接触阴影，画面偏"平" | 屏幕空间环境光遮蔽，或路径追踪 |

窗口输入和 CPU 渲染仍在同一线程，复杂模型会增加交互延迟。窗口的 `RenderContext` 持有主颜色和深度缓冲、阴影深度与光源矩阵。缓冲容量按需增长，缩小窗口后可继续占用峰值容量。离线入口仍返回独立图像。当前没有骨骼动画和完整的 MMD 材质支持，MTL 也只读取部分常用字段。

接下来计划完善非法参数与损坏资源的报错，接入持续集成，并评估异步预览和透明贴图裁切。
现阶段更重要的目标，是能解释清楚已有实现，定位渲染问题，并验证修改是否有效。
