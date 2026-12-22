# SoftBodyContact (Unreal Engine 5.9)

面向 **Unreal Engine 5.9** 的原生实时软组织挤压变形插件与双角色交互沙盒工程（**完全原生运行，零 Blender 依赖**）。

在原生 `USkeletalMeshComponent` + **`Optimus Deformer Graph`** 上实现双向 **Mesh-to-Mesh 自接触 + 外部刚体（球体 / 圆角立方体 / 胶囊体）统一软组织挤压**，配备实时 GPU 法线切线重算、纯四边面网格线（Quad Wireframe）一键切换、无影雕塑棚拍光照、全中文可视化控制面板，以及运行时 **ControlRig 风格 FK/IK 摆姿控制器**（含双臂 2-Bone IK、肘极向、手腕三轴、十指独立弯曲与一键「食指戳肚皮」实时交互）。

---

## 实机效果预览（UE 5.9 · RTX 3060 D3D12）

### 1. 官方 MetaHuman 迁移（零离线标定，纯骨骼权重自动 14 扇区 + 自动四边面重构）

| ControlRig 风格 FK/IK 双侧中文面板 + 3D 控制器手柄 | 食指实时戳肚皮特写（16.17 mm 凹坑 + 回鼓） |
| :---: | :---: |
| ![MetaHuman Rig UI](Docs/images/metahuman_rig_ui.png) | ![MetaHuman Finger Poke](Docs/images/metahuman_finger_poke.png) |

| 手压腰腹双向自接触（零波纹丝滑过渡） | 隐臂 + 纯四边面网格线（Quad Wireframe） |
| :---: | :---: |
| ![MetaHuman Hand Press](Docs/images/metahuman_hand_press.png) | ![MetaHuman Quad Wireframe](Docs/images/metahuman_quad_wire.png) |

### 2. Hero16 标定角色同款验证（643 辅助骨 + 39 表情 Morph + 28 区软组织标定）

![Hero16 Rig UI](Docs/images/hero16_rig_ui.png)

---

## 核心技术架构（`Plugins/SoftBodyContactDeformer`）

1. **双模统一软组织求解（实时一键切换）**
   - **`MeshToMesh` 模式（默认 · 网格级双向挤压）**：插件内置独立 C++17 求解器（`SoftContactMeshSolver.h`），支持 **Hero16 28 区精确标定** 与 **通用骨骼权重自动 14 扇区 + 三角对自动重构真四边面（MetaHuman 配对率 99.0%）**；手掌/手指/肢体自接触与外部拖拽的球体、圆角立方体、胶囊体在同一套压力分摊、自适应点按/面压核扩散、外圈体积回鼓（Rim Bulge）、保形双边表面张力平滑与四边面防反折（`protect()`）管线内联合求解，保证 `0 NaN`、`0 翻面`、薄肢背面 `0` 穿透。
   - **`GpuSdf` 模式（纯 GPU 通用极速）**：基于 `Optimus Deformer Graph`（`/Game/Hero/Deformer/DG_SoftBodyContact`）执行 6 级焊接测地扩散 + 外圈回鼓 + 一环防反折，适合低 CPU 开销的纯外部物体实时挤压。
2. **原生 `USkeletalMeshComponent` + `Optimus Deformer Graph`**
   - 经自定义 `UOptimusSoftContactDataInterface` 将焊接后的高精度位移上传至 GPU，与原生骨骼蒙皮、Morph Target 完美叠加，并紧跟 GPU `ComputeNormalsTangents` 实时重算法线与切线，兼容原生动画、光照与材质。
   - 像素级平滑云图热图与 4K 纯四边面边界贴图（零三角对角线，完全跟随 GPU 变形）。
3. **运行时 ControlRig 风格 FK/IK 摆姿（`USoftContactPoseAnimInstance`）**
   - 通用适配 Hero16 与 MetaHuman 骨架：双臂解析 2-Bone IK + 肘部极向量 + 锁骨柔和随动 + 分转骨扭转平滑（防糖纸塌陷）+ 脊柱/手腕 FK + 自动校准掌心向内弯指轴的十指独立弯曲。
   - 内置一键姿势预设：**食指戳肚皮**、**双指戳手臂**、**掌心压大腿**、**复原站姿**，并支持 3D 视口直接点击拖拽控制器手柄实时在身体任意位置戳压。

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
   - **[OpenEditor.cmd](OpenEditor.cmd)** — 在 UE 5.9 编辑器中打开工程

