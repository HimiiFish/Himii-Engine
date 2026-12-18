---
hide:
  - toc
---

# 开发路线图

<div class="himii-roadmap" markdown="1">

<nav class="roadmap-overview" aria-label="跳转到开发阶段">
  <a href="#foundation"><small>PHASE 1</small><strong>引擎基础</strong><span>核心系统与开发环境</span></a>
  <a href="#phase-a"><small>PHASE A</small><strong>2D 游戏开发</strong><span>场景、音频与发布</span></a>
  <a href="#phase-b"><small>PHASE B+</small><strong>后续方向</strong><span>候选功能，范围待定</span></a>
</nav>

进度按各阶段的功能清单统计。展开模块可以查看具体实现范围。

<section id="foundation" markdown="1">

## 引擎基础

从窗口和渲染到 C# 脚本与独立运行程序，以下清单记录第一阶段完成的功能。

<details markdown="1">
<summary>基础架构</summary>

- <span class="roadmap-status">已完成</span> **Application Loop**  
  实现应用启动、主循环、关闭流程
- <span class="roadmap-status">已完成</span> **LayerStack**  
  实现层的压栈、弹栈与遍历更新
- <span class="roadmap-status">已完成</span> **Window Abstraction**  
  基于 GLFW 封装跨平台窗口创建与上下文管理
- <span class="roadmap-status">已完成</span> **Event System**  
  实现键盘、鼠标、窗口事件的分发与回调
- <span class="roadmap-status">已完成</span> **Log System**  
  集成 spdlog 日志库

</details>

<details markdown="1">
<summary>渲染系统</summary>

- <span class="roadmap-status">已完成</span> **OpenGL Context**  
  集成 GLAD 并管理 OpenGL 上下文
- <span class="roadmap-status">已完成</span> **Shader Class**  
  着色器的加载、编译与链接
- <span class="roadmap-status">已完成</span> **Buffer System**  
  VertexBuffer, IndexBuffer, VertexArray 的抽象与实现
- <span class="roadmap-status">已完成</span> **Texture System**  
  2D 纹理加载与绑定 (stb_image)
- <span class="roadmap-status">已完成</span> **Orthographic Camera**  
  正交相机控制器
- <span class="roadmap-status">已完成</span> **Batch Renderer**  
  2D 批处理渲染 (自动合并 DrawCall)
- <span class="roadmap-status">已完成</span> **Framebuffer**  
  离屏渲染支持 (仅颜色附件)
- <span class="roadmap-status">已完成</span> **SubTexture2D**  
  纹理图集切片支持

</details>

<details markdown="1">
<summary>2D 物理</summary>

- <span class="roadmap-status">已完成</span> **Box2D World**  
  物理世界初始化与步进 (Step)
- <span class="roadmap-status">已完成</span> **Rigidbody2D**  
  刚体组件属性同步 (Transform <-> Box2D Body)
- <span class="roadmap-status">已完成</span> **BoxCollider2D**  
  创建矩形碰撞体及其 Fixture
- <span class="roadmap-status">已完成</span> **Collision Events 2D**  
  `OnCollisionEnter2D` / `OnCollisionExit2D` 脚本回调

</details>

<details markdown="1">
<summary>C# 脚本</summary>

- <span class="roadmap-status">已完成</span> **CoreCLR Host**  
  .NET 8 + 可收集 AssemblyLoadContext（非 Mono）
- <span class="roadmap-status">已完成</span> **Script Class**  
  C# 类加载与实例化（OnCreate / OnUpdate / OnDestroy）
- <span class="roadmap-status">已完成</span> **Internal Calls**  
  C++ 与 C# 互操作绑定
- <span class="roadmap-status">已完成</span> **Input API**  
  C# `Input.IsKeyDown` 等接口
- <span class="roadmap-status">已完成</span> **Script Fields**  
  Inspector 公开字段读写与 YAML 序列化（含 Entity 引用）
