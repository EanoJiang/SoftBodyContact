# SoftBodyContact (Unreal Engine 5.9)

面向 **Unreal Engine 5.9** 的原生实时软组织挤压变形插件与双角色交互工作台工程（**完全原生运行，零 Blender 依赖**；面向本地 Mod 开发与角色 3C/形变渲染管线研究）。

在原生 `USkeletalMeshComponent` + **`Optimus Deformer Graph`** 上实现双向 **Mesh-to-Mesh 自接触 + 外部刚体（球体 / 圆角立方体 / 胶囊体）统一软组织挤压**，配备 **GASP 深灰棚拍场景与编辑器非运行预览**、**macOS 暗色毛玻璃（Vibrancy Glass）原生 Slate 工作台**、**48 枚常驻全身 ControlRig 风格控制器（含 30 枚独立手指指节环）**、**全对象完整 3D 平移/旋转 Gizmo（控制器 + 球/方块/胶囊）**、以及 **未变形基线防穿模限位与严格表面分离门禁**。

---

## 实机效果预览（UE 5.9 · RTX 3060 D3D12 · 1920×1080）

### 1. 官方 MetaHuman 迁移（零离线标定，纯骨骼权重自动 14 扇区 + 自动四边面重构）

| 全身 48 枚 ControlRig 控制器 + macOS 毛玻璃 Slate UI + GASP 深灰地格 | 30 枚手指指节环 + `index_01_l` 3D 旋转 Gizmo |
| :---: | :---: |
| ![MetaHuman FullBody ControlRig](Docs/images/wave8_mh_fullbody.png) | ![MetaHuman Finger Joint Gizmo](Docs/images/wave8_mh_finger_gizmo.png) |

| 球体 200 mm 突进防穿模限位（虚线幽灵 + 贴面滑移） | 圆角立方体薄前臂厚度保护 + 45° 旋转防穿模 |
| :---: | :---: |
| ![MetaHuman Sphere Limit](Docs/images/wave8_mh_sphere_limit.png) | ![MetaHuman Cube Forearm Guard](Docs/images/wave8_mh_cube_forearm_guard.png) |

| 手部 64 探针自碰撞防穿模限位（17.9 / 18.0 mm） | `Shift+L` 纯净预览（无影雕塑光 + 指尖自然回鼓） |
| :---: | :---: |
| ![MetaHuman Hand Limit](Docs/images/wave8_mh_hand_limit.png) | ![MetaHuman Pure Preview](Docs/images/wave8_mh_pure_preview.png) |

### 2. Hero16 标定角色同款验证（643 辅助骨 + 39 表情 Morph + 28 区软组织标定）

| Hero16 全身 48 枚常驻控制器 | Hero16 食指贴腹滑移 + 独立指节旋转 Gizmo |
| :---: | :---: |
| ![Hero16 FullBody ControlRig](Docs/images/wave8_hero_fullbody.png) | ![Hero16 Finger Joint Gizmo](Docs/images/wave8_hero_finger_gizmo.png) |

---

## 核心技术架构（`Plugins/SoftBodyContactDeformer`）

1. **双模统一软组织求解（实时一键切换）**
   - **`MeshToMesh` 模式（默认 · 网格级双向挤压）**：插件内置独立 C++17 求解器（`SoftContactMeshSolver.h`），支持 **Hero16 28 区精确标定** 与 **通用骨骼权重自动 14 扇区 + 三角对自动重构真四边面（MetaHuman 配对率 99.0%）**；手掌/手指/肢体自接触与外部拖拽的球体、圆角立方体、胶囊体在同一套压力分摊、自适应点按/面压核扩散、外圈体积回鼓（Rim Bulge）、保形双边表面张力平滑与四边面防反折（`protect()`）管线内联合求解，保证 `0 NaN`、`0 翻面`、GPU-CPU 误差 `< 0.0005 mm`。
   - **`GpuSdf` 模式（纯 GPU 通用极速）**：基于 `Optimus Deformer Graph`（`/Game/Hero/Deformer/DG_SoftBodyContact`）执行 6 级焊接测地扩散 + 外圈回鼓 + 一环防反折，适合低 CPU 开销的纯外部物体实时挤压。
