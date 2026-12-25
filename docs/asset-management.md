# 第四阶段 · 资源管理与加载优化

从 [AssetLoader 的接口](../Project1/asset_loader.h) 到 [一次导入的实现](../Project1/asset_loader.cpp)，重点是回答三个问题。哪些面需要这张图？谁在保留像素？这个模型实际解码了几次贴图？

## 先复现

在仓库根目录打开开发者 PowerShell，使用 Visual Studio 生成器。

```powershell
cmake -S . -B build/cmake-vs -A x64 -DBUILD_TESTING=ON
cmake --build build/cmake-vs --config Release
ctest --test-dir build/cmake-vs -C Release -R "renderer[.](asset_loader|asset_usage|asset_sample|tga_loader)$" --output-on-failure
$exe = ".\build\cmake-vs\Release\renderer.exe"
$obj = "obj/luotianyi/luotianyi.obj"
& $exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats -o build/plain.png
& $exe $obj $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats -o build/twice.png
& $exe $obj --mmd -w 256 -H 192 --ssaa 1 --asset-stats --checker -o build/checker.png
```

每次运行都是新进程。第二条命令在同一场景中导入两次，几何也会保留两份。查看标准错误流里以 `[assets]` 开头的行。

| 场景 | decodes | hits | skipped | failures | live | bytes |
|---|---:|---:|---:|---:|---:|---:|
| 洛天依 | 3 | 24 | 0 | 0 | 3 | 9,437,184 |
| 洛天依 × 2 | 3 | 51 | 0 | 0 | 3 | 9,437,184 |
| 洛天依 + `--checker` | 0 | 0 | 27 | 0 | 0 | 0 |

- `decodes` 和 `hits` 分别统计成功解码与复用现有像素的请求数。第二个模型又提出 27 次请求，全部复用。
- `skipped` 只统计声明了文件路径却无需绑定的 MTL 贴图槽。按命名约定探测的文件不计入这列。
- `failures` 统计请求后找不到或解码失败的贴图。一次 OBJ 导入内，完全相同的路径只请求一次。可选约定文件不存在时安静跳过。
- `live` 和 `bytes` 统计查询时索引中仍存活的唯一文件纹理和有效像素字节。三张 1024² BGR 图合计 9 MiB。棋盘格、地板、顶点、容器容量和渲染工作区均在统计范围之外。

## 从一行 OBJ 到一份像素

1. **解析几何。** 默认对不超过 16 MiB 的非空 OBJ 预读文本，按记录类型预留几何数组容量。更大的文件逐行读取。两条路径使用相同的 `string_view` 分词和 `from_chars` 数字检查。负索引按当前行前已有的属性数量计算。多边形用三角扇拆分，普通凹多边形建议提前三角化。
2. **验证后绑定材质。** 记录每个 `usemtl` 对应的首个三角形和名字。读完几何再解析 `mtllib`，按名称表填充面区间，因此材质库可以后声明。同名材质保留首个绑定，未识别的材质下标为 `-1`。纯折线跳过材质阶段。坏位置索引和非法坐标会让该模型加载失败，缺失或越界的 UV、法线索引保留逐面回退。
3. **逐面汇总用途。** `map_Kd` 在强制棋盘格且三个面角都有 UV 时可跳过。任何共用该材质的面缺 UV，都要保留它的漫反射来源。`map_Ks` 保留原有高光语义。只有 UV 完整的面需要法线图。未使用的材质保留名称和常量，跳过其贴图。判断自动棋盘格时，只考虑参与绘制的材质。
4. **按通道补缺。** `mtllib` 相对 OBJ，`map_*` 相对实际打开的 MTL。缺少某个通道才探测对应的 `_diffuse.tga`、`_spec.tga`、`_nm_tangent.tga` 或 `_nm.tga`。切线空间法线图损坏时继续尝试物体空间图。`--checker` 只覆盖有效 UV 面的漫反射。模型还能切换视图，加载器不会按某一帧的光照开关丢掉其余通道。
5. **交给渲染器。** [Model](../Project1/model.cpp) 通过面下标与只读贴图采样。渲染期间无需再次查路径、打开文件或延迟解码。

## 两层复用与释放

`AssetLoader::Import::resolved` 只活到一次导入结束，合并相同路径的成功或失败请求。失败记录随导入结束清空，修好文件后下次可重试。跨模型的 `textures_` 用 `filesystem::canonical` 得到的 UTF-8 路径作为键，保留文件系统返回的大小写。它可以合并点段和符号链接，不做文件内容去重。

