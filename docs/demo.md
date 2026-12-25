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

1. 按 `Space` 自动环绕，检查头部与眼球是否对齐。按方向键接管，或在画面上按住左键拖动。观察松手后内部尺寸由 640×427 恢复到 960×640。
2. 用 `W/S` 推拉、`A/D` 横移、`Q/E` 升降，按住 `Shift` 加速。也可以右键把眼睛移到画面中央，向前滚动放大，再左键环绕。观察目标已随平移改变。
3. 按 `R` 恢复初始机位。按 `1` 至 `4` 或点击视图按钮，对比线框、Flat、Gouraud 和 Phong。按 `N`、`L` 分别对照法线贴图和阴影。
4. 按 `5`、`6`、`7` 查看深度、UV、世界法线，再按 `4` 返回 Phong。观察开关是否保留。按两次 `U` 或两次 `V` 可以临时检查 UV 或法线再返回。
5. 按 `F11` 全屏、`H` 隐藏操作栏，再按 `Space` 展示。暂停后按 `F12` 保存清晰帧。按 `F1` 查看帮助，依次按 `Esc` 收起帮助、离开全屏、关闭窗口。

## 演示阴影缓存与分项计时

1. 重新启动预览，保持默认窗口大小。按 `P` 展开计时，按 `L` 开启阴影。观察右上角的“重建 1024²”和本帧各项毫秒数。
2. 拖动相机再松开，内部长边在 640 和 960 间变化。阴影图仍为 1024，标题显示“阴影命中”。此时主趟仍执行逐像素着色和阴影查询。
3. 把客户区长边放大到 1024 以上。停止调整尺寸后应重建匹配新边长的阴影图。只保留最近一张图，切换尺寸时可能再次重建。
4. 按 `5` 查看主相机深度，阴影显示关闭。再按 `4` 返回 Phong，几何、光向与阴影图边长相同即可复用。按 `P` 收起计时，按 `R` 复位。

## 检查法线贴图