2. **未变形基线防穿模接触限位与严格表面分离门禁（`SoftContactConstraintSolver.h`）**
   - **零回环振荡架构**：所有外部物体与手部防穿模查询均在 **未变形蒙皮 14 扇区 BVH 基线**（带姿态哈希缓存，静态复用 0 额外蒙皮）上求解，杜绝位移反馈自激振荡（120 帧静态漂移 `0.0000 mm`）。
   - **外部刚体限位**：精确解析三角形最小 SDF、薄肢局部厚度保护（$L_{\text{thin}} \le 0.35\,T$）、连续扫掠子步防隧道穿透、多接触法向投影 + 切向贴面滑移（20 mm 环形滑移完成度 `96.9% ~ 97.9%`）、棱角旋转二分回退与 1 帧即时解锁。
   - **自碰撞手部 Constrained IK / FK 回退**：自动提取每侧手掌/五指/前臂 **64 枚表面极值探针**（零硬编码点号，全骨架通用），单手增量化限位实测 `p95 = 0.185 ms`（MetaHuman）/ `0.203 ms`（Hero16）；配备变形后 0.1 mm 严格表面分离门禁（`strict_surface_gate`，残余穿透 `0.0000 mm`）。
3. **运行时全身 48 枚 ControlRig 风格控制器与完整 3D Gizmo**
   - **18 枚躯干与四肢控制器**（`Root` 地面六边形、骨盆、下脊柱、上胸腔、颈、头、左右锁骨/肩/肘极向/手 IK/膝极向/脚 IK）+ **30 枚独立手指指节环**（左右手各五指 × 3 指节，红左蓝右），全骨架轴向自适应。
   - 控制器与外部 **球体 / 圆角立方体 / 胶囊体** 全部支持完整 **3D 平移 Gizmo（`W`，含三轴、三平面、金色接触法线 `N` 轴、中心自由拖移）** 与 **3D 旋转 Gizmo（`E`，含前后半球明暗区分、屏幕外环与扇形角度预览）**。
4. **macOS 暗色毛玻璃原生 Slate 工作台与 GASP 深灰棚拍环境**
   - 独立可复用深灰三阶世界对齐地格材质（`M_SoftContactStudioFloor`）与中性渐变天空球（`M_SoftContactStudioSky`），保持三点无影雕塑棚拍光（已配置独立 `ForwardShadingPriority`，零告警），并在编辑器未运行状态（`OnConstruction`）即完整呈现角色与初始球体。
   - **极简 macOS Sequoia 风格暗色毛玻璃工作台（`SSoftContactWorkbench`）**：实时 `SBackgroundBlur` 磨砂玻璃 + 外黑内白双层微高光窗边、红黄绿交通灯标题栏、右上角 `268 px` 自适应高度三标签面板（`摆姿 | 外物 | 显示`，零滚动条、视野 ≥ 85%）、Apple System Blue 分段控件、Apple Green 胶囊开关、蓝条白圆滑块、底部键帽浮动栏、点击空白处取消选中与 `Shift+L` 纯净预览。

---

## 环境要求与快速启动

### 环境要求
- **Unreal Engine 5.9**（需启用引擎内置 `MetaHumanCharacter`、`DeformerGraph`、`ComputeFramework` 插件，工程 `.uproject` 已配置好）
- **Visual Studio 2022**（包含“使用 C++ 的游戏开发”与 Windows SDK）
- 支持 DirectX 12 的显卡（测试环境：Windows 11 + RTX 3060）

### 一键编译与运行
1. 克隆仓库到本地（如 `D:\UE59_Projects\SoftBodyContact`）。如 UE 5.9 不在默认安装目录，在根目录 [Paths.cmd](Paths.cmd) 中取消注释并设置 `UE59`。
2. 双击 **[BuildEditor.cmd](BuildEditor.cmd)** 编译 `SoftBodyContactEditor` 与 `SoftBodyContactDeformer` 插件。
3. 直接双击启动任一交互沙盒（首次运行若未编译会自动触发编译）：
   - **[PlayMetaHumanSoftContact.cmd](PlayMetaHumanSoftContact.cmd)** — 官方 UE 5.9 MetaHuman 角色演示（零 `profile.bin`，纯通用骨骼自动 14 扇区）
   - **[PlaySoftContact.cmd](PlaySoftContact.cmd)** — Hero16 标定角色演示（643 骨 + 39 表情 Morph）
   - **[OpenEditor.cmd](OpenEditor.cmd)** — 在 UE 5.9 编辑器中打开工程（打开关卡不运行即可见完整角色与深灰棚拍场景）

---

## 交互说明（支持 macOS 毛玻璃 Slate 面板点击 + 标准 DCC 快捷键）