- <span class="roadmap-status">已完成</span> **Async Compile**  
  `dotnet build` 异步编译与文件监视
- <span class="roadmap-status">已完成</span> **Script Console**  
  已并入 Console：编译日志、错误行跳转 IDE
- <span class="roadmap-status">已完成</span> **IDE Launcher**  
  全局/项目 IDE 配置（VS / VS Code / Rider / Custom）
- <span class="roadmap-status">已完成</span> **Script Log API**  
  C# `Log.Info` / `Warning` / `Error`，经 C++ `Log::PrintMessage` 输出

</details>

<details markdown="1">
<summary>编辑器</summary>

- <span class="roadmap-status">已完成</span> **DockSpace**  
  全屏停靠布局支持
- <span class="roadmap-status">已完成</span> **Scene Viewport**  
  场景编辑视口 (渲染 FBO 纹理)
- <span class="roadmap-status">已完成</span> **Hierarchy Panel**  
  实体层级树状列表
- <span class="roadmap-status">已完成</span> **Properties Panel**  
  组件属性检视与修改
- <span class="roadmap-status">已完成</span> **Content Browser**  
  资源文件浏览与拖拽
- <span class="roadmap-status">已完成</span> **ImGuizmo**  
  视口内物体变换 Gizmo
- <span class="roadmap-status">已完成</span> **Editor Preferences**  
  全局编辑器设置（含默认脚本 IDE）
- <span class="roadmap-status">已完成</span> **Project Settings**  
  项目级 IDE 覆盖与 `.hproj` 序列化
- <span class="roadmap-status">已完成</span> **Console Panel**  
  运行时脚本日志 ImGui 面板（`Window → Console`）

</details>

<details markdown="1">
<summary>场景与游戏逻辑</summary>

- <span class="roadmap-status">已完成</span> **Prefab System（基础）**  
  单实体 `.hprefab` 保存与实例化（无实例覆盖）
- <span class="roadmap-status">已完成</span> **Scene Transition（基础）**  
  `SceneManager.LoadScene` + `ActiveScenePath`
- <span class="roadmap-status">已完成</span> **[SerializeField]**  
  ScriptCore 提供特性；private 字段 Inspector 显示与场景序列化
- <span class="roadmap-status">已完成</span> **Undo/Redo**  
  命令模式；Transform、Hierarchy 等操作已接入
- <span class="roadmap-status">已完成</span> **Project Packager（基础）**  
  已被完整 **Build Pipeline** 取代；历史：编辑器 File → Build Project 扁平拷贝 Runtime / 资源

</details>

<details markdown="1">
<summary>独立运行程序</summary>

- <span class="roadmap-status">已完成</span> **Runtime Application**  
  `HimiiRuntime` 剥离编辑器的游戏运行程序

</details>

</section>

<section id="phase-a" markdown="1">

## 2D 游戏开发

本阶段以功能清单为完成标准。场景与音频并行开发，最后整合项目构建和发布流程。

<details markdown="1" open>
<summary>场景层级、Prefab 与 UI</summary>

- <span class="roadmap-status">已完成</span> **Entity Parent Hierarchy**  
  只存 `Parent` 为唯一真相；Children 运行时重建/缓存；Hierarchy 显示为树
- <span class="roadmap-status">已完成</span> **Local Transform**  
  `TransformComponent` 的 Position/Rotation/Scale 语义改为 **Local**；世界矩阵由父链计算（可缓存）；字段名暂不强制重命名
- <span class="roadmap-status">已完成</span> **Multi-Entity Prefab**  
  利用父子层级序列化一组实体为 `.hprefab`；**不做**实例属性覆盖 / 变体 / Prefab 嵌套覆盖
- <span class="roadmap-status">已完成</span> **Canvas (Screen Space Overlay)**  
  引入 Canvas（或等价 UI 根）；至少支持 Screen Space Overlay
- <span class="roadmap-status">已完成</span> **Canvas Scaler**  
  参考分辨率自适应；无 Scaler 则 Canvas 不算完成
