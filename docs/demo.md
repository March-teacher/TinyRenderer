# TinyRenderer 演示与复现

这份说明用于从源码运行当前项目，也可以作为面试时的演示顺序。下面的离线示例输出静态图片。Windows 下还可通过 CMake 构建独立的 [窗口预览器](../README.md#窗口预览)。

## 构建当前版本

在 Windows 上安装 Visual Studio 的 C++ 桌面开发工具，进入仓库根目录，在 PowerShell 执行：

```powershell
.\build.bat
```

成功后生成 `renderer.exe`。CMake 和 Visual Studio 解决方案的使用方法见 [README](../README.md#快速开始)。当前代码仍有旧画线示例的数值转换警告，构建可以完成。

## 窗口演示

按 [CMake 构建说明](../README.md#窗口预览) 生成预览器，在仓库根目录运行。

```powershell
.\build\cmake-vs\Release\viewer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj
```

1. 左键拖到侧面，观察眼球和头部保持对齐。模型只在加载后统一归一化一次。
2. 右键把眼睛移到画面中央，向前滚动放大，再左键环绕。观察目标已随平移改变。
3. 按 `R` 恢复初始构图。依次按 `1`、`2`、`3`、`4`，在相同角度比较网格、面法线、逐顶点光照与逐像素光照。
4. 在 Phong 中按 `N`、`S` 分别对照法线贴图和阴影。按 `D`、`U`、`V` 查看深度、UV、插值法线，再按一次 `V` 返回 Phong。观察先前的开关是否保留。
5. 拖动相机，观察标题中的内部尺寸、渲染毫秒数、FPS 和输入三角形总数。停止操作后 FPS 回到 `--`。按 F1 查看帮助，Esc 退出。

## 演示阴影缓存与分项计时

1. 重新启动预览，保持默认窗口大小。按 `P` 展开计时，按 `S` 开启阴影。观察标题中的“阴影重建 1024”和本帧各项毫秒数。
2. 拖动相机再松开，内部长边在 640 和 960 间变化。阴影图仍为 1024，标题显示“阴影命中”。此时主趟仍执行逐像素着色和阴影查询。
3. 把客户区长边放大到 1024 以上。停止调整尺寸后应重建匹配新边长的阴影图。只保留最近一张图，切换尺寸时可能再次重建。
4. 按 `D` 查看主相机深度，阴影显示关闭。再按 `D` 返回 Phong，几何、光向与阴影图边长相同即可复用。按 `P` 收起计时，按 `R` 复位。

## 对照预览截图与命令行结果

从仓库根目录运行上面的双模型示例。保持初始画幅和机位，按 `D` 再按 `F12`。确认标题显示 960×640，文件路径以标题提示为准。以下命令使用同一组模型和尺寸。

```powershell
.\build\cmake-vs\Release\renderer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj -w 960 -H 640 --ssaa 1 --no-shadow -s depth -o build\depth-reference.png
$capture = Get-ChildItem -File .\captures\frame-*.png | Sort-Object LastWriteTime -Descending | Select-Object -First 1
(Get-FileHash -LiteralPath $capture.FullName).Hash -eq (Get-FileHash -LiteralPath .\build\depth-reference.png).Hash
```

相同构建下预期为 `True`。若尺寸不同，将命令中的宽高替换为标题值。截图只保存渲染器颜色图，拖动期间会得到较低分辨率的结果。

## 离线三步演示

首先运行默认素材：

```powershell
.\renderer.exe
```

预期生成 `output.png`，尺寸为 800×800，使用洛天依素材和 MMD 参数预设。这个预设不加载 PMX，也不包含骨骼或动画。

然后用头部和眼球展示多模型与阴影：

```powershell
.\renderer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj --floor -o output-shadow.png
.\renderer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj --floor --no-shadow -o output-no-shadow.png
```

两张图片仅切换阴影设置。观察地板上的投影，并结合 `Scene::render()` 解释光源深度图和相机主渲染两次处理。

最后用调试视图说明排查方法：

```powershell
.\renderer.exe obj\african_head\african_head.obj -s uv -o output-uv.png
.\renderer.exe obj\african_head\african_head.obj -s normal -o output-normal.png
.\renderer.exe obj\african_head\african_head.obj --dump-depth output-depth.png -o output-head.png
```

UV 视图用于检查纹理坐标，法线视图用于观察方向，深度图用于检查遮挡。它们是排查问题的辅助工具，不等同于自动化正确性测试。

## 阅读代码时关注什么

| 问题 | 入口 |
|---|---|
| 一次渲染如何组织？ | `scene.cpp` 的 `Scene::render()` |
| 如何判断三角形覆盖像素，如何处理遮挡？ | `our_gl.cpp` 的光栅化与深度测试 |
| 为什么 UV 需要透视校正？ | `rasterize_sub_triangle()` 中的插值权重计算 |
| 切换着色方式为什么不需要重写光栅化？ | `IShader` 接口及 `shaders.cpp` |
| 角色贴图错位和画面偏暗如何修复？ | `Texture::sample()` 和着色器中的 sRGB 转换 |

## 历史图片与当前结果

README 中的 `demo-luotianyi.png` 是本次整理时由当前源码生成的结果。其他原有展示图保留为历史演示，不保证与当前默认参数完全一致。

`Project1/output_uvfix.png`、`output_gamma.png`、`output_soft.png`、`output_mmd.png` 是此前角色适配时留下的阶段图片，本次一并归档。因为没有完整记录每张图的命令参数，不将它们作为严格的单变量对照或性能依据。

## 版本和范围

本次经过构建与运行检查的版本以提交记录中的 `docs: prepare student portfolio showcase and annotated sources` 为定位入口。需要固定演示版本时，可以记录该提交的完整哈希，通过 GitHub 的提交页面下载对应源码。

目前没有独立打包的 Release、自动化图像回归测试或性能基准，本文的运行检查不能替代完整测试。高级渲染和优化功能仍属于后续学习方向。
