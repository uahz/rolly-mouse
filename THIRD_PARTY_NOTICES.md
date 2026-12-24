# Third-Party Notices / 第三方组件声明

Rolly Mouse（奶酪轮上的小鼠）自身代码与原创资源遵循根目录 `LICENSE`（MIT License）。以下第三方组件在编译或运行时内嵌于本项目中，遵循其各自许可证：

## 1. raylib 5.5
- 项目地址：https://github.com/raysan5/raylib
- 作者：Ramon Santamaria (@raysan5) 与贡献者
- 许可证：**zlib/libpng license**
  > This software is provided "as-is", without any express or implied warranty. In no event will the authors be held liable for any damages arising from the use of this software. Permission is granted to anyone to use this software for any purpose, including commercial applications, and to alter it and redistribute it freely, subject to the following restrictions: 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software. 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original software. 3. This notice may not be removed or altered from any source distribution.

## 2. 内嵌字体子集（`src/font_data.h`、`src/latin_bold_data.h`）

游戏运行时通过 raylib `LoadFontFromMemory(".ttf", ...)` 加载内嵌 TTF 字节流（见 `src/ui.cpp`），不依赖系统外部字体文件。字体子集由 `gen_assets.py` 合并以下开源字体的所需字形：

| 字体 | 用途 | 许可证 |
|---|---|---|
| **Lato** (Regular / Heavy) | 拉丁字母与数字标题 | SIL Open Font License 1.1 (https://scripts.sil.org/OFL) |
| **WenQuanYi Zen Hei / 文泉驿正黑** | 中文汉字与部分符号 | GNU GPL v2 with Font Embedding Exception（允许文档/作品内嵌字体而不使整个作品受 GPL 约束；详见文泉驿字体发行包 COPYING 说明） |
| **DejaVu Sans** | 特殊符号兜底 | Bitstream Vera Fonts License + DejaVu 公有领域补充（https://dejavu-fonts.github.io/License.html） |

## 3. 纹理生成辅助（仅开发期脚本，不链接进 exe）
- `bake_textures.py` 使用 NumPy（BSD-3-Clause）、SciPy（BSD-3-Clause）、Pillow（HPND / MIT-CMU）生成程序化贴图与法线贴图；生成的 `baked_assets/*.png` 为项目原创生成内容。
- `gen_assets.py` 使用 `fontTools`（MIT）进行字体子集化与合并。
