# 奶酪轮上的小鼠 · ROLLY MOUSE（商业重制版 v3.1）

> 小老鼠踩着 ROLLY 芝士滚轮，在云端群岛赛道上翻滚、蓄力起跳、后空翻与狂热冲刺的 **原生 3D 电脑游戏**。
> 基于 **C++17 + raylib 5.5 + OpenGL 3.3** 开发，非网页、非 HTML 套壳；贴图、法线、字体与图标全部内嵌进单个静态 `.exe`，解压即玩、零外部 DLL 依赖。

[![Release](https://img.shields.io/github/v/release/uahz/rolly-mouse?color=ffb020&label=Release)](https://github.com/uahz/rolly-mouse/releases)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-blue)](https://github.com/uahz/rolly-mouse/releases/latest)
[![Engine](https://img.shields.io/badge/raylib-5.5%20%2F%20OpenGL%203.3-black)](https://www.raylib.com/)
[![Language](https://img.shields.io/badge/C%2B%2B-17-00599C)](https://isocpp.org/)
[![License](https://img.shields.io/badge/License-MIT-green)](./LICENSE)

## ⬇️ 直接下载游玩（无需编译）

前往 [**Releases 最新版**](https://github.com/uahz/rolly-mouse/releases/latest) 下载 `RollyMouse-v3.1.0-Windows-x64.zip`（约 17.3 MB）：

1. 解压整个文件夹到本地任意位置（请保留文件夹内的全部文件）；
2. 双击 `奶酪轮上的小鼠.exe` 即可开始游戏（Windows 10/11 64 位，支持 Intel / AMD 核显与 NVIDIA / AMD 独显）；
3. 进度与最佳成绩自动保存在本地，无需联网、无需安装运行库。

---

## 📸 实机画面预览

以下全部为 **Windows 真机（RTX 4060 Laptop）原生渲染实拍**，非概念图：

| 起点红白门楼全景（两侧干净无重复关卡） | 闯关跟随视角与 HUD |
| :---: | :---: |
| ![起点门楼全景](./docs/screenshots/01_start_gate.jpg) | ![闯关跟随视角](./docs/screenshots/02_gameplay_hud.jpg) |
| **常态特写：双脚 IK 稳踩轮冠** | **Space 满蓄力：整鼠压扁下压至 60%** |
| ![常态双脚贴轮](./docs/screenshots/03_rest_pose.jpg) | ![满蓄力特写](./docs/screenshots/04_charge_pressdown.jpg) |
| **侧视骑姿：屈膝踩轮与上翘粉尾** | **正面特写：琥珀眼 · 粉内耳 · 红围巾** |
| ![侧视骑姿](./docs/screenshots/05_side_pose.jpg) | ![正面特写](./docs/screenshots/06_hero_front.jpg) |

---

## ✨ 玩法与特色

### 1. 世界闯关模式：4 大关 × 4 小关 = 16 小关（共 48 星）
| 大关卡 | 小关卡（逐关解锁） | 主题机制 |
|---|---|---|
| 第 1 章 · 晴空原木港 | 起步滚轮 / 路桩小巷 / 栏杆节拍 / 港尾冲刺 | 经典路桩、节拍栏杆与基础飞跃 |
| 第 2 章 · 机关回廊 | 摆锤走廊 / 旋转扫杆 / 滑块浮桥 / 机关总动员 | 摆锤、旋转扫杆与横向滑块组合 |
| 第 3 章 · 奶酪工坊 | 滚酪坡道 / 弹跳奶酪 / 蒸汽窄梁 / 工坊大逃亡 | 大坡度、弹力奶酪垫与蒸汽喷发 |
| 第 4 章 · 暮光星环港 | 暮光初跃 / 星环航线 / 炉火高塔 / 巅峰奶酪王 | 高空星环、长缝隙飞跃与终章综合试炼 |

- **三星评价**：通关星 + 金牌计时星 + 奶酪星收集目标星，本地自动存档与逐关解锁；
- **检查点**：全 16 关共 49 个检查点，按 `R` 或坠落（低于最后站立地面 10.5m）即刻安全重生；
- **测试便利**：选关界面按 `U` 可临时开关「全部关卡解锁」，方便试玩与测试后期关卡。

此外还有多模式自由玩法（经典原味模式等），可在主菜单自由切换。

### 2. 原创核心机制
- **Space 整鼠下压蓄力跳**：按住 Space 时整只老鼠像弹簧一样往下压——躯干高度压至 **60%**、横向体积补偿拉宽到 **1.29 倍**，髋部下降约 **13.9cm**、头顶下降约 **28.1cm**，双耳后贴、双掌按向轮侧，双脚始终稳贴弯月轮面；**松开 Space 当帧物理子步零延迟起跳**，并附带拉伸回弹冲量。
- **空中后空翻（`Q` / 鼠标左键）**：离地 0.05 秒后即可释放，0.58 秒完成 360° 后空翻（前段团身抱膝、后段舒展找轮）；平稳落地触发「完美落地」加速奖励与金红粉彩纸特效。推荐在 `4-2 星环航线` 施展。
- **奶酪狂热冲刺（`F` / 鼠标右键）**：每颗奶酪星充能 5%（20 颗满能量），左下角金条实时显示进度；满能量释放后持续 **4.5 秒**，最高速度 `9.2 → 13.4 m/s`、磁力吸星半径 `1.25m → 4.4m`，伴随金色火花尾迹。

### 3. v3.1 骨骼、镜头与操控打磨
- **纯刚体四肢矩阵 + 解析双骨骼腿部 IK**：四肢/头颈/耳朵挂在不带非均匀缩放的刚体矩阵下，彻底消除父矩阵剪切导致的前臂折弯变形；双腿 IK 精确解算膝关节，脚底按圆柱曲率方程贴合轮冠，外八站距清晰落在肚皮外侧。
- **防穿模与尾巴碰撞**：肩挂点位于红围巾下缘以下，圆润粉爪带内嵌指垫；尾巴碰撞圆柱直接取真实滚轮矩阵的轮轴向量，静止呈自然上翘 J 弧，不贴 `ROLLY` 字标、不穿轮面。
- **S 纯刹车、方向键专属转视角**：`S` 只负责刹停（绝不倒车、不掉头、不转镜头）；`←` / `→` 专职左右旋转镜头（松手平滑回正），`V` 立即回正，`C` 切换远近镜头风格。
- **高空视锥剔除修复**：按 raylib `Matrix` 真实内存行向量构造六个裁剪平面（`MatrixMultiply(V, P)`），高空俯冲与镜头拉高时平台、栏杆不再整段消失。
- **三档画质与电影级材质**：高清 Albedo + 切线法线贴图、12-tap 柔和阴影、绒毛轮廓光与远景大气雾；`F2` 在极致 / 均衡 / 流畅三档间循环，`F3` 显示实时 FPS 胶囊。

### 4. 完整键位表

| 按键 | 功能 | 说明 |
|---|---|---|
| `W` | 前进 | 按住加速滚动 |
| `S` | **纯刹车** | 只减速到停，不倒车、不掉头、不改航向、不转镜头 |
| `A` / `D` | 转向 | 改变小鼠航向（不再绑定方向键） |
| `←` / `→` | **转视角** | 左右环绕旋转镜头（约 2.6 rad/s），松手约 0.8s 平滑回正 |
| `V` | 视角回正 | 立即将镜头拉回小鼠正后方 |
| `C` | 镜头远近 | 切换近景动感 / 远景宽阔两种跟随距离 |
| `Space`（按住/松开） | 蓄力 / 起跳 | 按住整鼠下压蓄力，松开零延迟起跳 |
| `Shift` | 冲刺 | 地面冲刺加速 / 空中向前突进（按 `S` 刹车会立即中断冲刺加速） |
| `Q` / 鼠标左键 | 空中后空翻 | 离地后释放，平稳落地获加速奖励 |
| `F` / 鼠标右键 | 奶酪狂热 | 奶酪星充能满后释放 4.5 秒高速磁吸冲刺 |
| `E` | 互动 / 爬回 | 特定机关互动或失衡后快速复位 |
| `R` | 检查点重生 | 立即回到最近检查点 |
| `ESC` / `P` | 暂停菜单 | 暂停、切换设置或返回主菜单 |
| `F2` | 画质档位 | 极致 → 均衡 → 流畅 循环切换 |
| `F3` | FPS 显示 | 开关右下角实时帧率显示 |
| `M` | 静音 | 开关声音 |
| `F11` | 全屏 | 窗口 / 全屏切换 |

---

## 🚀 从源码构建

仓库已包含全部 C++ 源码、内嵌头文件、烘焙好的高清贴图 `baked_assets/*.png`（以及可选的贴图重烘焙脚本）和图标资源。只有 raylib 5.5 静态库需要单独准备。

### 方式 A：一键脚本（推荐）

脚本会自动把 `baked_assets/*.png` 通过 `ld -r -b binary` 嵌入为链接对象，不依赖任何外部资源目录运行。

#### 1) 准备依赖
- **Windows 原生 exe（推荐用 MinGW-w64 交叉编译或 MSYS2 MinGW64）**：
  - 交叉编译器：`x86_64-w64-mingw32-g++`（需 posix 线程模型，Debian/Ubuntu：`sudo apt-get install g++-mingw-w64-x86-64-posix`）；
  - raylib 5.5 Windows 预编译静态库：运行 `./scripts/fetch_raylib.sh`（或手动下载官方 `raylib-5.5_win64_mingw-w64.zip` 解压到 `third_party/`），脚本默认识别 `third_party/raylib-5.5_win64_mingw-w64`，也可用环境变量 `RAYLIB_DIR` 指定其他路径。
- **Linux 原生构建（用于自测/跑图基准）**：
  - `g++`（支持 C++17）、OpenGL/X11 开发库（`libgl1-mesa-dev libx11-dev` 等）；
  - raylib 5.5 Linux 静态库：运行 `./scripts/fetch_raylib.sh linux`，默认识别 `third_party/raylib-5.5_linux_amd64`。

#### 2) 编译命令

```bash
# 交叉编译 Windows 单文件静态 exe（输出 dist/奶酪轮上的小鼠.exe）
./scripts/build_windows_mingw.sh

# 在 Windows 本机 MSYS2 MinGW64 终端内编译（自动使用本机 g++/windres）
./scripts/build_windows_mingw.sh --native

# Linux 原生构建（输出 build_linux/rolly_mouse）
./scripts/build_linux.sh
```

编译参数与线上发布版完全一致：`-O2 -std=c++17 -Wno-missing-field-initializers`，Windows 链接 `-mwindows -static -static-libgcc -static-libstdc++`。

### 方式 B：CMake

支持使用预编译 `libraylib.a`（通过 `-DRAYLIB_DIR=...` 或 `-DCMAKE_PREFIX_PATH=...` 指定）或自动通过 `FetchContent` 拉取 raylib 5.5 源码编译：

```bash
# 使用本地 raylib 5.5 目录（含 include/ 与 lib/libraylib.a）
cmake -S . -B build_cmake -DCMAKE_BUILD_TYPE=Release -DRAYLIB_DIR=/path/to/raylib-5.5
cmake --build build_cmake -j

# 或未安装 raylib 时，自动 FetchContent 拉取 raylib 5.5 源码构建
cmake -S . -B build_cmake -DCMAKE_BUILD_TYPE=Release -DROLLY_FETCH_RAYLIB=ON
cmake --build build_cmake -j
```

也可使用根目录 `Makefile`：`make`（Linux）、`make windows`（MinGW 交叉编译）、`make test`（运行自测）。

---

## ✅ 内置自动化自测、基准跑分与截图工具

程序内置了无头（隐藏窗口）自测与性能/截图命令，不需要写额外测试驱动：

```bash
# 1. 自动化物理/动画/关卡/防穿模/视锥/刹车/IK 回归自测（约 1~3 分钟）
#    结果写入当前工作目录的 selftest_report.txt，全部通过退出码为 0
./build_linux/rolly_mouse --selftest
# 在无显示器的 Linux 服务器上可用：
xvfb-run -a -s "-screen 0 1600x900x24" ./build_linux/rolly_mouse --selftest

# 2. 3 个代表性场景 FPS 基准测试（输出 bench_report.txt）
./奶酪轮上的小鼠.exe --bench

# 3. 批量渲染 22 张指定机位实机截图（PNG）到指定目录
./奶酪轮上的小鼠.exe --shots ./shots_out
```

### v3.1 实机性能（Windows 11 · RTX 4060 Laptop · 1600×900 极致画质）
| 场景 | 平均 FPS | 1% Low | 帧时间 P99 |
|---|---:|---:|---:|
| 起点追逐视角 | **711.3** | 464.9 | 2.0 ms |
| 路桩小巷 | **656.1** | 375.1 | — |
| 摆锤走廊 | **670.2** | 429.0 | — |

v3.1 自测全部通过：240/240 次松手起跳零子步延迟、60Hz 手臂最大单帧步长 0.0993 rad、60/60 防穿模用例残余穿透 0.0000m、16/16 小关几何可跳性与 49/49 检查点安全、高空视锥测试 0/3840 误剔除、`S` 刹车航向变化 0.0000 rad。完整报告见 [`docs/selftest_report_v3.1.txt`](./docs/selftest_report_v3.1.txt)。

---

## 🗂️ 目录结构与资源再生成

```text
RollyMouse/
├── src/                     # 全部 C++17 源码与内嵌资源头文件（font_data.h / icon_png.h 等）
│   ├── main.cpp             # 游戏主循环、物理子步、模式状态机、自测/bench/shots 驱动
│   ├── player.cpp/.h        # 小鼠骨骼矩阵、2-bone IK、Verlet 尾巴/围巾、蓄力弹簧与特技
│   ├── level.cpp/.h         # 16 小关配方生成器、机关、赛道、检查点与背景群岛
│   ├── materials.cpp/.h     # PBR/法线材质、自定义 shader 与视锥剔除（Frustum）
│   ├── mesh_builder.cpp/.h  # 程序化网格与多关节角色部件构建
│   ├── textures.cpp/.h      # 贴图上传、烘焙贴图加载与细节纹理
│   ├── ui.cpp/.h            # 主菜单、选关、HUD、结算、键帽与中文排版
│   ├── audio.cpp/.h         # 程序化音效与背景音乐合成
│   └── baked_res.cpp/.h     # ld -r -b binary 嵌入 PNG 的符号映射表
├── baked_assets/            # 13 张烘焙好的 Albedo + Normal PNG（已提交，可直接编译）
├── bake_textures.py         # 可选：程序化重烘焙贴图（Python + numpy/scipy/Pillow，会重写 baked_res.cpp/.h）
├── gen_assets.py            # 可选：重新生成内嵌字体子集头文件 font_data.h / latin_bold_data.h 与 icon.ico
├── icon.rc / icon.ico       # Windows exe 图标资源
├── scripts/                 # 一键构建、raylib 拉取、发布 zip 打包脚本
├── packaging/               # 随发行包附带的《使用说明》与《玩法与设计指南》
└── docs/                    # 实机截图、自测与跑分报告、Release 说明
```

- **修改界面中文或键位提示后**：若新增了字形，在 `native_game` 同级根目录运行 `python3 gen_assets.py` 重新生成 `src/font_data.h` 与 `src/latin_bold_data.h`（依赖系统字体 Lato / 文泉驿正黑 / DejaVu 及 `fontTools`），再全量重编。
- **想调整贴图纹理**：修改 `bake_textures.py` 后运行 `python3 bake_textures.py`（依赖 `numpy`、`scipy`、`Pillow`），它会重新输出 `baked_assets/*.png` 并同步 `src/baked_res.cpp/.h` 的符号声明，随后重新编译即可。
- **打包发行 zip**：`python3 scripts/package_release.py` 会把 `dist/奶酪轮上的小鼠.exe`（或指定 `--exe` 路径）、使用说明、玩法指南、自测报告与预览图打包成可直接上传 GitHub Release 的 zip。

---

## 📄 许可证与第三方声明

- 游戏源码与原创贴图/关卡/模型代码以 [**MIT License**](./LICENSE) 开源。
- 内置渲染引擎 [raylib 5.5](https://github.com/raysan5/raylib) 采用 zlib/libpng 许可证；内嵌字体子集来源于 Lato、文泉驿正黑（WenQuanYi Zen Hei）、DejaVu Sans，各自遵循其字体许可证。详见 [`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md)。
