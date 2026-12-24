#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generates embedded subset TTF + codepoint table (font_data.h) and multi-size icon.ico."""
import os
import glob

ROOT = os.path.dirname(os.path.abspath(__file__))
SRC_DIR = os.path.join(ROOT, "src")

BANK = """
奶酪轮上的小鼠云端原味进化星环特技赛厨房狂想黄昏炉火开始继续重新挑战返回主菜单退出游戏暂停设置
模式选择操作说明按键行走前进掉头往回跑转向蓄力松手起跳跳跃空中冲刺攀爬回轮检查点快速复位
鼠标左键空格手柄方向键确认返回全屏切换静音音量阴影质量高中低辅助防摔开关开启关闭
最佳纪录通关用时摔倒次数收集奶酪星穿过刷新冲刺完成新纪录恭喜胜利再来一局下一关
帧率流畅零延迟起跳物理步进第关进度剩余距离到终点原创延展非原视频画面
第一二三四模式简介经典复刻视频同款赛道模型与手感加上自己创意的丰富机关与收集玩法
高空金色连环航路连续穿环补充空中冲刺挑战极限速度滚落火雨蒸汽弹跳芝士球摆锤横扫欢乐混乱
鸡腿香肠餐盘刀叉蒸汽烤箱炉火奶油焦糖蜂蜜草莓蓝莓蛋糕面包烘焙下午茶野餐
红白方块起点门原木横梁暖光灯泡串铜球麻绳护栏路桩蓝框图标木方块黄低横杆蓝白三条纹栏红白五条纹高栏
黄色腰线浮空木板平台橡木甲板云海温暖正午阳光琥珀色大眼睛红围巾三道白条纹粉色小肉掌
提示按空格蓄力松开起跳按住越久跳得越高注意前方路桩和红球栏架掉进云海会回到最近检查点
靠近奶酪轮自动爬回也可按爬回原地摔倒脱轮滚落后追上去继续冒险太棒了新纪录
设置画质阴影分辨率软阴影距离剔除垂直同步锁定帧率显示帧数调试信息碰撞体线框
音效背景音乐滚轮声风声撞击声吃奶酪穿环检查点胜利音效已静音未静音
你确定了要离开当前进度吗离开继续退出确认取消是的不跳过教程查看帮助关闭
辅助功能镜头距离镜头高度灵敏度鼠标自由视角环视左右偏移自动回正
中国广州玩家时间分数排名第一名二三名金银铜牌奖章奖杯皇冠徽章旗帜终点拱门
风起云涌破空连跃穿环大师滚轮专家绝地反杀稳稳落地完美落地连续跳跃连击倍率加成奖励
左前后右上下东西南北东南西北左上右下左右移动键位自定义恢复默认重置保存已保存读取中
语言简体中文英文界面风格经典原味纯净显示仅保留底部键帽与蓄力圆盘复古像素无
版本号作者独立重制非官方粉丝向作品灵感来源直播片段游戏引擎原生桌面客户端无需联网即点即玩
单文件绿色免安装解压双击直接运行支持手柄键盘鼠标本游戏为原生桌面程序非网页浏览器套壳
警告错误未知失败成功文件读写存档已损坏格式化重建自动保存进度
%

0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ
，。！？、：；（）【】《》「」『』—…·％～“”‘’←→↑↓↖↗↘↙★☆●○◆◇■□▲▼△▽✓✔✕✖
"""

COMMON_HANZI = (
    "的一是不了在人有我他这为之大来以个中上们到说国和地也子时道出而要于就下得可你年生自会那后能对着事其里所去行过家十用发天如然作方成者多日都三小军二无同么经法当起与好看学进种将还分此心前面又定见只主没公从"
    "间工位正动老做身点们长力打如外情前明期本见实因美想任两些下问意相部样原压点立度究始管性化场十文现高特什爱命式术计深变果拉何料被东电已象金利理多入等内出安气最入线志世亲活万且须创历运我极决女解代结处"
    "色切值争活物尽制北记路感器断称题务记非造据则给养效统更益护识准素服全件府标系效千广西史交劳例容量认确愿传精细单反选命需算联策保验答思各指周根广段易节组济友白投效具斗完格并商表需观清界群术据建效"
)

def collect_codepoints():
    cps = set()
    # ASCII printable
    for c in range(0x20, 0x7F):
        cps.add(c)
    for text in (BANK, COMMON_HANZI):
        for ch in text:
            if ord(ch) >= 0x20:
                cps.add(ord(ch))
    for p in glob.glob(os.path.join(SRC_DIR, "*.cpp")) + glob.glob(os.path.join(SRC_DIR, "*.h")):
        if p.endswith("font_data.h"):
            continue
        with open(p, "r", encoding="utf-8", errors="ignore") as f:
            for ch in f.read():
                o = ord(ch)
                if o >= 0x20 and o != 0x7F:
                    cps.add(o)
    return sorted(cps)