---

## 交互说明（支持全中文可视化面板点击 + 快捷键）

- **左侧面板 · 摆姿控制（ControlRig）**：
  - `B` 开启/关闭摆姿模式、显隐 3D 控制器手柄
  - 一键预设：**食指戳肚皮** / **双指戳手臂** / **掌心压大腿** / **复原站姿**
  - 点击 3D 视口中的亮青/暖橙圆环（或左侧按钮）选中 `左手 IK` / `右手 IK` / `左肘极向` / `右肘极向`，用鼠标直接跟手拖拽，`Shift+滚轮` 或 `W/S` 沿视线前后戳深/抽出
  - 快捷手势（`食指` / `双指` / `贴掌` / `握拳` / `张开`）与手腕三轴、五指独立弯曲、躯干前倾/转身滑条
- **右侧面板 · 视觉、模式与外部挤压物体**：
  - `G` 纯四边面网格线、`H` 平滑热图、`U` 隐藏施压臂、`V` 碰撞体三态（实体 / 半透 / 隐藏）、`K` 素体与模板材质切换、`I/O/M` 面部表情（Hero16）
  - `C` 挤压总开关、`T` 切换 `MeshToMesh / GpuSdf`、`J` 切换 `SubD1 高模 / 原模`
  - `0/1/2/3` 切换无外物 / 球体 / 立方体 / 双物体，配 **压入深度**、**方块旋转**、**操作灵敏度（默认 1.50x）** 实时滑条
- **顶部与底部栏**：
  - `4/5/6/7` 部位预设视角、`R` 复位镜头、`X` 重置物体、`L` 收起/展开面板、`Space` 播放/暂停自接触动画、`P` 直跳满压帧及可拖动动作时间轴
- **鼠标操作**：
  - 左键空白处拖拽旋转镜头；滚轮缩放
  - 左键点中物体/IK 手柄直接拖拽，或右键在任意处直接跟手拖移当前操控对象；`Shift+滚轮` / `W/S` 调深；`Q/E` 旋转方块或手腕

---

## 迁移到任意自定义 UE 5.9 角色

1. 将 `Plugins/SoftBodyContactDeformer` 复制到目标 UE 5.9 工程并启用插件（同时启用 `DeformerGraph` 与 `ComputeFramework`）。
2. 为目标 `USkeletalMeshComponent` 挂载 `USoftContactBodyComponent`，并将 Mesh Deformer 指定为 `/Game/Hero/Deformer/DG_SoftBodyContact`（确保角色皮肤材质已勾选 `Used with Mesh Deformer`）。
3. 无需制作 `profile.bin`：插件会自动按标准人形骨骼权重划分为 14 扇区、自动配对重构四边面并加载解剖默认软组织参数（也可开启 `bUseVertexColorMaterial` 用顶点色 R/G/B 自定义逐点硬度、韧性与最大压深上限）。
4. 场景中挂载 `USoftContactColliderComponent`（支持 `Sphere` / `RoundedBox` / `Capsule`）即可自动参与同一套挤压求解。

---

## 目录结构

```text
SoftBodyContact/
├── SoftBodyContact.uproject
├── Config/                          # UE 5.9 引擎与默认沙盒关卡配置
├── Source/SoftBodyContact/          # 极简主工程模块
├── Plugins/SoftBodyContactDeformer/ # 独立可复用核心插件（C++ + HLSL + Optimus）
├── Content/
│   ├── Hero/                        # DG_SoftBodyContact、通用材质、Hero16 标定与沙盒
│   └── MetaHumanTest/               # 官方 UE 5.9 MetaHuman 迁移验证资产与沙盒
├── Docs/images/                     # 实机验证截图
└── BuildEditor.cmd / Play*.cmd      # 纯 UE 5.9 编译与启动脚本
```