- <span class="roadmap-status">已完成</span> **UIButton（最小）**  
  挂在 Canvas 子树下；点击回调（按下/悬停/点击）；不做通用布局系统

</details>

<details markdown="1" open>
<summary>音频播放与脚本控制</summary>

- <span class="roadmap-status">已完成</span> **AudioEngine Abstraction**  
  引擎侧音频接口抽象；首期后端为 **miniaudio**（解码与设备）；预留更换中间件的可能
- <span class="roadmap-status">已完成</span> **SoundAsset**  
  可引用音频资产（WAV / OGG / MP3）；一律解码进内存；`AssetHandle` 体系
- <span class="roadmap-status">已完成</span> **SoundPlayer（非空间化）**  
  Play / Stop / Pause、Loop、Volume、Mute、PlayOnStart、PlayOneShot；最多 32 voice（超限优先丢弃新 OneShot）；**不做** 空间衰减 / Listener / Mixer
- <span class="roadmap-status">已完成</span> **Audio C# API**  
  ScriptCore `SoundPlayer` 组件可驱动上述播放控制
- <span class="roadmap-status">已完成</span> **Audio Editor**  
  Inspector（含 Preview）、Content Browser 导入；仅 Play/Runtime 自动出声，Stop 时全部立刻停止

</details>

<details markdown="1" open>
<summary>项目构建与发布</summary>

- <span class="roadmap-status">已完成</span> **Build Pipeline**  
  编辑器可一键生成运行目录，包含精简的 `engine.hpck`、完整项目资源、Runtime、依赖项和 `GameAssembly`。Editor 与 Templates 分包，缺少关键文件时终止构建并报告错误。

</details>

<details markdown="1">
<summary>本阶段范围之外的功能</summary>

- **渲染与物理**　方向光与点光源阴影、Bloom、后处理和 3D 物理。
- **游戏逻辑**　玩家存档、Prefab 实例覆盖与变体、空间音频。
- **编辑工具**　统一资源导入、Console 增强和粒子系统完善。
- **其他**　网络、骨骼动画、任务系统和 Vulkan 后端。

</details>

</section>

<section id="phase-b" markdown="1">

## 后续方向

以下清单记录候选功能及已有实现。开发顺序和范围尚未确定。

<details markdown="1" open>
<summary>渲染与粒子</summary>

- <span class="roadmap-status">已完成</span> **Directional Shadow**  
  视锥级联阴影贴图（4 层 atlas，方向光）
- <span class="roadmap-status">待开发</span> **Point Shadow**  
  全向阴影 (CubeMap)
- <span class="roadmap-status">待开发</span> **Bloom**  
  泛光后处理特效
- <span class="roadmap-status">部分完成</span> **Post-Processing Stack**  
  已支持 HDR 场景颜色（RGBA16F）、相机曝光和 ACES 色调映射。Bloom 与完整的后处理流程仍待开发。
- <span class="roadmap-status">待开发</span> **Particle System**  
  GPU/CPU 粒子可用化（编辑器已有基础）

</details>

<details markdown="1" open>
<summary>3D 物理</summary>

- <span class="roadmap-status">待开发</span> **Physics Engine Integration**  
  集成 Jolt Physics 或 PhysX
- <span class="roadmap-status">待开发</span> **Sphere / Capsule / Mesh Collider**  
  3D 碰撞组件
- <span class="roadmap-status">待开发</span> **Physics Debug Draw**  
  线框可视化调试

</details>

<details markdown="1" open>
<summary>编辑器与资源导入</summary>

- <span class="roadmap-status">待开发</span> **Asset Importer**  
  统一的资源导入设置面板
- <span class="roadmap-status">待开发</span> **Console 增强**  
  日志过滤/搜索/复制；默认展示引擎日志等

</details>

**其他备选方向**　Prefab 实例覆盖与变体、2D 空间音频、玩家存档、UI 布局、任务系统、Vulkan 后端、网络、骨骼动画和 AI。

</section>

</div>