def _scale_ttf_upem(font, target_upem):
    from fontTools.pens.transformPen import TransformPen
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    scale = target_upem / font['head'].unitsPerEm
    if abs(scale - 1.0) < 1e-9:
        return font
    glyf = font['glyf']
    hmtx = font['hmtx']
    for name in list(glyf.keys()):
        g = glyf[name]
        if g.numberOfContours != 0:
            g.expand(glyf)
            pen = TTGlyphPen(glyf)
            g.draw(TransformPen(pen, (scale, 0, 0, scale, 0, 0)), glyf)
            glyf[name] = pen.glyph()
        adv, lsb = hmtx[name]
        hmtx[name] = (int(round(adv * scale)), int(round(lsb * scale)))
    font['head'].unitsPerEm = int(target_upem)
    if 'hhea' in font:
        font['hhea'].ascent = int(round(font['hhea'].ascent * scale))
        font['hhea'].descent = int(round(font['hhea'].descent * scale))
        font['hhea'].lineGap = int(round(font['hhea'].lineGap * scale))
    if 'OS/2' in font:
        os2 = font['OS/2']
        os2.sTypoAscender = int(round(os2.sTypoAscender * scale))
        os2.sTypoDescender = int(round(os2.sTypoDescender * scale))
        os2.sTypoLineGap = int(round(os2.sTypoLineGap * scale))
        os2.usWinAscent = int(round(os2.usWinAscent * scale))
        os2.usWinDescent = int(round(os2.usWinDescent * scale))
    if 'post' in font:
        font['post'].underlinePosition = int(round(font['post'].underlinePosition * scale))
        font['post'].underlineThickness = int(round(font['post'].underlineThickness * scale))
    return font


def _write_font_header(out_h, data, cps):
    h = []
    h.append("#pragma once\n#include <cstddef>\n")
    var = "EMBEDDED_FONT" if "font_data.h" in out_h else "LATIN_BOLD"
    h.append(f"static const unsigned int {var}_SIZE = {len(data)};\n")
    h.append(f"static const unsigned char {var}_DATA[] = {{\n")
    for i in range(0, len(data), 24):
        h.append("  " + ",".join(str(b) for b in data[i:i+24]) + ",\n")
    h.append("};\n\n")
    h.append(f"static const int {var}_CP_COUNT = {len(cps)};\n")
    h.append(f"static const int {var}_CODEPOINTS[] = {{\n")
    for i in range(0, len(cps), 20):
        h.append("  " + ",".join(str(c) for c in cps[i:i+20]) + ",\n")
    h.append("};\n")
    with open(out_h, "w", encoding="utf-8") as f:
        f.writelines(h)


def build_font():
    from fontTools.ttLib import TTFont
    from fontTools.subset import Subsetter, Options
    from fontTools.merge import Merger

    cps = set(collect_codepoints())
    KEEP = {'head', 'hhea', 'maxp', 'hmtx', 'cmap', 'loca', 'glyf', 'name', 'post', 'OS/2'}
    opts = Options()
    opts.name_IDs = []
    opts.layout_features = []
    opts.hinting = False

    # Lato Regular for Latin ASCII & punctuation it supports (matches original humanist sans UI)
    f_lat = TTFont('/usr/share/fonts/truetype/lato/Lato-Regular.ttf')
    lat_avail = set(f_lat.getBestCmap().keys())
    lat_cps = set(cp for cp in cps if cp < 0x2000 and cp in lat_avail)
    s1 = Subsetter(options=opts); s1.populate(unicodes=lat_cps); s1.subset(f_lat)
    for tag in list(f_lat.keys()):
        if tag not in KEEP: del f_lat[tag]
    _scale_ttf_upem(f_lat, 1024)
    f_lat.save('/tmp/_f_lat.ttf')

    # WQY Zen Hei (glyf TrueType, UPEM 1024) for CJK & symbols
    f_wqy = TTFont('/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc', fontNumber=0)
    wqy_avail = set(f_wqy.getBestCmap().keys())
    wqy_cps = set(cp for cp in cps if cp not in lat_cps and cp in wqy_avail)
    s2 = Subsetter(options=opts); s2.populate(unicodes=wqy_cps); s2.subset(f_wqy)
    for tag in list(f_wqy.keys()):
        if tag not in KEEP: del f_wqy[tag]
    f_wqy.save('/tmp/_f_wqy.ttf')

    # DejaVuSans fallback for any leftover symbols
    done = lat_cps | wqy_cps
    f_dj = TTFont('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf')
    dj_cps = set(cp for cp in cps if cp not in done and cp in f_dj.getBestCmap())
    s3 = Subsetter(options=opts); s3.populate(unicodes=dj_cps); s3.subset(f_dj)
    for tag in list(f_dj.keys()):
        if tag not in KEEP: del f_dj[tag]
    _scale_ttf_upem(f_dj, 1024)
    f_dj.save('/tmp/_f_dj.ttf')

    parts = ['/tmp/_f_lat.ttf', '/tmp/_f_wqy.ttf']
    if dj_cps:
        parts.append('/tmp/_f_dj.ttf')
    merged = Merger().merge(parts)
    merged.save('/tmp/_merged_raw.ttf')

    final_f = TTFont('/tmp/_merged_raw.ttf')
    opts3 = Options()
    opts3.name_IDs = []
    opts3.layout_features = []
    opts3.hinting = False
    ss = Subsetter(options=opts3)
    ss.populate(unicodes=cps)
    ss.subset(final_f)

    out_ttf = os.path.join(ROOT, "subset_font.ttf")
    final_f.save(out_ttf)
    cmap = final_f.getBestCmap()
    present = sorted([cp for cp in cps if cp in cmap])
    assert ord('W') in present and ord('w') in present and ord('奶') in present, "ASCII/CJK glyph missing!"
    data = open(out_ttf, "rb").read()
    _write_font_header(os.path.join(SRC_DIR, "font_data.h"), data, present)
    print(f"Font merged OK: {len(data)/1024:.1f} KB, {len(present)} codepoints (ASCII + CJK verified)")

    # Separate heavy bold Latin font for crisp ROLLY wheel band texture & big titles
    fb = TTFont('/usr/share/fonts/truetype/lato/Lato-Heavy.ttf')
    ob = Options()
    ob.name_IDs = []
    ob.layout_features = []
    ob.hinting = False
    sb = Subsetter(options=ob)
    sb.populate(unicodes=set(range(32, 127)))
    sb.subset(fb)
    for tag in list(fb.keys()):
        if tag not in KEEP: del fb[tag]
    fb.save('/tmp/_lato_heavy_sub.ttf')
    bdata = open('/tmp/_lato_heavy_sub.ttf', 'rb').read()
    bcps = list(range(32, 127))
    _write_font_header(os.path.join(SRC_DIR, "latin_bold_data.h"), bdata, bcps)
    print(f"Latin bold font OK: {len(bdata)} bytes -> latin_bold_data.h")