`Material` 和 `Model` 持有 `shared_ptr<const Texture>`。加载器索引只持有弱引用，最后一个强引用释放时像素即可释放。程序生成的棋盘格另用一个弱引用复用。修改原文件不会替换已持有的像素。要在旧模型仍存活时读取新文件，可以新建一个场景。组装同一场景仍需串行完成。

`stats().cache_entries` 包含过期的路径。可用 `prune_expired()` 立即回收这些条目。新纹理解码成功且索引达到阈值时也会自动清理，首次阈值是 32，之后取 32 与保留条目数两倍中的较大值。`stats()` 和清理都需要遍历路径表，放在加载与诊断阶段。

## 解码与预算

[读取器](../Project1/tgaimage.cpp) 支持 8 位灰度、24/32 位真彩，支持原样与 RLE、图像 ID 和四种原点。拒绝调色板和交错存储。带 TGA 2.0 签名时，像素读取范围在扩展区、开发者区或尾部前截止。RLE 按 64 KiB 分块读取，每个包写入前检查像素剩余空间。遇到截断或非法包时旧图保持有效。

```cpp
#include "scene.h"
#include <iostream>

int main() {
    AssetLoadOptions options;
    options.max_texture_bytes = 64u * 1024 * 1024; // 一张 4096² RGBA 图
    options.max_obj_buffer_bytes = 0;              // 强制逐行读 OBJ
    Scene scene(options);
    if (!scene.add_model("obj/african_head/african_head.obj")) return 1;
    std::cout << scene.asset_stats().live_bytes << '\n';
}
```

默认单图展开上限为 256 MiB。超限时返回加载失败，沿用约定图、材质常量或默认值。更大资源可通过 C++ 接口调整上限。OBJ 缓冲阈值只决定读法，逐行读取仍需要容纳最长一行。两项配置都无法约束整个场景的总内存，旧图和新图在成功替换前也可能同时驻留。

## 测量加载成本

```powershell
cmake --build build/cmake-vs --config Release --target asset_benchmark
.\build\cmake-vs\Release\asset_benchmark.exe 2> build/asset-load.log
```

[基准程序](../benchmarks/asset_benchmark.cpp) 预热后轮换三组顺序，每组 21 次，输出 CSV。`fresh` 使用空加载器，`reused` 保留一个模型后复用其加载器，`checker` 在空加载器上开启强制棋盘格。三组都重新解析几何。统计列为本次导入的增量，`live_bytes` 在模型存活时读取。计时只包围 `load_model`，包含加载日志，不含绘制、统计扫描与模型销毁。操作系统文件缓存未清空，计时不作为测试门槛。

| 本机 Windows x64 Release 中位数 | fresh | reused | checker |
|---|---:|---:|---:|
| african_head | 69.42 ms | 7.95 ms | 54.09 ms |
| diablo3_pose | 87.36 ms | 13.29 ms | 74.42 ms |
| luotianyi | 136.27 ms | 75.54 ms | 86.05 ms |

前两个模型在棋盘格模式下仍需解码法线图和高光图。洛天依的三张文件贴图都用于漫反射，跳过后仍有几何解析与程序化棋盘格生成成本。

### 本次改动对照

以 `153d055` 的工作区快照为基线，另用同一份 Windows 探针对照 `Scene::add_model`。每个样本开启新进程，成对预热后交替顺序，各取 15 次中位数。窗口、场景准备、绘制和图片写入都在计时之外。两种测量的入口与采样方式不同，横向比较请在同一张表内进行。

| 输入 | 改动前 | 改动后 | 文件解码次数 |
|---|---:|---:|---:|
| african_head | 434.17 ms | 66.77 ms | 3 → 3 |
| diablo3_pose | 470.97 ms | 82.41 ms | 3 → 3 |
| luotianyi | 578.92 ms | 131.98 ms | 3 → 3 |
| luotianyi 同场景加载两次，合计 | 1051.07 ms | 206.15 ms | 3 → 3 |
| luotianyi + `--checker` | 579.08 ms | 81.21 ms | 3 → 0 |

基线已有规范路径复用。普通模式收益来自解析、分配和读取路径的调整。固定相机轨迹的 217 帧与 48 张命令行输出均与基线一致。新增测试分别覆盖[真实素材和资源生命周期](../tests/asset_usage_test.cpp)以及[TGA 包边界与失败恢复](../tests/tga_loader_test.cpp)。对应的回归方法见 [README](../README.md#验证共享边和裁剪)。
