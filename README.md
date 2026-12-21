# TinyRenderer

一个用 C++20 编写的 CPU 软件光栅化渲染器。从 OBJ / MTL 模型加载、相机变换到三角形覆盖、透视校正、Blinn-Phong 着色和阴影贴图，整个渲染流程由 CPU 完成，无需 OpenGL、DirectX 或 Vulkan。

**体验最新版本**　打开 [`fix/rasterization-correctness`](https://github.com/March-teacher/TinyRenderer/tree/fix/rasterization-correctness)，可以使用 Windows 交互预览器、七种渲染视图、纹理共享和六面裁剪。该分支通过 17 项 CTest。[构建与运行](#架构与渲染迭代) · [窗口操作](https://github.com/March-teacher/TinyRenderer/blob/fix/rasterization-correctness/docs/demo.md#窗口演示) · [预览器截图](https://github.com/March-teacher/TinyRenderer/blob/fix/rasterization-correctness/docs/viewer.png)

**当前分支 `master`**　保留离线命令行版本，用于从模型导出 PNG 或 TGA。[快速开始](#快速开始) · [全部迭代](#仓库迭代记录) · [素材来源与署名](#素材来源与署名)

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
- [命令行参数](#命令行参数)
- [渲染管线原理](#渲染管线原理)
- [代码结构](#代码结构)
- [素材来源与署名](#素材来源与署名)
- [已知简化与可扩展方向](#已知简化与可扩展方向)

---

## 项目展示与实现范围

以下功能、参数和代码说明对应 `master` 的离线版本。需要预览器或最新渲染管线时，参见[架构与渲染迭代](#架构与渲染迭代)。

如果是第一次查看这个项目，可以先看效果图，再按照[演示步骤](docs/demo.md)构建和运行。
想了解代码组织，可以阅读[类图与职责说明](docs/TinyRenderer详细类图与职责说明.md)；
公式和常见问题整理在[技术复盘笔记](docs/TinyRenderer项目技术点与面试准备.md)中。

本项目沿用 [ssloy/tinyrenderer](https://github.com/ssloy/tinyrenderer) 的教学思路，几何模板与 TGA 读写沿用了原项目的部分实现。
仓库中整理和扩展的工作主要包括：

| 工作内容 | 代码入口 | 展示时可以验证的结果 |
|---|---|---|
| OBJ / MTL 加载与多模型场景组织 | `model.cpp`、`scene.cpp` | 头部和眼球保持相对位置，不同面使用对应材质 |
| 光栅化与着色器接口组织 | `our_gl.cpp`、`shaders.cpp` | 切换着色模式，观察深度、UV 和法线 |
| 阴影与抗锯齿接入 | `scene.cpp`、`shaders.cpp` | 对比阴影开关与不同 SSAA 倍率 |
| 角色素材适配与问题修复 | `texture.cpp`、`shaders.cpp`、`main.cpp` | 修正纹理 V 方向、光照颜色空间，并提供 MMD 参数预设 |
| 构建和使用说明整理 | `CMakeLists.txt`、`build.bat`、`docs/` | 从源码构建并复现示例图片 |

这些内容是当前代码的实现范围，不代表实现了完整游戏引擎或 MMD 渲染系统。
我更希望通过演示说明数据如何流动，以及遇到贴图错位、画面偏暗等问题时如何定位原因。

### 当前角色演示

![当前版本的洛天依渲染结果](docs/demo-luotianyi.png)

上图由当前程序以 `800×800`、`--ssaa 2` 和 `--mmd` 参数生成。
模型与贴图为第三方素材，来源状态见下方素材说明；角色模型制作不计入项目代码工作。

## 仓库迭代记录

离线版与各演示版本均保留在原分支。日期按提交时区 UTC+8 记录。下面先列出工程改动，再列出预览器和离线渲染的历史版本。

### 架构与渲染迭代

2026-12-21 同步。以下分支从键鼠交互版开始，按实际开发顺序递进。每行包含上一行的功能。测试数为 Windows x64 Release 下该版本的 CTest 通过数。

| 顺序 | 版本 | 分支 | 本次新增 | 测试 | 提交 |
|---:|---|---|---|---:|---|
| 1 | 工程基础 | [`feature/engineering-foundation`](https://github.com/March-teacher/TinyRenderer/tree/feature/engineering-foundation) | Windows 命令行支持中文路径，统一 OBJ、MTL、TGA 和 PNG 文件访问。离线默认输出和帮助同步为 1920×1080。 | 7/7 | [0845870](https://github.com/March-teacher/TinyRenderer/commit/0845870743f8656a4e11f33147b41ab544895c44) |
| 2 | 着色优化 | [`perf/shader-optimization`](https://github.com/March-teacher/TinyRenderer/tree/perf/shader-optimization) | 按三角形复用切线空间计算，保留镜像 UV 的方向，退化时回退到插值法线。增加材质测试和固定轨迹基准。 | 9/9 | [2fdfd94](https://github.com/March-teacher/TinyRenderer/commit/2fdfd94b06105780d7a95976a1a8a61d23ce03f4) |
| 3 | 渲染管线重构 | [`refactor/render-pipeline`](https://github.com/March-teacher/TinyRenderer/tree/refactor/render-pipeline) | 按绘制阶段传递矩阵，拆分场景、帧请求、渲染器与工作区。两个并发会话共 256 帧颜色和深度匹配串行参考。 | 13/13 | [a3c9e94](https://github.com/March-teacher/TinyRenderer/commit/a3c9e94c62b67633f5f70cacc668dfb2cfb45147)、[646fc0c](https://github.com/March-teacher/TinyRenderer/commit/646fc0cae08fbed4b26e94c4ae97127402cfe32f) |
| 4 | 资源管理 | [`feature/asset-management`](https://github.com/March-teacher/TinyRenderer/tree/feature/asset-management) | 独立解析 OBJ 和 MTL，按规范路径共享只读贴图。洛天依的 27 份材质复用 3 张纹理，解码次数从 27 降到 3。 | 14/14 | [215a4c6](https://github.com/March-teacher/TinyRenderer/commit/215a4c6cbef5be0c24f59b7e1bc077d4a3be4d22) |
| 5 | 光栅化正确性 | [`fix/rasterization-correctness`](https://github.com/March-teacher/TinyRenderer/tree/fix/rasterization-correctness) | 实体、阴影与线框统一六面裁剪。共享边按左上规则归属，修复棋盘格被材质贴图覆盖的问题。 | 17/17 | [153d055](https://github.com/March-teacher/TinyRenderer/commit/153d055b139601fc1d6e4a0a822aeb347fa96ecb) |

`feature/async-rendering` 仅预留分支。当前窗口按需同步渲染，单帧内部仍按顺序绘制。多会话测试验证了独立工作区可以并发使用。

[本次完整差异](https://github.com/March-teacher/TinyRenderer/compare/feature/viewer-controls...fix/rasterization-correctness) · [共享边修复前后对照](https://github.com/March-teacher/TinyRenderer/tree/fix/rasterization-correctness#验证共享边和裁剪) · [渲染回归用例](https://github.com/March-teacher/TinyRenderer/blob/fix/rasterization-correctness/tests/rasterization_test.cpp) · [类图与职责](https://github.com/March-teacher/TinyRenderer/blob/fix/rasterization-correctness/docs/TinyRenderer详细类图与职责说明.md)

使用 Windows 开发者 PowerShell 从新目录体验最新版本，需要支持 C++20 的 MSVC 和 CMake。已有仓库可切换到 `fix/rasterization-correctness`，从配置步骤开始。

```powershell
git clone --branch fix/rasterization-correctness https://github.com/March-teacher/TinyRenderer.git TinyRenderer-preview
Set-Location TinyRenderer-preview
cmake -S . -B build/preview -A x64 -DBUILD_TESTING=ON
cmake --build build/preview --config Release --parallel
ctest --test-dir build/preview -C Release --output-on-failure
.\build\preview\Release\viewer.exe
```

按 `Space` 自动环绕，`1` 至 `7` 切换渲染视图，`L` 控制阴影，`F1` 显示全部键位。该分支的离线默认输出是 1920×1080，`master` 仍为 800×800。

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
- 模型缺少法线时自动生成**面积加权平滑法线**
- **多模型场景**：整体统一归一化，保持模型之间的相对位置

**变换与光栅化**

- 坐标变换流程：模型 → 世界 → 观察 → 裁剪 → NDC → 屏幕
- 透视 / 正交两套投影矩阵
- 近平面裁剪（Sutherland–Hodgman），处理三角形跨越近平面时的投影问题
- 重心坐标光栅化 + **z-buffer 深度测试**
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
cmake -S . -B build\cmake-vs -A x64
cmake --build build\cmake-vs --config Release
```

CMake 会生成 `tinyrenderer_lib` 和 `renderer` 两个 target：核心渲染代码放在库中，命令行入口单独链接该库。后续分支在这个库上增加了 CTest，见[架构与渲染迭代](#架构与渲染迭代)。
CMake 生成的 Visual Studio 工程同样带有默认调试参数：`obj\luotianyi\luotianyi.obj --mmd`。

上述命令适用于 Visual Studio 生成器。构建后可从仓库根目录运行
`build\cmake-vs\Release\renderer.exe`。

如果 `cmake` 不在 `PATH` 中，可以使用 Visual Studio 自带的 CMake，或将其所在目录加入 `PATH`。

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
| `-w, --width <像素>` | 图像宽度 | `800` |
| `-H, --height <像素>` | 图像高度 | `800` |
| `--ssaa <1..4>` | 超采样抗锯齿倍率，`1` 即关闭 | `2` |
| `--dump-depth <文件>` | 额外输出一张深度缓冲可视化图 | 关 |

### 着色

| 选项 | 说明 | 默认 |
|---|---|---|
| `-s, --shader <模式>` | `wire`/`flat`/`gouraud`/`phong`/`normal`/`uv`/`depth` | `phong` |
| `--no-normal-map` | 关闭法线贴图 | 开启 |
| `--no-spec` | 关闭高光 | 开启 |
| `--shininess <值>` | 覆盖材质的高光指数 `Ns` | 用材质值 |
| `--checker` | 强制使用程序化棋盘格作为漫反射贴图 | 关 |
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

### 2. 观察变换 —— `our_gl.cpp: lookat()`

为相机建立一组标准正交基 `(x, y, z)`，其中 `z` 指向相机背后（约定相机沿 -z 看）。
将相机基向量按列排列得到相机方向到世界方向的旋转矩阵 `R`。因为 `R` 是正交矩阵，
其逆等于转置，所以把基向量按行排列就得到世界方向到相机方向的变换 `R⁻¹`，
再与将 `eye` 移到原点的平移变换组合；对顶点而言，先平移，再变换到相机基底。

### 3. 投影变换 —— `our_gl.cpp: perspective()`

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

### 5. 近平面裁剪 —— `our_gl.cpp: clip_against_near_plane()`

当前只显式裁剪近平面，屏幕包围盒限制了画布外的像素遍历范围。
这不等同于完整的六平面视锥裁剪。优先处理近平面，是因为顶点越过相机后，
`w` 可能为零或负数，直接进行透视除法会产生异常投影。

近平面在 NDC 里是 `z/w = -1`，即 `z + w = 0`，于是判据就是 `d(v) = v.z + v.w ≥ 0`。

裁剪会产生新顶点，因此还需要保留属性插值所需的信息。本项目为新顶点保存其在原三角形中的
重心坐标，光栅化时再将权重换算回原三角形。这样，着色器可以继续使用原来的顶点属性，
裁剪模块也不必逐一处理不同着色器的属性类型。

### 6. 透视除法与视口变换

裁剪空间坐标除以 `w` 得到 NDC，再乘视口矩阵映射到像素坐标，
同时把 `z` 从 `[-1,1]` 压到 `[0,1]`。

### 7. 光栅化 —— `our_gl.cpp: rasterize_sub_triangle()`

遍历三角形的屏幕包围盒（与画布求交，顺带完成上下左右的裁剪），
对每个像素中心算重心坐标；任一分量为负说明落在三角形外。

**背面剔除**：屏幕空间有向面积为负即视为背面。对封闭模型来说背面本来就会被正面挡住，
提前剔除可以减少后续计算，实际收益取决于模型和观察方向。

**深度测试**：z 值更小者胜出，写入 z-buffer 和颜色缓冲。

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

法线贴图存的是"相对于表面局部坐标系的扰动"，要用它就得先在世界空间里
把这个局部坐标系构造出来：法线 `n` 已知，还缺切线 `t` 和副切线 `b`。

`t` 的定义是"沿着 `u` 增长最快的方向"。设三角形两条边为 `e₁`、`e₂`，
对应的 uv 差为 `du₁`、`du₂`，则

```
e₁ · t = du₁
e₂ · t = du₂
n  · t = 0
```

写成矩阵形式 `A·t = (du₁, du₂, 0)`，其中 `A` 的三行分别是 `e₁`、`e₂`、`n`，求逆即得 `t`；
把右端换成 `dv` 就得到 `b`。

标架由当前三角形的数据推导，不需要额外存储逐顶点切线。
这便于理解法线贴图的坐标转换，但退化 UV 和切线约定差异仍可能影响效果。

### 11. 阴影贴图 —— `scene.cpp` + `shaders.cpp: shadow_factor()`

**第一趟**：把相机搬到光源位置，用正交投影渲染一张深度图，
记下完整的变换链 `M_shadow = Viewport · Projection · ModelView`。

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
├── model.h/cpp     OBJ/MTL 解析、三角化、法线生成、贴图发现、包围盒与变换
├── our_gl.h/cpp    ★ 管线核心：变换矩阵、IShader 抽象、近平面裁剪、光栅化 + z-buffer
├── shaders.h/cpp   ★ 各种着色器：Depth / Flat / Gouraud / Phong / Debug
├── scene.h/cpp     场景组装与渲染流程编排（阴影趟 → 主趟 → 降采样）
└── main.cpp        命令行解析、线框渲染，以及最早期的画线函数演进过程
```

主要职责可以概括为：

```
main        解析参数，组织程序入口和图片保存
scene       管理模型，安排阴影与主渲染流程
our_gl      执行裁剪和光栅化，调用着色器接口
shaders     读取模型属性和材质，计算片元颜色
model       管理网格、材质与纹理资源
```

`main.cpp` 里保留了 `line1` / `line2` / `line3` / `line` 四个版本的画线函数——
从"直接用参数方程采样"（采样密度和像素数对不上、有断点），
到"以 x 为参数"（斜率大时仍有断点），
到"交换 x/y 保证采样轴变化率更大"，
再到最终的"全整数 Bresenham"（消掉浮点参数 `t`）。
它们是这个项目的起点，也是最能说明"光栅化到底在做什么"的一段代码，因此原样留在这里；
线框模式用的就是最终版的 `line()`。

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
| 单线程 | 大模型 + 高倍 SSAA 会比较慢 | 按屏幕横条分块并行，每线程一份着色器实例 |
| 只支持单个平行光 | 无法做多光源、点光源、聚光灯 | 光源列表 + 每个光源一张阴影图（点光源用立方体贴图） |
| 不支持透明 / alpha 混合 | `african_head_eye_outer`（角膜）会渲染成不透明白球 | 按深度排序 + 混合，或改用 alpha test |
| 凹多边形按扇形三角化 | 可能产生错误的三角形覆盖 | 导出前先三角化，或改用耳切法 |
| PNG 采用未压缩的 deflate 块 | 输出文件较大 | 需要更小的文件时可在导出后无损压缩 |
| TGA 的 RLE 数据包可能跨行 | 部分解码器会报错 | 跨工具查看建议导出 PNG，后续可按扫描行分包 |
| 无 SSAO / 全局光照 | 凹陷处缺少接触阴影，画面偏"平" | 屏幕空间环境光遮蔽，或路径追踪 |

`master` 保留离线入口，实时预览见[架构与渲染迭代](#架构与渲染迭代)。目前没有骨骼动画和完整的 MMD 材质支持，MTL 也只读取部分常用字段。

后续计划继续完善参数检查和素材加载报错，接入持续集成，并探索异步预览和 mipmap。
现阶段更重要的目标，是能解释清楚已有实现，定位渲染问题，并验证修改是否有效。
