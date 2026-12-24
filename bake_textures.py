#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Commercial-grade procedural texture baker for ROLLY MOUSE (Sky Archipelago Edition).
Produces high-res Albedo + Tangent Normal maps (PNG) embedded via ld -r -b binary.
"""
import os, math, subprocess
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
from scipy.ndimage import gaussian_filter

ROOT = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(ROOT, "baked_assets")
os.makedirs(OUT, exist_ok=True)

FONT_HEAVY = "/usr/share/fonts/truetype/lato/Lato-Heavy.ttf"
FONT_BLACK = "/usr/share/fonts/truetype/lato/Lato-Black.ttf"
if not os.path.exists(FONT_BLACK):
    FONT_BLACK = FONT_HEAVY

def fbm(h, w, sigmas, weights, seed, wrap=True):
    rng = np.random.default_rng(seed)
    mode = "wrap" if wrap else "nearest"
    acc = np.zeros((h, w), dtype=np.float32)
    for s, wt in zip(sigmas, weights):
        n = gaussian_filter(rng.standard_normal((h, w), dtype=np.float32), sigma=(s, s), mode=mode)
        n /= (float(np.std(n)) + 1e-8)
        acc += n * wt
    return acc

def save_normal(hmap, strength, out_name, downsize=None):
    gy, gx = np.gradient(hmap.astype(np.float32))
    nx = -gx * strength
    ny = -gy * strength
    nz = np.ones_like(hmap, dtype=np.float32)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-12)
    nx *= inv; ny *= inv; nz *= inv
    rgb = np.stack([(nx * 0.5 + 0.5) * 255.0, (ny * 0.5 + 0.5) * 255.0, (nz * 0.5 + 0.5) * 255.0], axis=-1)
    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), "RGB")
    if downsize:
        img = img.resize(downsize, Image.Resampling.LANCZOS)
    img.save(os.path.join(OUT, out_name), optimize=True)
    print("saved", out_name)

def draw_mouse_silhouette(draw, cx, cy, s, fill, cut=None):
    # Ears
    draw.ellipse([cx - 0.92*s, cy - 0.95*s, cx - 0.10*s, cy - 0.15*s], fill=fill)
    draw.ellipse([cx + 0.10*s, cy - 0.95*s, cx + 0.92*s, cy - 0.15*s], fill=fill)
    # Head + cheeks
    draw.ellipse([cx - 0.86*s, cy - 0.48*s, cx + 0.86*s, cy + 0.98*s], fill=fill)
    if cut is not None:
        draw.ellipse([cx - 0.72*s, cy - 0.75*s, cx - 0.30*s, cy - 0.33*s], fill=cut)
        draw.ellipse([cx + 0.30*s, cy - 0.75*s, cx + 0.72*s, cy - 0.33*s], fill=cut)
        draw.ellipse([cx - 0.38*s, cy - 0.06*s, cx - 0.20*s, cy + 0.20*s], fill=cut)
        draw.ellipse([cx + 0.20*s, cy - 0.06*s, cx + 0.38*s, cy + 0.20*s], fill=cut)
        draw.ellipse([cx - 0.24*s, cy + 0.34*s, cx + 0.24*s, cy + 0.66*s], fill=cut)

# ---------------- 1. Cheese face (2048 albedo + 1024 normal) ----------------
def bake_cheese_face():
    S = 2048
    rng = np.random.default_rng(701)
    base_fbm = fbm(S, S, [90, 28, 8], [1.0, 0.55, 0.22], 702)
    fine = fbm(S, S, [2.2], [1.0], 703)
    yy, xx = np.mgrid[0:S, 0:S].astype(np.float32)
    rNorm = np.hypot(xx - S/2, yy - S/2) / (S/2)

    # Base golden Swiss color with radial rim AO
    mott = 0.965 + 0.045 * base_fbm + 0.018 * fine
    edge = 1.0 - 0.14 * np.clip((rNorm - 0.86) / 0.14, 0, 1) ** 1.5
    baseR = np.clip(246 * mott * edge, 0, 255)
    baseG = np.clip(190 * mott * edge, 0, 255)
    baseB = np.clip(78 * mott * (0.97 + 0.05*base_fbm) * edge, 0, 255)

    H = np.zeros((S, S), dtype=np.float32)
    # Place organic non-overlapping holes
    holes = []
    for _ in range(18000):
        if len(holes) >= 80: break
        a = rng.uniform(0, 2*math.pi)
        rr = math.sqrt(rng.uniform(0.03, 0.62)) * (S*0.5)
        cx, cy = S/2 + math.cos(a)*rr, S/2 + math.sin(a)*rr
        if math.hypot(cx - S/2, cy - S/2) < 170 + 30: continue  # leave center stamp clean
        u = rng.random()
        rad = rng.uniform(54, 80) if u < 0.24 else (rng.uniform(34, 52) if u < 0.72 else rng.uniform(27, 34))
        ok = True
        for hx, hy, hr in holes:
            if math.hypot(cx - hx, cy - hy) < (rad + hr) * 1.04 + 12:
                ok = False; break
        if not ok: continue
        holes.append((cx, cy, rad))
        pad = int(rad * 1.35) + 4
        x0, x1 = max(0, int(cx)-pad), min(S, int(cx)+pad)
        y0, y1 = max(0, int(cy)-pad), min(S, int(cy)+pad)
        lx = xx[y0:y1, x0:x1] - cx
        ly = yy[y0:y1, x0:x1] - cy
        th = np.arctan2(ly, lx)
        # Slight organic outline wobble
        wob = 1.0 + 0.045*np.sin(3*th + rng.uniform(0,6.28)) + 0.03*np.cos(5*th + rng.uniform(0,6.28))
        rn = np.hypot(lx, ly) / (rad * wob)
        # Bowl depth profile: smooth cosine-ish concave wall, flat-ish deep center
        t = np.clip(rn, 0.0, 1.0)
        bowl = -np.sqrt(np.maximum(0.0, 1.0 - t*t))
        lip = np.where(rn < 1.0, 0.0, np.exp(-((rn-1.06)/0.07)**2) * 0.12)
        H[y0:y1, x0:x1] += rad * 0.62 * bowl + rad * lip

    # Subtle debossed artisan stamp in center: double thin ring + tiny mouse mark
    stamp_im = Image.new("L", (S, S), 0)
    sd = ImageDraw.Draw(stamp_im)
    sd.ellipse([S/2-168, S/2-168, S/2+168, S/2+168], outline=255, width=7)
    sd.ellipse([S/2-150, S/2-150, S/2+150, S/2+150], outline=255, width=3)
    draw_mouse_silhouette(sd, S/2, S/2-8, 78.0, fill=255)
    stamp = np.asarray(stamp_im, dtype=np.float32) / 255.0
    stamp = gaussian_filter(stamp, sigma=2.0)
    H -= stamp * 5.5

    # Smooth tiny noise on height & compute lighting relief
    Hs = gaussian_filter(H, sigma=1.6)
    gy, gx = np.gradient(Hs)
    # Inner wall directional shading (light from top-left: -x, -y)
    wall = (-gx * 0.55 - gy * 0.65)
    cavity = np.clip(-Hs / 55.0, 0.0, 1.0)
    ao = 1.0 - 0.36 * (cavity ** 0.9)
    shade = np.clip(0.98 + wall * 0.008 - 0.13 * cavity, 0.68, 1.10) * (0.94 + 0.06*ao)
    # Highlight rim on lip: where height rises near hole edge
    rim = np.clip(Hs / (np.abs(Hs)+25.0), -0.2, 0.2)

    albedo = np.zeros((S, S, 3), dtype=np.float32)
    albedo[..., 0] = baseR * (shade * 0.97 + 0.03) + rim * 120
    albedo[..., 1] = baseG * (shade * 0.98 + 0.02) + rim * 90
    albedo[..., 2] = (baseB + 34.0 * cavity) * shade + rim * 40
    # Curd speckles
    spk = (fine > 1.35) * 0.08
    albedo *= (1.0 - spk[..., None])
    Image.fromarray(np.clip(albedo, 0, 255).astype(np.uint8), "RGB").save(
        os.path.join(OUT, "cheese_face.png"), optimize=True)
    save_normal(Hs, 0.42, "cheese_face_n.png", downsize=(1024, 1024))
    print("cheese_face holes:", len(holes))

# ---------------- 2. Cheese label band (2048x1024 albedo + normal) ----------------
def bake_cheese_band():
    W, Hh = 2048, 1024
    yy, xx = np.mgrid[0:Hh, 0:W].astype(np.float32)
    v = yy / Hh
    # Rich cranberry lacquer with curved cylindrical sheen & subtle paper grain
    sheen = 0.78 + 0.32 * np.sin(np.clip(v, 0.03, 0.97) * math.pi) ** 1.2
    grain = fbm(Hh, W, [1.5, 12], [0.35, 0.25], 811, wrap=False)
    # Fine jacquard diamond lattice in low contrast
    diag = ((np.floor((xx + yy) / 38.0) + np.floor((xx - yy) / 38.0)) % 2 == 0).astype(np.float32)
    jacq = 1.0 + 0.022 * (diag - 0.5) + 0.018 * grain

    albedo = np.zeros((Hh, W, 3), dtype=np.float32)
    albedo[..., 0] = 198 * (0.82 + 0.28*np.sin(np.clip(v,0.02,0.98)*math.pi)) * jacq
    albedo[..., 1] = 32 * sheen * jacq
    albedo[..., 2] = 44 * sheen * jacq
    hmap = grain * 0.25

    # Gold foil top & bottom bands (rows in texture space)
    for edgeY in (30, Hh - 70):
        bandRows = (yy >= edgeY) & (yy < edgeY + 40)
        innerHi = (yy >= edgeY + 6) & (yy < edgeY + 11)
        innerLo = (yy >= edgeY + 30) & (yy < edgeY + 34)
        goldGrad = 0.85 + 0.3 * np.cos(((yy - edgeY) / 40.0 - 0.4) * math.pi)
        albedo[..., 0] = np.where(bandRows, 238 * goldGrad, albedo[..., 0])
        albedo[..., 1] = np.where(bandRows, 188 * goldGrad, albedo[..., 1])
        albedo[..., 2] = np.where(bandRows, 76 * goldGrad, albedo[..., 2])
        albedo = np.where(innerHi[..., None], np.array([255, 236, 150]), albedo)
        albedo = np.where(innerLo[..., None], np.array([150, 98, 24]), albedo)
        hmap = np.where(bandRows, 2.2, hmap)
        # Gold beads repeating along x
    for bx in range(24, W, 128):
        for by in (108, Hh - 108):
            d2 = (xx - bx)**2 + (yy - by)**2
            bead = d2 < 13**2
            albedo = np.where(bead[..., None], np.array([244, 198, 92]), albedo)
            hmap = np.where(bead, np.sqrt(np.maximum(0, 13**2 - d2)) * 0.18, hmap)

    base_img = Image.fromarray(np.clip(albedo, 0, 255).astype(np.uint8), "RGB")
    # Draw unwarped quadrants on physical aspect canvas then stretch to 512x1024
    # Physical: quadrant arc ~1.09m wide, band width ~0.35m -> ratio 3.11:1. Canvas 1400 x 450
    CW, CH = 1400, 450
    SS = 2
    for q in range(4):
        qc = Image.new("RGBA", (CW*SS, CH*SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(qc)
        s = SS
        if q % 2 == 0:
            # Drop shadow + stroke + cream letters for ROLLY
            txt = "ROLLY"
            font = ImageFont.truetype(FONT_BLACK, 250*s)
            bbox = d.textbbox((0, 0), txt, font=font, stroke_width=4*s)
            tw, th = bbox[2]-bbox[0], bbox[3]-bbox[1]
            tx = (CW*s - tw)/2 - bbox[0]
            ty = 168*s - th/2 - bbox[1]
            d.text((tx + 7*s, ty + 10*s), txt, font=font, fill=(92, 10, 20, 255), stroke_width=8*s, stroke_fill=(92, 10, 20, 255))
            d.text((tx, ty), txt, font=font, fill=(255, 244, 210, 255), stroke_width=5*s, stroke_fill=(138, 18, 30, 255))
            # Subtitle FROMAGE with wide tracking + flanking gold lines
            sub = "FROMAGE"
            sf = ImageFont.truetype(FONT_HEAVY, 58*s)
            track = 14*s
            widths = [d.textlength(ch, font=sf) for ch in sub]
            tot = sum(widths) + track*(len(sub)-1)
            sx = (CW*s - tot)/2
            sy = 306*s
            for ch, wch in zip(sub, widths):
                d.text((sx, sy), ch, font=sf, fill=(248, 204, 98, 255))
                sx += wch + track
            d.line([(CW*s/2 - tot/2 - 120*s, sy + 30*s), (CW*s/2 - tot/2 - 34*s, sy + 30*s)], fill=(248, 204, 98, 255), width=5*s)
            d.line([(CW*s/2 + tot/2 + 34*s, sy + 30*s), (CW*s/2 + tot/2 + 120*s, sy + 30*s)], fill=(248, 204, 98, 255), width=5*s)
        else:
            # Round cream badge with double gold rim, crimson mouse crest + two gold stars
            cx, cy = CW*s/2, CH*s/2
            rOut = 136*s
            d.ellipse([cx-rOut-6*s, cy-rOut+4*s, cx+rOut-6*s, cy+rOut+12*s], fill=(92, 10, 20, 255))
            d.ellipse([cx-rOut, cy-rOut, cx+rOut, cy+rOut], fill=(250, 238, 206, 255), outline=(236, 188, 74, 255), width=10*s)
            rIn = 116*s
            d.ellipse([cx-rIn, cy-rIn, cx+rIn, cy+rIn], outline=(176, 30, 44, 255), width=4*s)
            draw_mouse_silhouette(d, cx, cy-6*s, 74*s, fill=(184, 24, 38, 255), cut=(250, 238, 206, 255))
            # Pink nose accent inside muzzle cutout
            d.ellipse([cx-8*s, cy+22*s, cx+8*s, cy+34*s], fill=(232, 92, 106, 255))
            # Side gold 5-point stars
            for side in (-1, 1):
                scx = cx + side*235*s
                pts = []
                for k in range(10):
                    ang = -math.pi/2 + k*math.pi/5
                    rr = (34 if k%2==0 else 14)*s
                    pts.append((scx + math.cos(ang)*rr, cy + math.sin(ang)*rr))
                d.polygon(pts, fill=(246, 200, 92, 255))
            # Small "EST" dots above/below? Keep clean
        qc_small = qc.resize((CW, CH), Image.Resampling.LANCZOS)
        qc_stretched = qc_small.resize((512, Hh), Image.Resampling.LANCZOS)
        from PIL import ImageOps
        qc_stretched = ImageOps.mirror(qc_stretched)  # un-mirror glyph orientation on outer cylinder wall
        base_img.paste(qc_stretched, (q*512, 0), qc_stretched)

    base_img.save(os.path.join(OUT, "cheese_band.png"), optimize=True)
    save_normal(hmap, 1.6, "cheese_band_n.png", downsize=(1024, 512))
    lum = np.asarray(base_img.convert("L"), dtype=np.float32)
    lum_s = gaussian_filter(lum, 1.2)
    lgy, lgx = np.gradient(lum_s)
    # Emboss relief where bright cream/gold print sits above crimson lacquer
    emboss = np.clip((lum_s - 120.0) / 100.0, 0.0, 1.0) * 1.8
    Hfull = hmap + emboss
    save_normal(Hfull, 1.35, "cheese_band_n.png", downsize=(1024, 512))
    print("saved cheese_band")

# ---------------- 3. Wood planks (2048 albedo + 1024 normal) & dark wood ----------------
def bake_wood():
    S = 2048
    rng = np.random.default_rng(901)
    planks = 8
    ph = S // planks  # 256px tall per plank -> 0.72m wide on 5.76m V span
    grain_fine = gaussian_filter(rng.standard_normal((S, S), dtype=np.float32), sigma=(1.3, 34.0), mode="wrap")
    grain_fine /= grain_fine.std()
    grain_mid = gaussian_filter(rng.standard_normal((S, S), dtype=np.float32), sigma=(4.5, 85.0), mode="wrap")
    grain_mid /= grain_mid.std()
    ring_noise = fbm(S, S, [14], [1.0], 902)

    yy, xx = np.mgrid[0:S, 0:S].astype(np.float32)
    rowP = (yy // ph).astype(np.int32)
    localV = (yy % ph) / ph  # 0..1 within plank
    # Per-plank random offsets & tints
    pOffset = rng.uniform(0, 1, planks)
    pTint = rng.uniform(0.82, 1.13, planks)
    pWarm = rng.uniform(-1, 1, planks)
    # Ring cathedral pattern along U
    ringPhase = (yy + ring_noise * 26.0 + pOffset[rowP]*180.0) * 0.11
    rings = np.sin(ringPhase) * 0.5 + 0.5
    grainVal = grain_fine * 0.55 + grain_mid * 0.45 + (rings - 0.5) * 0.35

    tint = pTint[rowP]
    warm = pWarm[rowP]
    g = (0.96 + 0.065 * grainVal) * tint
    albedo = np.zeros((S, S, 3), dtype=np.float32)
    albedo[..., 0] = 198 * g + warm * 7
    albedo[..., 1] = 146 * g + warm * 2
    albedo[..., 2] = 98 * g - warm * 5

    # Height map for bevelled plank edges & grain relief
    H = grainVal * 0.45 + (localV - 0.5) * 0.0
    # Long edges at localV ~0 and ~1: V-groove & bevel highlight
    edgeDist = np.minimum(localV, 1.0 - localV) * ph  # px distance to long seam
    groove = np.clip(edgeDist / 3.2, 0, 1)  # 0 at seam, 1 inside
    bevel = np.clip((edgeDist - 3.2) / 10.0, 0, 1)
    H = H - (1 - groove) * 4.5 - (1 - bevel) * 0.9

    # Butt joints (staggered end seams along U) + nail heads
    jointXs = []
    for p in range(planks):
        y0 = p * ph
        jx = int((p * 431 + 260) % S)
        jointXs.append(jx)
        for jj in (jx, (jx + S) % S if jx < 6 else jx):
            pass
        # Seam line (vertical in image = across plank width V)
        for ox in (-1.2, 0, 1.2):
            colx = (jx + int(round(ox))) % S
            albedo[y0:y0+ph, colx] *= 0.48
            H[y0:y0+ph, colx] -= 3.5
        # Highlight right next to joint
        colh = (jx + 3) % S
        albedo[y0:y0+ph, colh] = np.minimum(255, albedo[y0:y0+ph, colh] * 1.12)
        # Nail pairs on each side of joint
        for nxOff in (-24, 24):
            for nyOff in (56, ph - 56):
                cx, cy = (jx + nxOff) % S, y0 + nyOff
                x0, x1 = int(cx)-8, int(cx)+9
                y0n, y1n = int(cy)-8, int(cy)+9
                lx, ly = xx[y0n:y1n, max(0,x0):min(S,x1)] - cx, yy[y0n:y1n, max(0,y0n):min(S,y1n)] - cy
                d2 = lx*lx + ly*ly
                hole = d2 < 25
                albedo[y0n:y1n, max(0,x0):min(S,x1)] = np.where(hole[..., None], np.array([62, 46, 38]), albedo[y0n:y1n, max(0,x0):min(S,x1)])
                H[y0n:y1n, max(0,x0):min(S,x1)] = np.where(hole, H[y0n:y1n, max(0,x0):min(S,x1)] - 2.2, H[y0n:y1n, max(0,x0):min(S,x1)])

    # Darken long groove albedo & add warm bevel highlight line
    darkSeam = groove < 0.98
    albedo = np.where(darkSeam[..., None], albedo * (0.38 + 0.62 * groove[..., None]), albedo)
    hiLine = (edgeDist > 3.5) & (edgeDist < 6.5)
    albedo = np.where(hiLine[..., None], np.minimum(255, albedo * 1.14), albedo)

    Image.fromarray(np.clip(albedo, 0, 255).astype(np.uint8), "RGB").save(os.path.join(OUT, "plank.png"), optimize=True)
    save_normal(H, 1.6, "plank_n.png", downsize=(1024, 1024))

    # Dark walnut wood for beams (1024) reuse style scaled
    S2 = 1024
    gf2 = gaussian_filter(rng.standard_normal((S2, S2), dtype=np.float32), sigma=(1.0, 22.0), mode="wrap")
    gf2 /= gf2.std()
    gm2 = fbm(S2, S2, [18], [1.0], 909)
    yy2, xx2 = np.mgrid[0:S2, 0:S2].astype(np.float32)
    lv2 = (yy2 % 256) / 256.0
    ed2 = np.minimum(lv2, 1.0 - lv2) * 256
    gr2 = np.clip(ed2 / 2.5, 0, 1)
    dg = (0.94 + 0.07 * gf2 + 0.05 * gm2) * (0.55 + 0.45*gr2)
    dArr = np.zeros((S2, S2, 3), dtype=np.float32)
    dArr[..., 0] = 118 * dg; dArr[..., 1] = 70 * dg; dArr[..., 2] = 44 * dg
    Image.fromarray(np.clip(dArr, 0, 255).astype(np.uint8), "RGB").save(os.path.join(OUT, "dark_wood.png"), optimize=True)
    print("saved wood textures")

# ---------------- 4. Cheese rind (1024 albedo + normal) ----------------
def bake_rind():
    S = 1024
    curd1 = fbm(S, S, [4.5], [1.0], 1001)
    curd2 = fbm(S, S, [12], [1.0], 1002)
    macro = fbm(S, S, [40, 90], [1.0, 0.5], 1003)
    H = curd1 * 1.5 + curd2 * 0.5 + macro * 1.4
    g = 0.975 + 0.018*curd1 + 0.025*macro - 0.012*np.clip(curd1, 0.5, 2.5)
    arr = np.zeros((S, S, 3), dtype=np.float32)
    arr[..., 0] = 236 * g
    arr[..., 1] = 184 * g
    arr[..., 2] = 88 * g
    Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGB").save(os.path.join(OUT, "rind.png"), optimize=True)
    save_normal(H * 0.28, 0.85, "rind_n.png")
    print("saved rind")

# ---------------- 5. Icon atlas (1024x512) ----------------
def bake_icons():
    W, Hh = 1024, 512
    S = 4
    # Wood grain background tinted ivory paint
    grain = fbm(512, 1024, [1.2, 26], [1.0], 1101)
    ivory = np.zeros((512, 1024, 3), dtype=np.float32)
    ivory[..., 0] = 238 + grain*5
    ivory[..., 1] = 229 + grain*5
    ivory[..., 2] = 211 + grain*5
    img = Image.fromarray(np.clip(ivory, 0, 255).astype(np.uint8)).resize((W*S, Hh*S), Image.Resampling.BILINEAR)
    d = ImageDraw.Draw(img)

    for panel in (0, 1):
        ox = panel * 512 * S
        pw = 512 * S
        # Navy painted outer frame (42px at 1x)
        ft = 44 * S
        d.rectangle([ox, 0, ox+pw, Hh*S], fill=(34, 82, 130, 255))
        # Wood side highlight on left/top of frame, shadow bottom/right (bevel)
        d.polygon([(ox,0),(ox+pw,0),(ox+pw-ft,ft),(ox+ft,ft),(ox+ft,Hh*S-ft),(ox,Hh*S)], fill=(78, 136, 186, 255))
        d.polygon([(ox+pw,0),(ox+pw,Hh*S),(ox,Hh*S),(ox+ft,Hh*S-ft),(ox+ft,ft),(ox+pw-ft,ft)], fill=(18, 48, 84, 255))
        d.rectangle([ox+ft, ft, ox+pw-ft, Hh*S-ft], fill=(240, 230, 210, 255))
        # Inner bevel highlight inside panel edge
        d.line([(ox+ft, ft), (ox+pw-ft, ft)], fill=(255, 250, 238, 255), width=3*S)
        d.line([(ox+ft, ft), (ox+ft, Hh*S-ft)], fill=(255, 250, 238, 255), width=3*S)
        # Corner brass rivets
        for rx in (ft*0.5, pw-ft*0.5):
            for ry in (ft*0.5, ft*0.5 + Hh*S - ft):
                cx, cy = ox + rx, ry
                rr = 11 * S
                d.ellipse([cx-rr, cy-rr, cx+rr, cy+rr], fill=(142, 96, 32, 255))
                d.ellipse([cx-rr*0.78, cy-rr*0.78, cx+rr*0.78, cy+rr*0.78], fill=(232, 182, 76, 255))
                d.ellipse([cx-rr*0.42, cy-rr*0.46, cx+rr*0.1, cy-rr*0.05], fill=(255, 238, 180, 255))

    # Left: red mouse icon with drop shadow
    ox = 256 * S
    cy = 268 * S
    draw_mouse_silhouette(d, ox + 8*S, cy + 10*S, 128*S, fill=(198, 184, 160, 255))
    draw_mouse_silhouette(d, ox, cy, 128*S, fill=(202, 26, 36, 255), cut=(244, 236, 220, 255))
    d.ellipse([ox-12*S, cy+38*S, ox+12*S, cy+56*S], fill=(202, 26, 36, 255))

    # Right: rich 3D golden cheese wedge (front face + darker side + rind + holes)
    ox2 = 512 * S
    cx, cy = ox2 + 256*S, 262*S
    # Shadow
    d.polygon([(cx-134*S, cy+52*S), (cx+126*S, cy+22*S), (cx+138*S, cy+58*S), (cx-122*S, cy+76*S)], fill=(202, 188, 164, 255))
    # Wedge geometry: top sloped face from left tip (cx-150, cy-20) to right tall back (cx+120, cy-118)
    A = (cx - 150*S, cy - 10*S)
    B = (cx + 122*S, cy - 118*S)
    C = (cx + 122*S, cy + 12*S)
    D = (cx - 150*S, cy + 52*S)
    B2 = (cx + 122*S, cy - 96*S)
    D2 = (cx - 150*S, cy + 74*S)
    # Side extruded face toward bottom-right
    d.polygon([D, C, (C[0]+16*S, C[1]+38*S), (D[0]+16*S, D[1]+38*S)], fill=(208, 138, 30, 255))
    # Rind top-back strip
    d.polygon([B, (B[0]+16*S, B[1]+10*S), (C[0]+16*S, C[1]+38*S), C], fill=(184, 108, 24, 255))
    # Main front face golden gradient approximation via bands
    d.polygon([A, B, C, D], fill=(248, 190, 56, 255))
    d.polygon([A, B, ((A[0]+B[0])/2, (A[1]+B[1])/2)], fill=(255, 210, 92, 255))
    # Crisp holes on wedge face with inner shadow & rim highlight
    for hx, hy, hr in [(-75,-8,16),(-15,8,21),(58,-28,19),(32,32,13),(-60,30,10),(70,4,10)]:
        px, py, pr = cx + hx*S, cy + hy*S, hr*S
        d.ellipse([px-pr, py-pr*0.86, px+pr, py+pr*0.86], fill=(180, 112, 22, 255))
        d.ellipse([px-pr*0.82, py-pr*0.68, px+pr*0.92, py+pr*0.86], fill=(214, 144, 32, 255))
        d.arc([px-pr, py-pr*0.86, px+pr, py+pr*0.86], start=20, end=180, fill=(255, 226, 128, 255), width=2*S)

    img_small = img.resize((W, Hh), Image.Resampling.LANCZOS)
    # Blend subtle wood grain onto inner ivory area so panel isn't flat vector
    arr = np.asarray(img_small).astype(np.float32)
    innerMask = np.zeros((Hh, W), dtype=bool)
    for p in (0, 1):
        innerMask[48:Hh-48, p*512+48:p*512+464] = True
    for c in range(3):
        arr[..., c] = np.where(innerMask, arr[..., c] + grain*4.0, arr[..., c])
    Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)).save(os.path.join(OUT, "icons.png"), optimize=True)

    # Normal map for frame bevels (height from panel border)
    Hn = np.zeros((Hh, W), dtype=np.float32)
    for p in (0, 1):
        ox = p*512
        # Raised frame height
        for k in range(44):
            prof = math.sin(min(1.0, k/8.0)*math.pi/2) * 3.0
            Hn[0:Hh, ox+k] = np.maximum(Hn[0:Hh, ox+k], prof)
            Hn[0:Hh, ox+511-k] = np.maximum(Hn[0:Hh, ox+511-k], prof)
            Hn[k, ox:ox+512] = np.maximum(Hn[k, ox:ox+512], prof)
            Hn[Hh-1-k, ox:ox+512] = np.maximum(Hn[Hh-1-k, ox:ox+512], prof)
    save_normal(gaussian_filter(Hn, 1.5), 2.2, "icons_n.png")
    print("saved icons")

# ---------------- 6. Plush fur (1024 albedo + normal) ----------------
def bake_fur():
    S = 1024
    rng = np.random.default_rng(1201)
    # Tileable soft micro-fiber via layered anisotropic Gaussian noise
    n1 = gaussian_filter(rng.standard_normal((S, S), dtype=np.float32), sigma=(0.7, 2.8), mode="wrap")
    n2 = gaussian_filter(rng.standard_normal((S, S), dtype=np.float32), sigma=(1.8, 6.5), mode="wrap")
    mott = fbm(S, S, [28, 70], [1.0, 0.5], 1202)
    n1 /= n1.std(); n2 /= n2.std()
    H = n1 * 0.55 + n2 * 0.35 + mott * 0.25
    g = 0.975 + 0.016*n1 + 0.012*mott
    arr = np.zeros((S, S, 3), dtype=np.float32)
    arr[..., 0] = 248 * g
    arr[..., 1] = 244 * g
    arr[..., 2] = 238 * g
    Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGB").save(os.path.join(OUT, "fur.png"), optimize=True)
    save_normal(H, 0.85, "fur_n.png")
    print("saved fur")

if __name__ == "__main__":
    bake_cheese_face()
    bake_cheese_band()
    bake_wood()
    bake_rind()
    bake_icons()
    bake_fur()
    # Write header that declares symbols & a name->range lookup implemented in baked_res.cpp
    names = ["cheese_face", "cheese_face_n", "cheese_band", "cheese_band_n", "plank", "plank_n",
             "dark_wood", "rind", "rind_n", "icons", "icons_n", "fur", "fur_n"]
    hdr = ["#pragma once", "#include <cstddef>", "struct BakedResEntry { const char* name; const unsigned char* data; size_t size; };",
           "const BakedResEntry* GetBakedResources(int& outCount);"]
    cpp = ['#include "baked_res.h"', '#include <cstring>', '']
    for n in names:
        cpp.append(f'extern "C" const unsigned char _binary_baked_assets_{n}_png_start[];')
        cpp.append(f'extern "C" const unsigned char _binary_baked_assets_{n}_png_end[];')
    cpp.append('')
    cpp.append('static const BakedResEntry kEntries[] = {')
    for n in names:
        cpp.append(f'    {{ "{n}", _binary_baked_assets_{n}_png_start, (size_t)(_binary_baked_assets_{n}_png_end - _binary_baked_assets_{n}_png_start) }},')
    cpp.append('};')
    cpp.append('const BakedResEntry* GetBakedResources(int& outCount) { outCount = (int)(sizeof(kEntries)/sizeof(kEntries[0])); return kEntries; }')
    open(os.path.join(ROOT, "src", "baked_res.h"), "w").write("\n".join(hdr) + "\n")
    open(os.path.join(ROOT, "src", "baked_res.cpp"), "w").write("\n".join(cpp) + "\n")
    total = sum(os.path.getsize(os.path.join(OUT, n + ".png")) for n in names)
    print(f"Total embedded PNG size: {total/1024/1024:.2f} MB")
