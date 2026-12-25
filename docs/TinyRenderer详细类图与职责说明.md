# TinyRenderer 详细类图与职责说明

> 基于 `Project1/` 和 `viewer/` 的当前版本整理，参见 [最小调用示例](../README.md#在代码中渲染一帧)。本文使用 Mermaid，可在支持 Mermaid 的 Markdown 编辑器中直接渲染。

## 1. 总体结构类图

```mermaid
classDiagram
direction LR
class Scene {
  -AssetLoader loader_
  -vector~Model~ models_
  +add_model(path, checker) bool
  +asset_stats() AssetLoadStats
  +prepare(build)
  +models()
  +geometry_version()
  +bbox(lo, hi)
}
class Renderer {
  +render(scene, request)
  +render(scene, request, context)
  +camera_matrices(request, w, h) PassMatrices
  -render_frame()
  -prepare_shadow()
  -render_wireframe()
  -post_process()
}
class FrameRequest {
  +ShaderMode mode
  +int width
  +int height
  +int ssaa
  +vec3 eye
  +vec3 light_dir
}
class PassMatrices {
  +mat4 view
  +mat4 projection
  +mat4 viewport
  +clip(world) vec4
}
class RenderContext {
  -RenderTarget main_
  -ShadowCache shadow_
  -TGAImage resolved_
  -TGAImage depth_rgb_
  +stats() RenderStats
}
CLI ..> Scene
Viewer ..> Scene
CLI ..> Renderer
Viewer ..> Renderer
Viewer *-- RenderContext
Scene *-- AssetLoader
Scene *-- "0..*" Model
Scene ..> SceneBuildOptions
Model *-- "0..*" Material
Material o-- Texture
Renderer ..> Scene : reads
Renderer ..> FrameRequest : reads
Renderer ..> RenderContext : writes
Renderer ..> PassMatrices : creates per pass
Renderer ..> IShader
IShader ..> PassMatrices
RenderContext *-- RenderTarget
RenderContext *-- ShadowCache
ShadowCache *-- RenderTarget
```

### 总体关系解读

场景只在组装时发生变化。`Scene::prepare` 统一缩放，再按需创建地板。`Renderer` 接收只读场景和本帧参数，在工作区上完成绘制。CLI 可以按值取得图像，预览器持有工作区并借用输出。图中 CLI、Viewer 表示应用入口，未额外定义同名类。

`PassMatrices` 的生命周期是一趟绘制。`FrameRequest` 描述一帧，`RenderContext` 跨多帧复用，`Scene` 可被多个独立会话同时读取。这里按数据寿命划分职责，方便判断一项新状态应该存放在哪里。

`scene.h` 保留旧式 `Scene::render` 声明，定义在 `renderer.cpp` 末尾，两个重载都只转发参数。业务代码直接调用 `Renderer::render`。

## 2. 着色器继承体系

```mermaid
classDiagram
direction TB

class IShader {
  <<abstract>>
  +vertex(PassMatrices pass, int iface, int nthvert) vec4*
  +fragment(vec3 bar, TGAColor color) bool*
}

class DepthShader {
  +const Model& model
  +vertex(pass, iface, nthvert) vec4
  +fragment(bar, color) bool
}

class FlatShader {
  +const Model& model
  +const Lighting& light
  +mat3 varying_world
  +mat2x3 varying_uv
  +int cur_face
  +vertex(pass, iface, nthvert) vec4
  +fragment(bar, color) bool
}

class GouraudShader {
  +const Model& model
  +const Lighting& light
  +vec3 varying_intensity
  +mat2x3 varying_uv
  +int cur_face
  +vertex(pass, iface, nthvert) vec4
  +fragment(bar, color) bool
}

class PhongShader {
  +const Model& model
  +const Lighting& light
  +mat3 varying_normal
  +mat3 varying_world
  +mat2x3 varying_uv
  +int cur_face
  -bool face_dirty_
  -NormalMapView normal_map_
  -TangentFrame frame_
  +vertex(pass, iface, nthvert) vec4
  +fragment(bar, color) bool
}

class TangentFrame {
  -vec3 u_edge_
  -vec3 v_edge_
  -vec3 face_normal_
  +prepare(world, uv) TangentFrame
  +to_world(n, sample) vec3
  +valid() bool
}

class DebugShader {
  +const Model& model
  +Kind kind
  +mat3 varying_normal
  +mat2x3 varying_uv
  +int cur_face
  +vertex(pass, iface, nthvert) vec4
  +fragment(bar, color) bool
}

class DebugKind {
  <<enumeration>>
  Normal
  UV
}

IShader <|-- DepthShader
IShader <|-- FlatShader
IShader <|-- GouraudShader
IShader <|-- PhongShader
IShader <|-- DebugShader
DebugShader --> DebugKind
DepthShader --> Model
FlatShader --> Model
FlatShader --> Lighting
GouraudShader --> Model
GouraudShader --> Lighting
PhongShader --> Model
PhongShader --> Lighting
IShader ..> PassMatrices
PhongShader *-- TangentFrame
DebugShader --> Model
```

### 各着色器职责

#### `IShader`
渲染器的扩展接口。`vertex(pass, iface, nthvert)` 按只读引用接收本趟矩阵并返回裁剪空间位置，`fragment()` 根据透视校正后的原三角形重心坐标生成颜色。光栅化器不关心具体光照模型。

#### `DepthShader`
阴影趟与相机深度视图共用。顶点调用 `pass.clip`，片元返回白色占位。光源目标只写深度，主相机的深度视图在后处理时转为灰度。

#### `FlatShader`
保存三角形三个世界坐标与 UV。片元阶段用两条边叉乘得到统一面法线，因此同一个三角形内几何法线一致，能清楚观察网格棱面；纹理颜色仍可能逐片元变化；当前 FlatShader 没有阴影查询。

#### `GouraudShader`
顶点阶段计算三个顶点的 Lambert 光强，片元阶段只插值光强与 UV。优点是片元计算少；当前实现只计算 Lambert 漫反射，没有实现 Gouraud 顶点高光；一般 Gouraud 模型即使加入顶点高光，也可能漏掉三角形内部的窄高光。

#### `PhongShader`
主力着色器。顶点阶段写入世界坐标、法线和 UV；片元阶段依次完成：

1. varying 插值；
2. 法线重新归一化；
3. 当前面首次需要贴图时选择资源与空间。只有切线空间路径才准备标架常量，逐片元用插值法线完成方向变换。
4. Lambert 漫反射；
5. Blinn-Phong 高光；
6. 阴影查询和 PCF；
7. 环境光、漫反射与高光合成。

#### `DebugShader`
把内部数据映射成颜色，支持 Normal 和 UV 两类视图。它不是最终视觉效果，而是定位法线翻转、UV 接缝、插值异常等问题的可视化诊断工具。

### Varying 的存放方式
每个着色器对象一次处理一个三角形，三个顶点属性按矩阵的列存放：

```text
varying_world.col(0) = 顶点 0 世界坐标
varying_world.col(1) = 顶点 1 世界坐标
varying_world.col(2) = 顶点 2 世界坐标

片元属性 = varying_world × barycentric
```

因此着色器实例含有可变的“当前三角形状态”，如果未来多线程按三角形渲染，每个线程或任务必须使用独立着色器实例。

## 3. 模型、材质与纹理类图

```mermaid
classDiagram
direction LR

class AssetLoader {
  +load_model(filename, force_checker) Model
  +stats() AssetLoadStats
  +prune_expired() size_t
  -load_texture(filename) TextureHandle
  -checker_texture() TextureHandle
}
class AssetLoadOptions {
  +size_t max_texture_bytes
  +size_t max_obj_buffer_bytes
}
class Import {
  +read_geometry(stream, filename) bool
  +bind_materials(filename)
  +load_material_lib(path)
  +bind_textures(filename, force_checker)
  +discover_textures_by_convention(filename, missing)
  +request(filename) TextureHandle
}
class Model {
  -Geometry arrays
  -Face index arrays
  -Line index array
  -vector~Material~ materials
  -TextureHandle map_diffuse
  -TextureHandle checker
  -has_valid_uv(iface) bool
  -TextureHandle map_normal
  -TextureHandle map_spec
  -generate_smooth_normals() void
  +Model(filename, force_checker)
  +make_background(...)$ Model
  +valid() bool
  +nverts() int
  +nfaces() int
  +nlines() int
  +vert(...) vec3
  +uv(...) vec2
  +normal(...) vec3
  +face_normal(...) vec3
  +diffuse(...) vec3
  +specular(...) double
  +spec_color(...) vec3
  +shininess(...) double
  +normal_map(iface) NormalMapView
  +has_normal_map(iface) bool
  +sample_normal_map(...) vec3
  +bbox(...) void
  +transform(M) void
}

class Material {
  +string name
  +vec3 Kd = 0.75
  +vec3 Ks = 0.30
  +double Ns = 32
  +TextureHandle map_Kd
  +TextureHandle map_Ks
  +TextureHandle map_bump
}

class Texture {
  -TGAImage image
  -bool loaded
  +load(filename, max_bytes) bool
  +pixel_bytes() size_t
  +make_checker(...) void
  +sample(uv) vec3
  +sample_gray(uv) double
  +sample_normal(uv) vec3
}

class TGAImage {
  -vector~uint8_t~ data
  -int w
  -int h
  -int bpp
  +read_tga_file(...) bool
  +write_tga_file(...) bool
  +get(x,y) TGAColor
  +set(x,y,color) void
}

class TGAColor {
  +uint8_t bgra[4]
  +uint8_t bytespp
  +operator[] index
}

Model *-- "0..*" Material
AssetLoader *-- AssetLoadOptions
AssetLoader ..> Import : one per OBJ
Import ..> Model : builds
Import ..> AssetLoader : requests texture
AssetLoader ..> Texture : weak cache
Model o-- "0..4" Texture : fallback maps and checker
Material o-- "0..3" Texture : MTL maps
Texture *-- "1" TGAImage
TGAImage ..> TGAColor : get and set
```

### `AssetLoader` 和 `Model`

`AssetLoader::load_model` 为每次导入创建私有的 `AssetLoader::Import`，由它解析 OBJ 位置、UV、法线和折线，把正负索引转为零基数组下标，按扇形拆分凸多边形，并为每个三角形记录材质下标。未提供任何法线时调用 `Model::generate_smooth_normals`。没有材质库时仍能按约定发现贴图。

`Import` 暂存 `usemtl` 的起始面下标和材质名。几何有效后再读材质库，按三角形区间分配材质。`bind_textures` 根据各面 UV 完整性和棋盘格选项汇总每种材质的用途，只绑定用到的通道。纯折线跳过整个材质阶段。

`mtllib` 相对于 OBJ，`map_*` 相对于实际读到的 MTL。加载器按规范化文件路径组织弱引用。模型和材质以 `shared_ptr<const Texture>` 持有贴图，因此同一份像素可被多个材质、模型和用途读取。同一导入内完全相同的路径只尝试一次。下一次导入可重试失败请求。释放最后一个持有者后，再加载会重新读文件。

`prune_expired()` 只清除过期的弱引用。`stats()` 和 `Scene::asset_stats()` 在查询时统计活跃文件像素，程序化棋盘格单独复用。默认 OBJ 预读阈值为 16 MiB，单张文件贴图的解码预算为 256 MiB。两项都能通过 `AssetLoadOptions` 设置。

`Model` 保存几何、索引和材质，提供逐面查询、包围盒、法线逆转置与程序化地板。保留的 `Model(path)` 构造函数委托给临时加载器。多个 OBJ 需要共享贴图时，交给同一个 `Scene` 或同一个 `AssetLoader`。

`face_vrt`、`face_tex`、`face_nrm` 是并行数组。OBJ 中同一个位置可在不同面引用不同 UV 或法线，所以三类索引不能假定相同。

### `Material` 的详细职责
`Material` 是 MTL 中一个 `newmtl` 块的内存表示：

- `Kd`：漫反射基色；
- `Ks`：高光颜色；
- `Ns`：高光指数；
- `map_Kd`：漫反射贴图；
- `map_Ks`：高光强度贴图；
- `map_bump` 按切线空间法线贴图解释。`Model::normal_map` 返回当前面借用的贴图和空间标志，无需复制纹理。

它本身没有采样策略，采样与回退由 `Model` 统一对着色器提供。

### `Texture` 的详细职责
`Texture` 是图像像素与“纹理语义”之间的适配层：

- 负责加载 TGA；
- 使用 repeat 处理 UV 越界；
- 使用 2×2 纹素做双线性采样；
- UV 到纹素坐标时减 0.5，处理纹素中心；
- `sample_gray()` 将贴图作为标量读取；
- `sample_normal()` 将 RGB 从 `[0,1]` 解码到 `[-1,1]` 并归一化；
- `--checker` 在 UV 完整且有限的面上优先返回棋盘格，只影响漫反射。缺少 UV 的面继续使用原有材质回退。未指定该选项且模型没有基色信息时，加载器仍可生成备用棋盘格。

### `TGAImage` 与 `TGAColor`
`TGAImage` 是底层像素容器，内部按连续字节保存图像。它在临时图像中解码 TGA，按块校验并展开 RLE，统一原点后才替换旧像素。`TGAColor` 以 BGRA 顺序保存最多四个通道；着色器输出 RGB 时要注意与内部 BGR 顺序转换。

## 4. 场景与渲染目标类图

```mermaid
classDiagram
direction TB
Scene ..> SceneBuildOptions : prepare
Renderer ..> Scene : const
Renderer ..> FrameRequest : const
Renderer ..> RenderContext : exclusive
Renderer ..> Lighting : local
Renderer ..> PassMatrices : local
RenderOptions --|> FrameRequest
RenderOptions --|> SceneBuildOptions
RenderContext *-- RenderStats
RenderContext *-- RenderTarget : main
RenderContext *-- ShadowCache
ShadowCache *-- RenderTarget : depth only
ShadowCache o-- SceneGeometryVersion
Scene o-- SceneGeometryVersion
Lighting --> RenderTarget : borrows shadow_map
RenderTarget *-- TGAImage : color
```

### 两类参数

| 输入 | 举例 | 变更结果 |
|---|---|---|
| `SceneBuildOptions` | `fit`、`floor` | 统一变换顶点、添加地板，更新几何版本 |
| `FrameRequest` | 尺寸、SSAA、视图、相机、光照、背景 | 决定本帧输出，不改写场景 |
| 兼容类型 `RenderOptions` | 继承上述两组字段 | 原有 `opt.fit` 和 `opt.width` 写法仍然有效 |

### 数据由谁持有

- `RenderTarget` 将颜色和深度与尺寸放在一起，`reset` 清空两者，`reset_depth_only` 只为光源保留深度。线框路径只更新主颜色图。
- `RenderContext` 另外保存降采样图、可选深度图暂存和最近一帧 CPU 分项计时。不可复制，同一时刻只能有一个写入者。
- `Lighting` 是帧内局部数据。`shadow_map` 临时指向缓存目标，`shadow_matrix` 同时取自同一份缓存。
- `SceneGeometryVersion` 只有身份意义。复制场景时几何尚相同，副本可以命中原缓存。某一副本变化后单独换标记，旧缓存仍可被另一副本识别。

## 5. 数学基础类型类图

```mermaid
classDiagram
direction LR

class VecN {
  <<template n>>
  +double data[n]
  +operator[](i) double
}

class Vec2 {
  +double x
  +double y
}

class Vec3 {
  +double x
  +double y
  +double z
}

class Vec4 {
  +double x
  +double y
  +double z
  +double w
}

class MatRC {
  <<template rows,cols>>
  +VecN rows[nrows]
  +identity()$ MatRC
  +operator[](row) VecN
  +col(index) VecN
  +set_col(index, value) void
  +det() double
  +cofactor(row,col) double
  +invert_transpose() MatRC
  +invert() MatRC
  +transpose() MatCR
}

class MathFunctions {
  <<free functions>>
  +dot(a,b) double
  +cross(a,b) vec3
  +norm(v) double
  +normalized(v) vector
  +embed(targetDim,v,fill) vector
  +proj(targetDim,v) vector
  +matrix/vector operators
}

VecN <|-- Vec2 : specialization
VecN <|-- Vec3 : specialization
VecN <|-- Vec4 : specialization
MatRC *-- VecN : rows
MathFunctions ..> VecN
MathFunctions ..> MatRC
```

说明：C++ 中 `vec<2>`、`vec<3>`、`vec<4>` 是模板特化，不是真正的运行时继承；图中的泛化箭头只是表达“由通用模板特化而来”。

### 向量类型

- 支持点积、加减、标量乘除、范数和归一化；
- `vec3` 支持叉积；
- `vec2/3/4` 以命名字段方便图形学代码表达；
- `embed<4>(p,1)` 将三维点升为齐次点；
- `embed<4>(d,0)` 表示不受平移影响的方向；
- `proj<3>()` 截取前三个分量，透视除法必须由调用者先完成。

### 矩阵类型

- 以行向量数组存储；
- 提供列读取与列写入，便于 varying 按列存三个顶点；
- 编译期维度限制矩阵乘法组合；
- 行列式由递归模板 `dt<n>` 计算；
- 逆矩阵通过余子式和伴随矩阵得到；
- `invert_transpose()` 直接支持法线变换。

这套实现适合 2×2、3×3、4×4 教学矩阵。对于大型矩阵或高数值稳定性场景，应使用 LU、QR 或成熟线性代数库。

## 6. 核心非成员函数与类的协作

```mermaid
flowchart TD
  A["lookat + perspective + viewport"] --> C["主相机 PassMatrices"]
  B["lookat + orthographic + viewport"] --> L["光源 PassMatrices"]
  L --> D["DepthShader.vertex"]
  C --> E["主趟 shader.vertex"]
  C --> W["线框 draw_edge"]
  D --> R["rasterize 用各自的 pass.viewport"]
  E --> R
  R --> T["裁剪和透视校正插值"]
  T --> F["深度测试和 fragment"]
  W --> P["主颜色图"]
  F --> P
  F --> S["光源深度图"]
  S -.-> Q["主趟 Phong 阴影查询"]
```

`pass_matrices.cpp` 中的四个构造函数返回矩阵值。`PassMatrices::clip` 计算 `projection * (view * embed<4>(world, 1.0))`。同一趟采用同一套变换，裁剪后才除以 w，视口把 NDC 转为像素。

`renderer.cpp` 中的 `draw_model` 把同一份矩阵传给 `vertex` 和 `rasterize`。`our_gl.cpp` 对实体三角形和阴影多边形逐面裁剪，`wireframe.cpp` 只缩短原边。二者共用 `clip_space.h` 的六面判定和交点算法。光源深度只由主趟 Phong 片元查询。

## 7. 一次完整渲染的时序图

```mermaid
sequenceDiagram
    participant App as CLI / Viewer
    participant S as Scene
    participant A as AssetLoader
    participant R as Renderer
    participant C as RenderContext
    participant G as 着色器和光栅化器
    App->>S: add_model(path)
    S->>A: load_model(path)
    A->>A: 解析几何并记录 usemtl 区间
    opt 有有效的三角形
        A->>A: 绑定材质并汇总各通道的用途
        A->>A: 复用仍存活的贴图或按需解码
    end
    A-->>S: 返回模型，仅接收有效几何
    App->>S: prepare(build)
    loop 请求发生变化
        App->>R: render(scene, request, context)
        R->>R: 校验尺寸，构造主相机矩阵和光照
        opt Phong 开启阴影
            R->>C: 比较几何版本、单位光向和边长
            opt 未命中
                R->>G: 光源矩阵，DepthShader，关闭剔除
                G-->>C: 写光源深度
                R->>C: 发布有效版本
            end
            C-->>R: 光源矩阵和深度目标
        end
        alt 线框
            R->>R: render_wireframe
        else 实体
            R->>G: 主相机矩阵，按模型选择着色器
            G-->>C: 写主颜色与深度
        end
        R->>R: post_process
        R-->>App: 借用最终图像或移出离线结果
    end
```

窗口中连续两次请求完全相同会跳过渲染。主相机改变时仍会重新绘制主图，如果光源缓存键没变则可以复用阴影。这两个复用条件分别在 `compare_preview_request` 和 `Renderer::prepare_shadow` 中实现。

## 8. 光栅化阶段内部对象关系

`IShader::vertex(pass, iface, nthvert)` 为当前三角形三个顶点填充 varying 并返回 `clip[3]`。`rasterize()` 内部使用临时 `ClipVertex`：

```text
ClipVertex
├─ pos  : 裁剪空间 vec4
└─ bary : 相对原三角形的重心坐标 vec3
```

1. `clip_space::planes` 定义近、远、左、右、下、上六个齐次半空间。
2. `clip_to_frustum` 同步插值位置和原三角形权重，两块栈上数组交替读写。
3. 透视除法和视口变换生成 `ScreenVertex`，保留裁剪空间 w 与原权重。
4. 用三角扇拆分凸多边形，最多 9 个顶点、7 个子三角形。
5. 按屏幕绕序剔除背面，关闭剔除时统一到逆时针。
6. 每条 `Edge` 按左上规则判断像素中心是否归本三角形。
7. 用屏幕面积权重插值投影后的深度，严格小于已存值才继续。
8. 用 `λ/w` 归一化得到透视校正权重。
9. 将子三角形权重映回原三角形，按原始顺序传给 `fragment`。
10. 片元被接受后写深度。主目标同时写颜色，阴影目标仅写深度。

这个设计保证 `IShader` 永远只面对原始三角形的三组 varying，不必知道裁剪后产生了几个新顶点。

## 9. 主类的单一职责与潜在重构

| 对象 | 现在负责 | 何时值得继续拆分 |
|---|---|---|
| `Scene` | 集合、包围盒、场景准备与几何版本 | 新增独立运动的物体时再设计实例变换和失效范围 |
| `AssetLoader` | 解析、路径和贴图复用 | 需要更多格式时分离格式解析和缓存策略 |
| `Model` | 属性索引、材质查询、网格变换 | 大量实例共享网格时区分网格数据和实例状态 |
| `Renderer` | 选择绘制路径和输出，局部着色器 | 多个后处理相互依赖时再引入显式资源调度 |
| `RenderContext` | 独占缓冲、单张阴影缓存、计时 | 多光源或内存预算要求增加时定义淘汰条件 |
| `PassMatrices` | 一趟的只读坐标变换 | 增加视图时每趟创建独立值 |
| `PreviewRequest` 头文件 | 帧组装与比较 | 允许动态更换场景时需要同时比较场景版本 |

单帧内部目前仍按模型和三角形顺序绘制。将三角形提交并行化之前，需处理共用的深度像素、颜色写入及着色器每面的临时数据。

## 10. 生命周期与所有权

```mermaid
flowchart TD
    S["Scene"] --> M["Model 与 Material"]
    S --> A["AssetLoader"]
    M -->|共享只读| T["Texture"]
    A -.->|弱引用| T
    M --> V["顶点与索引"]
    C["RenderContext"] --> B["主目标和降采样图"]
    C --> D["光源深度与配套矩阵"]
    L["本帧 Lighting"] -.->|借用| D
    H["本模型的 shader"] -.-> L
    H -.-> M
    W["PreviewFrame"] -.->|借用| B
```

`Renderer::render(scene, request)` 在局部工作区销毁前移出最终图像。`Renderer::render(scene, request, context)` 返回 `const TGAImage&`。下一次复用同一工作区时旧图会被覆盖，跨帧比较要先复制。`depth_out` 始终是调用方提供的独立图像。

`RenderContext` 不可并发写入。并行测试将两个工作区分别放在两个执行线程中，只有已准备好的场景被共享。`AssetLoader` 仅在组装时工作。场景修改不能与读取该场景的渲染并发。

## 11. 面试时如何讲这张类图

先从一次相机拖动讲起。窗口生成新请求，主相机变了，场景没有变。`Renderer` 新建主相机矩阵，复用原场景和该窗口的工作区。如果单位光向与阴影图边长也没变，就直接借用配对的光源深度图和投影矩阵。主趟绘制后，窗口借用最终像素进行展示。

再说两个证据。`renderer.sessions` 令两个会话交错绘制 256 帧，逐字节对照串行参考。默认模型 27 份材质仅指向 3 个不同文件，实际 TGA 解码从 27 次降为 3 次。前者验证本组并行输入下的隔离，后者验证加载期资源复用。两者都不能说明单帧光栅化已经并行。

## 12. 阅读源码的建议入口

1. 对照 `main.cpp`、`viewer/viewer_main.cpp` 和 `viewer/PreviewRequest.h`，找到场景准备与帧请求的分界。
2. 在 `renderer.cpp` 从 `Renderer::render_frame` 跟到 `prepare_shadow`、`draw_main_pass` 和 `post_process`。
3. 在 `pass_matrices.h`、`shaders.cpp`、`our_gl.cpp` 中追踪同一顶点和同一视口。线框分支在 `wireframe.cpp`。
4. 在 `asset_loader.cpp` 看路径和弱引用，再到 `model.cpp` 看材质采样和回退。
5. 以 `tests/renderer_test.cpp`、`tests/render_sessions_test.cpp`、`tests/asset_loader_test.cpp`、`tests/asset_usage_test.cpp` 和 `tests/tga_loader_test.cpp` 检查所有权、独立工作区与贴图寿命。