1. 用上面的头部模型启动预览器。按 `R` 复位，进入 `4` Phong，按 `N` 切换贴图。观察额头和鼻翼的光照细节，轮廓和深度应保持一致。
2. 按 `7` 检查插值法线。这个视图显示几何提供的法线，未叠加法线贴图。按 `4` 返回，重新开启贴图后按 `Space` 环绕。
3. 对比性能时，保持两个版本都开启贴图。按 `P` 可以观察主趟开销。要复现相同的相机轨迹并逐字节核对画面，请运行 [shader_benchmark](../README.md#跨版本比较-phong-着色)。

## 对照预览截图与命令行结果

从仓库根目录运行上面的双模型示例。保持初始画幅和机位，按 `5` 再按 `F12`。确认标题显示 960×640，文件路径以标题提示为准。以下命令使用同一组模型和尺寸。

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

预期生成 `output.png`，尺寸为 1920×1080，使用洛天依素材和 MMD 参数预设。这个预设不加载 PMX，也不包含骨骼或动画。

然后用头部和眼球展示多模型与阴影：

```powershell
.\renderer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj --floor -o output-shadow.png
.\renderer.exe obj\african_head\african_head.obj obj\african_head\african_head_eye_inner.obj --floor --no-shadow -o output-no-shadow.png
```

两张图片仅切换阴影设置。观察地板上的投影，并结合 `Renderer::prepare_shadow()` 和 `Renderer::render_frame()` 解释光源深度图和相机主渲染两次处理。

最后用调试视图说明排查方法：

```powershell
.\renderer.exe obj\african_head\african_head.obj -s uv -o output-uv.png
.\renderer.exe obj\african_head\african_head.obj -s normal -o output-normal.png
.\renderer.exe obj\african_head\african_head.obj --dump-depth output-depth.png -o output-head.png
```

UV 视图用于检查纹理坐标，法线视图用于观察方向，深度图用于检查遮挡。它们是排查问题的辅助工具，不等同于自动化正确性测试。

## 演示资源复用

用 `build.bat` 生成的离线程序，在仓库根目录运行。观察控制台的 `[assets]` 行和输出的两张图片。

```powershell
New-Item -ItemType Directory -Force build/asset-demo | Out-Null
$obj = "obj/luotianyi/luotianyi.obj"
.\renderer.exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats -o build/asset-demo/plain.png
.\renderer.exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats --checker -o build/asset-demo/checker.png
```

第一张保留角色原色，`decodes=3 hits=24`。第二张显示棋盘格，`decodes=0` 且 `skipped=27`。换成 `african_head` 时要保留法线和高光两张图，开启棋盘格也应有两次解码。[查看混合 UV 规则与基准方法](asset-management.md)

## 光栅化回归

使用前面构建的 `renderer.exe`，在仓库根目录运行。样例写入 `build/raster-demo`。远处三角形要关闭自动归一化，避免被移回可见范围。

```powershell
$dir = "build/raster-demo"
New-Item -ItemType Directory -Force $dir | Out-Null
@("v -16 -16 -120", "v 16 -16 -120", "v 0 16 -120", "f 1 2 3") |
    Set-Content -Encoding ascii "$dir/far.obj"
foreach ($mode in "flat", "wire") {
    .\renderer.exe "$dir/far.obj" -w 128 -H 128 --ssaa 1 --eye "0,0,0" --center "0,0,-1" --no-fit --no-cull --no-shadow -s $mode -o "$dir/$mode.png"
}
.\renderer.exe obj/luotianyi/luotianyi.obj --mmd -w 256 -H 192 --ssaa 1 -o "$dir/plain.png" --dump-depth "$dir/plain-z.png"
.\renderer.exe obj/luotianyi/luotianyi.obj --mmd -w 256 -H 192 --ssaa 1 --checker -o "$dir/checker.png" --dump-depth "$dir/checker-z.png"
Get-FileHash "$dir/*.png"
```

`flat.png` 和 `wire.png` 都只含背景，应有相同哈希。`plain.png` 和 `checker.png` 颜色不同，两个 `-z.png` 应相同。跨编码器比较时先解码像素。更多用例见[共享边与裁剪](../README.md#验证共享边和裁剪)。

## 阅读代码时关注什么

| 问题 | 入口 |
|---|---|
| 按住方向键如何驱动相机？ | `CameraInput.h` 的 `down` 和 `tick`、`PreviewWindow.cpp` 的 `camera_timer` |
| 为什么截图不含操作栏？ | `PreviewOverlay::paint` 只在显示时合成，`save_frame` 读取 `PreviewFrame::image()` |
| 一次渲染如何组织？ | [renderer.cpp](../Project1/renderer.cpp) 的 `Renderer::render_frame` 依次选择阴影、主绘制和后处理 |
| 转动主相机为何不会改写光源相机？ | [pass_matrices.h](../Project1/pass_matrices.h) 与 [render_sessions_test.cpp](../tests/render_sessions_test.cpp) 分别展示状态传递与并发验证 |
| 哪些输入能复用同一帧？ | [PreviewRequest.h](../viewer/PreviewRequest.h) 比较固定场景的完整请求，只有相机移动时保留帧率样本 |
| 同一张贴图为何只需解码一次？ | [asset_loader.cpp](../Project1/asset_loader.cpp) 按规范路径查找，材质共享只读资源 |
| 如何判断三角形覆盖像素，如何处理遮挡？ | `our_gl.cpp` 的光栅化与深度测试 |
| 为什么 UV 需要透视校正？ | `rasterize_sub_triangle()` 中的插值权重计算 |
| 切换着色方式为什么不需要重写光栅化？ | `IShader` 接口及 `shaders.cpp` |
| 角色贴图错位和画面偏暗如何修复？ | `Texture::sample()` 和着色器中的 sRGB 转换 |

## 历史图片与当前结果

README 中的 `demo-luotianyi.png` 是本次整理时由当前源码生成的结果。其他原有展示图保留为历史演示，不保证与当前默认参数完全一致。

`Project1/output_uvfix.png`、`output_gamma.png`、`output_soft.png`、`output_mmd.png` 是此前角色适配时留下的阶段图片，本次一并归档。因为没有完整记录每张图的命令参数，不将它们作为严格的单变量对照或性能依据。

## 版本和范围

键位以当前构建的 `viewer.exe --help` 为准。复测时记录代码版本、构建配置、模型列表、采样和相机参数。

Windows 下 20 项 CTest 覆盖六面裁剪、左上规则、透视插值、相机、输入、显示、渲染视图、缓存、标架、材质、帧请求、矩阵隔离、接口兼容、资源生命周期和 TGA 解码边界。实际窗口消息和 F12 文件对照需单独验证。两条入口共用渲染核心，结果一致仍可能遗漏共同的着色错误。切线标架测试另用矩阵解作参考，光栅化测试用原始齐次坐标反算像素权重。工作区复用的性能采样见 [render_benchmark](../README.md#复测渲染性能)。