def build_icon():
    from PIL import Image, ImageDraw

    S = 256
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Warm rounded-square badge background (deep caramel)
    d.rounded_rectangle([6, 6, S - 6, S - 6], radius=52, fill=(112, 64, 34, 255), outline=(245, 196, 74, 255), width=8)
    # Cheese wheel bottom golden ellipse
    d.ellipse([28, 120, 228, 238], fill=(236, 168, 38, 255), outline=(168, 96, 16, 255), width=5)
    d.rectangle([28, 162, 228, 198], fill=(114, 63, 28, 255))
    d.ellipse([28, 182, 228, 240], fill=(114, 63, 28, 255))
    d.ellipse([28, 106, 228, 200], fill=(248, 192, 52, 255), outline=(176, 108, 22, 255), width=4)
    # Cheese holes on top
    for (hx, hy, r) in [(72, 148, 12), (186, 146, 10), (162, 172, 9), (66, 174, 8)]:
        d.ellipse([hx - r, hy - r * 0.7, hx + r, hy + r * 0.7], fill=(194, 128, 24, 255))
    # Mouse ears (outer cream, inner pink)
    d.ellipse([58, 34, 118, 94], fill=(240, 234, 224, 255), outline=(196, 186, 176, 255), width=3)
    d.ellipse([70, 46, 106, 82], fill=(244, 172, 178, 255))
    d.ellipse([138, 34, 198, 94], fill=(240, 234, 224, 255), outline=(196, 186, 176, 255), width=3)
    d.ellipse([150, 46, 186, 82], fill=(244, 172, 178, 255))
    # Red scarf band behind head
    d.rounded_rectangle([76, 104, 180, 132], radius=12, fill=(214, 34, 40, 255))
    # Mouse head & body
    d.ellipse([84, 62, 172, 138], fill=(242, 237, 228, 255))
    # Amber eyes + pupil + highlight
    for ex in (106, 150):
        d.ellipse([ex - 10, 88, ex + 10, 110], fill=(164, 92, 28, 255))
        d.ellipse([ex - 7, 92, ex + 7, 108], fill=(32, 22, 18, 255))
        d.ellipse([ex - 5, 92, ex + 1, 98], fill=(255, 255, 255, 255))
    # Pink nose
    d.ellipse([120, 112, 136, 124], fill=(238, 132, 142, 255))
    # Tiny scarf tail with stripes
    d.polygon([(166, 114), (200, 124), (192, 152), (160, 136)], fill=(214, 34, 40, 255))
    d.line([(176, 119), (170, 138)], fill=(250, 242, 230, 255), width=4)
    d.line([(186, 123), (180, 143)], fill=(250, 242, 230, 255), width=4)

    ico_path = os.path.join(ROOT, "icon.ico")
    im.save(ico_path, format="ICO", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    with open(os.path.join(ROOT, "icon.rc"), "w", encoding="utf-8") as f:
        f.write('1 ICON "icon.ico"\n')
    im.save(os.path.join(ROOT, "icon_preview.png"))
    print("Icon OK ->", ico_path)


if __name__ == "__main__":
    build_font()
    build_icon()