- **视角操控（最高优先级，全界面统一）**：
  - `Shift + 左键/中键拖拽`（或 `Alt + 中键`）：**1:1 透视精准平移画面**（在 Gizmo / 控制器上方按住 `Shift` 同样优先平移，绝不误拖物体）
  - 空白处 `左键拖拽` / `中键拖拽` / `Alt + 左键`：围绕中心轨道旋转镜头
  - `滚轮` / `Alt + 右键拖拽`：缩放镜头
  - `F` 聚焦当前选中控制器或碰撞体、`R` 一键完整复位镜头（含平移中心与距离）、`4/5/6/7` 切换腰腹/上臂/大腿/全身预设视角
- **3D Gizmo 与 48 枚 ControlRig 控制器**：
  - `W` 切换 **3D 平移 Gizmo**、`E` 切换 **3D 旋转 Gizmo**、`Q` 切换 **局部/世界坐标系**（对所有全身控制器、30 枚手指指节以及外部球体、立方体、胶囊体均生效）
  - `Ctrl + 滚轮` 或 `[` / `]` 或拖动金色 `N` 轴：沿当前接触法线微调压深（拖动任意 Gizmo 时按住 `Ctrl` 进入 `0.1x` 精密微调模式）
  - `B` 切换摆姿模式、顶栏/面板一键显隐常驻控制器、快捷姿势预设（**食指戳腹 / 双指戳臂 / 掌压大腿 / 双手托胸 / 复原站姿**）与手势（**食指 / 双指 / 贴掌 / 握拳 / 张开**）；**左键单击视口空白处**或按 `Esc` 立即取消选中并隐藏 Gizmo
- **防穿模限位、历史与视觉切换**：
  - 右侧面板顶部实时显示当前接触部位与 `d / Lallow mm` 限位进度条，可分别开关 **外物限位 / 自碰限位 / 严格表面门禁 / 腕部微让位** 与设置外物/自碰最大压深上限
  - `Ctrl+Z` / `Ctrl+Y`（`Ctrl+Shift+Z`）支持 64 步撤销/重做，`存A/载A`、`存B/载B` 快速对比两套姿态，`Esc` 取消当前拖拽
  - `L` 收起/展开右侧面板、`Shift+L` 一键纯净预览（隐藏全部 UI/控制器/Gizmo）
  - `G` 纯四边面网格线、`H` 平滑热图、`U` 隐藏施压臂、`V` 碰撞体三态（实体 / 半透 / 隐藏）、`K` 素体与模板材质切换、`C` 挤压总开关、`T` 切换 `MeshToMesh / GpuSdf`、`J` 切换 `SubD1 高模 / 原模`、`Space` 播放自接触动画、`P` 直跳满压帧

---

## 迁移到任意自定义 UE 5.9 角色

1. 将 `Plugins/SoftBodyContactDeformer` 复制到目标 UE 5.9 工程并启用插件（同时启用 `DeformerGraph` 与 `ComputeFramework`）。
2. 为目标 `USkeletalMeshComponent` 挂载 `USoftContactBodyComponent`，并将 Mesh Deformer 指定为 `/Game/Hero/Deformer/DG_SoftBodyContact`（确保角色皮肤材质已勾选 `Used with Mesh Deformer`）。
3. 无需制作 `profile.bin`：插件会自动按标准人形骨骼权重划分为 14 扇区、自动配对重构四边面并加载解剖默认软组织参数（也可开启 `bUseVertexColorMaterial` 用顶点色 R/G/B 自定义逐点硬度、韧性与最大压深上限）。
4. 场景中挂载 `USoftContactColliderComponent`（支持 `Sphere` / `RoundedBox` / `Capsule`）即可自动参与同一套挤压求解与防穿模限位。

---

## 目录结构

```text
SoftBodyContact/
├── SoftBodyContact.uproject
├── Config/                          # UE 5.9 引擎与默认沙盒关卡配置
├── Source/SoftBodyContact/          # 极简主工程模块
├── Plugins/SoftBodyContactDeformer/ # 独立可复用核心插件（C++ + HLSL + Slate UI + Optimus）
├── Content/
│   ├── Hero/                        # DG_SoftBodyContact、GASP 深灰棚拍/通用材质、Hero16 标定与沙盒
│   └── MetaHumanTest/               # 官方 UE 5.9 MetaHuman 迁移验证资产与沙盒
├── Docs/images/                     # 1920×1080 实机验证截图
└── BuildEditor.cmd / Play*.cmd      # 纯 UE 5.9 编译与启动脚本
```
