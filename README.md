# 奶酪轮上的小鼠 · ROLLY MOUSE（原生重制版 v3.2）

> 小老鼠踩着 ROLLY 芝士滚轮，在云端群岛赛道上翻滚、蓄力起跳、后空翻与狂热冲刺的 **原生 3D 电脑游戏**。
> 基于 **C++17 + raylib 5.5 + OpenGL 3.3** 开发，非网页、非 HTML 套壳；贴图、法线、中文字体与图标全部内嵌进单个静态 `.exe`，解压即玩、零外部 DLL 依赖。

[![Release](https://img.shields.io/github/v/release/uahz/rolly-mouse?color=ffb020&label=Release)](https://github.com/uahz/rolly-mouse/releases)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-blue)](https://github.com/uahz/rolly-mouse/releases/latest)
[![Engine](https://img.shields.io/badge/raylib-5.5%20%2F%20OpenGL%203.3-black)](https://www.raylib.com/)
[![Language](https://img.shields.io/badge/C%2B%2B-17-00599C)](https://isocpp.org/)
[![License](https://img.shields.io/badge/License-MIT-green)](./LICENSE)

## ⬇️ 直接下载游玩（无需编译）

前往 [**Releases 最新版**](https://github.com/uahz/rolly-mouse/releases/latest) 下载 `RollyMouse-v3.2.0-Windows-x64.zip`（约 17 MB）：

1. 解压整个文件夹到本地任意位置；
2. 双击 `奶酪轮上的小鼠.exe` 即可开始游戏（Windows 10/11 64 位，支持 Intel / AMD 核显与 NVIDIA / AMD 独显）；
3. **打开游戏直接玩**：无需手动把中文输入法切成英文，默认移动鼠标即可转视角，按 `ESC` 随时弹出暂停选项框；
4. 进度与最佳成绩自动保存在本地，**v3.1 旧存档自动兼容继承**，无需联网、无需安装运行库。

---

## 📸 v3.2 实机画面预览（Windows RTX 4060 Laptop 原生实拍）

| 「厨房狂想·黄昏炉火」主坡修复（黑洞与黄立板已根治） | 8 大章选关界面（第 5 章极光冰海峡） |
| :---: | :---: |
| ![黄昏炉火主坡修复](./docs/screenshots/23_mode3_main_ramp_fixed.jpg) | ![第5章选关](./docs/screenshots/25_campaign_select_chapter5.jpg) |
| **第 7 章霓虹加速：护盾 + 滑翔翼展开** | **新玩法：失控巨芝士轮追逐逃亡** |
| ![加速带与滑翔翼](./docs/screenshots/28_level_7_1_boost_glider.jpg) | ![巨轮追逐大逃亡](./docs/screenshots/30_mode5_pursuit_cheese_wheel.jpg) |
| **新主菜单：7 张大卡（世界闯关 32 关 + 6 种独立模式）** | **按 ESC 稳定弹出的 7 项暂停选项框** |
| ![7卡主菜单](./docs/screenshots/24_main_menu_7cards.jpg) | ![ESC暂停菜单](./docs/screenshots/31_pause_menu_esc_open.jpg) |

更多实机图见 [`docs/screenshots/`](./docs/screenshots/) 与压缩包内 `预览截图/`。

---

## ✨ v3.2 重点更新（逐项回应实机反馈）

### 1. 打开游戏直接玩，不用手动切英文输入法
- 游戏窗口聚焦期间，Win32 子类化窗口过程通过 **IMM32 + TSF 双保险**（`ImmAssociateContextEx(hwnd, nullptr, 0)` + `ImmAssociateContext(hwnd, nullptr)`）把中文输入法与游戏窗口分离，并拦截 `WM_INPUTLANGCHANGEREQUEST` 与 `WM_IME_*` 合成/候选窗消息。
- 不管你当前挂着微软拼音还是其他中文输入法，**WASD / Space / Shift / Q / F / ESC 全部直接生效**，绝不弹打字候选框。
- **Alt+Tab 或点去其他窗口时自动恢复原中文输入法**，回到桌面或其他软件照常打中文；切回游戏自动重新隔离（每帧复检防外部工具重新挂接）。

### 2. 默认鼠标转动视角，鼠标中键切换鼠标模式
- **默认即开鼠标视角**：直接移动鼠标转镜头（右移向右看、左移向左看、下移俯视、上移仰视），底层走 **Win32 RawInput 硬件相对位移**（`lLastX/lLastY`），与锁定光标兼容，甩到屏幕边缘也不会卡住，也不回弹。
- **鼠标中键（滚轮按下）一键切换**：在「鼠标视角模式」与「自由光标模式」之间来回切换，单源 latch 读后清零保证**按一次只切一次、绝不连跳**。右上角常驻胶囊显示当前模式；菜单、暂停、胜利、失焦时自动释放光标方便点击。
- 鼠标左键后空翻、鼠标右键狂热冲刺、滚轮缩放镜头全部照常工作；`V` 回正，`←`/`→` 与鼠标同向转视角。

### 3. 「厨房狂想 · 黄昏炉火」（图2 模式卡）地形 BUG 根治
- **主斜坡黑洞**：根因是 `AddRampSolid` 顶面法线 `y` 分量为负，`PushTriIdx` 跟随法线翻转了绕序，导致主坡顶面两个三角形从上方看变成背面被剔除，露出斜坡内部黑裙底。现已修正 `upN` 恒朝上（`ny > 0.98`）并与正面 CCW 绕序一致，顶面木纹完整可见。
- **两侧 1.88m 黄色大三角立板**：根因是黄色漆条底部只传了平底 `yBase`，远端侧板从 `-0.035m` 一直立到坡顶 `1.85m`。已为 `AddRampSolid` 新增 `yBaseZ1` 参数让黄漆条随坡度抬升底面，变成 **4.7cm 等厚斜薄条**紧贴坡缘。

### 4. 热气球不再抽搐，永久固定在原地
- 旧代码每帧在绘制时新建随机数发生器抽气球位置，且**在抽随机数中途做视锥剔除 `continue`**——镜头一转某个气球被剔除，后面所有气球的随机序列当场错位瞬移（这就是“重复抽搐”的真凶），再叠加时间正弦浮动，甚至飘进左上 HUD。
- 现在建关时一次性固定生成 **20 只**热气球（横向 `|x|≥40m` 远离 HUD 与主赛道），绘制时**零随机、零时间漂移、零浮动旋转**。自动化测试验证连续 600 次物理更新 + 随机相位扰动后所有气球位置/缩放/朝向逐字节不变。

### 5. ESC 稳定弹出 7 项暂停选项框
- **根治“按 ESC 暂停框一闪即关”**：旧代码从 `ST_PLAY` 切到 `ST_PAUSE` 时直接 `continue`，**跳过了 `EndDrawing()`（raylib 只在这里 `PollInputEvents()`）**，导致下一帧 `IsKeyPressed(KEY_ESCAPE)` 仍为真，在 `ST_PAUSE` 里又触发一次“继续游戏”把刚弹出的框关掉！叠加中文输入法吞 ESC，表现为“有时不弹、有时闪一下就没”。
- 现改为：**物理按键上升沿单源锁存**（一帧全局只消费一次）+ 0.20~0.25s 冷却防抖 + 聚焦宽限保护 + 所有分支 `continue` 前必走完整 `BeginDrawing()/EndDrawing()`。主菜单忽略 ESC 防误退，游戏内切出窗口自动弹出暂停保护进度。

### 6. 五大新玩法机制 + 两个全新独立模式
| 新机制 | 效果 |
|---|---|
| **泡泡护盾** | 最多叠 2 层透明气泡护罩；重击脱轮或坠落深渊时扣 1 层抵挡（不掉下轮、不计坠落次数），原地拾取点 14s 刷新 |
| **加速带** | 青蓝霓虹箭头垫，滚上瞬间爆发提速至 16.8~21 m/s、轻抬起飞并刷新空中冲刺 |
| **冰面** | 低摩擦冰蓝台面（滑行减速只有木面约 1/9，转弯微漂移）；**冰面上 S 仍是纯刹车，不倒车不转头** |
| **崩塌平台** | 赤陶裂纹砖踩上后红光摇晃预警 0.8s → 碎裂失去支撑 → 3.2s 后自动重建，必须连贯冲过 |
| **滑翔翼** | 拾取装备后，起跳在空中【松开一下 Space 再按住 Space】展开翼面滑翔（下沉仅 2.35 m/s、巡航 12.2~13.8 m/s），带燃料条落地自动回满，`Q` 可收翼后空翻 |

新增独立模式（模式 0~5 共 6 个，主菜单 7 张卡 = 世界闯关 + 6 模式）：
- **模式 4 · 限时秒表狂飙**：头顶倒计时秒表不停扣，**归零自动重新开局**；吃星 `+0.6s`、穿环 `+2.5s`、过检查点 `+5s`（上限 40s），带冰面近道与加速带，拼极限路线！
- **模式 5 · 巨轮追逐大逃亡**：身后一只直径 **5.1 米**的失控巨芝士轮加速追来、横向跟随！被撞即重击脱轮（护盾可挡并把巨轮弹开），利用沿途加速带、护盾和滑翔翼逃出生天。

### 7. 闯关难度加大 & 世界闯关扩到 8 章 × 4 小关 = 32 小关（96 星）

| 大关卡 | 4 个小关卡 | 主题机制 |
|---|---|---|
| 第 1 章 · 晴空原木港 | 起步滚轮 / 路桩小巷 / 栏杆节拍 / 港尾冲刺 | 经典路桩与节拍栏杆（机关速度已上调） |
| 第 2 章 · 机关回廊 | 摆锤走廊 / 旋转扫杆 / 滑块浮桥 / 机关总动员 | 摆锤、扫杆、滑块提速组合 |
| 第 3 章 · 奶酪工坊 | 滚酪坡道 / 弹跳奶酪 / 蒸汽窄梁 / 工坊大逃亡 | 大坡度、弹力奶酪与蒸汽滚酪 |
| 第 4 章 · 暮光星环塔 | 暮光初跃 / 星环航线 / 炉火高塔 / 巅峰奶酪王 | 高空星环与滑翔试飞 |
| 第 5 章 · 极光冰海峡 | 冰原初滑 / 碎冰桥阵 / 冰面扫杆 / 极光狂飙 | 冰面打滑 + 崩塌桥阵 + 加速带 |
| 第 6 章 · 熔心芝士火山 | 熔岩滚酪 / 蒸汽裂谷 / 炽焰坡道 / 火山大喷发 | 高速滚酪潮 + 蒸汽喷口 + 崩塌板 |
| 第 7 章 · 霓虹加速星港 | 霓虹推进 / 星环极速 / 光梭窄桥 / 超新星冲刺 | 多段加速带接力 + 滑翔越谷 + 高速摆锤 |
| 第 8 章 · 奶酪王座碎星殿 | 王座引桥 / 碎星天梯 / 万象机关阵 / 奶酪王座终试 | 全机制终极大混战 |

- **难度上调**：全 32 关摆锤/扫杆/滑块/滚酪速度乘以递增系数（第 8 章最高达 1.82 倍），大宽台补入额外滚酪威胁；自测量化对比前 2 章与第 7~8 章机关平均速度与难度评分。
- **逐关解锁 & 存档兼容**：4-4 通关解锁 5-1，直至 8-4；`SaveData` 在旧字段后追加新栏位，旧 v3.1 二进制存档直接读取继承，不丢进度。
- 保留 v3.1 打磨成果：解析双骨骼腿部 IK、整鼠下压蓄力（60% 压扁）、松手零子步延迟起跳、S 纯刹车、视锥剔除修复、三档画质与电影级法线材质。

---

## 🎮 完整键位表

| 按键 | 功能 | 说明 |
|---|---|---|
| **鼠标移动** | **转动镜头（默认开启）** | 右移向右看、下移俯视；RawInput 相对位移无边缘卡死；约 3s 不动且持续前进时缓慢回正 |
| **鼠标中键（滚轮按下）** | **切换鼠标模式** | 在「鼠标视角模式」与「自由光标模式」间单次切换，右上角胶囊实时提示 |
| 鼠标滚轮 | 镜头远近缩放 | 任何鼠标模式下均可用 |
| `W` | 前进 | 按住加速滚动 |
| `S` | **纯刹车** | 只减速到停，冰面上也一样：不倒车、不掉头、不改航向、不转镜头 |
| `A` / `D` | 转向 | 改变小鼠航向 |
| `←` / `→` | 左右转视角 | 与鼠标视角同方向，松手平滑回正 |
| `V` | 视角回正 | 立即归零鼠标偏航与俯仰偏移，回到小鼠正后方 |
| `C` | 镜头风格 | 切换近景动感 / 远景宽阔两种跟随距离 |
| `Space` 按住 / 松开 | 蓄力 / 起跳 | 整鼠下压蓄力，松开零延迟起跳 |
| 空中松开再按住 `Space` | **展开滑翔翼** | 需已拾取滑翔翼；消耗左下燃料条，`Q` 收翼 |
| `Shift` | 冲刺 | 地面冲刺加速 / 空中向前突进（按 `S` 立即中断冲刺加速） |
| `Q` / 鼠标左键 | 空中后空翻 | 0.58s 后空翻，完美落地获加速奖励与彩纸 |
| `F` / 鼠标右键 | 奶酪狂热 | 奶酪星充能满后释放 4.5 秒高速磁吸冲刺 |
| `E` | 互动 / 爬回 | 失衡脱轮后快速复位 |
| `R` | 检查点重生 | 回到最近检查点（重置崩塌砖） |
| `ESC` / `P` | **暂停菜单** | 稳定弹出/收起 7 项暂停选项框，自动释放光标 |
| `F2` / `F3` | 画质 / FPS | `F2` 极致/均衡/流畅循环；`F3` 开关实时 FPS 胶囊 |
| `F11` / `M` | 全屏 / 静音 | 切换全屏 / 静音 |
| 选关界面 `U` | 全解锁开关 | 临时开启/恢复全部 32 小关自由解锁（方便测试第 5~8 章） |

---

## 🚀 从源码构建

仓库已包含全部 C++ 源码、内嵌头文件、烘焙好的高清贴图 `baked_assets/*.png` 和图标资源。只有 raylib 5.5 静态库需要单独准备。

### 方式 A：一键脚本（推荐）

脚本会自动把 `baked_assets/*.png` 通过 `ld -r -b binary` 嵌入为链接对象，不依赖任何外部资源目录运行。

#### 1) 准备依赖
- **Windows 原生 exe（推荐用 MinGW-w64 交叉编译或 MSYS2 MinGW64）**：
  - 交叉编译器：`x86_64-w64-mingw32-g++`（Debian/Ubuntu：`sudo apt-get install g++-mingw-w64-x86-64-posix`）；
  - raylib 5.5 Windows 预编译静态库：运行 `./scripts/fetch_raylib.sh`，或手动下载官方 `raylib-5.5_win64_mingw-w64.zip` 解压到 `third_party/`；也可用环境变量 `RAYLIB_DIR` 指定。
- **Linux 原生构建（用于自测/回归验证）**：
  - `g++`（支持 C++17）、OpenGL/X11 开发库；
  - raylib 5.5 Linux 静态库：运行 `./scripts/fetch_raylib.sh linux`。

#### 2) 编译命令

```bash
# 交叉编译 Windows 单文件静态 exe（输出 dist/奶酪轮上的小鼠.exe）
./scripts/build_windows_mingw.sh

# 在 Windows 本机 MSYS2 MinGW64 终端内编译（自动使用本机 g++/windres）
./scripts/build_windows_mingw.sh --native

# Linux 原生构建（输出 build_linux/rolly_mouse）
./scripts/build_linux.sh
```

编译参数：`-O2 -std=c++17 -Wno-missing-field-initializers`；Windows 链接 `-mwindows -static -static-libgcc -static-libstdc++` 并链接 `-limm32`（输入法隔离 IMM32/TSF API 所需）。`CMakeLists.txt` 与 `Makefile` 同样已同步 `sys_input.cpp` 与 `imm32` 链接项。

### 方式 B：CMake

支持使用预编译 `libraylib.a`（通过 `-DRAYLIB_DIR=...` 指定）或自动通过 `FetchContent` 拉取 raylib 5.5 源码编译：

```bash
cmake -S . -B build_cmake -DCMAKE_BUILD_TYPE=Release -DRAYLIB_DIR=/path/to/raylib-5.5
cmake --build build_cmake -j
```

也可使用根目录 `Makefile`：`make`（Linux）、`make windows`（MinGW 交叉编译）、`make test`。

---

## ✅ 内置自动化自测、基准跑分与截图工具

```bash
# 1. 全量自动化回归自测（写入当前工作目录 selftest_report.txt，全部通过退出码为 0）
./奶酪轮上的小鼠.exe --selftest
# Linux 无头显示下：
xvfb-run -a -s "-screen 0 1600x900x24" ./build_linux/rolly_mouse --selftest

# 2. 3 个代表性场景 FPS 基准测试（输出 bench_report.txt）
./奶酪轮上的小鼠.exe --bench

# 3. 批量渲染 31 张指定机位实机截图（PNG）到指定目录（含黄昏炉火主坡修复对比图、5-2崩塌冰面、7-1滑翔、限时秒表、巨轮追逐等）
./奶酪轮上的小鼠.exe --shots ./shots_out
```

### v3.2 自测与性能验证
Windows 10/11 真机（NVIDIA GeForce RTX 4060 Laptop，驱动 610.62，OpenGL 3.3，1600×900）与 Linux 交叉验证均已通过，最终发行 exe（17,713,402 字节）自测进程退出码 **0**：

| 验证项目 | 结果 |
|---|---|
| 基础回归 [1]–[6]（松手零延迟、手臂防抽搐、防穿模、41 个独立模式检查点静置、v3.1 回归等） | **ALL PASS** |
| 7A 存档兼容 | v3.1 旧字节偏移不变（272B→488B 尾部补零兼容），32 关与新模式扩展槽读写正常 |
| 7B 黄昏炉火主坡修复 | 主坡顶面 2/2 三角形从上方可见（不被背面剔除），黄色边条远端厚度 0.047m（旧 BUG 1.88m） |
| 7C 热气球固定 | 20 只热气球全部远离近景（横坐标绝对值 ≥40m），600 次 Update + 随机相位扰动后位置/缩放/朝向逐字节不变 |
| 7D 输入法 / ESC / 中键 / 鼠标视角 | 首沿触发、按住不重复、松开无沿、二次按下、失焦抑制、清洁恢复全 1；真机 `ImmGetContext=0`，真实按键 ESC 弹出暂停框、中键弹出模式切换提示 |
| 7E 五大新玩法物理 | 护盾第 3 击脱轮、加速带提速与冷却、崩塌平台 0.8s 摇晃→碎裂→3.2s 重建、冰面 S 末速 0.000m/s 航向偏移 0、滑翔翼滞空 5.12s/61.46m（自由落体 1.12s/10.12m） |
| 7F 难度曲线与关卡数量 | 后 2 章动态机关均速较第 1–2 章 **+40.99%**（1.59→2.24），难度评分均值 **2.62→8.12**，共 **8 章 × 4 = 32 小关 / 96 星**（32 个闯关小关各 3 个检查点 + 独立模式 41 个检查点） |

**Windows RTX 4060 Laptop 跑分（`--bench`，1600×900）**：

| 场景 | 平均 FPS | 1% Low FPS | 平均帧耗时 | 单帧 Draw Call |
|---|---:|---:|---:|---:|
| `Camp_1_1` 起步追踪 | **690.8** | 444.8 | 1.4 ms | 188 |
| `Camp_1_3` 栏杆节拍 | **673.2** | 370.2 | 1.5 ms | 198 |
| `Camp_2_1` 摆锤走廊 | **643.4** | 418.0 | 1.6 ms | 209 |

> 完整原始输出见 [`docs/selftest_report_v3.2.txt`](./docs/selftest_report_v3.2.txt)；下方为本次 Windows 真机实拍预览图。

---

## 🗂️ 目录结构与资源再生成

```text
RollyMouse/
├── src/                     # 全部 C++17 源码与内嵌资源头文件（font_data.h / icon_png.h 等）
│   ├── main.cpp             # 游戏主循环、ESC单源分发、巨轮追逐步进、自测/bench/shots 驱动
│   ├── sys_input.cpp/.h     # v3.2 新增：Win32 窗口子类化、IME/TSF 自动隔离与恢复、RawInput 鼠标、ESC/中键单源锁存
│   ├── player.cpp/.h        # 小鼠骨骼 IK、Verlet 围巾尾巴、蓄力弹簧、护盾/冰面/加速带/崩塌/滑翔翼物理
│   ├── level.cpp/.h         # 32 小关配方生成器（8×4）、6 独立模式、崩塌状态机、固定热气球、等厚斜坡网格
│   ├── materials.cpp/.h     # PBR/法线材质、自定义 shader 与视锥剔除（Frustum）
│   ├── mesh_builder.cpp/.h  # 程序化网格与多关节角色部件构建（含修复后的 AddRampSolid 等厚斜板）
│   ├── textures.cpp/.h      # 贴图上传、烘焙贴图加载与细节纹理
│   ├── ui.cpp/.h            # 7 卡主菜单、8 章选关、特殊模式 HUD、装备芯片、结算与中文排版
│   ├── audio.cpp/.h         # 程序化音效与背景音乐合成
│   └── baked_res.cpp/.h     # ld -r -b binary 嵌入 PNG 的符号映射表
├── baked_assets/            # 13 张烘焙好的 Albedo + Normal PNG（已提交，可直接编译）
├── bake_textures.py         # 可选：程序化重烘焙贴图
├── gen_assets.py            # 可选：重新生成内嵌字体子集 font_data.h / latin_bold_data.h 与 icon.ico
├── icon.rc / icon.ico       # Windows exe 图标资源
├── scripts/                 # 一键构建、raylib 拉取、发布 zip 打包脚本
├── packaging/               # 随发行包附带的《使用说明》与《玩法与设计指南》
└── docs/                    # 实机截图、自测与跑分报告、Release 说明
```

- **修改界面中文或键位提示后**：若新增了汉字字形，运行 `python3 gen_assets.py` 重新生成 `src/font_data.h` 与 `src/latin_bold_data.h`（依赖系统字体 Lato / 文泉驿正黑 / DejaVu 及 `fontTools`），再全量重编。
- **打包发行 zip**：`python3 scripts/package_release.py` 会把 `dist/奶酪轮上的小鼠.exe`、使用说明、玩法指南、`docs/selftest_report_v3.2.txt` 与预览图打包成可直接上传 GitHub Release 的 zip，并生成 `SHA256SUMS.txt`。

---

## 👥 贡献者与开发工具

### 项目作者

- **uahz** —— 游戏策划、关卡与数值设计、真机验收、构建发布与长期维护（[GitHub 主页](https://github.com/uahz)）。

### AI 协作贡献者（按作者要求公开署名）

本项目由作者主导设计与验收，并使用 AI 编程助手协同完成代码实现、缺陷排查、自动化测试与构建脚本：

| 贡献者 | 提供方 | 主要参与内容 |
|---|---|---|
| **Kimi** | [Moonshot AI 月之暗面](https://www.moonshot.cn/) | 游戏功能开发、物理 / 渲染 / 输入法疑难问题排查、32 关自测用例、跨平台构建与打包脚本 |
| **OpenAI Codex** | [OpenAI](https://openai.com/) | 代码实现辅助、重构与工程化改进 |

> 所有 AI 生成内容均经过作者在 Windows 真机（RTX 4060 Laptop）与 Linux 自动化自测中编译、运行和验收；游戏玩法取向、难度数值与最终发布决定由项目作者负责。

### 🛠 使用的编程语言、技术栈与文件编码

- **游戏主体**：C++17（`src/` 下全部玩法、物理、渲染、UI 与音频代码），无脚本运行时、无网页套壳。
- **资源与工具链**：Python 3（中文字体子集化 `gen_assets.py`、贴图烘焙、发布打包）、Bash 与 PowerShell（Linux / Windows 一键构建脚本）。
- **图形与音频**：[raylib 5.5](https://www.raylib.com/) + OpenGL 3.3，自定义 GLSL 着色器、程序化网格 / 贴图 / 音效合成。
- **Windows 系统接口**：Win32 API、Raw Input 相对鼠标输入、IMM32 / TSF 输入法隔离与恢复、GDI 图标资源；MinGW-w64 静态链接为单个 `.exe`，无需安装运行库。
- **构建与分发**：CMake、Make、`x86_64-w64-mingw32-g++` 交叉编译，GitHub Releases 发布。
- **源码与文本编码**：所有 C++ / Python / Markdown / 脚本源文件统一使用 **UTF-8**；随 Windows 发行包附带的 `.txt` 使用 **UTF-8 with BOM**，保证旧版记事本直接打开不乱码。

---

## 📄 许可证与第三方声明

- 游戏源码与原创贴图/关卡/模型代码以 [**MIT License**](./LICENSE) 开源。
- 内置渲染引擎 [raylib 5.5](https://github.com/raysan5/raylib) 采用 zlib/libpng 许可证；内嵌字体子集来源于 Lato、文泉驿正黑（WenQuanYi Zen Hei）、DejaVu Sans，各自遵循其字体许可证。详见 [`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md)。
