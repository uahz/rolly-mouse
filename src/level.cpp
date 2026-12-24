#include "level.h"
#include <map>

namespace {

const Color CHEESE_GOLD = CColor(232, 166, 44);

Color StripeColor(int s) {
    switch (s) {
        case 0: return Pal::YellowPaint;
        case 1: return Pal::BlueStripe;
        case 2: return Pal::RedPaint;
        default: return CColor(255, 255, 255);
    }
}

// Quad facing along outward normal; uRight derived so texture reads correctly from outside
void AddFaceQuad(MeshBuilder& mb, Vector3 center, Vector3 normal, float w, float h, float u0, float v0, float u1, float v1, Color col = CColor(255, 255, 255)) {
    Vector3 up = {0, 1, 0};
    if (std::abs(normal.y) > 0.99f) up = {0, 0, 1};
    Vector3 right = Vector3Normalize(Vector3CrossProduct(up, normal));
    Vector3 up2 = Vector3Normalize(Vector3CrossProduct(normal, right));
    Vector3 bl = Vector3Add(center, Vector3Subtract(Vector3Scale(right, -w * 0.5f), Vector3Scale(up2, h * 0.5f)));
    Vector3 br = Vector3Add(center, Vector3Add(Vector3Scale(right, w * 0.5f), Vector3Scale(up2, -h * 0.5f)));
    Vector3 tr = Vector3Add(center, Vector3Add(Vector3Scale(right, w * 0.5f), Vector3Scale(up2, h * 0.5f)));
    Vector3 tl = Vector3Add(center, Vector3Add(Vector3Scale(right, -w * 0.5f), Vector3Scale(up2, h * 0.5f)));
    Vector3 n = normal;
    mb.AddQuadExplicit(bl, br, tr, tl, n, n, n, n, {u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}, col, col, col, col);
}

// Icon panel flat quad using iconAtlas (kind: 0 mouse u[0..0.5], 1 cheese u[0.5..1])
void AddIconFace(MeshBuilder& mb, Vector3 center, Vector3 normal, float size, int iconIdx) {
    float u0 = (iconIdx == 0) ? 0.0f : 0.5f;
    float u1 = (iconIdx == 0) ? 0.5f : 1.0f;
    AddFaceQuad(mb, center, normal, size, size, u0, 0.0f, u1, 1.0f);
}

void ComputeMeshBounds(const std::vector<Mesh>& ms, Vector3& outCenter, float& outRadius) {
    float minx = 1e9f, miny = 1e9f, minz = 1e9f, maxx = -1e9f, maxy = -1e9f, maxz = -1e9f;
    bool any = false;
    for (auto& m : ms) {
        if (!m.vertices || m.vertexCount <= 0) continue;
        for (int i = 0; i < m.vertexCount; ++i) {
            float x = m.vertices[i * 3], y = m.vertices[i * 3 + 1], z = m.vertices[i * 3 + 2];
            minx = std::min(minx, x); maxx = std::max(maxx, x);
            miny = std::min(miny, y); maxy = std::max(maxy, y);
            minz = std::min(minz, z); maxz = std::max(maxz, z);
            any = true;
        }
    }
    if (!any) { outCenter = {0, 0, 0}; outRadius = 1.0f; return; }
    outCenter = {(minx + maxx) * 0.5f, (miny + maxy) * 0.5f, (minz + maxz) * 0.5f};
    float dx = (maxx - minx) * 0.5f, dy = (maxy - miny) * 0.5f, dz = (maxz - minz) * 0.5f;
    outRadius = std::sqrt(dx * dx + dy * dy + dz * dz);
}

void FreeMeshList(std::vector<Mesh>& ms) {
    for (auto& m : ms) if (m.vaoId != 0 || m.vertices != nullptr) UnloadMesh(m);
    ms.clear();
}

// Catenary curve between two 3D points with given sag
std::vector<Vector3> Catenary(Vector3 a, Vector3 b, float sag, int segs = 16) {
    std::vector<Vector3> pts;
    for (int i = 0; i <= segs; ++i) {
        float t = (float)i / segs;
        Vector3 p = V3Lerp(a, b, t);
        p.y -= sag * 4.0f * t * (1.0f - t);
        pts.push_back(p);
    }
    return pts;
}

// Add string of warm bulbs along curve (wire in dark smooth builder, bulbs in bulb smooth builder, positions stored for halos)
void AddBulbString(MeshBuilder& wireB, MeshBuilder& bulbB, std::vector<Vector3>* halos, Vector3 a, Vector3 b, float sag, float bulbSpacing) {
    auto pts = Catenary(a, b, sag, 20);
    wireB.AddTube(pts, 0.016f, 0.016f, 6, MatrixIdentity(), CColor(38, 30, 26), 1.0f, true);
    float totalLen = 0;
    for (size_t i = 1; i < pts.size(); ++i) totalLen += Vector3Distance(pts[i], pts[i - 1]);
    int nBulbs = std::max(2, (int)(totalLen / bulbSpacing));
    for (int k = 1; k < nBulbs; ++k) {
        float ft = (float)k / nBulbs * (pts.size() - 1);
        int idx = std::min((int)pts.size() - 2, (int)ft);
        float frac = ft - idx;
        Vector3 p = V3Lerp(pts[idx], pts[idx + 1], frac);
        (void)bulbB;
        // Dark socket cap below wire (bulb glass itself is rendered from halos positions with emissive shader)
        wireB.AddCylinderY(0.030f, 0.025f, 0.045f, 8, Xf({p.x, p.y - 0.045f, p.z}), CColor(52, 38, 30));
        Vector3 bp = {p.x, p.y - 0.11f, p.z};
        if (halos) halos->push_back(bp);
    }
}

// Turned dark wooden post with brass ball finial + rope collar (f_15, f_20)
void AddFencePost(MeshBuilder& woodB, MeshBuilder& goldB, MeshBuilder& ropeB, Vector3 base) {
    // Lathe turned post profile
    std::vector<Vector2> prof = {
        {0.0f, 0.0f}, {0.058f, 0.0f}, {0.06f, 0.04f}, {0.044f, 0.08f},
        {0.039f, 0.52f}, {0.052f, 0.56f}, {0.052f, 0.61f}, {0.04f, 0.64f},
        {0.042f, 0.67f}, {0.032f, 0.69f}
    };
    woodB.AddRevolveY(prof, 12, Xf(base), CColor(214, 190, 175), false, 1.0f, false);
    // Brass neck ring & ball finial
    goldB.AddTorus(0.044f, 0.012f, 12, 6, Xf({base.x, base.y + 0.69f, base.z}), Pal::Brass);
    goldB.AddSphere({0.052f, 0.052f, 0.052f}, 12, 9, Xf({base.x, base.y + 0.738f, base.z}), Pal::Brass);
    // Rope wrap around collar at y+0.58
    ropeB.AddTorus(0.05f, 0.015f, 12, 6, Xf({base.x, base.y + 0.575f, base.z}), Pal::RopeTan);
}

// Rope fence along polyline of ground points (each point has ground y) -> posts vertical, ropes sagging
void AddRopeFence(std::vector<RopeSpan>* ropeColliders, MeshBuilder& woodB, MeshBuilder& goldB, MeshBuilder& ropeB, const std::vector<Vector3>& groundPts, float maxPostSpacing = 2.6f) {
    if (groundPts.size() < 2) return;
    std::vector<Vector3> posts;
    for (size_t i = 0; i + 1 < groundPts.size(); ++i) {
        Vector3 a = groundPts[i], b = groundPts[i + 1];
        float len = Vector3Distance(a, b);
        int segs = std::max(1, (int)std::ceil(len / maxPostSpacing));
        for (int s = 0; s < segs; ++s) {
            posts.push_back(V3Lerp(a, b, (float)s / segs));
        }
    }
    posts.push_back(groundPts.back());
    for (auto& p : posts) AddFencePost(woodB, goldB, ropeB, p);
    for (size_t i = 0; i + 1 < posts.size(); ++i) {
        Vector3 a = {posts[i].x, posts[i].y + 0.575f, posts[i].z};
        Vector3 b = {posts[i + 1].x, posts[i + 1].y + 0.575f, posts[i + 1].z};
        float dist = Vector3Distance(a, b);
        float sag = 0.12f + dist * 0.012f;
        auto cpts = Catenary(a, b, sag, 10);
        ropeB.AddTube(cpts, 0.016f, 0.016f, 6, MatrixIdentity(), Pal::RopeTan, 6.0f, true);
        if (ropeColliders) {
            // Split span into collider segments of ~2.6m so groundY & heights stay local
            RopeSpan rs; rs.a = a; rs.b = b; rs.groundY = std::min(posts[i].y, posts[i + 1].y);
            ropeColliders->push_back(rs);
        }
    }
}

void AddBollardGeometry(MeshBuilder& woodB, MeshBuilder& smoothB, MeshBuilder& goldB, float x, float y, float z) {
    // Dark brown turned base plinth (radius ~0.38m)
    std::vector<Vector2> baseProf = {{0, 0}, {0.37f, 0}, {0.38f, 0.045f}, {0.355f, 0.105f}, {0.285f, 0.145f}, {0.0f, 0.148f}};
    woodB.AddRevolveY(baseProf, 28, Xf({x, y, z}), Pal::PostBrown, false, 1.0f);
    // Tapered glossy red post with crisp white middle band (total post to gold collar ~1.50m)
    float y0 = y + 0.11f, yTop = y + 1.48f;
    auto rAt = [&](float yy) { return 0.28f + (0.172f - 0.28f) * ((yy - y0) / (yTop - y0)); };
    auto addConeSeg = [&](float ya, float yb, Color col, float dr) {
        smoothB.AddCylinderY(rAt(ya) + dr, rAt(yb) + dr, yb - ya, 32, Xf({x, ya, z}), col, 1.0f, false, false);
    };
    addConeSeg(y0, y + 0.66f, CColor(202, 22, 27), 0.0f);
    addConeSeg(y + 0.66f, y + 1.04f, CColor(240, 236, 226), 0.003f);
    addConeSeg(y + 1.04f, yTop, CColor(202, 22, 27), 0.0f);
    // Gold collar ring + neck disk
    goldB.AddCylinderY(0.212f, 0.212f, 0.045f, 28, Xf({x, yTop - 0.006f, z}), Pal::Gold);
    goldB.AddTorus(0.214f, 0.034f, 28, 10, Xf({x, yTop + 0.03f, z}), Pal::Gold);
    // Big glossy red ball head (r=0.38 -> top at y+2.29m, matching original f_6 proportions!)
    smoothB.AddSphere({0.38f, 0.38f, 0.38f}, 32, 22, Xf({x, y + 1.91f, z}), CColor(208, 20, 26));
}

void AddIconCrateMeshes(MeshBuilder& blueB, MeshBuilder& iconB, Vector3 baseCenterBottom, float s, int kind, float yaw) {
    // Build around local origin centered (0, s/2, 0), rotate by yaw and translate to bottom position
    Matrix root = Xf(baseCenterBottom, {0, yaw, 0});
    blueB.AddBox({s, s, s}, Xf({0, s * 0.5f, 0}, {0, 0, 0}, {1, 1, 1}, root), Pal::BlueFrame, GRAIN_Y, 0.6f, 0.6f);

    float f = s * 0.5f + 0.006f;
    // kind: 0 mouse on +-Z & cheese on +-X; 1 swapped; 2 all mouse; 3 all cheese
    int zIcon = (kind == 1 || kind == 3) ? 1 : 0;
    int xIcon = (kind == 0 || kind == 2) ? 1 : 0;
    if (kind == 2) xIcon = 0;
    if (kind == 3) { xIcon = 1; zIcon = 1; }

    auto T = [&](Vector3 lp) { return Vector3Transform(lp, root); };
    AddIconFace(iconB, T({0, s * 0.5f, f}), TransformDir({0, 0, 1}, root), s, zIcon);
    AddIconFace(iconB, T({0, s * 0.5f, -f}), TransformDir({0, 0, -1}, root), s, zIcon);
    AddIconFace(iconB, T({f, s * 0.5f, 0}), TransformDir({1, 0, 0}, root), s, xIcon);
    AddIconFace(iconB, T({-f, s * 0.5f, 0}), TransformDir({-1, 0, 0}, root), s, xIcon);
    AddIconFace(iconB, T({0, s + 0.006f, 0}), TransformDir({0, 1, 0}, root), s, zIcon);
}

void AddHurdleStatic(std::vector<Obstacle>& obs, MeshBuilder& redPaintB, MeshBuilder& paintB, MeshBuilder& woodB, MeshBuilder& goldB,
                     float x, float baseY, float z, int kind, float height) {
    Obstacle o;
    o.isStatic = true;
    o.x = x; o.y = baseY; o.z = z;

    if (kind == 0) {
        // Yellow low hurdle: yellow beam + two low dark end blocks
        o.type = OB_HURDLE_YELLOW;
        o.w = 10.4f; o.d = 0.56f; o.h = 0.43f;
        paintB.AddBox({9.6f, 0.26f, 0.28f}, Xf({x, baseY + 0.30f, z}), Pal::YellowPaint, GRAIN_X, 0.2f, 0.5f);
        paintB.AddBox({9.6f, 0.04f, 0.30f}, Xf({x, baseY + 0.435f, z}), ColorScaleF(Pal::YellowPaint, 1.12f), GRAIN_X);
        for (float sx : {-4.95f, 4.95f}) {
            woodB.AddBox({0.50f, 0.43f, 0.56f}, Xf({x + sx, baseY + 0.215f, z}), Pal::DarkWood, GRAIN_Y);
        }
        obs.push_back(o);
    } else if (kind == 1) {
        // Blue-white-blue 3 bands + chunky dark brown end blocks with brass square studs + dark base plank
        o.type = OB_HURDLE_BLUE;
        o.w = 10.9f; o.d = 0.56f; o.h = height;
        float bandH = (height - 0.06f) / 3.0f;
        float yStart = baseY + 0.06f;
        Color cols[3] = {Pal::BlueStripe, CColor(238, 233, 224), Pal::BlueStripe};
        for (int b = 0; b < 3; ++b) {
            paintB.AddBox({9.4f, bandH, 0.26f}, Xf({x, yStart + (b + 0.5f) * bandH, z}), cols[b], GRAIN_X, 0.15f, 1.4f);
        }
        // Base plinth rail
        woodB.AddBox({10.9f, 0.08f, 0.58f}, Xf({x, baseY + 0.04f, z}), Pal::PostBrown, GRAIN_X);
        for (float sx : {-4.98f, 4.98f}) {
            woodB.AddBox({0.56f, o.h, 0.48f}, Xf({x + sx, baseY + o.h * 0.5f, z}), Pal::PostBrown, GRAIN_Y);
            for (float ry : {0.24f, 0.62f}) {
                for (float sz : {0.25f, -0.25f}) {
                    goldB.AddBox({0.10f, 0.10f, 0.035f}, Xf({x + sx, baseY + ry, z + sz}), Pal::Brass, GRAIN_X);
                }
            }
        }
        obs.push_back(o);
    } else {
        // Red-white-red-white-red 5 bands (bottom red, top red) with chunky brown posts, brass rivets and top pegs
        o.type = OB_HURDLE_RED;
        o.w = 10.7f; o.d = 0.58f; o.h = height;
        float baseH = 0.09f;
        float spanH = height - baseH;
        float bandH = spanH / 5.0f;
        for (int b = 0; b < 5; ++b) {
            bool isRed = (b % 2 == 0);
            Color col = isRed ? CColor(255, 255, 255) : Pal::CreamPaint;
            if (isRed) {
                redPaintB.AddBox({9.5f, bandH, 0.30f}, Xf({x, baseY + baseH + (b + 0.5f) * bandH, z}), col, GRAIN_X, 0.12f, 0.8f);
            } else {
                paintB.AddBox({9.5f, bandH, 0.30f}, Xf({x, baseY + baseH + (b + 0.5f) * bandH, z}), col, GRAIN_X, 0.12f, 0.8f);
            }
        }
        woodB.AddBox({10.7f, baseH, 0.62f}, Xf({x, baseY + baseH * 0.5f, z}), Pal::PostBrown, GRAIN_X);
        float postH = height + 0.04f;
        for (float sx : {-5.12f, 5.12f}) {
            woodB.AddBox({0.74f, postH, 0.54f}, Xf({x + sx, baseY + postH * 0.5f, z}), Pal::PostBrown, GRAIN_Y);
            for (float ry : {0.30f, height - 0.32f}) {
                for (float sz : {0.28f, -0.28f}) {
                    goldB.AddBox({0.11f, 0.11f, 0.03f}, Xf({x + sx, baseY + ry, z + sz}), Pal::Brass, GRAIN_X);
                    goldB.AddSphere({0.032f, 0.032f, 0.018f}, 8, 6, Xf({x + sx, baseY + ry, z + sz * 1.08f}), Pal::Gold);
                }
            }
            // Little dark pegs sticking up on top of end posts (signature detail in f_14)
            for (int p = 0; p < 4; ++p) {
                float pz = z - 0.18f + p * 0.12f;
                woodB.AddCylinderY(0.032f, 0.026f, 0.16f, 10, Xf({x + sx, baseY + postH, pz}), CColor(120, 78, 58));
            }
        }
        obs.push_back(o);
    }
}

void AddPlatformStatic(MeshBuilder& plankB, MeshBuilder& woodB, MeshBuilder& paintB, MeshBuilder& paintRedB, const Platform& p) {
    if (p.surfType == 2) return; // crumble platforms drawn dynamically so they can break & rebuild
    // Top plank slab (ice platforms get frosty cyan-blue tint and icy blue belt)
    Color topCol = (p.surfType == 1) ? CColor(164, 232, 255) : CColor(244, 226, 206);
    Matrix topXf = Xf({p.x, p.top - 0.08f, p.z});
    plankB.AddBox({p.w, 0.16f, p.d}, topXf, topCol, GRAIN_X, 1.0f / 7.0f, 1.0f / (8.0f * 0.62f));

    // Dark brown skirt below plank slab
    float skirtH = std::max(0.2f, p.thick - 0.16f);
    woodB.AddBox({p.w - 0.07f, skirtH, p.d - 0.07f}, Xf({p.x, p.top - 0.16f - skirtH * 0.5f, p.z}), CColor(236, 218, 210), GRAIN_Z, 0.15f, 0.5f);

    // Accent stripe belt around skirt upper third (signature yellow belt!)
    if (p.stripe >= 0 && p.stripe <= 2) {
        Color sc = (p.surfType == 1) ? CColor(64, 204, 255) : StripeColor(p.stripe);
        float beltH = 0.15f;
        float beltY = p.top - 0.36f;
        // Four thin outer strips (slightly proud of skirt by 1.2cm) so color stays crisp and avoids top-face overlap
        float hx = (p.w - 0.07f) * 0.5f, hz = (p.d - 0.07f) * 0.5f;
        float stripD = 0.024f;
        paintB.AddBox({p.w - 0.04f, beltH, stripD}, Xf({p.x, beltY, p.z + hz}), sc, GRAIN_X);
        paintB.AddBox({p.w - 0.04f, beltH, stripD}, Xf({p.x, beltY, p.z - hz}), sc, GRAIN_X);
        paintB.AddBox({stripD, beltH, p.d - 0.04f}, Xf({p.x + hx, beltY, p.z}), sc, GRAIN_Z);
        paintB.AddBox({stripD, beltH, p.d - 0.04f}, Xf({p.x - hx, beltY, p.z}), sc, GRAIN_Z);
    }
}


// Peg row along bridge edge (little dark pegs like f_20/f_23 sky bridges)
void AddPegRow(MeshBuilder& woodB, Vector3 start, Vector3 end, float spacing = 0.38f, float h = 0.36f) {
    float len = Vector3Distance(start, end);
    int n = std::max(1, (int)(len / spacing));
    for (int i = 0; i <= n; ++i) {
        Vector3 p = V3Lerp(start, end, (float)i / n);
        woodB.AddCylinderY(0.034f, 0.03f, h, 8, Xf(p), CColor(160, 124, 105));
    }
}

// Long decorative sky bridge (may be rotated by yaw around Y)
// Giant floating Swiss cheese wheel islands with miniature piers & pennants (pure scenery, no collision)
template <typename BuilderFn>
static void AddFloatingCheeseArchipelago(int seedMode, float trackTopY, float finishZ, BuilderFn B) {
    Rng rng(7700 + seedMode * 131);
    float minZ = std::min(finishZ, -160.0f);
    int nIslands = 22;
    for (int i = 0; i < nIslands; ++i) {
        float side = (i % 2 == 0) ? -1.0f : 1.0f;
        float x = side * rng.Range(165.0f, 300.0f); // far background horizon, never flanking the track
        float z = Lerpf(10.0f, minZ - 30.0f, (float)i / (nIslands - 1)) + rng.Range(-12.0f, 12.0f);
        float topY = trackTopY - rng.Range(34.0f, 62.0f); // well below track plane
        float R = rng.Range(15.0f, 30.0f);
        float thick = rng.Range(3.2f, 6.5f);
        Matrix root = Xf({x, topY, z}, {rng.Range(-0.08f, 0.08f), rng.Range(0, 6.28f), rng.Range(-0.08f, 0.08f)});
        // Giant aged-cheese islands: golden satin rind body, Swiss faces, rounded rind collar lips (no stretched tiny label)
        float uRep = std::max(4.0f, std::round(6.2831853f * R / 2.2f));
        B(z, M_CHEESE_FACE).AddCylinderY(R * 0.962f, R * 0.962f, 0.3f, 48, MatMulSeq(MatrixTranslate(0, thick * 0.5f - 0.3f, 0), root), CColor(255, 252, 244), 1.0f, true, false);
        B(z, M_CHEESE_FACE).AddCylinderY(R * 0.962f, R * 0.962f, 0.3f, 48, MatMulSeq(MatrixTranslate(0, -thick * 0.5f, 0), root), CColor(245, 238, 230), 1.0f, false, true);
        B(z, M_RIND).AddCylinderY(R, R, thick - 0.6f, 48, MatMulSeq(MatrixTranslate(0, -thick * 0.5f + 0.3f, 0), root), CColor(255, 255, 255), uRep, false, false);
        B(z, M_RIND).AddCylinderY(R * 1.006f, R * 1.002f, 0.55f, 48, MatMulSeq(MatrixTranslate(0, thick * 0.5f - 0.58f, 0), root), CColor(255, 255, 255), uRep, true, false);
        B(z, M_RIND).AddCylinderY(R * 1.002f, R * 1.006f, 0.55f, 48, MatMulSeq(MatrixTranslate(0, -thick * 0.5f + 0.03f, 0), root), CColor(255, 255, 255), uRep, false, true);
    }
}

void AddSkyBridge(MeshBuilder& woodB, MeshBuilder& plankB, MeshBuilder& iconB, MeshBuilder& paintB, Vector3 center, float length, float width, float yaw, bool withIcons, bool withPegs, bool withLights, std::vector<Vector3>* halos) {
    Matrix root = Xf(center, {0, yaw, 0});
    // Main reddish-brown beam body
    woodB.AddBox({width, 0.42f, length}, Xf({0, -0.21f, 0}, {0, 0, 0}, {1, 1, 1}, root), CColor(212, 148, 122), GRAIN_Z, 1.0f / 7.0f, 0.3f);
    // Top plank surface slightly proud in lighter reddish wood
    plankB.AddBox({width - 0.06f, 0.07f, length}, Xf({0, 0.02f, 0}, {0, 0, 0}, {1, 1, 1}, root), CColor(205, 136, 102), GRAIN_Z, 1.0f / 7.0f, 0.25f);

    if (withPegs) {
        Vector3 s0 = Vector3Transform({-width * 0.5f + 0.16f, 0.05f, -length * 0.5f}, root);
        Vector3 s1 = Vector3Transform({-width * 0.5f + 0.16f, 0.05f, length * 0.5f}, root);
        AddPegRow(woodB, s0, s1, 1.85f, 0.34f);
        Vector3 r0 = Vector3Transform({width * 0.5f - 0.16f, 0.05f, -length * 0.5f}, root);
        Vector3 r1 = Vector3Transform({width * 0.5f - 0.16f, 0.05f, length * 0.5f}, root);
        AddPegRow(woodB, r0, r1, 1.85f, 0.34f);
    }
    if (withIcons) {
        // Row of square blue icon signs hanging on both sides of bridge apron (signature in f_16-f_29!)
        int nSigns = (int)(length / 1.35f);
        for (int i = 0; i < nSigns; ++i) {
            if (i != 0 && i != nSigns - 1) continue; // sparse end signs only; clean apron in between like f_6/f_23
            float lz = -length * 0.5f + 0.8f + i * 1.35f;
            for (int side : {-1, 1}) {
                Vector3 lp = {side * (width * 0.5f + 0.03f), -0.42f, lz};
                Vector3 wc = Vector3Transform(lp, root);
                Vector3 wn = TransformDir({(float)side, 0, 0}, root);
                // Blue frame box behind sign
                paintB.AddBox({0.10f, 0.92f, 0.92f}, Xf(wc, {0, yaw, 0}), Pal::BlueFrame, GRAIN_Y);
                int iconIdx = ((i + (side > 0 ? 0 : 1)) % 3 == 2) ? 1 : 0;
                AddIconFace(iconB, Vector3Add(wc, Vector3Scale(wn, 0.055f)), wn, 0.88f, iconIdx);
            }
        }
    }
    // Clean colored side waist stripe (yellow / blue / red as in f_23) instead of dense sign teeth
    {
        int pick = ((int)std::abs((int)(center.z * 0.13f + center.x * 0.07f))) % 3;
        Color bandCol = (pick == 0) ? CColor(232, 182, 34) : (pick == 1) ? CColor(36, 96, 176) : CColor(192, 42, 42);
        for (int side : {-1, 1}) {
            Vector3 lp = {side * (width * 0.5f + 0.012f), -0.21f, 0.0f};
            Vector3 wc = Vector3Transform(lp, root);
            paintB.AddBox({0.03f, 0.15f, length - 0.08f}, Xf(wc, {0, yaw, 0}), bandCol, GRAIN_Y);
        }
    }
    if (withLights) {
        // Thin tall poles + sagging string lights along bridge
        Vector3 prevTop = {0, 0, 0};
        bool first = true;
        for (float lz = -length * 0.5f + 1.0f; lz <= length * 0.5f - 0.5f; lz += 7.5f) {
            Vector3 pb = Vector3Transform({width * 0.5f - 0.1f, 0, lz}, root);
            woodB.AddCylinderY(0.04f, 0.03f, 1.75f, 8, Xf(pb), CColor(90, 62, 50));
            Vector3 pt = {pb.x, pb.y + 1.72f, pb.z};
            if (!first) {
                AddBulbString(woodB, woodB, halos, prevTop, pt, 0.35f, 0.9f);
            }
            prevTop = pt;
            first = false;
        }
    }
}

void AddStartGate(MeshBuilder& redB, MeshBuilder& paintB, MeshBuilder& woodB, MeshBuilder& goldB, MeshBuilder& ropeB, std::vector<SolidBox>& solids, std::vector<Vector3>* halos, float z, float baseY, bool isFinish) {
    float cubeS = isFinish ? 0.88f : 0.80f;
    int nCubes = isFinish ? 7 : 6;
    float xPos = isFinish ? 5.3f : 2.80f;
    Rng rng(1001);

    for (int side : {-1, 1}) {
        float px = side * xPos;
        for (int k = 0; k < nCubes; ++k) {
            bool redCube = (k % 2 == 0); // bottom red, top cream (8 cubes: k=7 cream; 7 cubes: k=6 red for finish)
            float cy = baseY + (k + 0.5f) * cubeS;
            float jx = rng.Range(-0.018f, 0.018f);
            float jz = rng.Range(-0.018f, 0.018f);
            float jyaw = rng.Range(-0.028f, 0.028f);
            if (redCube) redB.AddBox({cubeS, cubeS, cubeS}, Xf({px + jx, cy, z + jz}, {0, jyaw, 0}), CColor(255, 255, 255), GRAIN_Y, 1.0f / cubeS, 1.0f / cubeS);
            else paintB.AddBox({cubeS, cubeS, cubeS}, Xf({px + jx, cy, z + jz}, {0, jyaw, 0}), Pal::CreamPaint, GRAIN_Y, 1.0f / cubeS, 1.0f / cubeS);
        }
        float topY = baseY + nCubes * cubeS;
        // Timber cap plate & brass finial collar
        woodB.AddBox({cubeS + 0.16f, 0.14f, cubeS + 0.16f}, Xf({px, topY + 0.07f, z}), CColor(190, 142, 106), GRAIN_X);
        // Solid collider for pillar tower
        SolidBox sb = {px - cubeS * 0.5f - 0.02f, px + cubeS * 0.5f + 0.02f, baseY, topY + 0.4f, z - cubeS * 0.5f - 0.02f, z + cubeS * 0.5f + 0.02f};
        solids.push_back(sb);

        // Side poles further out for diagonal string lights
        for (float oz : {-7.0f, 4.8f}) {
            Vector3 poleBase = {side * 11.6f, baseY, z + oz};
            woodB.AddCylinderY(0.075f, 0.06f, 3.30f, 12, Xf(poleBase), Pal::PostBrown);
            goldB.AddSphere({0.085f, 0.085f, 0.085f}, 12, 8, Xf({poleBase.x, poleBase.y + 4.58f, poleBase.z}), Pal::Brass);
            // Diagonal catenary light string from top pillar corner to side pole top
            Vector3 from = {px + side * 0.35f, topY + 0.15f, z};
            Vector3 to = {poleBase.x, poleBase.y + 3.25f, poleBase.z};
            AddBulbString(woodB, paintB, halos, from, to, 0.55f, 0.85f);
            // Note: bulbs were added to paintB (non-emissive white) -> instead add glowing bulbs separately via halos; wire in woodB
        }

        // String lights down outer sides of start gate to ground-side poles for framing (f_0.5)
    }

    float beamY = baseY + nCubes * cubeS + 0.14f + 0.23f;
    float span = xPos * 2.0f + 2.2f;
    // Chunky natural timber lintel
    woodB.AddBox({span, 0.46f, 0.50f}, Xf({0, beamY, z}), CColor(205, 162, 124), GRAIN_X, 0.25f, 1.0f);
    // Decorative golden star finials on lintel ends
    goldB.AddSphere({0.14f, 0.14f, 0.14f}, 12, 8, Xf({-xPos - 0.9f, beamY + 0.3f, z}), Pal::Gold);
    goldB.AddSphere({0.14f, 0.14f, 0.14f}, 12, 8, Xf({xPos + 0.9f, beamY + 0.3f, z}), Pal::Gold);

    // Central warm bulb garland hanging under lintel
    // Use dedicated glowing bulbs in separate mesh (emissive) -> store halos + draw bulbs dynamically from bulbPositions
    std::vector<Vector3> curve = Catenary({-xPos - 0.6f, beamY - 0.24f, z}, {xPos + 0.6f, beamY - 0.24f, z}, 0.85f, 24);
    ropeB.AddTube(curve, 0.016f, 0.016f, 6, MatrixIdentity(), CColor(46, 34, 28), 1.0f, true);
    int nB = 15;
    for (int i = 1; i < nB; ++i) {
        float t = (float)i / nB;
        Vector3 p = V3Lerp(curve.front(), curve.back(), t);
        p.y -= 0.85f * 4.0f * t * (1.0f - t);
        Vector3 bulbP = {p.x, p.y - 0.11f, p.z};
        goldB.AddCylinderY(0.032f, 0.026f, 0.055f, 8, Xf({p.x, p.y - 0.055f, p.z}), CColor(70, 48, 32));
        halos->push_back(bulbP);
    }

    if (isFinish) {
        // Festive pennant flags strung from finish arch ends diagonally outward
        for (int side : {-1, 1}) {
            Vector3 a = {side * (xPos - 0.2f), beamY - 0.1f, z};
            Vector3 b = {side * 12.0f, baseY + 3.6f, z - 2.5f};
            woodB.AddCylinderY(0.06f, 0.05f, 3.6f, 10, Xf({b.x, baseY, b.z}), Pal::PostBrown);
            auto pts = Catenary(a, b, 0.5f, 16);
            ropeB.AddTube(pts, 0.014f, 0.014f, 5, MatrixIdentity(), Pal::RopeTan);
            // Triangle pennant flags along curve
            for (int i = 1; i < 15; ++i) {
                Vector3 p = pts[i * 16 / 16 < (int)pts.size() ? (i * (int)pts.size() / 16) : (int)pts.size() - 1];
                Color fc = (i % 2 == 0) ? Pal::RedPaint : Pal::YellowPaint;
                Vector3 p0 = {p.x - 0.18f, p.y, p.z}, p1 = {p.x + 0.18f, p.y, p.z}, p2 = {p.x, p.y - 0.36f, p.z};
                Vector3 n = {0, 0, 1};
                uint32_t i0 = paintB.AddVert(p0, n, 0, 0, fc);
                uint32_t i1 = paintB.AddVert(p1, n, 1, 0, fc);
                uint32_t i2 = paintB.AddVert(p2, n, 0.5f, 1, fc);
                paintB.PushTriIdx(i0, i1, i2);
            }
        }
    }
}

} // namespace

void BuildCheeseWheelMeshes(float s, std::vector<Mesh> outParts[3]) {
    float R = WHEEL_R * s;
    Matrix axR = MatrixRotateZ(-PI_F * 0.5f);
    Matrix axL = MatrixRotateZ(PI_F * 0.5f);
    // Wide cranberry wrapper covers ~80% of wheel width; slim rounded gold rind lips frame it
    float bandHalf = WHEEL_W * 0.40f * s;
    float yEnd = WHEEL_W * 0.5f * s;

    // [0] Golden Swiss cheese end caps (recessed inside raised rind lip)
    {
        MeshBuilder mb;
        float faceR = R * 0.950f;
        float xOff = yEnd - 0.004f * s;
        mb.AddCylinderY(faceR, faceR, 0.002f, 96, MatMulSeq(MatrixTranslate(0, xOff - 0.002f, 0), axR), CColor(255, 255, 255), 1.0f, true, false);
        mb.AddCylinderY(faceR, faceR, 0.002f, 96, MatMulSeq(MatrixTranslate(0, xOff - 0.002f, 0), axL), CColor(255, 255, 255), 1.0f, true, false);
        outParts[0] = mb.BuildMeshes();
    }
    // [1] Wide flush cranberry ROLLY wrapper band
    {
        MeshBuilder mb;
        float bandR = R * 0.988f;
        mb.AddCylinderY(bandR, bandR, bandHalf * 2.0f, 112, MatMulSeq(MatrixTranslate(0, -bandHalf, 0), axR), CColor(255, 255, 255), 1.0f, false, false);
        outParts[1] = mb.BuildMeshes();
    }
    // [2] Slim rounded satin golden rind collar rims
    {
        MeshBuilder mb;
        std::vector<Vector2> prof = {
            {R * 0.986f, bandHalf - 0.002f * s},
            {R * 1.000f, bandHalf + 0.006f * s},
            {R * 1.004f, bandHalf + 0.018f * s},
            {R * 1.004f, yEnd - 0.016f * s},
            {R * 0.998f, yEnd - 0.004f * s},
            {R * 0.982f, yEnd + 0.001f * s},
            {R * 0.956f, yEnd - 0.001f * s},
            {R * 0.950f, yEnd - 0.006f * s}
        };
        mb.AddRevolveY(prof, 112, axR, CColor(255, 255, 255), false, 3.0f, false);
        mb.AddRevolveY(prof, 112, axL, CColor(255, 255, 255), false, 3.0f, false);
        outParts[2] = mb.BuildMeshes();
    }
}

void Obstacle::Step(float t, float dt) {
    prevPos = curPos;
    switch (type) {
        case OB_PENDULUM: {
            float a = std::sin(phase + t * speed) * amp;
            // Swing in X around pivot, length = h
            float L = h;
            curPos = {pivot.x + std::sin(a) * L, pivot.y - std::cos(a) * L, pivot.z};
            angle = a;
            break;
        }
        case OB_SPINNER: {
            angle = phase + t * speed;
            curPos = {x, y, z};
            break;
        }
        case OB_SLIDER: {
            curPos = {x + std::sin(phase + t * speed) * amp, y + h * 0.5f, z};
            angle = 0.0f;
            break;
        }
        case OB_BOUNCE_PAD: {
            curPos = {x, y, z};
            break;
        }
        case OB_STEAM_VENT: {
            float cycle = std::fmod(t + phase, 3.2f);
            if (cycle < 0) cycle += 3.2f;
            float target = (cycle < 0.85f) ? 1.0f : 0.0f;
            extra = ExpDampf(extra, target, target > 0.5f ? 16.0f : 6.0f, dt);
            curPos = {x, y, z};
            break;
        }
        case OB_ROLL_CHEESE: {
            float prevX = curPos.x;
            float nx = x + std::sin(phase + t * speed) * amp;
            curPos = {nx, y + radius, z};
            // Rolling wheel rotation around axle
            float dx = nx - (isStatic ? (x + std::sin(phase + std::max(0.0f, t - dt) * speed) * amp) : prevX);
            angle += dx / std::max(0.1f, radius);
            break;
        }
        case OB_BOOST_PAD:
        case OB_SHIELD_PICKUP:
        case OB_GLIDER_PICKUP: {
            // extra = cooldown / respawn timer (seconds remaining). Never used as bounce timestamp.
            if (extra > 0.0f) extra = std::max(0.0f, extra - dt);
            curPos = {x, y, z};
            break;
        }
        default: {
            curPos = {x, y, z};
            break;
        }
    }
    vel = (dt > 1e-6f) ? Vector3Scale(Vector3Subtract(curPos, prevPos), 1.0f / dt) : Vector3{0, 0, 0};
}

void Level::ResetMechanics() {
    mechEvents.clear();
    for (auto& p : platforms) {
        if (p.surfType == 2) { p.crumbleTimer = -1.0f; p.respawnTimer = 0.0f; p.popScale = 1.0f; }
    }
    for (auto& o : obstacles) {
        if (o.type == OB_BOOST_PAD || o.type == OB_SHIELD_PICKUP || o.type == OB_GLIDER_PICKUP) o.extra = 0.0f;
    }
}

void Level::ResetCollectibles() {
    for (auto& s : stars) { s.taken = false; s.timer = 0.0f; }
    for (auto& r : rings) r.cooldown = 0.0f;
    ResetMechanics();
}

void Level::Update(float t, float dt) {
    curTime = t;
    for (auto& o : obstacles) {
        if (!o.isStatic) o.Step(t, dt);
    }
    for (auto& s : stars) {
        if (s.taken) {
            s.timer -= dt;
            if (s.timer <= 0.0f) s.taken = false;
        }
    }
    for (auto& r : rings) if (r.cooldown > 0.0f) r.cooldown -= dt;

    // Crumble platform state machine: solid -> (triggered by player) shaking 0.80s -> broken/hidden 3.2s -> pop-in rebuild
    for (auto& p : platforms) {
        if (p.surfType != 2) continue;
        if (p.respawnTimer > 0.0f) {
            p.respawnTimer -= dt;
            if (p.respawnTimer <= 0.0f) {
                p.respawnTimer = 0.0f;
                p.crumbleTimer = -1.0f;
                p.popScale = 0.18f;
                mechEvents.push_back({2, {p.x, p.top, p.z}});
            }
            p.popScale = std::min(1.0f, p.popScale + dt * 4.5f);
        } else if (p.crumbleTimer >= 0.0f) {
            if (p.crumbleTimer < 1e-5f) mechEvents.push_back({3, {p.x, p.top, p.z}}); // warning shake started
            p.crumbleTimer += dt;
            p.popScale = 1.0f;
            if (p.crumbleTimer >= 0.80f) {
                p.crumbleTimer = -1.0f;
                p.respawnTimer = 3.2f;
                mechEvents.push_back({1, {p.x, p.top, p.z}}); // platform broke
            }
        } else {
            p.popScale = 1.0f;
        }
    }
}

void Level::GenerateFixedBalloons() {
    fixedBalloons.clear();
    // Precomputed once at level build: fixed position, scale, yaw and tint forever.
    // Never animated by time, never re-rolled per frame (zero tugging/twitching, zero HUD corner clutter).
    int seedB = (campaignWorld >= 0) ? (campaignWorld * 7 + campaignSub * 13 + 101) : (mode * 19 + 3);
    Rng brng(4400 + seedB * 53);
    float minZ = std::min(finishZ, -140.0f);
    float baseSkyY = (campaignWorld >= 0) ? std::min(16.0f, finishGroundY * 0.35f) : 0.0f;
    for (int i = 0; i < 20; ++i) {
        FixedBalloon fb;
        float side = (i % 2 == 0) ? -1.0f : 1.0f;
        // Keep lateral distance >= 46m from track center so balloons never crowd top-left/top-right HUD panels
        float x = side * brng.Range(46.0f, 128.0f);
        float y = baseSkyY + brng.Range(11.0f, 42.0f);
        float z = Lerpf(18.0f, minZ - 40.0f, (float)i / 19.0f) + brng.Range(-9.0f, 9.0f);
        fb.pos = {x, y, z};
        fb.scale = brng.Range(0.86f, 1.32f);
        fb.yaw = brng.Range(0.0f, 6.2831853f);
        fb.tint = (i % 3 == 0) ? CColor(255, 220, 210) : ((i % 3 == 1) ? CColor(220, 245, 255) : CColor(255, 250, 225));
        fixedBalloons.push_back(fb);
    }
}

static void SpawnBoostPad(Level& lv, float x, float y, float z, float strength = 17.5f) {
    Obstacle o; o.type = OB_BOOST_PAD; o.isStatic = false;
    o.x = x; o.y = y; o.z = z; o.w = 3.3f; o.d = 4.8f; o.h = strength; o.extra = 0.0f;
    o.curPos = {x, y, z}; o.prevPos = o.curPos;
    lv.obstacles.push_back(o);
}
static void SpawnShieldPickup(Level& lv, float x, float y, float z) {
    Obstacle o; o.type = OB_SHIELD_PICKUP; o.isStatic = false;
    o.x = x; o.y = y; o.z = z; o.w = 0.9f; o.d = 0.9f; o.h = 0.9f; o.radius = 0.5f; o.extra = 0.0f;
    o.curPos = {x, y, z}; o.prevPos = o.curPos;
    lv.obstacles.push_back(o);
}
static void SpawnGliderPickup(Level& lv, float x, float y, float z) {
    Obstacle o; o.type = OB_GLIDER_PICKUP; o.isStatic = false;
    o.x = x; o.y = y; o.z = z; o.w = 1.1f; o.d = 0.9f; o.h = 0.8f; o.radius = 0.55f; o.extra = 0.0f;
    o.curPos = {x, y, z}; o.prevPos = o.curPos;
    lv.obstacles.push_back(o);
}

// ======================= WORLD CAMPAIGN DEFINITIONS =======================
const CampaignWorldDef CAMPAIGN_WORLDS[CAMPAIGN_WORLD_COUNT] = {
    {"晴空原木港", "蓝天白云 · 原木浮台与红白门楼", "本章机制：错位红路桩阵、黄/蓝白/红白栏杆蓄力节拍与云海小浮台连跳（速度已上调）。", CColor(244, 185, 40), 0.0f},
    {"机关回廊", "午后金光 · 摆锤扫杆与滑动机关", "本章机制：红球摆锤、正反旋转扫杆、横向滑动图标箱，看准节奏穿隙而过。", CColor(72, 160, 224), 0.18f},
    {"奶酪工坊", "暖金工坊 · 蒸汽弹跳与巨型滚酪", "本章机制：弹跳奶酪垫弹上高台、定时蒸汽喷口推进、巨型芝士轮横向来回滚动。", CColor(230, 128, 44), 0.36f},
    {"暮光星环塔", "蜜桃紫夕阳 · 高空星环航线", "本章机制：夕阳云海高空浮岛、星环连锁冲刺续航（空中 Shift 穿环补充冲刺）与登高终章。", CColor(214, 84, 96), 0.95f},
    {"极光冰海峡", "冰川蓝 · 低摩擦冰面与加速带", "新机制：冰面低摩擦易侧滑（S 纯刹车依然可靠）+ 霓虹加速带极速推进，搭配冰面护盾容错。", CColor(82, 204, 255), 0.10f},
    {"熔心芝士火山", "熔岩橙红 · 碎裂崩塌桥与火山喷口", "新机制：踩后 0.8 秒摇晃崩塌的裂砖（3.2 秒后重生）+ 高密度滚酪与蒸汽喷口，考验果断连跳。", CColor(255, 106, 46), 0.92f},
    {"霓虹加速星港", "粉紫霓虹 · 加速光带与星环极速航路", "新机制：连环霓虹加速带 + 星环空中接力 + 高速扫杆窄桥，把速度用到极致。", CColor(255, 96, 196), 0.72f},
    {"奶酪王座碎星殿", "王冠金辉 · 全机制终极殿堂", "终极毕业篇：冰面、崩塌桥、滑翔翼远渡、护盾、星环、加速带与全机关混编大考。", CColor(255, 210, 64), 1.0f},
};

const CampaignSubDef CAMPAIGN_SUBS[CAMPAIGN_WORLD_COUNT][CAMPAIGN_SUBS_PER_WORLD] = {
    {
        {"起步滚轮", "宽道黄栏热身，熟悉蓄力跳与小浮台", 27.0f, 20, 1},
        {"路桩小巷", "错位红路桩 S 弯穿插，窄桥稳住重心", 29.0f, 20, 2},
        {"栏杆节拍", "黄低栏到红白高栏递进，练蓄力节奏", 31.0f, 22, 3},
        {"港尾冲刺", "第一章综合小考：路桩窄桥连跳加红白栏", 33.0f, 22, 3},
    },
    {
        {"摆锤走廊", "双摆锤交错摆动提速，观察空当一气冲过", 31.0f, 22, 2},
        {"旋转扫杆", "正反双向低扫杆跳越或绕行，巧避滑块", 31.0f, 22, 3},
        {"滑块浮桥", "图标箱波浪横移提速，搭配高空双子窄桥", 33.0f, 22, 3},
        {"机关总动员", "摆锤、扫杆、滑块轮番上阵的机关大考", 36.0f, 24, 4},
    },
    {
        {"滚酪坡道", "沿原木坡道登高，躲开来回滚的芝士轮", 33.0f, 22, 3},
        {"弹跳奶酪", "踩弹跳奶酪垫腾空而起，弹上高台摘星", 31.0f, 22, 3},
        {"蒸汽窄梁", "看准喷气间歇穿过蒸汽阵，踏上高空窄梁", 33.0f, 24, 4},
        {"工坊大逃亡", "滚酪、弹跳、蒸汽同台的工坊大逃亡", 37.0f, 26, 4},
    },
    {
        {"暮光初跃", "在蜜桃色夕阳下练高空浮岛连跳", 33.0f, 24, 3},
        {"星环航线", "串成航路的金色星环，空中穿环续航冲刺", 35.0f, 24, 4},
        {"炉火高塔", "步步登高的暮光阶梯，弹跳与坡道直上云霄", 39.0f, 24, 4},
        {"巅峰奶酪王", "前四章全要素终章大考，登上高塔冲过终极金门", 45.0f, 28, 5},
    },
    {
        {"冰原初滑", "冰面低摩擦初体验，借加速带冲过冰蓝海峡", 36.0f, 26, 5},
        {"碎冰桥阵", "踏上裂砖后 0.8 秒即崩塌，连续跃动不可停步", 38.0f, 28, 6},
        {"冰面扫杆", "打滑冰面上闪避高速扫杆，用护盾提高容错", 40.0f, 28, 6},
        {"极光狂飙", "加速飞跃峡谷接碎冰连跳，冰海峡终考", 44.0f, 30, 7},
    },
    {
        {"熔岩滚酪", "火山高台滚酪连阵，拾取护盾硬抗容错", 40.0f, 28, 6},
        {"蒸汽裂谷", "蒸汽喷口与崩塌砖阵交织，节奏就是生命", 42.0f, 28, 6},
        {"炽焰坡道", "火山坡道登高 + 加速飞跃 + 滑翔翼远渡", 44.0f, 30, 7},
        {"火山大喷发", "滚酪蒸汽崩塌桥与加速摆锤熔岩大考", 48.0f, 30, 8},
    },
    {
        {"霓虹推进", "连环霓虹加速带高速推进，S 刹车精准控速", 36.0f, 28, 6},
        {"星环极速", "加速腾空串穿星环航路，续航冲刺不掉线", 38.0f, 28, 7},
        {"光梭窄桥", "窄光桥配高速滑块与摆锤，毫厘操控", 40.0f, 28, 8},
        {"超新星冲刺", "加速、星环、碎桥与窄道超新星综合试炼", 44.0f, 30, 8},
    },
    {
        {"王座引桥", "全机制混编前哨：冰面、碎砖、护盾与滑翔", 44.0f, 30, 8},
        {"碎星天梯", "崩塌砖与登高台阶交错，滑翔远渡大裂谷", 48.0f, 32, 9},
        {"万象机关阵", "冰扫杆、滚酪蒸汽、加速飞跃与滑翔接力", 52.0f, 34, 9},
        {"奶酪王座终试", "8 章 32 关终极毕业考：登顶夺取奶酪王冠", 58.0f, 36, 10},
    },
};

const char* CampaignSubCode(int w, int s) {
    static char buf[CAMPAIGN_TOTAL_SUBS][16];
    int slot = ((w * 4 + s) % CAMPAIGN_TOTAL_SUBS + CAMPAIGN_TOTAL_SUBS) % CAMPAIGN_TOTAL_SUBS;
    char tmp[16];
    std::snprintf(tmp, sizeof(tmp), "%d-%d", (w % CAMPAIGN_WORLD_COUNT + CAMPAIGN_WORLD_COUNT) % CAMPAIGN_WORLD_COUNT + 1, (s % 4 + 4) % 4 + 1);
    size_t len = std::strlen(tmp);
    if (len > sizeof(buf[slot]) - 1) len = sizeof(buf[slot]) - 1;
    std::memcpy(buf[slot], tmp, len);
    buf[slot][len] = '\0';
    return buf[slot];
}

void Level::BuildCampaignTrack(int world, int sub, std::map<int, MeshBuilder>& builders) {
    world = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, world));
    sub = std::max(0, std::min(CAMPAIGN_SUBS_PER_WORLD - 1, sub));
    campaignWorld = world;
    campaignSub = sub;

    auto keyOf = [](float z, int matId) -> int {
        int cz = (int)std::floor(z / 36.0f);
        return (cz + 100) * 64 + matId;
    };
    auto B = [&](float z, int matId) -> MeshBuilder& { return builders[keyOf(z, matId)]; };

    float curTop = 0.0f;
    float curX = 0.0f;
    float frontZ = -20.0f;
    float trackMaxY = 4.0f;

    auto TrackTop = [&](float y) { if (y > trackMaxY) trackMaxY = y; };

    auto SideRopes = [&](float px, float w, float zNear, float zFar, float y) {
        float half = w * 0.5f - 0.42f;
        for (float sx : {px - half, px + half}) {
            float zm = (zNear + zFar) * 0.5f;
            AddRopeFence(&ropes, B(zm, M_DARKWOOD), B(zm, M_GOLD), B(zm, M_ROPE),
                         {{sx, y, zNear - 0.4f}, {sx, y, zFar + 0.4f}}, 2.6f);
        }
    };

    auto Plat = [&](float px, float zNear, float w, float d, float top, int stripe, float thick, int surfType = 0) {
        Platform p; p.x = px; p.z = zNear - d * 0.5f; p.w = w; p.d = d; p.top = top; p.thick = thick; p.stripe = stripe; p.isDeck = false; p.surfType = surfType;
        platforms.push_back(p);
        AddPlatformStatic(B(p.z, M_PLANK), B(p.z, M_DARKWOOD), B(p.z, M_PAINT), B(p.z, M_PAINT_RED), p);
        if (thick >= 1.2f && surfType != 2) {
            int nb = std::max(2, (int)(d / 7.0f));
            for (int bi = 0; bi < nb; ++bi) {
                float bz = zNear - 2.2f - (d - 4.4f) * (nb > 1 ? (float)bi / (nb - 1) : 0.5f);
                B(bz, M_DARKWOOD).AddBox({w + 0.5f, 0.32f, 0.46f}, Xf({px, top - thick - 0.12f, bz}), Pal::DarkWood, GRAIN_X);
            }
        }
        TrackTop(top);
        curTop = top; curX = px; frontZ = zNear - d;
        return zNear - d;
    };

    auto Boost = [&](float x, float y, float z, float strength = 17.5f) { SpawnBoostPad(*this, x, y, z, strength); };
    auto ShieldAt = [&](float x, float y, float z) { SpawnShieldPickup(*this, x, y, z); };
    auto GliderAt = [&](float x, float y, float z) { SpawnGliderPickup(*this, x, y, z); };

    auto Bol = [&](float x, float y, float z) {
        AddBollardGeometry(B(z, M_DARKWOOD), B(z, M_SMOOTH), B(z, M_GOLD), x, y, z);
        Obstacle o; o.type = OB_BOLLARD; o.isStatic = true;
        o.x = x; o.y = y; o.z = z; o.radius = 0.30f; o.h = 1.98f; o.curPos = {x, y, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto Hurd = [&](float x, float y, float z, int kind, float h) {
        AddHurdleStatic(obstacles, B(z, M_PAINT_RED), B(z, M_PAINT), B(z, M_DARKWOOD), B(z, M_GOLD), x, y, z, kind, h);
    };
    auto StarAt = [&](float x, float y, float z) { stars.push_back({{x, y, z}, false, 0.0f}); };
    auto StarLineZ = [&](float x, float y, float zA, float zB, int n) {
        for (int i = 0; i < n; ++i) {
            float t = (n > 1) ? (float)i / (n - 1) : 0.5f;
            StarAt(x, y + 0.95f, Lerpf(zA, zB, t));
        }
    };
    auto StarArc = [&](float x0, float y0, float z0, float x1, float y1, float z1, int n = 3) {
        for (int i = 0; i < n; ++i) {
            float t = (n > 1) ? (float)i / (n - 1) : 0.5f;
            float arc = std::sin(t * PI_F) * 1.35f;
            StarAt(Lerpf(x0, x1, t), Lerpf(y0, y1, t) + 1.15f + arc, Lerpf(z0, z1, t));
        }
    };
    auto RingAt = [&](float x, float y, float z, float yaw = 0.0f) {
        StarRing r; r.pos = {x, y, z}; r.radius = 1.45f; r.yaw = yaw; r.cooldown = 0.0f;
        rings.push_back(r);
    };
    auto Pad = [&](float x, float y, float z) {
        Obstacle o; o.type = OB_BOUNCE_PAD; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.w = 2.5f; o.d = 2.5f; o.h = 0.42f; o.curPos = {x, y, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto Pend = [&](float x, float y, float z, float len, float amp, float spd, float ph) {
        Obstacle o; o.type = OB_PENDULUM; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.h = len; o.amp = amp; o.speed = spd; o.phase = ph;
        o.pivot = {x, y + len + 1.3f, z}; o.curPos = o.pivot; o.prevPos = o.curPos;
        obstacles.push_back(o);
        float spanHalf = std::sin(amp) * (len + 1.3f) + 1.6f;
        for (float side : {-1.0f, 1.0f}) {
            float px = x + side * spanHalf;
            B(z, M_DARKWOOD).AddBox({0.32f, len + 1.7f, 0.32f}, Xf({px, y + (len + 1.7f) * 0.5f, z}), Pal::DarkWood, GRAIN_Y);
            solids.push_back({px - 0.16f, px + 0.16f, y, y + len + 1.7f, z - 0.16f, z + 0.16f});
        }
        B(z, M_DARKWOOD).AddBox({spanHalf * 2.0f + 0.6f, 0.32f, 0.34f}, Xf({x, y + len + 1.45f, z}), Pal::DarkWood, GRAIN_X);
    };
    auto Spin = [&](float x, float y, float z, float fullLen, float spd, float ph) {
        Obstacle o; o.type = OB_SPINNER; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.w = fullLen; o.d = 0.28f; o.h = 0.42f; o.speed = spd; o.phase = ph;
        o.curPos = {x, y, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto Slide = [&](float x, float y, float z, float size, float ampX, float spd, float ph) {
        Obstacle o; o.type = OB_SLIDER; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.h = size; o.amp = ampX; o.speed = spd; o.phase = ph;
        o.curPos = {x, y + size * 0.5f, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto Steam = [&](float x, float y, float z, float ph) {
        Obstacle o; o.type = OB_STEAM_VENT; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.w = 2.4f; o.d = 2.4f; o.h = 0.2f; o.phase = ph;
        o.curPos = {x, y, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto Roll = [&](float x, float y, float z, float r, float ampX, float spd, float ph) {
        Obstacle o; o.type = OB_ROLL_CHEESE; o.isStatic = false;
        o.x = x; o.y = y; o.z = z; o.radius = r; o.amp = ampX; o.speed = spd; o.phase = ph;
        o.curPos = {x + std::sin(ph) * ampX, y + r, z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    };
    auto CrateStack = [&](float x, float y, float z, float yaw = 0.0f) {
        Vector3 bot = {x, y, z};
        AddIconCrateMeshes(B(z, M_PAINT), B(z, M_ICONS), bot, 1.25f, (x < 0) ? 0 : 1, yaw);
        Vector3 bot2 = {x, y + 1.25f, z};
        AddIconCrateMeshes(B(z, M_PAINT), B(z, M_ICONS), bot2, 1.25f, (x < 0) ? 2 : 3, -yaw);
        solids.push_back({x - 0.63f, x + 0.63f, y, y + 2.5f, z - 0.63f, z + 0.63f});
    };

    // 1) Signature start timber plaza with red-white gate at z = 0
    {
        float zNear = 10.0f, d = 30.0f, w = 22.0f, zc = zNear - d * 0.5f;
        Platform p; p.x = 0; p.z = zc; p.w = w; p.d = d; p.top = 0.0f; p.thick = 2.2f; p.stripe = 3; p.isDeck = false;
        platforms.push_back(p);
        B(zc, M_PLANK).AddBox({w, 0.5f, d}, Xf({0, -0.25f, zc}), CColor(242, 222, 198), GRAIN_Z, 1.0f / 7.0f, 1.0f / (8.0f * 0.72f));
        B(zc, M_DARKWOOD).AddBox({w - 0.2f, 1.6f, d - 0.2f}, Xf({0, -1.3f, zc}), CColor(220, 200, 190), GRAIN_Z);
        B(zc, M_DARKWOOD).AddBox({w + 0.06f, 0.16f, d + 0.06f}, Xf({0, -0.56f, zc}), Pal::DarkWood, GRAIN_X);
        AddStartGate(B(0, M_PAINT_RED), B(0, M_PAINT), B(0, M_DARKWOOD), B(0, M_GOLD), B(0, M_ROPE), solids, &bulbPositions, 0.0f, 0.0f, false);
        SideRopes(0.0f, w, -3.5f, -18.5f, 0.0f);
        Bol(-7.6f, 0.0f, -9.0f); Bol(7.6f, 0.0f, -9.0f);
        CrateStack(-8.3f, 0.0f, -16.5f, 0.06f); CrateStack(8.3f, 0.0f, -16.5f, -0.05f);
        StarLineZ(0.0f, 0.0f, -3.8f, -11.0f, 3);
        startPos = {0, WHEEL_R, 2.0f}; startHeading = 0.0f;
        curTop = 0.0f; curX = 0.0f; frontZ = -20.0f;
    }

    auto DeckSeg = [&](float d, float gapBefore, float newX, int pat, float w = 20.0f, float rise = 0.0f, int seed = 0) {
        float zNear = frontZ - gapBefore;
        float top = curTop + rise;
        float cx = newX;
        int deckSurf = (pat == 14) ? 1 : 0; // pat 14 = dedicated low-friction ice deck
        Plat(cx, zNear, w, d, top, (deckSurf == 1) ? 1 : (seed % 3), 1.8f, deckSurf);
        float zc = zNear - d * 0.5f;
        if (pat != 6 && pat != 7 && pat != 8) {
            CrateStack(cx - (w * 0.5f - 1.5f), top, zNear - 2.0f, 0.05f);
            CrateStack(cx + (w * 0.5f - 1.5f), top, zNear - 2.0f, -0.05f);
        }
        switch (pat) {
            case 0:
                StarLineZ(cx, top, zNear - 3.0f, zNear - d + 3.0f, 6);
                break;
            case 1: {
                float z1 = zc + 5.0f, z2 = zc, z3 = zc - 5.0f;
                for (float bx : {-5.4f, -1.8f, 4.9f}) Bol(cx + bx, top, z1);
                for (float bx : {-4.9f, 1.8f, 5.4f}) Bol(cx + bx, top, z2);
                for (float bx : {-3.2f, 3.4f}) Bol(cx + bx, top, z3);
                StarAt(cx + 2.8f, top, z1); StarAt(cx - 1.0f, top, z1);
                StarAt(cx - 0.4f, top, z2); StarAt(cx + 4.0f, top, z2);
                StarAt(cx, top, z3 - 1.5f);
                break;
            }
            case 2: {
                for (int i = 0; i < 4; ++i) {
                    float bz = zc + 6.6f - i * 4.4f;
                    Bol(cx - 5.0f, top, bz); Bol(cx + 5.0f, top, bz);
                }
                Bol(cx + 2.3f, top, zc + 2.4f);
                Bol(cx - 2.3f, top, zc - 2.4f);
                StarAt(cx - 1.6f, top, zc + 3.4f); StarAt(cx + 1.4f, top, zc); StarAt(cx + 1.6f, top, zc - 3.4f);
                StarLineZ(cx, top, zNear - 1.8f, zNear - d + 1.8f, 3);
                break;
            }
            case 3:
                Hurd(cx, top, zc + 4.0f, 0, 0.43f);
                Hurd(cx, top, zc - 4.2f, 0, 0.43f);
                StarArc(cx, top, zc + 6.4f, cx, top, zc + 1.6f, 3);
                StarArc(cx, top, zc - 1.8f, cx, top, zc - 6.6f, 3);
                break;
            case 4:
                Hurd(cx, top, zc + 4.8f, 0, 0.43f);
                Hurd(cx, top, zc - 4.8f, 1, 0.80f);
                StarArc(cx, top, zc + 7.2f, cx, top, zc + 2.4f, 3);
                StarArc(cx, top, zc - 2.4f, cx, top, zc - 7.2f, 3);
                Bol(cx - 7.6f, top, zc); Bol(cx + 7.6f, top, zc);
                break;
            case 5:
                Hurd(cx, top, zc + 5.0f, 1, 0.80f);
                Hurd(cx, top, zc - 4.5f, 2, 1.30f);
                StarArc(cx, top, zc + 7.8f, cx, top, zc + 2.2f, 3);
                StarArc(cx, top, zc - 1.6f, cx, top, zc - 7.6f, 4);
                RingAt(cx, top + 2.55f, zc - 4.5f);
                break;
            case 6: {
                float spd = (seed % 2 == 0) ? 1.60f : 1.85f;
                Pend(cx, top, zc + 4.5f, 3.3f, 0.82f, spd, 0.0f);
                Pend(cx, top, zc - 5.0f, 3.3f, 0.82f, spd, 2.2f + (float)seed * 0.4f);
                StarLineZ(cx, top, zc + 8.5f, zc - 9.0f, 6);
                break;
            }
            case 7:
                Spin(cx, top, zc + 4.2f, 7.4f, 1.75f, 0.0f);
                Spin(cx, top, zc - 5.0f, 7.0f, -1.95f, 1.2f);
                StarLineZ(cx, top, zc + 9.0f, zc - 9.5f, 5);
                break;
            case 8:
                Slide(cx, top, zc + 5.5f, 1.45f, 3.1f, 1.65f, 0.0f);
                Slide(cx, top, zc, 1.45f, 3.1f, 1.65f, 2.1f);
                Slide(cx, top, zc - 5.5f, 1.45f, 3.1f, 1.65f, 4.2f);
                StarAt(cx - 4.4f, top, zc + 3.0f); StarAt(cx + 4.4f, top, zc + 3.0f);
                StarAt(cx, top, zc - 2.8f); StarAt(cx, top, zc - 8.0f);
                break;
            case 9:
                Roll(cx, top, zc + 4.5f, 1.0f, 6.2f, 1.25f, 0.0f);
                Roll(cx, top, zc - 4.8f, 1.05f, 6.2f, 1.40f, 2.3f);
                StarAt(cx - 3.2f, top, zc); StarAt(cx + 3.2f, top, zc); StarAt(cx, top, zc - 8.6f);
                StarLineZ(cx, top, zNear - 2.0f, zNear - 5.0f, 2);
                break;
            case 10:
                Steam(cx - 3.8f, top, zc + 4.8f, 0.0f);
                Steam(cx + 3.8f, top, zc + 4.8f, 1.6f);
                Steam(cx + 3.8f, top, zc - 4.8f, 0.8f);
                Steam(cx - 3.8f, top, zc - 4.8f, 2.4f);
                StarAt(cx - 3.8f, top + 3.2f, zc + 4.8f);
                StarAt(cx + 3.8f, top + 3.2f, zc - 4.8f);
                StarLineZ(cx, top, zc + 7.5f, zc - 7.5f, 5);
                break;
            case 11:
                Pad(cx - 4.4f, top, zc + 2.6f);
                Pad(cx + 4.4f, top, zc - 2.8f);
                for (int k = 0; k < 4; ++k) StarAt(cx - 4.4f, top + 1.8f + k * 0.85f, zc + 2.6f - k * 0.8f);
                for (int k = 0; k < 4; ++k) StarAt(cx + 4.4f, top + 1.8f + k * 0.85f, zc - 2.8f - k * 0.8f);
                StarLineZ(cx, top, zNear - 2.5f, zNear - d + 2.5f, 5);
                break;
            case 12:
                Roll(cx, top, zc, 1.0f, 4.3f, 1.35f, 0.4f + seed * 0.7f);
                Steam(cx - 6.4f, top, zc + 5.5f, 0.0f);
                Steam(cx + 6.4f, top, zc - 5.5f, 1.6f);
                StarLineZ(cx, top, zNear - 3.0f, zNear - 6.0f, 3);
                StarAt(cx - 4.0f, top, zc - 3.5f); StarAt(cx + 4.0f, top, zc + 3.5f); StarAt(cx, top, zc - 9.0f);
                break;
            case 13: // Boost pad sprint deck + shield pickup option on side lane
                Boost(cx, top, zc + 5.5f);
                Boost(cx, top, zc - 5.0f);
                ShieldAt(cx - 7.6f, top, zc);
                StarLineZ(cx, top, zNear - 2.0f, zNear - d + 2.0f, 9);
                break;
            case 14: { // Low-friction ice deck + neon boosts + spinner (ice physics from surfType=1)
                Boost(cx, top, zc + 6.6f, 18.0f);
                Spin(cx, top, zc - 0.6f, 7.6f, (seed % 2 == 0) ? 2.05f : -2.05f, 0.5f);
                Boost(cx - 4.2f, top, zc - 5.6f, 18.0f);
                ShieldAt(cx + 7.2f, top, zc - 4.5f);
                StarLineZ(cx, top, zNear - 2.5f, zNear - d + 2.5f, 8);
                break;
            }
            case 15: { // Boost launch into aerial star ring arc
                Boost(cx, top, zNear - 3.6f, 19.0f);
                for (int r = 0; r < 3; ++r) {
                    RingAt(cx, top + 2.5f + r * 0.7f, zc - 3.5f - r * 3.6f);
                }
                for (int k = 0; k < 6; ++k) StarAt(cx, top + 1.8f + std::sin(k * 0.5f) * 1.4f, zc + 6.0f - k * 2.8f);
                ShieldAt(cx + 7.4f, top, zc - 3.0f);
                break;
            }
            case 16: { // Fast pendulum + bollard weave corridor
                Pend(cx - 2.2f, top, zc + 5.5f, 3.4f, 0.92f, 2.15f, 0.0f);
                Pend(cx + 2.4f, top, zc + 0.5f, 3.4f, 0.92f, 2.15f, 1.7f);
                Pend(cx - 2.0f, top, zc - 5.2f, 3.4f, 0.92f, 2.15f, 3.4f);
                Bol(cx - 6.8f, top, zc - 2.4f); Bol(cx + 6.8f, top, zc + 3.2f);
                StarLineZ(cx, top, zc + 8.0f, zc - 8.0f, 7);
                break;
            }
            case 17: { // Roller + slider + steam gauntlet with side escape boost
                Roll(cx, top, zc + 4.5f, 1.0f, 5.8f, 1.65f, 0.3f);
                Slide(cx, top, zc - 2.0f, 1.45f, 3.4f, 2.0f, 0.8f);
                Steam(cx - 3.6f, top, zc - 6.8f, 0.4f);
                Steam(cx + 3.6f, top, zc - 6.8f, 2.0f);
                Boost(cx - 6.5f, top, zc + 5.0f, 17.0f);
                StarAt(cx - 6.5f, top + 1.0f, zc); StarAt(cx + 3.4f, top + 1.0f, zc); StarAt(cx - 1.4f, top + 1.0f, zc - 8.6f);
                break;
            }
            case 18: { // Glider launch apron on wide deck -> aerial rings & stars ahead
                GliderAt(cx, top, zNear - 3.2f);
                Boost(cx, top, zNear - 7.4f, 18.5f);
                RingAt(cx, top + 3.1f, zc - 1.0f);
                RingAt(cx, top + 4.0f, zc - 5.2f);
                StarLineZ(cx, top, zc + 4.0f, zc - 9.0f, 7);
                break;
            }
        }
    };

    // Chain of crumbling cracked platforms: each shakes 0.80s after touch then falls for 3.2s before rebuilding.
    // Edge-to-edge gaps are short (~2.2m) so a continuous rolling/jumping flow clears them cleanly, but camping is fatal!
    auto CrumbleChain = [&](int count, float gapFirst, float gapNext, float w, float d, float risePer) {
        float prevX = curX, prevTop = curTop, prevZ = frontZ;
        for (int i = 0; i < count; ++i) {
            float g = (i == 0) ? gapFirst : gapNext;
            float zNear = frontZ - g;
            float top = curTop + risePer;
            float nx = Clampf(prevX * 0.5f + std::sin((float)(i + count) * 1.7f) * 1.1f, -1.6f, 1.6f);
            Plat(nx, zNear, w, d, top, 2, 0.88f, 2); // surfType = 2 (crumble)
            StarArc(prevX, prevTop, prevZ, nx, top, zNear, 3);
            StarLineZ(nx, top, zNear - 1.6f, zNear - d + 1.6f, 2);
            prevX = nx; prevTop = top; prevZ = zNear - d;
        }
    };

    // Glider-assisted sky crossing: launch apron with glider pickup + boost pad, then wide aerial islands.
    // All gaps stay <= 5.8m edge-to-edge so full-charge jump + air Shift dash can also cross without the glider!
    auto GlideSpan = [&](int count, float gapFirst, float gapNext, float w, float d, float risePer) {
        // Launch apron
        float zApr = frontZ - gapFirst;
        float topApr = curTop + 0.6f;
        Plat(curX, zApr, 17.0f, 11.0f, topApr, 0, 1.5f, 0);
        GliderAt(curX - 2.2f, topApr, zApr - 3.2f);
        Boost(curX, topApr, zApr - 7.2f, 18.5f);
        StarLineZ(curX, topApr, zApr - 2.0f, zApr - 8.5f, 4);
        float prevX = curX, prevTop = topApr, prevZ = zApr - 11.0f;
        for (int i = 0; i < count; ++i) {
            float zNear = frontZ - gapNext;
            float top = curTop + risePer;
            float nx = Clampf(prevX * 0.4f + std::sin((float)(i + 2) * 1.9f) * 2.2f, -2.6f, 2.6f);
            Plat(nx, zNear, w, d, top, (i % 2 == 0) ? 0 : 1, 0.88f, 0);
            StarArc(prevX, prevTop, prevZ, nx, top, zNear, 4);
            RingAt((prevX + nx) * 0.5f, (prevTop + top) * 0.5f + 2.4f, (prevZ + zNear) * 0.5f);
            StarLineZ(nx, top, zNear - 2.2f, zNear - d + 2.2f, 3);
            prevX = nx; prevTop = top; prevZ = zNear - d;
        }
    };

    auto IslesSeg = [&](int count, float gapBefore, float spacing, float w, float d, float risePer, float lateralAmp, bool ringsOnGaps, int seed) {
        for (int i = 0; i < count; ++i) {
            float g = (i == 0) ? gapBefore : spacing;
            float zNear = frontZ - g;
            float top = curTop + (i == 0 ? risePer * 0.5f : risePer);
            float xOff = std::sin((float)(i + seed) * 1.35f) * lateralAmp;
            float nx = Clampf(curX * 0.45f + xOff, -3.6f, 3.6f);
            float prevTop = curTop, prevZ = frontZ, prevX = curX;
            Plat(nx, zNear, w, d, top, (i % 2 == 0) ? 0 : 1, 0.88f);
            StarArc(prevX, prevTop, prevZ + 0.3f, nx, top, zNear - 0.3f, 3);
            StarLineZ(nx, top, zNear - 2.6f, zNear - d + 2.6f, 2);
            if (ringsOnGaps) RingAt((prevX + nx) * 0.5f, (prevTop + top) * 0.5f + 2.35f, (prevZ + zNear) * 0.5f);
        }
    };

    auto NarrowSeg = [&](float w, float d, float gapBefore, float newX, float rise, int sideBoards) {
        float zNear = frontZ - gapBefore;
        float top = curTop + rise;
        float nx = Clampf(newX, -3.2f, 3.2f);
        float prevTop = curTop, prevZ = frontZ, prevX = curX;
        Plat(nx, zNear, w, d, top, 1, 0.88f);
        StarArc(prevX, prevTop, prevZ, nx, top, zNear, 3);
        StarLineZ(nx, top, zNear - 2.4f, zNear - d + 2.4f, 5);
        AddPegRow(B(frontZ, M_DARKWOOD), {nx - w * 0.5f + 0.10f, top, zNear - 0.5f}, {nx - w * 0.5f + 0.10f, top, zNear - d + 0.5f}, 0.38f, 0.26f);
        if (sideBoards > 0) {
            int nb = std::max(2, (int)(d / 1.5f));
            for (int i = 0; i < nb; ++i) {
                float sz = zNear - 1.0f - i * ((d - 2.0f) / std::max(1, nb - 1));
                float bx = nx + w * 0.5f + 0.08f;
                Vector3 wc = {bx, top + 0.52f, sz};
                B(sz, M_PAINT).AddBox({0.10f, 0.86f, 0.86f}, Xf(wc), Pal::BlueFrame, GRAIN_Y);
                AddIconFace(B(sz, M_ICONS), Vector3Add(wc, Vector3{0.055f, 0, 0}), {1, 0, 0}, 0.80f, (i % 3 == 2) ? 1 : 0);
            }
        }
    };

    auto TwinSeg = [&](float d, float gapBefore, float rise) {
        float zNear = frontZ - gapBefore;
        float top = curTop + rise;
        float prevTop = curTop, prevZ = frontZ;
        StarArc(0, prevTop, prevZ, -2.55f, top, zNear, 3);
        StarArc(0, prevTop, prevZ, 2.55f, top, zNear, 3);
        for (float sx : {-2.55f, 2.55f}) {
            Plat(sx, zNear, 2.7f, d, top, 1, 0.88f);
            StarLineZ(sx, top, zNear - 2.5f, zNear - d + 2.5f, 4);
        }
        for (float side : {-1.0f, 1.0f}) {
            float bx = side * 3.98f;
            for (int i = 0; i < 8; ++i) {
                float sz = zNear - 0.7f - i * ((d - 1.4f) / 7.0f);
                Vector3 wc = {bx, top - 0.07f, sz};
                B(sz, M_PAINT).AddBox({0.10f, 0.88f, 0.88f}, Xf(wc), Pal::BlueFrame, GRAIN_Y);
                AddIconFace(B(sz, M_ICONS), Vector3Add(wc, Vector3Scale(Vector3{side, 0, 0}, 0.055f)), {side, 0, 0}, 0.84f, (i % 3 == 2) ? 1 : 0);
            }
        }
        curTop = top; curX = 0.0f; frontZ = zNear - d;
    };

    auto CpPad = [&](float gapBefore, float newX, float rise) {
        float zNear = frontZ - gapBefore;
        float top = curTop + rise;
        float px = Clampf(newX, -3.0f, 3.0f);
        float prevTop = curTop, prevZ = frontZ, prevX = curX;
        Plat(px, zNear, 15.0f, 13.0f, top, 1, 1.3f);
        StarArc(prevX, prevTop, prevZ, px, top, zNear, 3);
        SideRopes(px, 15.0f, zNear - 0.8f, zNear - 12.2f, top);
        CrateStack(px - 5.7f, top, zNear - 10.4f, 0.04f);
        CrateStack(px + 5.7f, top, zNear - 10.4f, -0.04f);
        StarLineZ(px, top, zNear - 2.4f, zNear - 8.5f, 3);
        Checkpoint cp; cp.wheelPos = {px, top + WHEEL_R, zNear - 5.8f}; cp.heading = 0.0f; cp.triggerZ = zNear - 2.6f; cp.triggerHalfW = 7.0f;
        checkpoints.push_back(cp);
    };

    auto RampSeg = [&](float rw, float runLen, float rise) {
        float z0 = frontZ, z1 = frontZ - runLen;
        float y0 = curTop, y1 = curTop + rise;
        Ramp r; r.x = curX; r.z0 = z0; r.z1 = z1; r.w = rw; r.y0 = y0; r.y1 = y1;
        ramps.push_back(r);
        float zc = (z0 + z1) * 0.5f;
        B(zc, M_PLANK).AddRampSolid(curX - rw * 0.5f, curX + rw * 0.5f, z0, z1, y0 - 1.2f, y0, y1, MatrixIdentity(), CColor(232, 210, 186), Pal::DarkWood, 1.0f / 7.0f, 1.0f / (8.0f * 0.72f), y1 - 1.2f);
        for (float side : {-1.0f, 1.0f}) {
            float sx = curX + side * (rw * 0.5f - 0.62f), hw = 0.52f;
            B(zc, M_PAINT).AddRampSolid(sx - hw, sx + hw, z0, z1, y0 - 0.04f, y0 + 0.012f, y1 + 0.012f, MatrixIdentity(), Pal::YellowPaint, Pal::YellowPaint, 0.2f, 0.4f, y1 - 0.04f);
        }
        for (float side : {-1.0f, 1.0f}) {
            float sx = curX + side * (rw * 0.5f + 0.08f);
            std::vector<Vector3> fpts;
            for (int i = 0; i <= 4; ++i) { float t = i / 4.0f; fpts.push_back({sx, Lerpf(y0, y1, t), Lerpf(z0, z1, t)}); }
            AddRopeFence(&ropes, B(zc, M_DARKWOOD), B(zc, M_GOLD), B(zc, M_ROPE), fpts, 2.4f);
        }
        for (int i = 0; i < 4; ++i) {
            float t = (i + 0.5f) / 4.0f;
            StarAt(curX, Lerpf(y0, y1, t) + 1.0f, Lerpf(z0, z1, t));
        }
        curTop = y1; frontZ = z1;
        TrackTop(y1);
    };

    // Triple-path ascent: bounce pads on a launch apron + center step stone two-hop fallback
    auto BounceClimb = [&](float riseToAdd, int seed) {
        float zNear = frontZ - 3.5f;
        float top0 = curTop, cx = curX;
        Plat(cx, zNear, 18.0f, 13.0f, top0, 0, 1.4f);
        float zc = zNear - 6.5f;
        Pad(cx - 5.0f, top0, zc + 1.2f);
        Pad(cx + 5.0f, top0, zc - 1.2f);
        for (int k = 0; k < 3; ++k) {
            StarAt(cx - 5.0f, top0 + 2.0f + k * 0.95f, zc + 1.2f - k * 1.4f);
            StarAt(cx + 5.0f, top0 + 2.0f + k * 0.95f, zc - 1.2f - k * 1.4f);
        }
        StarLineZ(cx, top0, zNear - 2.2f, zNear - 10.0f, 4);
        (void)seed;

        float prevZ = frontZ;
        float stepTop = top0 + riseToAdd * 0.42f;
        float stepNear = frontZ - 2.8f;
        Plat(cx, stepNear, 6.8f, 5.2f, stepTop, 0, 0.88f);
        StarArc(cx, top0, prevZ, cx, stepTop, stepNear, 3);

        float prevStepZ = frontZ, prevStepTop = curTop;
        float upperNear = frontZ - 2.8f;
        float nextTop = top0 + riseToAdd;
        Plat(cx, upperNear, 14.0f, 11.5f, nextTop, 1, 0.88f);
        StarArc(cx, prevStepTop, prevStepZ, cx, nextTop, upperNear, 3);
        RingAt(cx, top0 + 3.6f, upperNear + 4.8f);
    };

    auto RingRouteSeg = [&](int islands, float islandD, float islandW, int seed) {
        for (int i = 0; i < islands; ++i) {
            float zNear = frontZ - 7.2f;
            float nx = (i % 2 == 0) ? -1.4f : 1.4f;
            float top = curTop + (i % 2 == 0 ? 0.35f : -0.10f);
            float prevZ = frontZ, prevTop = curTop, prevX = curX;
            for (int r = 0; r < 3; ++r) {
                float t = (r + 1) / 4.0f;
                float rz = Lerpf(prevZ, zNear, t);
                float ry = Lerpf(prevTop, top, t) + 1.9f + std::sin(t * PI_F) * 1.25f;
                RingAt(Lerpf(prevX, nx, t), ry, rz);
            }
            Plat(nx, zNear, islandW, islandD, top, 2, 0.88f);
            StarLineZ(nx, top, zNear - 2.0f, zNear - islandD + 2.0f, 3);
            (void)seed;
        }
    };

    auto FinishPlaza = [&](float gapBefore) {
        float zNear = frontZ - gapBefore;
        float top = curTop;
        float prevTop = curTop, prevZ = frontZ, prevX = curX;
        Plat(0.0f, zNear, 18.0f, 28.0f, top, 0, 1.2f);
        StarArc(prevX, prevTop, prevZ, 0.0f, top, zNear, 3);
        float fz = zNear - 8.0f, fy = top;
        finishZ = fz; finishGroundY = fy;
        AddStartGate(B(fz, M_PAINT_RED), B(fz, M_PAINT), B(fz, M_DARKWOOD), B(fz, M_GOLD), B(fz, M_ROPE), solids, &bulbPositions, fz, fy, true);
        int nSq = 36; float spanW = 12.0f, sqW = spanW / nSq;
        for (int row = 0; row < 2; ++row) {
            for (int i = 0; i < nSq; ++i) {
                bool dark = ((i + row) % 2 == 0);
                Color c = dark ? CColor(58, 40, 30) : CColor(248, 240, 224);
                B(fz, M_PAINT).AddBox({sqW, 0.006f, 0.36f}, Xf({-spanW * 0.5f + (i + 0.5f) * sqW, fy + 0.005f, fz - 0.18f + row * 0.36f}), c, GRAIN_X);
            }
        }
        B(fz - 9, M_DARKWOOD).AddBox({2.4f, 1.3f, 2.4f}, Xf({0, fy + 0.65f, fz - 9.0f}), Pal::PostBrown, GRAIN_Y);
        B(fz - 9, M_PAINT).AddBox({2.5f, 0.16f, 2.5f}, Xf({0, fy + 1.3f, fz - 9.0f}), Pal::YellowPaint, GRAIN_X);
        solids.push_back({-1.25f, 1.25f, fy, fy + 1.38f, fz - 9.0f - 1.25f, fz - 9.0f + 1.25f});
        SideRopes(0.0f, 18.0f, zNear - 0.8f, zNear - 26.8f, top);
        CrateStack(-6.9f, top, fz - 5.4f, 0.06f);
        CrateStack(6.9f, top, fz - 5.4f, -0.06f);
        StarLineZ(0.0f, top, zNear - 1.6f, fz + 0.8f, 3);
    };

    // ==================== 16 curated sub-level scripts ====================
    switch (world * 4 + sub) {
        case 0: // 1-1 起步滚轮
            DeckSeg(20, 3.5f, 0.0f, 0, 20.0f, 0.0f, 0);
            DeckSeg(22, 3.5f, 0.0f, 3, 20.0f, 0.2f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(22, 4.0f, 0.0f, 1, 20.0f, 0.0f, 2);
            IslesSeg(2, 4.2f, 4.5f, 10.5f, 10.5f, 0.25f, 1.2f, false, 1);
            CpPad(4.0f, 0.0f, 0.2f);
            DeckSeg(24, 4.0f, 0.0f, 4, 20.0f, 0.0f, 0);
            FinishPlaza(4.5f);
            break;
        case 1: // 1-2 路桩小巷
            DeckSeg(22, 3.5f, 0.0f, 2, 20.0f, 0.0f, 0);
            NarrowSeg(3.8f, 13.0f, 3.5f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 1, 20.0f, 0.0f, 1);
            IslesSeg(3, 4.2f, 4.4f, 9.5f, 9.5f, 0.2f, 1.8f, false, 2);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 4, 20.0f, 0.2f, 2);
            FinishPlaza(4.5f);
            break;
        case 2: // 1-3 栏杆节拍
            DeckSeg(22, 3.5f, 0.0f, 3, 20.0f, 0.0f, 0);
            DeckSeg(24, 4.0f, 0.0f, 4, 20.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 5, 20.0f, 0.0f, 2);
            NarrowSeg(4.0f, 12.0f, 4.0f, 0.0f, 0.1f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 5, 20.0f, 0.0f, 3);
            FinishPlaza(4.5f);
            break;
        case 3: // 1-4 港尾冲刺
            DeckSeg(22, 3.5f, 0.0f, 2, 20.0f, 0.0f, 1);
            IslesSeg(3, 4.2f, 4.5f, 9.5f, 9.5f, 0.2f, 1.6f, false, 3);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 5, 20.0f, 0.0f, 0);
            NarrowSeg(3.6f, 13.0f, 4.0f, 0.0f, 0.2f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(22, 4.0f, 0.0f, 1, 20.0f, 0.0f, 3);
            DeckSeg(26, 4.2f, 0.0f, 5, 20.0f, 0.2f, 4);
            FinishPlaza(4.5f);
            break;
        case 4: // 2-1 摆锤走廊
            DeckSeg(24, 3.5f, 0.0f, 6, 20.0f, 0.0f, 0);
            DeckSeg(24, 4.2f, 0.0f, 6, 20.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(2, 4.2f, 4.6f, 10.0f, 10.0f, 0.2f, 1.4f, false, 2);
            DeckSeg(24, 4.2f, 0.0f, 6, 20.0f, 0.0f, 2);
            CpPad(4.0f, 0.0f, 0.0f);
            NarrowSeg(4.0f, 13.0f, 4.0f, 0.0f, 0.1f, 1);
            DeckSeg(24, 4.0f, 0.0f, 6, 20.0f, 0.0f, 3);
            FinishPlaza(4.5f);
            break;
        case 5: // 2-2 旋转扫杆
            DeckSeg(24, 3.5f, 0.0f, 7, 20.0f, 0.0f, 0);
            DeckSeg(24, 4.2f, 0.0f, 8, 20.0f, 0.0f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            NarrowSeg(4.2f, 14.0f, 4.0f, 0.0f, 0.15f, 1);
            DeckSeg(24, 4.0f, 0.0f, 7, 20.0f, 0.0f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 8, 20.0f, 0.0f, 2);
            DeckSeg(24, 4.2f, 0.0f, 7, 20.0f, 0.1f, 2);
            FinishPlaza(4.5f);
            break;
        case 6: // 2-3 滑块浮桥
            DeckSeg(22, 3.5f, 0.0f, 8, 20.0f, 0.0f, 0);
            IslesSeg(3, 4.2f, 4.5f, 9.5f, 9.2f, 0.2f, 1.5f, false, 4);
            CpPad(4.0f, 0.0f, 0.0f);
            NarrowSeg(4.0f, 12.0f, 3.8f, 0.0f, 0.1f, 1);
            DeckSeg(26, 4.0f, 0.0f, 8, 20.0f, 0.0f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            TwinSeg(13.0f, 4.0f, 0.15f);
            DeckSeg(26, 4.2f, 0.0f, 8, 20.0f, 0.0f, 2);
            FinishPlaza(4.5f);
            break;
        case 7: // 2-4 机关总动员
            DeckSeg(24, 3.5f, 0.0f, 6, 20.0f, 0.0f, 2);
            DeckSeg(24, 4.2f, 0.0f, 7, 20.0f, 0.1f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 8, 20.0f, 0.0f, 2);
            NarrowSeg(3.8f, 12.0f, 4.0f, 0.0f, 0.1f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.2f, 0.0f, 6, 20.0f, 0.0f, 3);
            DeckSeg(24, 4.2f, 0.0f, 7, 20.0f, 0.0f, 3);
            FinishPlaza(4.5f);
            break;
        case 8: // 3-1 滚酪坡道
            DeckSeg(26, 3.5f, 0.0f, 9, 20.0f, 0.0f, 0);
            RampSeg(9.0f, 11.0f, 1.8f);
            DeckSeg(24, -0.25f, 0.0f, 9, 20.0f, 0.0f, 1);
            CpPad(4.0f, 0.0f, 0.1f);
            DeckSeg(26, 4.2f, 0.0f, 9, 20.0f, 0.0f, 2);
            IslesSeg(2, 4.2f, 4.5f, 10.5f, 10.5f, 0.25f, 1.2f, false, 5);
            CpPad(4.0f, 0.0f, 0.0f);
            RampSeg(9.0f, 10.0f, 1.6f);
            DeckSeg(24, -0.25f, 0.0f, 9, 20.0f, 0.0f, 3);
            FinishPlaza(4.5f);
            break;
        case 9: // 3-2 弹跳奶酪
            DeckSeg(24, 3.5f, 0.0f, 11, 20.0f, 0.0f, 0);
            BounceClimb(1.9f, 0);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 11, 20.0f, 0.0f, 1);
            IslesSeg(2, 4.2f, 4.5f, 10.5f, 10.5f, 0.25f, 1.2f, true, 6);
            CpPad(4.0f, 0.0f, 0.0f);
            BounceClimb(1.9f, 1);
            DeckSeg(24, 4.0f, 0.0f, 11, 20.0f, 0.0f, 2);
            FinishPlaza(4.5f);
            break;
        case 10: // 3-3 蒸汽窄梁
            DeckSeg(24, 3.5f, 0.0f, 10, 20.0f, 0.0f, 0);
            NarrowSeg(4.2f, 15.0f, 4.0f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 10, 20.0f, 0.1f, 1);
            NarrowSeg(3.8f, 14.0f, 4.2f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 12, 20.0f, 0.0f, 0);
            FinishPlaza(4.5f);
            break;
        case 11: // 3-4 工坊大逃亡
            DeckSeg(26, 3.5f, 0.0f, 12, 20.0f, 0.0f, 1);
            RampSeg(9.0f, 11.0f, 1.8f);
            DeckSeg(24, -0.25f, 0.0f, 11, 20.0f, 0.0f, 2);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 9, 20.0f, 0.0f, 3);
            NarrowSeg(3.8f, 13.0f, 4.0f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 10, 20.0f, 0.0f, 2);
            DeckSeg(26, 4.2f, 0.0f, 12, 20.0f, 0.1f, 2);
            FinishPlaza(4.5f);
            break;
        case 12: // 4-1 暮光初跃
            DeckSeg(20, 3.5f, 0.0f, 0, 20.0f, 0.0f, 1);
            IslesSeg(3, 4.2f, 4.8f, 9.5f, 9.5f, 0.25f, 1.5f, true, 7);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(3, 4.4f, 4.8f, 9.0f, 9.2f, 0.25f, 2.0f, true, 8);
            NarrowSeg(4.0f, 13.0f, 4.2f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 4, 20.0f, 0.1f, 2);
            IslesSeg(2, 4.2f, 4.5f, 10.0f, 10.0f, 0.2f, 1.3f, true, 9);
            FinishPlaza(4.5f);
            break;
        case 13: // 4-2 星环航线
            RingRouteSeg(2, 7.5f, 8.0f, 0);
            CpPad(4.0f, 0.0f, 0.2f);
            RingRouteSeg(3, 7.2f, 7.6f, 1);
            NarrowSeg(4.2f, 12.0f, 4.0f, 0.0f, 0.2f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            RingRouteSeg(3, 7.2f, 7.6f, 2);
            FinishPlaza(4.5f);
            break;
        case 14: // 4-3 炉火高塔
            RampSeg(9.0f, 10.0f, 1.8f);
            DeckSeg(24, -0.25f, 0.0f, 11, 20.0f, 0.0f, 3);
            BounceClimb(2.0f, 2);
            CpPad(4.0f, 0.0f, 0.0f);
            RampSeg(8.5f, 10.0f, 1.8f);
            NarrowSeg(3.8f, 13.0f, -0.2f, 0.0f, 0.0f, 1);
            BounceClimb(2.0f, 3);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(2, 4.2f, 4.6f, 10.0f, 10.0f, 0.25f, 1.3f, true, 10);
            FinishPlaza(4.5f);
            break;
        case 15: // 4-4 巅峰奶酪王
            DeckSeg(26, 3.5f, 0.0f, 5, 20.0f, 0.0f, 1);
            DeckSeg(24, 4.2f, 0.0f, 6, 20.0f, 0.0f, 4);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.2f, 0.0f, 7, 20.0f, 0.1f, 4);
            NarrowSeg(3.6f, 13.0f, 4.0f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 12, 20.0f, 0.0f, 3);
            RingRouteSeg(2, 7.5f, 8.0f, 3);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 5, 20.0f, 0.0f, 5);
            FinishPlaza(4.5f);
            break;
        // ==================== 第 5 章 极光冰海峡（冰面 + 加速带 + 崩塌平台） ====================
        case 16: // 5-1 冰原初滑
            DeckSeg(22, 3.5f, 0.0f, 13, 20.0f, 0.0f, 1);
            DeckSeg(26, 4.0f, 0.0f, 14, 20.0f, 0.0f, 2);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(3, 4.4f, 4.8f, 10.0f, 10.0f, 0.15f, 1.8f, false, 11);
            DeckSeg(26, 4.0f, 0.0f, 14, 20.0f, 0.0f, 3);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 13, 20.0f, 0.2f, 4);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(2, 4.6f, 4.8f, 9.5f, 9.8f, 0.2f, 1.5f, true, 12);
            FinishPlaza(4.5f);
            break;
        case 17: // 5-2 碎冰桥阵
            DeckSeg(20, 3.5f, 0.0f, 0, 20.0f, 0.0f, 5);
            CrumbleChain(4, 3.4f, 2.2f, 8.8f, 5.6f, 0.10f);
            DeckSeg(18, 3.6f, 0.0f, 13, 20.0f, 0.2f, 6);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 14, 20.0f, 0.0f, 7);
            CrumbleChain(5, 3.2f, 2.3f, 8.4f, 5.4f, 0.08f);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(3, 4.3f, 4.7f, 9.5f, 9.8f, 0.2f, 1.6f, true, 13);
            CpPad(4.0f, 0.0f, 0.0f);
            CrumbleChain(4, 3.2f, 2.2f, 8.6f, 5.4f, 0.06f);
            DeckSeg(20, 3.5f, 0.0f, 0, 20.0f, 0.0f, 8);
            FinishPlaza(4.5f);
            break;
        case 18: // 5-3 冰面扫杆
            DeckSeg(24, 3.5f, 0.0f, 14, 20.0f, 0.0f, 9);
            DeckSeg(26, 4.0f, 0.0f, 7, 20.0f, 0.0f, 10);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 14, 20.0f, 0.0f, 11);
            NarrowSeg(4.2f, 13.0f, 3.8f, 0.0f, 0.15f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            GlideSpan(2, 3.8f, 5.0f, 10.0f, 10.0f, 0.2f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 17, 20.0f, 0.0f, 12);
            FinishPlaza(4.5f);
            break;
        case 19: // 5-4 极光狂飙
            DeckSeg(24, 3.5f, 0.0f, 15, 20.0f, 0.0f, 13);
            DeckSeg(26, 4.0f, 0.0f, 14, 20.0f, 0.1f, 14);
            CpPad(4.0f, 0.0f, 0.0f);
            CrumbleChain(4, 3.4f, 2.2f, 8.4f, 5.4f, 0.1f);
            DeckSeg(24, 3.8f, 0.0f, 13, 20.0f, 0.3f, 15);
            CpPad(4.0f, 0.0f, 0.0f);
            GlideSpan(3, 3.8f, 5.2f, 9.8f, 9.8f, 0.25f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 18, 20.0f, 0.0f, 16);
            IslesSeg(2, 4.4f, 4.8f, 9.5f, 9.8f, 0.2f, 1.6f, true, 17);
            FinishPlaza(4.8f);
            break;
        // ==================== 第 6 章 熔心芝士火山（滚酪 + 蒸汽 + 崩塌桥） ====================
        case 20: // 6-1 熔岩滚酪
            DeckSeg(26, 3.5f, 0.0f, 9, 20.0f, 0.3f, 20);
            DeckSeg(24, 4.0f, 0.0f, 13, 20.0f, 0.2f, 21);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 12, 20.0f, 0.1f, 22);
            DeckSeg(26, 4.2f, 0.0f, 17, 20.0f, 0.0f, 23);
            CpPad(4.0f, 0.0f, 0.0f);
            IslesSeg(3, 4.3f, 4.8f, 9.6f, 9.8f, 0.2f, 1.8f, false, 24);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 9, 20.0f, 0.3f, 25);
            FinishPlaza(4.5f);
            break;
        case 21: // 6-2 蒸汽裂谷
            DeckSeg(24, 3.5f, 0.0f, 10, 20.0f, 0.2f, 26);
            CrumbleChain(4, 3.4f, 2.2f, 8.6f, 5.4f, 0.1f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 10, 20.0f, 0.1f, 27);
            IslesSeg(3, 4.2f, 4.6f, 9.5f, 9.5f, 0.2f, 1.5f, false, 28);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 17, 20.0f, 0.1f, 29);
            CrumbleChain(4, 3.2f, 2.2f, 8.4f, 5.4f, 0.08f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 10, 20.0f, 0.2f, 30);
            FinishPlaza(4.5f);
            break;
        case 22: // 6-3 炽焰坡道
            RampSeg(10.0f, 10.0f, 2.0f);
            DeckSeg(26, 4.0f, 0.0f, 9, 20.0f, 0.2f, 31);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 18, 20.0f, 0.1f, 32);
            GlideSpan(3, 4.0f, 5.2f, 10.0f, 10.0f, 0.3f);
            CpPad(4.0f, 0.0f, 0.0f);
            RampSeg(9.0f, 10.0f, 1.9f);
            DeckSeg(24, 3.8f, 0.0f, 15, 20.0f, 0.1f, 33);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 12, 20.0f, 0.2f, 34);
            FinishPlaza(4.5f);
            break;
        case 23: // 6-4 火山大喷发
            DeckSeg(26, 3.5f, 0.0f, 12, 20.0f, 0.2f, 35);
            DeckSeg(24, 4.0f, 0.0f, 16, 20.0f, 0.1f, 36);
            CpPad(4.0f, 0.0f, 0.0f);
            CrumbleChain(5, 3.2f, 2.2f, 8.4f, 5.2f, 0.1f);
            DeckSeg(24, 3.6f, 0.0f, 13, 20.0f, 0.2f, 37);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 17, 20.0f, 0.1f, 38);
            IslesSeg(3, 4.4f, 4.8f, 9.2f, 9.6f, 0.2f, 1.8f, true, 39);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 16, 20.0f, 0.0f, 40);
            FinishPlaza(4.6f);
            break;
        // ==================== 第 7 章 霓虹加速星港（加速光带 + 星环极速） ====================
        case 24: // 7-1 霓虹推进
            DeckSeg(24, 3.5f, 0.0f, 13, 20.0f, 0.0f, 41);
            DeckSeg(26, 3.8f, 0.0f, 13, 20.0f, 0.1f, 42);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 15, 20.0f, 0.1f, 43);
            NarrowSeg(4.4f, 13.0f, 4.0f, 0.0f, 0.1f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 3.8f, 0.0f, 14, 20.0f, 0.0f, 44);
            DeckSeg(26, 4.0f, 0.0f, 7, 20.0f, 0.0f, 45);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 13, 20.0f, 0.0f, 46);
            FinishPlaza(4.5f);
            break;
        case 25: // 7-2 星环极速
            DeckSeg(24, 3.5f, 0.0f, 15, 20.0f, 0.0f, 47);
            RingRouteSeg(2, 8.0f, 8.5f, 48);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 18, 20.0f, 0.0f, 49);
            IslesSeg(3, 4.4f, 4.8f, 9.6f, 9.8f, 0.25f, 1.8f, true, 50);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 4.0f, 0.0f, 15, 20.0f, 0.1f, 51);
            RingRouteSeg(2, 7.5f, 8.0f, 52);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 13, 20.0f, 0.0f, 53);
            FinishPlaza(4.5f);
            break;
        case 26: // 7-3 光梭窄桥
            NarrowSeg(4.4f, 12.0f, 3.5f, 0.0f, 0.1f, 1);
            DeckSeg(24, 3.6f, 0.0f, 8, 20.0f, 0.0f, 54);
            CpPad(4.0f, 0.0f, 0.0f);
            TwinSeg(12.0f, 4.0f, 0.2f);
            DeckSeg(26, 4.0f, 0.0f, 16, 20.0f, 0.0f, 55);
            CpPad(4.0f, 0.0f, 0.0f);
            NarrowSeg(3.6f, 13.5f, 4.2f, 0.0f, 0.2f, 1);
            DeckSeg(24, 3.8f, 0.0f, 13, 20.0f, 0.0f, 56);
            CpPad(4.0f, 0.0f, 0.0f);
            TwinSeg(12.0f, 4.0f, 0.2f);
            DeckSeg(24, 4.0f, 0.0f, 17, 20.0f, 0.0f, 57);
            FinishPlaza(4.5f);
            break;
        case 27: // 7-4 超新星冲刺
            DeckSeg(24, 3.5f, 0.0f, 15, 20.0f, 0.0f, 58);
            DeckSeg(24, 4.0f, 0.0f, 14, 20.0f, 0.0f, 59);
            CpPad(4.0f, 0.0f, 0.0f);
            CrumbleChain(4, 3.2f, 2.2f, 8.4f, 5.4f, 0.1f);
            RingRouteSeg(2, 7.5f, 8.0f, 60);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 7, 20.0f, 0.1f, 61);
            NarrowSeg(3.8f, 13.0f, 3.8f, 0.0f, 0.1f, 1);
            CpPad(4.0f, 0.0f, 0.0f);
            GlideSpan(3, 3.8f, 5.2f, 9.6f, 9.6f, 0.2f);
            DeckSeg(24, 3.6f, 0.0f, 15, 20.0f, 0.0f, 62);
            FinishPlaza(4.5f);
            break;
        // ==================== 第 8 章 奶酪王座碎星殿（全机制终极混编） ====================
        case 28: // 8-1 王座引桥
            DeckSeg(24, 3.5f, 0.0f, 14, 20.0f, 0.0f, 63);
            CrumbleChain(3, 3.4f, 2.2f, 8.8f, 5.6f, 0.1f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 3.8f, 0.0f, 18, 20.0f, 0.0f, 64);
            GlideSpan(2, 4.0f, 5.2f, 10.0f, 10.0f, 0.2f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 16, 20.0f, 0.1f, 65);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 17, 20.0f, 0.1f, 66);
            FinishPlaza(4.5f);
            break;
        case 29: // 8-2 碎星天梯
            BounceClimb(2.2f, 67);
            CrumbleChain(4, 3.4f, 2.2f, 8.4f, 5.4f, 0.25f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 3.6f, 0.0f, 13, 20.0f, 0.2f, 68);
            BounceClimb(2.2f, 69);
            IslesSeg(3, 4.4f, 4.9f, 9.0f, 9.6f, 0.25f, 1.8f, true, 70);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(24, 3.8f, 0.0f, 18, 20.0f, 0.2f, 71);
            GlideSpan(3, 4.0f, 5.3f, 9.6f, 9.8f, 0.3f);
            CpPad(4.0f, 0.0f, 0.0f);
            FinishPlaza(4.5f);
            break;
        case 30: // 8-3 万象机关阵
            DeckSeg(26, 3.5f, 0.0f, 17, 20.0f, 0.1f, 72);
            DeckSeg(26, 4.0f, 0.0f, 14, 20.0f, 0.1f, 73);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 16, 20.0f, 0.0f, 74);
            GlideSpan(2, 3.8f, 5.2f, 10.0f, 10.0f, 0.2f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 12, 20.0f, 0.2f, 75);
            CrumbleChain(4, 3.2f, 2.2f, 8.4f, 5.4f, 0.1f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.0f, 0.0f, 18, 20.0f, 0.1f, 76);
            IslesSeg(2, 4.4f, 4.8f, 9.4f, 9.8f, 0.2f, 1.6f, true, 77);
            FinishPlaza(4.8f);
            break;
        case 31: // 8-4 奶酪王座终试
            DeckSeg(26, 3.5f, 0.0f, 15, 20.0f, 0.0f, 78);
            DeckSeg(26, 4.2f, 0.0f, 16, 20.0f, 0.1f, 79);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 14, 20.0f, 0.0f, 80);
            CrumbleChain(5, 3.2f, 2.2f, 8.4f, 5.2f, 0.12f);
            CpPad(4.0f, 0.0f, 0.0f);
            DeckSeg(26, 4.2f, 0.0f, 12, 20.0f, 0.2f, 81);
            GlideSpan(3, 3.8f, 5.3f, 9.6f, 9.8f, 0.3f);
            CpPad(4.0f, 0.0f, 0.0f);
            RingRouteSeg(2, 7.5f, 8.0f, 82);
            DeckSeg(26, 4.2f, 0.0f, 17, 20.0f, 0.1f, 83);
            BounceClimb(2.4f, 84);
            DeckSeg(26, 4.0f, 0.0f, 5, 20.0f, 0.0f, 85);
            FinishPlaza(5.0f);
            break;
    }

    // Difficulty tuning pass: faster moving hazards & extra rolling cheeses on wide non-checkpoint decks.
    // Chapter 1 sub 1 gets +11.5% speed up to Chapter 8 sub 4 capped at +82%; higher star goals & tighter gold times above.
    float speedMul = std::min(1.82f, 1.08f + 0.075f * (float)world + 0.035f * (float)sub);
    for (auto& o : obstacles) {
        if (o.type == OB_PENDULUM || o.type == OB_SPINNER || o.type == OB_SLIDER || o.type == OB_ROLL_CHEESE) {
            o.speed *= speedMul;
        }
    }
    // Add fair, side-passable rolling cheeses on wide ordinary decks (never on ice/crumble, checkpoints or right at corners)
    std::vector<Platform> deckCopy = platforms;
    for (auto& p : deckCopy) {
        if (p.isDeck || p.surfType != 0 || p.d < 23.5f || p.w < 19.0f) continue;
        // Skip platforms near finish gate and near starting area (no ambush within 12m of spawn)
        if (p.z + p.d * 0.5f < finishZ + 28.0f) continue;
        if (p.z + p.d * 0.5f > startPos.z - 12.0f) continue;
        // Skip if already has >= 1 roller or slider nearby to keep fair spacing
        int crowded = 0;
        for (auto& o : obstacles) {
            if (!o.isStatic && (o.type == OB_ROLL_CHEESE || o.type == OB_SLIDER || o.type == OB_SPINNER) &&
                std::abs(o.z - p.z) < p.d * 0.5f && std::abs(o.x - p.x) < p.w * 0.5f) crowded++;
        }
        if (crowded > 0) continue;
        Obstacle rc; rc.type = OB_ROLL_CHEESE; rc.isStatic = false;
        rc.radius = 0.86f; rc.amp = std::min(4.2f, p.w * 0.21f); rc.speed = 1.45f; rc.phase = 0.7f;
        rc.x = p.x; rc.y = p.top; rc.z = p.z - 1.5f;
        rc.curPos = {rc.x + std::sin(rc.phase) * rc.amp, rc.y + rc.radius, rc.z}; rc.prevPos = rc.curPos;
        rc.speed *= speedMul;
        obstacles.push_back(rc);
    }

    // Original vista: floating Swiss-cheese archipelago far beside/below track (zero overhead black beams!)
    AddFloatingCheeseArchipelago(campaignWorld, trackMaxY, finishZ, B);
}

void Level::Build(int modeId, int campaignW, int campaignSub) {
    Unload();
    campaignWorld = (campaignW >= 0) ? std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, campaignW)) : -1;
    campaignSub = std::max(0, std::min(3, campaignSub));
    mode = (campaignW >= 0) ? 4 : modeId; // campaign uses mode>=1 pickup/perfect-land rules
    if (campaignWorld >= 0) {
        sunset = CAMPAIGN_WORLDS[campaignWorld].sunset;
        lightDir = (sunset > 0.6f) ? Vector3Normalize({-0.62f, 0.46f, -0.38f}) : Vector3Normalize({-0.55f, 0.74f, -0.38f});
    } else {
        sunset = (mode == 3) ? 1.0f : 0.0f;
        lightDir = (mode == 3) ? Vector3Normalize({-0.62f, 0.46f, -0.38f}) : Vector3Normalize({-0.55f, 0.74f, -0.38f});
    }
    curTime = 0.0f;
    startPos = {0, WHEEL_R, 2.0f};
    startHeading = 0.0f;

    // Static chunk builders keyed by (chunkIndex, matId)
    // Chunk index by Z slabs of 36m: idx = floor(z / 36.0)
    auto keyOf = [](float z, int matId) -> int {
        int cz = (int)std::floor(z / 36.0f);
        // pack cz and matId
        return (cz + 100) * 64 + matId;
    };
    std::map<int, MeshBuilder> builders;
    auto B = [&](float z, int matId) -> MeshBuilder& { return builders[keyOf(z, matId)]; };

    if (campaignW < 0) {
    // ---- 1. Start wooden deck ----
    Platform startDeck;
    startDeck.x = 0; startDeck.z = -30; startDeck.w = 22.0f; startDeck.d = 80.0f; startDeck.top = 0.0f; startDeck.thick = 2.2f; startDeck.isDeck = true; startDeck.stripe = 3;
    platforms.push_back(startDeck);
    // Top plank deck: warm oak with long planks along Z
    B(0, M_PLANK).AddBox({22.0f, 0.5f, 80.0f}, Xf({0, -0.25f, -30.0f}), CColor(242, 222, 198), GRAIN_Z, 1.0f / 7.0f, 1.0f / (8.0f * 0.72f));
    B(0, M_DARKWOOD).AddBox({21.8f, 1.6f, 79.8f}, Xf({0, -1.3f, -30.0f}), CColor(220, 200, 190), GRAIN_Z);

    // Start gate at z = 0
    AddStartGate(B(0, M_PAINT_RED), B(0, M_PAINT), B(0, M_DARKWOOD), B(0, M_GOLD), B(0, M_ROPE), solids, &bulbPositions, 0.0f, 0.0f, false);

    // Rope fences along start deck sides at x = +-8.6 from z = -5 to z = -67 (with brass ball posts)
    for (float side : {-8.6f, 8.6f}) {
        std::vector<Vector3> pts;
        for (float z = -5.0f; z >= -67.0f; z -= 15.5f) pts.push_back({side, 0.0f, z});
        pts.push_back({side, 0.0f, -67.0f});
        // Split by Z chunk boundaries so posts/ropes go into local chunks:
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            Vector3 a = pts[i], b = pts[i + 1];
            float midZ = (a.z + b.z) * 0.5f;
            AddRopeFence(&ropes, B(midZ, M_DARKWOOD), B(midZ, M_GOLD), B(midZ, M_ROPE), {a, b}, 2.6f);
        }
    }

    // Blue-bordered icon crate clusters outside rope fences (signature in f_4, f_8, f_10!)
    struct CrateSpot { float x, z, s; int stack; float yaw; int kind; };
    std::vector<CrateSpot> crateSpots = {
        {-10.3f, -7.5f, 1.45f, 2, 0.08f, 0}, {-11.8f, -8.2f, 1.45f, 1, -0.05f, 1},
        {10.4f, -12.5f, 1.45f, 2, -0.06f, 0}, {11.9f, -12.5f, 1.45f, 2, 0.04f, 2},
        {-10.5f, -18.0f, 1.5f, 2, -0.05f, 1}, {-10.4f, -19.6f, 1.5f, 1, 0.1f, 0},
        {10.6f, -23.0f, 1.45f, 1, 0.07f, 3}, {12.0f, -23.2f, 1.45f, 2, -0.08f, 0},
        {-10.3f, -28.5f, 1.45f, 2, 0.04f, 2}, {10.8f, -33.0f, 1.5f, 2, -0.05f, 0},
        {-10.6f, -43.0f, 1.5f, 2, 0.06f, 0}, {-12.0f, -42.5f, 1.5f, 1, -0.05f, 3},
        {10.6f, -47.0f, 1.5f, 2, -0.06f, 1}, {12.1f, -47.4f, 1.5f, 2, 0.04f, 2},
        {-10.5f, -57.5f, 1.45f, 2, 0.05f, 3}, {10.5f, -59.0f, 1.45f, 2, -0.06f, 0}
    };
    for (size_t i = 0; i < crateSpots.size(); ++i) {
        auto& cs = crateSpots[i];
        int stack = cs.stack;
        Rng crng(2000 + (uint32_t)i);
        for (int k = 0; k < stack; ++k) {
            Vector3 bot = {cs.x + crng.Range(-0.03f, 0.03f), 0.0f + k * cs.s, cs.z + crng.Range(-0.03f, 0.03f)};
            AddIconCrateMeshes(B(bot.z, M_PAINT), B(bot.z, M_ICONS), bot, cs.s, (k == 0) ? cs.kind : ((cs.kind + 1) % 4), cs.yaw + crng.Range(-0.04f, 0.04f));
            SolidBox sb = {bot.x - cs.s * 0.5f, bot.x + cs.s * 0.5f, bot.y, bot.y + cs.s, bot.z - cs.s * 0.5f, bot.z + cs.s * 0.5f};
            solids.push_back(sb);
        }
    }
    // Extra side-by-side companion crates (like f_10 2x2 clusters)
    struct PairC { float x, z; };
    for (auto pc : {PairC{11.85f, -12.6f}, PairC{-11.9f, -28.6f}, PairC{12.2f, -33.1f}}) {
        for (int k = 0; k < 2; ++k) {
            Vector3 bot = {pc.x, k * 1.45f, pc.z};
            AddIconCrateMeshes(B(bot.z, M_PAINT), B(bot.z, M_ICONS), bot, 1.45f, k == 0 ? 1 : 0, 0.05f);
            SolidBox sb = {bot.x - 0.725f, bot.x + 0.725f, bot.y, bot.y + 1.45f, bot.z - 0.725f, bot.z + 0.725f};
            solids.push_back(sb);
        }
    }

    // Scattered red bollards on start deck (organic slalom matching f_1.2, f_2, f_10)
    struct BPos { float x, z; };
    std::vector<BPos> bollards = {
        {-3.7f, -8.8f}, {4.3f, -10.6f}, {7.0f, -9.5f},
        {-5.6f, -14.2f}, {-1.5f, -14.8f}, {2.8f, -15.2f}, {6.4f, -14.0f},
        {-6.8f, -20.0f}, {-3.1f, -20.2f}, {1.3f, -20.8f}, {5.1f, -19.8f},
        {-5.0f, -25.2f}, {-0.8f, -25.8f}, {4.3f, -25.0f}, {7.2f, -24.2f},
        {-7.2f, -35.5f}, {7.2f, -36.0f}, {-7.3f, -47.0f}, {7.3f, -47.5f}, {-7.0f, -57.0f}, {7.0f, -56.5f}
    };
    for (auto& bp : bollards) {
        AddBollardGeometry(B(bp.z, M_DARKWOOD), B(bp.z, M_SMOOTH), B(bp.z, M_GOLD), bp.x, 0.0f, bp.z);
        Obstacle o; o.type = OB_BOLLARD; o.isStatic = true;
        o.x = bp.x; o.y = 0.0f; o.z = bp.z; o.radius = 0.30f; o.h = 1.98f; o.curPos = {bp.x, 0.0f, bp.z}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    }

    // Four signature hurdles: yellow bar, blue-white-blue, red-white medium, red-white tall
    AddHurdleStatic(obstacles, B(-30.2f, M_PAINT_RED), B(-30.2f, M_PAINT), B(-30.2f, M_DARKWOOD), B(-30.2f, M_GOLD), 0, 0.0f, -30.2f, 0, 0.43f);
    AddHurdleStatic(obstacles, B(-40.5f, M_PAINT_RED), B(-40.5f, M_PAINT), B(-40.5f, M_DARKWOOD), B(-40.5f, M_GOLD), 0, 0.0f, -40.5f, 1, 0.82f);
    AddHurdleStatic(obstacles, B(-51.5f, M_PAINT_RED), B(-51.5f, M_PAINT), B(-51.5f, M_DARKWOOD), B(-51.5f, M_GOLD), 0, 0.0f, -51.5f, 2, 1.25f);
    AddHurdleStatic(obstacles, B(-62.2f, M_PAINT_RED), B(-62.2f, M_PAINT), B(-62.2f, M_DARKWOOD), B(-62.2f, M_GOLD), 0, 0.0f, -62.2f, 2, 1.85f);

    // ---- 2. Ramp with yellow side stripes and brass-ball rope fences ----
    Ramp ramp; ramp.x = 0; ramp.z0 = -68.0f; ramp.z1 = -78.0f; ramp.w = 9.6f; ramp.y0 = 0.0f; ramp.y1 = 1.85f;
    ramps.push_back(ramp);
    // Ramp body (plank surface with grain along Z)
    B(-73.0f, M_PLANK).AddRampSolid(-4.8f, 4.8f, -68.0f, -78.0f, -1.2f, 0.0f, 1.85f, MatrixIdentity(), CColor(232, 210, 186), Pal::DarkWood, 1.0f / 7.0f, 1.0f / (8.0f * 0.72f), 1.85f - 1.2f);
    // Yellow side painted stripes flush on slope (f_16)
    for (float sx : {-4.18f, 4.18f}) {
        float halfW = 0.52f;
        B(-73.0f, M_PAINT).AddRampSolid(sx - halfW, sx + halfW, -68.0f, -78.0f, -0.035f, 0.012f, 1.862f, MatrixIdentity(), Pal::YellowPaint, Pal::YellowPaint, 0.2f, 0.4f, 1.85f - 0.035f);
    }
    // Ramp side skirt fascia & rope fences following slope
    for (float sx : {-4.88f, 4.88f}) {
        std::vector<Vector3> fpts;
        for (int i = 0; i <= 4; ++i) {
            float t = (float)i / 4;
            float z = Lerpf(-68.0f, -78.0f, t);
            float y = Lerpf(0.0f, 1.85f, t);
            fpts.push_back({sx, y, z});
        }
        AddRopeFence(&ropes, B(-73.0f, M_DARKWOOD), B(-73.0f, M_GOLD), B(-73.0f, M_ROPE), fpts, 2.4f);
    }

    // ---- 3. Floating platforms ----
    std::vector<Platform> plats;
    auto AddP = [&](float x, float z, float w, float d, float top, int stripe = 0) {
        Platform p; p.x = x; p.z = z; p.w = w; p.d = d; p.top = top; p.thick = 0.88f; p.stripe = stripe; p.isDeck = false;
        platforms.push_back(p); plats.push_back(p);
        AddPlatformStatic(B(z, M_PLANK), B(z, M_DARKWOOD), B(z, M_PAINT), B(z, M_PAINT_RED), p);
    };

    AddP(0.0f, -84.0f, 12.6f, 12.0f, 1.85f, 0);         // P1: z -78..-90
    AddP(0.0f, -100.0f, 11.6f, 11.0f, 2.25f, 0);        // P2: -94.5..-105.5
    AddP(-0.7f, -116.25f, 11.0f, 11.5f, 2.65f, 0);      // P3: -110.5..-122
    AddP(-0.2f, -127.5f, 3.5f, 11.0f, 2.65f, 0);        // Narrow bridge: -122..-133
    AddP(0.4f, -143.0f, 12.0f, 11.0f, 3.0f, 0);         // P4: -137.5..-148.5
    AddP(-2.55f, -154.0f, 2.7f, 11.0f, 3.0f, 1);        // Twin bridge L
    AddP(2.55f, -154.0f, 2.7f, 11.0f, 3.0f, 1);         // Twin bridge R
    AddP(0.0f, -166.5f, 13.5f, 14.0f, 3.4f, 0);         // P5: -159.5..-173.5
    AddP(-1.8f, -180.95f, 6.2f, 6.5f, 3.8f, 0);         // Step 1: -177.7..-184.2
    AddP(1.8f, -191.65f, 6.2f, 6.5f, 4.2f, 0);          // Step 2: -188.4..-194.9
    AddP(0.0f, -202.35f, 7.2f, 6.5f, 4.6f, 1);          // Step 3: -199.1..-205.6
    AddP(0.0f, -222.8f, 17.0f, 26.4f, 5.2f, 0);         // Finish platform: -209.6..-236

    // Blue & icon details on platforms:
    // Blue-white hurdle on P5 (baseY = 3.4, z = -164.5)
    AddHurdleStatic(obstacles, B(-164.5f, M_PAINT_RED), B(-164.5f, M_PAINT), B(-164.5f, M_DARKWOOD), B(-164.5f, M_GOLD), 0, 3.4f, -164.5f, 1, 0.80f);
    // Two red bollards on P4 (baseY = 3.0)
    for (float bx : {-3.2f, 3.5f}) {
        AddBollardGeometry(B(-143.2f, M_DARKWOOD), B(-143.2f, M_SMOOTH), B(-143.2f, M_GOLD), bx, 3.0f, -143.2f);
        Obstacle o; o.type = OB_BOLLARD; o.isStatic = true;
        o.x = bx; o.y = 3.0f; o.z = -143.2f; o.radius = 0.30f; o.h = 1.98f; o.curPos = {bx, 3.0f, -143.2f}; o.prevPos = o.curPos;
        obstacles.push_back(o);
    }
    // Icon crate stacks on P5 rear corners (on top of platform)
    for (float cx : {-5.3f, 5.3f}) {
        Vector3 bot = {cx, 3.4f, -171.2f};
        AddIconCrateMeshes(B(bot.z, M_PAINT), B(bot.z, M_ICONS), bot, 1.25f, cx < 0 ? 0 : 1, 0.05f);
        Vector3 bot2 = {cx, 4.65f, -171.2f};
        AddIconCrateMeshes(B(bot2.z, M_PAINT), B(bot2.z, M_ICONS), bot2, 1.25f, cx < 0 ? 2 : 3, -0.04f);
        solids.push_back({cx - 0.63f, cx + 0.63f, 3.4f, 5.9f, -171.2f - 0.63f, -171.2f + 0.63f});
    }

    // Peg rows & icon signs along narrow bridge and twin bridges (visual authenticity from f_16/f_20)
    AddPegRow(B(-127.5f, M_DARKWOOD), {-1.82f, 2.65f, -122.5f}, {-1.82f, 2.65f, -132.5f}, 0.38f, 0.28f);
    for (float side : {-1.0f, 1.0f}) {
        // Blue icon signboards on outer side of twin bridges (f_16 look)
        float bx = side * 3.98f;
        for (int i = 0; i < 7; ++i) {
            float sz = -149.6f - i * 1.4f;
            Vector3 wc = {bx, 2.58f, sz};
            Vector3 wn = {side, 0, 0};
            B(sz, M_PAINT).AddBox({0.10f, 0.88f, 0.88f}, Xf(wc), Pal::BlueFrame, GRAIN_Y);
            AddIconFace(B(sz, M_ICONS), Vector3Add(wc, Vector3Scale(wn, 0.055f)), wn, 0.84f, (i % 3 == 2) ? 1 : 0);
        }
    }

    // Rope fences on platform edges (partial segments so open jump fronts stay open!)
    auto AddPlatRope = [&](float x0, float z0, float x1, float z1, float y) {
        AddRopeFence(&ropes, B((z0 + z1) * 0.5f, M_DARKWOOD), B((z0 + z1) * 0.5f, M_GOLD), B((z0 + z1) * 0.5f, M_ROPE), {{x0, y, z0}, {x1, y, z1}}, 2.4f);
    };
    AddPlatRope(-5.9f, -78.4f, -5.9f, -89.4f, 1.85f); // P1 left fence
    AddPlatRope(5.9f, -78.4f, 5.9f, -82.5f, 1.85f);   // P1 short right rear corner
    AddPlatRope(-5.5f, -95.0f, -5.5f, -104.5f, 2.25f); // P2 left fence
    AddPlatRope(5.5f, -95.0f, 5.5f, -101.0f, 2.25f);
    AddPlatRope(-5.8f, -111.0f, -5.8f, -121.0f, 2.65f); // P3 left fence
    AddPlatRope(5.8f, -111.0f, 5.8f, -117.0f, 2.65f);
    AddPlatRope(-5.2f, -160.0f, -5.2f, -173.0f, 3.4f); // P5 side fences inside width? P5 w=13.5 -> edges +-6.75; set at +-6.2
    AddPlatRope(6.2f, -160.0f, 6.2f, -173.0f, 3.4f);
    AddPlatRope(-8.0f, -210.4f, -8.0f, -235.0f, 5.2f); // Finish side fences
    AddPlatRope(8.0f, -210.4f, 8.0f, -235.0f, 5.2f);

    // ---- Finish arch, checker line & golden cheese trophy ----
    {
        float fz = -218.0f, fy = 5.2f;
        finishZ = fz; finishGroundY = fy;
        AddStartGate(B(fz, M_PAINT_RED), B(fz, M_PAINT), B(fz, M_DARKWOOD), B(fz, M_GOLD), B(fz, M_ROPE), solids, &bulbPositions, fz, fy, true);
        // Checkered finish line on planks
        int nSq = 36;
        float spanW = 12.0f, sqW = spanW / nSq;
        for (int row = 0; row < 2; ++row) {
            for (int i = 0; i < nSq; ++i) {
                bool dark = ((i + row) % 2 == 0);
                Color c = dark ? CColor(58, 40, 30) : CColor(248, 240, 224);
                B(fz, M_PAINT).AddBox({sqW, 0.006f, 0.36f}, Xf({-spanW * 0.5f + (i + 0.5f) * sqW, fy + 0.005f, fz - 0.18f + row * 0.36f}), c, GRAIN_X);
            }
        }
        // Wooden trophy pedestal behind finish line
        B(fz - 9, M_DARKWOOD).AddBox({2.4f, 1.3f, 2.4f}, Xf({0, fy + 0.65f, fz - 9.0f}), Pal::PostBrown, GRAIN_Y);
        B(fz - 9, M_PAINT).AddBox({2.5f, 0.16f, 2.5f}, Xf({0, fy + 1.3f, fz - 9.0f}), Pal::YellowPaint, GRAIN_X);
        solids.push_back({-1.25f, 1.25f, fy, fy + 1.38f, fz - 9.0f - 1.25f, fz - 9.0f + 1.25f});
    }

    // Original vista: floating Swiss-cheese archipelago far beside/below track (never crosses camera view)
    AddFloatingCheeseArchipelago(mode, 4.0f, finishZ, B);

    // ---- 5. Mode-specific gameplay extensions (creative additions beyond 1:1) ----
    if (mode >= 1) {
        // Remix / StarRing / Kitchen: cheese stars over hurdles & along course + star rings in air
        auto AddStarArc = [&](Vector3 center, float radius, float spanAngle, int count, float baseAngle = 0.0f) {
            for (int i = 0; i < count; ++i) {
                float t = (count > 1) ? (float)i / (count - 1) : 0.5f;
                float a = baseAngle + (t - 0.5f) * spanAngle;
                Vector3 p = {center.x + std::sin(a) * radius, center.y + std::cos(a) * radius * 0.55f, center.z - (t - 0.5f) * radius * 2.2f};
                stars.push_back({p, false, 0.0f});
            }
        };
        // Stars above 4 hurdles
        for (float hz : {-30.2f, -40.5f, -51.5f, -62.2f}) {
            for (int i = -1; i <= 1; ++i) stars.push_back({{i * 1.3f, 2.4f + (i == 0 ? 0.5f : 0.0f), hz}, false, 0.0f});
        }
        // Stars over platform gaps (reward jumping cleanly)
        for (float gz : {-92.2f, -108.0f, -135.5f, -176.0f, -186.3f, -197.3f, -207.5f}) {
            float gy = 4.0f + (-gz - 90.0f) * 0.022f;
            stars.push_back({{0, gy, gz}, false, 0.0f});
            stars.push_back({{-1.2f, gy - 0.3f, gz}, false, 0.0f});
            stars.push_back({{1.2f, gy - 0.3f, gz}, false, 0.0f});
        }
        // Aerial star rings after ramp & between platforms (for Remix & Kitchen limited rings; Mode 2 full ring route)
        if (mode != 2) {
            rings.push_back({{0.0f, 5.2f, -92.2f}, 1.45f, 0.0f, 0.0f});
            rings.push_back({{-0.4f, 6.4f, -108.0f}, 1.45f, 0.0f, 0.0f});
            rings.push_back({{0.0f, 7.2f, -135.5f}, 1.45f, 0.0f, 0.0f});
            rings.push_back({{0.0f, 8.2f, -186.3f}, 1.45f, 0.0f, 0.0f});
        }

        // Bounce cheese pads on platforms & deck
        auto AddPad = [&](float x, float y, float z) {
            Obstacle o; o.type = OB_BOUNCE_PAD; o.isStatic = false;
            o.x = x; o.y = y; o.z = z; o.w = 2.5f; o.d = 2.5f; o.h = 0.42f; o.curPos = {x, y, z}; o.prevPos = o.curPos;
            obstacles.push_back(o);
        };
        AddPad(-3.6f, 0.0f, -36.0f);
        AddPad(3.8f, 2.25f, -101.5f);
        AddPad(0.4f, 3.0f, -145.8f);

        // Pendulum red-ball hammers on deck & platforms
        auto AddPend = [&](float x, float y, float z, float len, float ampRad, float spd, float ph) {
            Obstacle o; o.type = OB_PENDULUM; o.isStatic = false;
            o.x = x; o.y = y; o.z = z; o.h = len; o.amp = ampRad; o.speed = spd; o.phase = ph;
            o.pivot = {x, y + len + 1.3f, z}; o.curPos = o.pivot; o.prevPos = o.curPos;
            obstacles.push_back(o);
            // Build static gantry frame into world builders
            float spanHalf = std::sin(ampRad) * (len + 1.3f) + 1.6f;
            for (float side : {-1.0f, 1.0f}) {
                float px = x + side * spanHalf;
                B(z, M_DARKWOOD).AddBox({0.32f, len + 1.7f, 0.32f}, Xf({px, y + (len + 1.7f) * 0.5f, z}), Pal::DarkWood, GRAIN_Y);
                solids.push_back({px - 0.16f, px + 0.16f, y, y + len + 1.7f, z - 0.16f, z + 0.16f});
            }
            B(z, M_DARKWOOD).AddBox({spanHalf * 2.0f + 0.6f, 0.32f, 0.34f}, Xf({x, y + len + 1.45f, z}), Pal::DarkWood, GRAIN_X);
        };
        AddPend(0.0f, 0.0f, -46.0f, 3.6f, 0.95f, 1.55f, 0.0f);
        AddPend(0.0f, 2.65f, -116.2f, 3.2f, 0.90f, 1.75f, 1.3f);
        AddPend(0.0f, 3.4f, -170.0f, 3.4f, 0.95f, 1.85f, 2.1f);

        // Spinning sweeper bars on P1 & P4 & start deck
        auto AddSpin = [&](float x, float y, float z, float fullLen, float spd, float ph) {
            Obstacle o; o.type = OB_SPINNER; o.isStatic = false;
            o.x = x; o.y = y; o.z = z; o.w = fullLen; o.d = 0.28f; o.h = 0.42f; o.speed = spd; o.phase = ph;
            o.curPos = {x, y, z}; o.prevPos = o.curPos;
            obstacles.push_back(o);
        };
        AddSpin(2.0f, 0.0f, -22.5f, 5.0f, 1.6f, 0.2f);
        AddSpin(0.0f, 1.85f, -84.5f, 7.2f, 1.8f, 0.0f);
        AddSpin(0.4f, 3.0f, -141.0f, 7.6f, 2.1f, 1.0f);

        // Sliding blue icon blocks on narrow bridge & step platforms
        auto AddSlide = [&](float x, float y, float z, float size, float ampX, float spd, float ph) {
            Obstacle o; o.type = OB_SLIDER; o.isStatic = false;
            o.x = x; o.y = y; o.z = z; o.h = size; o.amp = ampX; o.speed = spd; o.phase = ph;
            o.curPos = {x, y + size * 0.5f, z}; o.prevPos = o.curPos;
            obstacles.push_back(o);
        };
        AddSlide(-0.2f, 2.65f, -126.5f, 1.55f, 1.6f, 1.9f, 0.0f);
        AddSlide(-1.8f, 3.8f, -181.0f, 1.35f, 2.1f, 2.1f, 1.1f);

        if (mode == 3) {
            // Kitchen sunset extras: steam vents & rolling giant cheese wheels
            auto AddSteam = [&](float x, float y, float z, float ph) {
                Obstacle o; o.type = OB_STEAM_VENT; o.isStatic = false;
                o.x = x; o.y = y; o.z = z; o.w = 2.4f; o.d = 2.4f; o.h = 0.2f; o.phase = ph;
                o.curPos = {x, y, z}; o.prevPos = o.curPos;
                obstacles.push_back(o);
            };
            AddSteam(3.2f, 0.0f, -16.0f, 0.0f);
            AddSteam(-3.2f, 0.0f, -45.0f, 1.1f);
            AddSteam(0.0f, 2.65f, -119.0f, 2.0f);
            AddSteam(1.8f, 4.2f, -191.6f, 0.6f);

            auto AddRoll = [&](float x, float y, float z, float r, float ampX, float spd, float ph) {
                Obstacle o; o.type = OB_ROLL_CHEESE; o.isStatic = false;
                o.x = x; o.y = y; o.z = z; o.radius = r; o.amp = ampX; o.speed = spd; o.phase = ph;
                o.curPos = {x + std::sin(ph) * ampX, y + r, z}; o.prevPos = o.curPos;
                obstacles.push_back(o);
            };
            AddRoll(0.0f, 0.0f, -36.5f, 0.95f, 5.5f, 1.3f, 0.0f);
            AddRoll(0.0f, 2.25f, -100.0f, 0.9f, 4.5f, 1.6f, 1.7f);
            AddRoll(0.0f, 3.4f, -168.0f, 1.05f, 5.0f, 1.4f, 0.8f);
        }

        if (mode == 2) {
            // Star-Ring Stunt Course: aerial ring highway soaring over the platforms!
            // Launch rings rise above ramp and curve around, giving continuous aerial dash refills
            rings.clear();
            stars.clear();
            // Ring chain 1: ascending from ramp exit up into sky (y 3.5 -> 9.5) z -80..-120
            for (int i = 0; i < 9; ++i) {
                float t = (float)i / 8.0f;
                Vector3 p = {std::sin(t * 3.5f) * 3.0f, 3.4f + t * 6.0f + std::sin(t * PI_F) * 1.5f, -78.0f - t * 40.0f};
                rings.push_back({p, 1.55f, 0.0f, 0.0f});
            }
            // Ring chain 2: swooping high dive curve x weaving -5..+5, z -120..-165, y 9.5..7.5
            for (int i = 0; i < 10; ++i) {
                float t = (float)i / 9.0f;
                Vector3 p = {std::sin(t * TAU_F * 0.8f) * 4.5f, 9.4f - t * 2.0f + std::cos(t * TAU_F) * 1.2f, -120.0f - t * 42.0f};
                rings.push_back({p, 1.55f, 0.0f, 0.0f});
            }
            // Ring chain 3: climb to final sky arch z -162..-206, y 7.8..9.5
            for (int i = 0; i < 9; ++i) {
                float t = (float)i / 8.0f;
                Vector3 p = {std::sin((1.0f - t) * 3.0f) * 3.0f * (1.0f - t), 8.0f + std::sin(t * PI_F) * 2.5f + t * 1.2f, -162.0f - t * 44.0f};
                rings.push_back({p, 1.55f, 0.0f, 0.0f});
            }
            // Cheese stars inside and between rings for bonus score
            for (auto& r : rings) {
                stars.push_back({{r.pos.x, r.pos.y, r.pos.z}, false, 0.0f});
            }
            // Add intermediate bonus floating mini-islands for ground route & checkpoints
            for (float mz : {-96.0f, -130.0f, -164.0f, -198.0f}) {
                float mx = (mz == -130.0f) ? 6.5f : (mz == -164.0f ? -6.5f : 0.0f);
                float mtop = (mz == -96.0f) ? 4.2f : (mz == -130.0f ? 7.6f : (mz == -164.0f ? 7.4f : 7.8f));
                Platform mp; mp.x = mx; mp.z = mz; mp.w = 5.5f; mp.d = 6.0f; mp.top = mtop; mp.thick = 0.7f; mp.stripe = 2;
                platforms.push_back(mp);
                AddPlatformStatic(B(mz, M_PLANK), B(mz, M_DARKWOOD), B(mz, M_PAINT), B(mz, M_PAINT_RED), mp);
            }
            // Extra checkpoints on ring highway mini-islands & start of aerial section
            checkpoints.push_back({{0.0f, 1.85f + WHEEL_R, -80.0f}, 0.0f, -77.5f, 5.0f});
            checkpoints.push_back({{0.0f, 4.2f + WHEEL_R, -95.0f}, 0.0f, -93.5f, 3.0f});
            checkpoints.push_back({{6.5f, 7.6f + WHEEL_R, -129.0f}, 0.0f, -127.5f, 3.2f});
            checkpoints.push_back({{-6.5f, 7.4f + WHEEL_R, -163.0f}, 0.0f, -161.5f, 3.2f});
        }

        // Mode 3 (厨房狂想 · 黄昏炉火) additions: twin starter boost pads + shield pickup for rolling-cheese runs
        if (mode == 3) {
            SpawnBoostPad(*this, -3.9f, 0.0f, -17.0f, 17.8f);
            SpawnBoostPad(*this, 3.9f, 0.0f, -17.0f, 17.8f);
            SpawnShieldPickup(*this, -4.5f, 0.0f, -24.0f);
            SpawnShieldPickup(*this, 0.0f, 3.4f, -169.0f);
        }

        // Mode 4 (限时秒表狂飙): neon boost network, risk-vs-reward ice shortcut lanes & crumble sky-bridges, shields
        if (campaignW < 0 && mode == 4) {
            // Starter straight-line boost pads flanking bollards (away from z=-22.5 spinner and z=-30.2 hurdle)
            SpawnBoostPad(*this, -4.6f, 0.0f, -14.8f, 18.5f);
            SpawnBoostPad(*this, 4.6f, 0.0f, -14.8f, 18.5f);
            SpawnShieldPickup(*this, 0.0f, 0.0f, -11.5f);
            // Main route boosts on platforms (P1 top 1.85, P2 2.25, P4 3.0, P5 3.4, finish approach)
            SpawnBoostPad(*this, 0.0f, 1.85f, -81.5f, 19.0f);
            SpawnBoostPad(*this, 0.0f, 2.25f, -99.5f, 18.5f);
            SpawnBoostPad(*this, 0.4f, 3.0f, -141.0f, 18.5f);
            SpawnBoostPad(*this, 0.0f, 3.4f, -161.0f, 18.5f);
            SpawnShieldPickup(*this, -0.7f, 2.65f, -118.5f);
            // Left-side elevated ICE shortcut lane from ramp exit (x=-8.8, z -80..-106) -> lands back near P3 left side
            {
                Platform ip; ip.x = -8.8f; ip.z = -93.0f; ip.w = 3.8f; ip.d = 26.0f; ip.top = 1.65f; ip.thick = 0.8f; ip.stripe = 1; ip.surfType = 1;
                platforms.push_back(ip);
                AddPlatformStatic(B(ip.z, M_PLANK), B(ip.z, M_DARKWOOD), B(ip.z, M_PAINT), B(ip.z, M_PAINT_RED), ip);
                SpawnBoostPad(*this, -8.8f, ip.top, -87.0f, 19.5f);
                SpawnBoostPad(*this, -8.8f, ip.top, -98.0f, 19.5f);
                for (int k = 0; k < 6; ++k) stars.push_back({{-8.8f, ip.top + 1.0f, -82.0f - k * 4.0f}, false, 0.0f});
                rings.push_back({{-8.8f, ip.top + 2.3f, -107.5f}, 1.55f, 0.0f, 0.0f});
            }
            // Right-side crumble sky shortcut (x=+8.6, z -139..-171) bridging past narrow/twin bridge
            for (int k = 0; k < 5; ++k) {
                Platform cp; cp.x = 8.6f; cp.z = -141.0f - k * 7.0f; cp.w = 4.4f; cp.d = 5.0f; cp.top = 3.05f + k * 0.06f; cp.thick = 0.8f; cp.stripe = 2; cp.surfType = 2;
                platforms.push_back(cp);
                stars.push_back({{cp.x, cp.top + 1.0f, cp.z}, false, 0.0f});
            }
            rings.push_back({{0.0f, 6.2f, -80.0f}, 1.65f, 0.0f, 0.0f});
            rings.push_back({{0.0f, 7.2f, -132.0f}, 1.65f, 0.0f, 0.0f});
            rings.push_back({{0.0f, 7.4f, -196.0f}, 1.65f, 0.0f, 0.0f});
        }

        // Mode 5 (巨轮追逐大逃亡): escape boosts, free starter shield, shield caches and a P5 glider pickup for dramatic sky escapes
        if (campaignW < 0 && mode == 5) {
            SpawnBoostPad(*this, -4.2f, 0.0f, -15.8f, 19.0f);
            SpawnBoostPad(*this, 4.2f, 0.0f, -15.8f, 19.0f);
            SpawnShieldPickup(*this, 0.0f, 0.0f, -11.8f); // one shield right on start deck to learn the mechanic
            SpawnBoostPad(*this, 0.0f, 1.85f, -81.2f, 19.0f);
            SpawnBoostPad(*this, -0.7f, 2.65f, -112.0f, 18.5f);
            SpawnShieldPickup(*this, 3.2f, 2.25f, -102.0f);
            SpawnBoostPad(*this, 0.0f, 3.4f, -161.5f, 19.0f);
            SpawnGliderPickup(*this, 0.0f, 3.4f, -170.5f); // glide over Steps straight toward finish in high style!
            SpawnShieldPickup(*this, -1.8f, 3.8f, -180.2f);
            SpawnBoostPad(*this, 1.8f, 4.2f, -191.4f, 18.5f);
        }
    }

    // Checkpoints for Classic/Remix/Kitchen (mode 2 adds its own extra ones and uses core platform ones too)
    if (mode != 2) {
        checkpoints.push_back({{0.0f, 1.85f + WHEEL_R, -82.0f}, 0.0f, -78.5f, 5.5f});
        checkpoints.push_back({{-0.7f, 2.65f + WHEEL_R, -114.0f}, 0.0f, -111.0f, 4.5f});
        checkpoints.push_back({{0.4f, 3.0f + WHEEL_R, -140.5f}, 0.0f, -138.0f, 5.0f});
        checkpoints.push_back({{0.0f, 3.4f + WHEEL_R, -161.5f}, 0.0f, -160.0f, 5.5f});
        checkpoints.push_back({{-1.8f, 3.8f + WHEEL_R, -179.5f}, 0.0f, -178.2f, 2.6f});
        checkpoints.push_back({{0.0f, 4.6f + WHEEL_R, -201.5f}, 0.0f, -199.6f, 3.0f});
    } else {
        checkpoints.push_back({{0.0f, 1.85f + WHEEL_R, -82.0f}, 0.0f, -78.5f, 5.5f});
    }
    } else {
        BuildCampaignTrack(campaignW, campaignSub, builders);
    }

    // Ensure CP0 is start and all checkpoints sit safely on real platform tops, sorted in course order
    {
        checkpoints.insert(checkpoints.begin(), {startPos, startHeading, startPos.z + 2.5f, 12.0f});
        for (size_t ci = 1; ci < checkpoints.size(); ++ci) {
            auto& cp = checkpoints[ci];
            const Platform* bestP = nullptr;
            float bestScore = 1e9f;
            for (auto& p : platforms) {
                if (p.isDeck || p.surfType == 2) continue;
                float cz = Clampf(cp.wheelPos.z, p.z - p.d * 0.5f, p.z + p.d * 0.5f);
                float cx = Clampf(cp.wheelPos.x, p.x - p.w * 0.5f, p.x + p.w * 0.5f);
                float dz = std::abs(cp.wheelPos.z - cz);
                float dx = std::abs(cp.wheelPos.x - cx);
                float topExpected = cp.wheelPos.y - WHEEL_R;
                float dy = std::abs(p.top - topExpected);
                if (dy > 2.0f && dz > 0.01f) continue;
                float score = dz + dx * 0.6f + dy * 1.5f;
                if (score < bestScore) { bestScore = score; bestP = &p; }
            }
            if (bestP) {
                float mx = std::max(0.2f, bestP->w * 0.5f - 0.72f), mz = std::max(0.2f, bestP->d * 0.5f - 0.72f);
                float baseX = Clampf(cp.wheelPos.x, bestP->x - mx, bestP->x + mx);
                float baseZ = Clampf(cp.wheelPos.z, bestP->z - mz, bestP->z + mz);
                auto clearOfStatic = [&](float tx, float tz) -> bool {
                    for (auto& o : obstacles) {
                        if (!o.isStatic) continue;
                        if (std::abs(o.z - tz) > 5.0f) continue;
                        if (o.type == OB_BOLLARD) {
                            float bwx = o.x - tx, bwz = o.z - tz;
                            if (bwx * bwx + bwz * bwz < 1.55f * 1.55f && o.y < bestP->top + 1.5f) return false;
                        } else if (o.type == OB_HURDLE_YELLOW || o.type == OB_HURDLE_BLUE || o.type == OB_HURDLE_RED || o.type == OB_SLIDER) {
                            float hw = std::max(0.3f, o.w * 0.5f), hd = 0.45f;
                            float oxr = (o.type == OB_SLIDER) ? o.x : o.x;
                            float oyr = o.y + (o.type == OB_HURDLE_YELLOW ? 0.50f : 1.1f);
                            if (oyr < bestP->top + 0.25f) continue;
                            float pad = WHEEL_R * 0.965f + 0.25f;
                            if (tx > oxr - hw - pad && tx < oxr + hw + pad && tz > o.z - hd - pad && tz < o.z + hd + pad) return false;
                        }
                    }
                    return true;
                };
                float chosenX = baseX, chosenZ = baseZ;
                if (!clearOfStatic(baseX, baseZ)) {
                    bool found = false;
                    for (float rad = 1.2f; rad <= 4.6f && !found; rad += 0.55f) {
                        for (int k = 0; k < 16; ++k) {
                            float a = k * (PI * 2.0f / 16.0f) + rad;
                            float tx = Clampf(baseX + std::cos(a) * rad, bestP->x - mx, bestP->x + mx);
                            float tz = Clampf(baseZ + std::sin(a) * rad, bestP->z - mz, bestP->z + mz);
                            if (clearOfStatic(tx, tz)) { chosenX = tx; chosenZ = tz; found = true; break; }
                        }
                    }
                    (void)found;
                }
                cp.wheelPos = {chosenX, bestP->top + WHEEL_R, chosenZ};
                cp.triggerHalfW = std::min(cp.triggerHalfW, bestP->w * 0.5f);
            }
        }
        std::sort(checkpoints.begin(), checkpoints.end(), [](const Checkpoint& a, const Checkpoint& b) {
            return a.triggerZ > b.triggerZ;
        });
        for (size_t ci = 1; ci < checkpoints.size(); ++ci) {
            if (checkpoints[ci].triggerZ >= checkpoints[ci-1].triggerZ - 1.0f) {
                checkpoints[ci].triggerZ = checkpoints[ci-1].triggerZ - 1.0f;
            }
            if (checkpoints[ci].triggerZ >= checkpoints[ci].wheelPos.z + 6.0f) {
                checkpoints[ci].triggerZ = checkpoints[ci].wheelPos.z + 1.5f;
            }
        }
        // Re-sort after triggerZ adjustment to strictly decreasing triggerZ
        std::sort(checkpoints.begin() + 1, checkpoints.end(), [](const Checkpoint& a, const Checkpoint& b) {
            return a.triggerZ > b.triggerZ;
        });
    }

    // Keep neon boost pads off checkpoint/start respawn rects so an idle player never gets auto-launched.
    for (auto& o : obstacles) {
        if (o.type != OB_BOOST_PAD) continue;
        auto overlapsAt = [&](float tx, float px, float pz) {
            return std::abs(tx - px) < (o.w * 0.5f + 2.3f) && std::abs(o.z - pz) < (o.d * 0.5f + 2.3f);
        };
        bool overlapsAny = overlapsAt(o.x, startPos.x, startPos.z);
        for (const auto& cp : checkpoints) if (overlapsAt(o.x, cp.wheelPos.x, cp.wheelPos.z)) overlapsAny = true;
        if (!overlapsAny) continue;
        const Platform* host = nullptr;
        for (const auto& p : platforms) {
            if (p.surfType != 0) continue;
            if (std::abs(p.top - o.y) < 0.25f &&
                o.x >= p.x - p.w * 0.5f - 0.1f && o.x <= p.x + p.w * 0.5f + 0.1f &&
                o.z >= p.z - p.d * 0.5f - 0.1f && o.z <= p.z + p.d * 0.5f + 0.1f) {
                if (!host || p.w * p.d > host->w * host->d) host = &p;
            }
        }
        if (!host) { o.x += 4.2f; o.curPos = {o.x, o.y, o.z}; o.prevPos = o.curPos; continue; }
        float bestX = o.x, bestClear = -1e9f;
        for (int k = 0; k < 17; ++k) {
            float tx = (host->x - host->w * 0.5f + o.w * 0.5f + 0.6f) +
                       (host->w - o.w - 1.2f) * (k / 16.0f);
            float minClear = 1e9f;
            auto clearTo = [&](float px, float pz) {
                float dx = std::abs(tx - px) - (o.w * 0.5f + 2.3f);
                float dz = std::abs(o.z - pz) - (o.d * 0.5f + 2.3f);
                return std::max(dx, dz);
            };
            minClear = std::min(minClear, clearTo(startPos.x, startPos.z));
            for (const auto& cp : checkpoints) minClear = std::min(minClear, clearTo(cp.wheelPos.x, cp.wheelPos.z));
            if (minClear > bestClear) { bestClear = minClear; bestX = tx; }
        }
        o.x = bestX; o.curPos = {o.x, o.y, o.z}; o.prevPos = o.curPos;
    }

    // Build bulb glass spheres per Z chunk (drawn with emissive golden material, separate from M_GOLD brass)
    {
        std::map<int, MeshBuilder> bb;
        for (auto& p : bulbPositions) {
            int cz = (int)std::floor(p.z / 36.0f);
            bb[cz].AddSphere({0.080f, 0.086f, 0.080f}, 10, 8, Xf(p), CColor(255, 255, 255));
        }
        for (auto& kv : bb) {
            auto mlist = kv.second.BuildMeshes();
            if (mlist.empty()) continue;
            bulbGlassCz.push_back(kv.first);
            bulbGlassMeshes.push_back(mlist);
        }
    }

    // Build static chunk meshes per Z slab (BuildMeshes called ONCE per MeshBuilder!)
    std::map<int, std::map<int, std::vector<Mesh>>> byCzMat;
    for (auto& kv : builders) {
        int packed = kv.first;
        int cz = packed / 64 - 100;
        int matId = packed % 64;
        if (matId < 0 || matId >= MAT_COUNT) continue;
        auto mlist = kv.second.BuildMeshes();
        for (auto& m : mlist) byCzMat[cz][matId].push_back(m);
    }
    for (auto& ckv : byCzMat) {
        ChunkRender cr;
        bool any = false;
        float minX = 1e9f, minY = 1e9f, minZ = 1e9f, maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;
        for (auto& mkv : ckv.second) {
            cr.parts[mkv.first] = mkv.second;
            for (auto& ms : mkv.second) {
                if (!ms.vertices || ms.vertexCount <= 0) continue;
                for (int i = 0; i < ms.vertexCount; ++i) {
                    float x = ms.vertices[i * 3], y = ms.vertices[i * 3 + 1], z = ms.vertices[i * 3 + 2];
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                    minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
                    any = true;
                }
            }
        }
        if (any) {
            cr.center = {(minX + maxX) * 0.5f, (minY + maxY) * 0.5f, (minZ + maxZ) * 0.5f};
            float dx = (maxX - minX) * 0.5f, dy = (maxY - minY) * 0.5f, dz = (maxZ - minZ) * 0.5f;
            cr.radius = std::sqrt(dx * dx + dy * dy + dz * dz);
            staticChunks.push_back(cr);
        } else {
            for (int m = 0; m < MAT_COUNT; ++m) FreeMeshList(cr.parts[m]);
        }
    }

    // ---- Cloud sea & soft cloud billows (optimized low-poly smooth normals + cool undersides) ----
    {
        std::map<int, MeshBuilder> cloudB;
        cloudB[-10000].AddBox({2600.0f, 4.0f, 2600.0f}, Xf({0, -14.0f, -120.0f}), CColor(252, 253, 255), GRAIN_Z);
        Rng rng(4242 + mode * 97);
        for (float gx = -200.0f; gx <= 200.0f; gx += 16.5f) {
            for (float gz = 60.0f; gz >= -420.0f; gz -= 16.0f) {
                float x = gx + rng.Range(-5.5f, 5.5f);
                float z = gz + rng.Range(-5.5f, 5.5f);
                bool nearStart = (z > -72.0f);
                if (nearStart && std::abs(x) < 24.0f && z < 24.0f) continue;
                if (rng.NextF() < 0.18f) continue;
                float baseY = nearStart ? -13.0f + rng.Range(-1.2f, 0.6f) : -10.0f + rng.Range(-1.6f, 0.9f);
                int key = (int)std::floor(z / 30.0f) * 4 + (x < 0 ? 0 : 1);
                MeshBuilder& cb = cloudB[key];
                Color topC = CColor(255, 255, 254), botC = CColor(232, 240, 253);
                // Chubby cumulus domes: 3 plump overlapping puffs with bright pearl bases
                cb.AddSphere({rng.Range(4.0f, 6.0f), rng.Range(2.3f, 3.3f), rng.Range(4.0f, 6.0f)}, 12, 8, Xf({x, baseY + 1.15f, z}), topC, botC);
                cb.AddSphere({rng.Range(3.2f, 4.8f), rng.Range(1.9f, 2.7f), rng.Range(3.2f, 4.8f)}, 12, 8, Xf({x - rng.Range(2.6f, 4.2f), baseY + 0.5f, z + rng.Range(-2.2f, 2.2f)}), topC, botC);
                cb.AddSphere({rng.Range(3.2f, 4.8f), rng.Range(1.9f, 2.7f), rng.Range(3.2f, 4.8f)}, 12, 8, Xf({x + rng.Range(2.6f, 4.2f), baseY + 0.6f, z + rng.Range(-2.2f, 2.2f)}), topC, botC);
            }
        }
        for (int i = 0; i < 56; ++i) {
            float side = (i % 2 == 0) ? -1.0f : 1.0f;
            float x = side * rng.Range(34.0f, 95.0f);
            float z = rng.Range(-30.0f, -330.0f);
            float y = rng.Range(-2.5f, 1.0f);
            int key = (int)std::floor(z / 30.0f) * 4 + (x < 0 ? 0 : 1);
            MeshBuilder& cb = cloudB[key];
            cb.AddSphere({rng.Range(4.6f, 7.2f), rng.Range(2.2f, 3.2f), rng.Range(4.6f, 7.2f)}, 12, 8, Xf({x, y + 0.6f, z}), CColor(255, 255, 254), CColor(232, 240, 253));
            cb.AddSphere({rng.Range(3.8f, 5.8f), rng.Range(1.1f, 1.7f), rng.Range(3.8f, 5.8f)}, 10, 6, Xf({x + rng.Range(-4.0f, 4.0f), y - 0.2f, z + rng.Range(-4.0f, 4.0f)}), CColor(255, 254, 252), CColor(204, 220, 245));
        }
        std::map<int, ChunkRender> cMap;
        for (auto& kv : cloudB) {
            auto ms = kv.second.BuildMeshes();
            if (ms.empty()) continue;
            for (auto& m : ms) cMap[kv.first].parts[M_CLOUD].push_back(m);
        }
        for (auto& kv : cMap) {
            ChunkRender cr = kv.second;
            Vector3 mn = {1e9f, 1e9f, 1e9f}, mx = {-1e9f, -1e9f, -1e9f};
            for (auto& m : cr.parts[M_CLOUD]) {
                for (int i = 0; i < m.vertexCount; ++i) {
                    float x = m.vertices[i * 3], y = m.vertices[i * 3 + 1], z = m.vertices[i * 3 + 2];
                    mn.x = std::min(mn.x, x); mx.x = std::max(mx.x, x);
                    mn.y = std::min(mn.y, y); mx.y = std::max(mx.y, y);
                    mn.z = std::min(mn.z, z); mx.z = std::max(mx.z, z);
                }
            }
            cr.center = {(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f};
            float dx = (mx.x - mn.x) * 0.5f, dy = (mx.y - mn.y) * 0.5f, dz = (mx.z - mn.z) * 0.5f;
            cr.radius = std::sqrt(dx * dx + dy * dy + dz * dz);
            cloudChunks.push_back(cr);
        }
    }

    // ---- Sky dome sphere ----
    {
        MeshBuilder skyB;
        skyB.AddSphere({650.0f, 650.0f, 650.0f}, 32, 20, MatrixIdentity(), CColor(255, 255, 255));
        skyMesh = skyB.BuildOne();
    }
    {
        MeshBuilder qb;
        qb.AddQuadExplicit({-0.5f, -0.5f, 0}, {0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}, {-0.5f, 0.5f, 0},
                           {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1},
                           {0, 1}, {1, 1}, {1, 0}, {0, 0},
                           CColor(255, 255, 255), CColor(255, 255, 255), CColor(255, 255, 255), CColor(255, 255, 255));
        glowQuadMesh = qb.BuildOne();
    }

    // ---- Shared dynamic collectible & obstacle meshes ----
    {
        MeshBuilder sb;
        sb.AddRampSolid(-0.23f, 0.23f, -0.13f, 0.13f, -0.14f, -0.09f, 0.16f, MatrixIdentity(), CColor(255, 238, 190), CColor(236, 206, 140), 1.0f, 1.0f);
        sb.AddBox({0.47f, 0.035f, 0.27f}, Xf({0, -0.125f, 0}), CColor(218, 162, 68));
        starMeshes.push_back(sb.BuildOne());
    }
    {
        MeshBuilder rb;
        rb.AddTorus(1.0f, 0.082f, 56, 14, MatrixRotateX(PI_F * 0.5f), CColor(255, 225, 140));
        for (int k = 0; k < 8; ++k) {
            float a = k * (TAU_F / 8.0f);
            rb.AddSphere({0.12f, 0.12f, 0.12f}, 12, 8, Xf({std::cos(a) * 1.0f, std::sin(a) * 1.0f, 0}), CColor(255, 242, 180));
        }
        ringMeshes.push_back(rb.BuildOne());
    }
    {
        MeshBuilder fb, bb, rb;
        Matrix axR = MatrixRotateZ(-PI_F * 0.5f), axL = MatrixRotateZ(PI_F * 0.5f);
        float s = 1.55f, R = WHEEL_R * s;
        fb.AddCylinderY(R * 0.955f, R * 0.955f, 0.001f, 64, MatMulSeq(MatrixTranslate(0, WHEEL_W * 0.5f * s - 0.001f, 0), axR), CColor(255, 255, 255), 1.0f, true, false);
        fb.AddCylinderY(R * 0.955f, R * 0.955f, 0.001f, 64, MatMulSeq(MatrixTranslate(0, WHEEL_W * 0.5f * s - 0.001f, 0), axL), CColor(255, 255, 255), 1.0f, true, false);
        trophyMeshes.push_back(fb.BuildOne());

        float bh = 0.164f * s;
        bb.AddCylinderY(R * 0.964f, R * 0.964f, bh * 2.0f, 64, MatMulSeq(MatrixTranslate(0, -bh, 0), axR), CColor(255, 255, 255), 1.0f, false, false);
        trophyMeshes.push_back(bb.BuildOne());

        float yEnd = WHEEL_W * 0.5f * s;
        std::vector<Vector2> prof = {{R * 0.948f, bh - 0.004f * s}, {R * 0.992f, bh}, {R, bh + 0.01f * s}, {R, yEnd - 0.01f * s}, {R * 0.992f, yEnd}, {R * 0.955f, yEnd}, {R * 0.948f, yEnd - 0.006f * s}};
        rb.AddRevolveY(prof, 64, axR, CColor(255, 255, 255), false, 1.0f, false);
        rb.AddRevolveY(prof, 64, axL, CColor(255, 255, 255), false, 1.0f, false);
        trophyMeshes.push_back(rb.BuildOne());
    }
    {
        MeshBuilder ballB;
        ballB.AddSphere({0.58f, 0.58f, 0.58f}, 28, 20, MatrixIdentity(), CColor(206, 24, 28));
        pendBallMeshes.push_back(ballB.BuildOne());
        MeshBuilder bandB;
        bandB.AddTorus(0.575f, 0.042f, 28, 10, MatrixIdentity(), Pal::Gold);
        bandB.AddSphere({0.12f, 0.12f, 0.12f}, 12, 8, Xf({0, 0.56f, 0}), Pal::Gold);
        pendBallMeshes.push_back(bandB.BuildOne());
        MeshBuilder armB;
        armB.AddBox({0.17f, 1.0f, 0.17f}, Xf({0, -0.5f, 0}), CColor(205, 180, 165), GRAIN_Y);
        pendFrameMeshes.push_back(armB.BuildOne()); // [0] = unit pendulum arm (M_DARKWOOD)
        MeshBuilder vb;
        vb.AddTorus(1.05f, 0.14f, 28, 10, Xf({0, 0.06f, 0}), CColor(255, 255, 255));
        pendFrameMeshes.push_back(vb.BuildOne());   // [1] = vent copper rim (M_GOLD)
    }
    {
        MeshBuilder armB;
        int segs = 8;
        float segL = 1.0f / segs;
        for (int i = 0; i < segs; ++i) {
            Color c = (i % 2 == 0) ? CColor(214, 34, 38) : Pal::CreamPaint;
            armB.AddBox({segL * 0.99f, 0.24f, 0.26f}, Xf({-0.5f + (i + 0.5f) * segL, 0, 0}), c, GRAIN_X, 1.0f, 1.0f);
        }
        spinnerMeshes.push_back(armB.BuildOne()); // draw with M_SMOOTH (vertex colored red/white)
        MeshBuilder hubB;
        hubB.AddCylinderY(0.20f, 0.16f, 0.56f, 18, MatrixIdentity(), CColor(255, 255, 255));
        spinnerMeshes.push_back(hubB.BuildOne()); // draw with M_DARKWOOD
        MeshBuilder capB;
        capB.AddSphere({0.15f, 0.15f, 0.15f}, 12, 8, Xf({0, 0.66f, 0}), CColor(255, 255, 255));
        spinnerMeshes.push_back(capB.BuildOne()); // draw with M_GOLD
    }
    {
        MeshBuilder blueB, iconB;
        AddIconCrateMeshes(blueB, iconB, {0, -0.5f, 0}, 1.0f, 0, 0.0f);
        sliderMeshes[0] = blueB.BuildMeshes();
        sliderMeshes[1] = iconB.BuildMeshes();
    }
    {
        MeshBuilder pb;
        std::vector<Vector2> prof = {{0.0f, 0.0f}, {1.12f, 0.0f}, {1.22f, 0.06f}, {1.25f, 0.18f}, {1.20f, 0.36f}, {1.06f, 0.42f}, {0.7f, 0.43f}, {0.0f, 0.43f}};
        pb.AddRevolveY(prof, 40, MatrixIdentity(), CColor(255, 255, 255), false, 1.0f);
        pb.AddTorus(1.19f, 0.05f, 40, 10, Xf({0, 0.32f, 0}), CColor(255, 226, 130));
        padMeshes = pb.BuildMeshes();
    }
    {
        MeshBuilder puffB;
        puffB.AddSphere({0.65f, 0.55f, 0.65f}, 12, 9, MatrixIdentity(), CColor(255, 252, 248));
        steamPuffMesh = puffB.BuildOne();
    }
    BuildCheeseWheelMeshes(1.0f / WHEEL_R, rollCheeseParts);

    // Dynamic mechanic meshes (built once per level Build)
    {
        // Crumble platform: [0] cracked terracotta plank top, [1] unit skirt (y -1..0), [2] red warning border frame
        MeshBuilder cb0;
        cb0.AddBox({1.0f, 0.12f, 1.0f}, Xf({0, -0.06f, 0}), CColor(238, 150, 108), GRAIN_X, 0.6f, 0.6f);
        // Cracks baked across top (no z-fighting: raised 0.004m, dark charcoal-brown)
        cb0.AddBox({0.62f, 0.008f, 0.026f}, Xf({-0.10f, 0.004f, -0.12f}, {0, 0.48f, 0}), CColor(96, 48, 34));
        cb0.AddBox({0.52f, 0.008f, 0.024f}, Xf({0.16f, 0.004f, 0.14f}, {0, -0.62f, 0}), CColor(96, 48, 34));
        cb0.AddBox({0.30f, 0.008f, 0.022f}, Xf({-0.22f, 0.004f, 0.24f}, {0, 1.05f, 0}), CColor(96, 48, 34));
        crumbleDeckMeshes.clear();
        crumbleDeckMeshes.push_back(cb0.BuildOne());

        MeshBuilder cb1;
        cb1.AddBox({0.99f, 1.0f, 0.99f}, Xf({0, -0.5f, 0}), CColor(206, 126, 88), GRAIN_Y);
        crumbleDeckMeshes.push_back(cb1.BuildOne());

        MeshBuilder cb2;
        cb2.AddBox({0.96f, 0.006f, 0.065f}, Xf({0, 0.004f, -0.45f}), CColor(255, 76, 48));
        cb2.AddBox({0.96f, 0.006f, 0.065f}, Xf({0, 0.004f, 0.45f}), CColor(255, 76, 48));
        cb2.AddBox({0.065f, 0.006f, 0.85f}, Xf({-0.45f, 0.004f, 0}), CColor(255, 76, 48));
        cb2.AddBox({0.065f, 0.006f, 0.85f}, Xf({0.45f, 0.004f, 0}), CColor(255, 76, 48));
        crumbleDeckMeshes.push_back(cb2.BuildOne());
    }
    {
        // Neon boost pad: [0] base chassis + side rails, [1] three bright chevron arrows pointing -Z (forward)
        boostPadMeshes.clear();
        MeshBuilder bb;
        bb.AddBox({1.0f, 0.05f, 1.0f}, Xf({0, 0.015f, 0}), CColor(34, 44, 62));
        bb.AddBox({0.065f, 0.075f, 0.98f}, Xf({-0.465f, 0.035f, 0}), CColor(72, 226, 255));
        bb.AddBox({0.065f, 0.075f, 0.98f}, Xf({0.465f, 0.035f, 0}), CColor(72, 226, 255));
        boostPadMeshes.push_back(bb.BuildOne());

        MeshBuilder cb;
        for (int k = 0; k < 3; ++k) {
            float cz = 0.28f - k * 0.28f;
            cb.AddBox({0.36f, 0.03f, 0.10f}, Xf({-0.14f, 0.056f, cz}, {0, -0.58f, 0}), CColor(135, 255, 242));
            cb.AddBox({0.36f, 0.03f, 0.10f}, Xf({0.14f, 0.056f, cz}, {0, 0.58f, 0}), CColor(135, 255, 242));
        }
        boostPadMeshes.push_back(cb.BuildOne());
    }
    {
        // Shield pickup: cyan-crystal hex crest with golden rim and cheese-star core
        MeshBuilder sb;
        sb.AddCylinderY(0.52f, 0.44f, 0.12f, 6, Xf({0, 0, 0}, {0, 0, PI_F * 0.5f}), CColor(255, 210, 80));
        sb.AddCylinderY(0.44f, 0.38f, 0.16f, 6, Xf({0, 0, 0}, {0, 0, PI_F * 0.5f}), CColor(110, 226, 255));
        sb.AddSphere({0.26f, 0.26f, 0.12f}, 16, 12, MatrixIdentity(), CColor(225, 252, 255));
        sb.AddTorus(0.50f, 0.035f, 24, 8, Xf({0, 0, 0}, {PI_F * 0.5f, 0, 0}), CColor(255, 224, 110));
        shieldPickupMeshes.clear();
        shieldPickupMeshes.push_back(sb.BuildOne());
    }
    {
        // Glider pickup: swept twin wings (red + cream) + wooden keel & spars
        MeshBuilder gb;
        gb.AddBox({1.18f, 0.055f, 0.46f}, Xf({-0.52f, 0.06f, 0}, {0, -0.28f, 0.14f}), CColor(232, 54, 48));
        gb.AddBox({1.18f, 0.055f, 0.46f}, Xf({0.52f, 0.06f, 0}, {0, 0.28f, -0.14f}), CColor(232, 54, 48));
        gb.AddBox({0.56f, 0.06f, 0.48f}, Xf({0, 0.04f, 0}), CColor(255, 248, 230));
        gb.AddBox({2.12f, 0.03f, 0.08f}, Xf({0, 0.095f, -0.18f}), CColor(255, 214, 90));
        gb.AddCapsule({0, -0.04f, 0.46f}, {0, 0.12f, -0.52f}, 0.028f, 0.024f, 10, MatrixIdentity(), CColor(140, 88, 46));
        gb.AddCapsule({-0.72f, -0.14f, -0.05f}, {0.72f, -0.14f, -0.05f}, 0.022f, 0.022f, 10, MatrixIdentity(), CColor(140, 88, 46));
        gliderPickupMeshes.clear();
        gliderPickupMeshes.push_back(gb.BuildOne());
    }

    GenerateFixedBalloons();
    ResetMechanics();
}

void Level::Unload() {
    campaignWorld = -1;
    campaignSub = 0;
    for (auto& cr : staticChunks) for (int m = 0; m < MAT_COUNT; ++m) FreeMeshList(cr.parts[m]);
    staticChunks.clear();
    for (auto& cr : cloudChunks) for (int m = 0; m < MAT_COUNT; ++m) FreeMeshList(cr.parts[m]);
    cloudChunks.clear();
    for (auto& ms : bulbGlassMeshes) FreeMeshList(ms);
    bulbGlassMeshes.clear(); bulbGlassCz.clear();

    if (skyMesh.vaoId != 0 || skyMesh.vertices) UnloadMesh(skyMesh);
    skyMesh = Mesh{0};
    if (glowQuadMesh.vaoId != 0 || glowQuadMesh.vertices) UnloadMesh(glowQuadMesh);
    glowQuadMesh = Mesh{0};

    FreeMeshList(starMeshes);
    FreeMeshList(ringMeshes);
    FreeMeshList(trophyMeshes);
    FreeMeshList(pendBallMeshes);
    FreeMeshList(pendFrameMeshes);
    FreeMeshList(spinnerMeshes);
    for (int i = 0; i < 2; ++i) FreeMeshList(sliderMeshes[i]);
    FreeMeshList(padMeshes);
    FreeMeshList(crumbleDeckMeshes);
    FreeMeshList(boostPadMeshes);
    FreeMeshList(shieldPickupMeshes);
    FreeMeshList(gliderPickupMeshes);
    fixedBalloons.clear();
    mechEvents.clear();
    for (int i = 0; i < 3; ++i) FreeMeshList(rollCheeseParts[i]);
    if (steamPuffMesh.vaoId != 0 || steamPuffMesh.vertices) UnloadMesh(steamPuffMesh);
    steamPuffMesh = Mesh{0};
    starBatch.Unload(); ringBatch.Unload(); glowBatch.Unload(); balloonBatch.Unload(); basketBatch.Unload();
    if (balloonEnvMesh.vaoId != 0 || balloonEnvMesh.vertices) UnloadMesh(balloonEnvMesh);
    if (balloonBasketMesh.vaoId != 0 || balloonBasketMesh.vertices) UnloadMesh(balloonBasketMesh);
    balloonEnvMesh = Mesh{0}; balloonBasketMesh = Mesh{0}; balloonMeshesReady = false;

    platforms.clear(); ramps.clear(); solids.clear(); obstacles.clear(); ropes.clear();
    checkpoints.clear(); stars.clear(); rings.clear(); bulbPositions.clear();
}

void Level::DrawStatic(MaterialLib& ml, Vector3 focusPos) {
    auto paramsFor = [](int m) -> DrawParams {
        switch (m) {
            case M_PLANK: return DrawParams::Tex(0.28f, 38.0f);
            case M_DARKWOOD: return DrawParams::Tex(0.20f, 24.0f);
            case M_PAINT_RED: return DrawParams::Tex(0.38f, 42.0f);
            case M_PAINT: return DrawParams::Tex(0.30f, 32.0f);
            case M_RIND: return DrawParams::Tex(0.16f, 24.0f);
            case M_CHEESE_FACE: return DrawParams::Tex(0.18f, 26.0f);
            case M_CHEESE_BAND: return DrawParams::Tex(0.20f, 28.0f);
            case M_ICONS: return DrawParams::Tex(0.36f, 40.0f);
            case M_ROPE: { DrawParams p = DrawParams::Tex(0.08f, 14.0f); p.wrap = 0.35f; return p; }
            case M_SMOOTH: return DrawParams::Smooth(CColor(255, 255, 255), 0.92f, 96.0f);
            case M_GOLD: { DrawParams p = DrawParams::Smooth(CColor(255, 218, 120), 1.15f, 90.0f); p.metal = 0.55f; return p; }
            default: return DrawParams::Tex();
        }
    };

    for (auto& cr : staticChunks) {
        Vector3 d = Vector3Subtract(cr.center, focusPos);
        float dist = Vector3Length(d);
        if (dist - cr.radius > 360.0f) continue;
        if (!ml.SphereVisible(cr.center, cr.radius)) continue;
        for (int m = 0; m < MAT_COUNT; ++m) {
            if (cr.parts[m].empty()) continue;
            ml.DrawMeshesP(cr.parts[m], m, MatrixIdentity(), paramsFor(m));
        }
    }

    // Glowing warm bulb glass (emissive) in visible chunks
    for (size_t i = 0; i < bulbGlassMeshes.size(); ++i) {
        float czf = (float)bulbGlassCz[i] * 36.0f + 18.0f;
        if (std::abs(czf - focusPos.z) > 260.0f) continue;
        DrawParams bp = DrawParams::Smooth(CColor(255, 214, 112), 0.2f, 16.0f);
        bp.emissive = 1.22f;
        ml.DrawMeshesP(bulbGlassMeshes[i], M_SMOOTH, MatrixIdentity(), bp);
    }
}

void Level::DrawClouds(MaterialLib& ml, Vector3 camPos) {
    DrawParams cp; cp.color = CColor(255, 255, 255); cp.spec = 0.05f; cp.shininess = 8.0f; cp.cloud = 1.0f; cp.wrap = 0.5f; cp.bump = 0.0f;
    for (auto& cr : cloudChunks) {
        Vector3 d = Vector3Subtract(cr.center, camPos);
        float dist = Vector3Length(d);
        if (dist - cr.radius > 310.0f) continue;
        if (!ml.SphereVisible(cr.center, cr.radius)) continue;
        ml.DrawMeshesP(cr.parts[M_CLOUD], M_CLOUD, MatrixIdentity(), cp);
    }
}

void Level::DrawDynamicProps(MaterialLib& ml, Vector3 focusPos, float t, bool shadowPass, Camera3D cam) {
    auto near = [&](Vector3 p, float maxD, float rad = 0.0f) -> bool {
        Vector3 d = Vector3Subtract(p, focusPos);
        if ((d.x * d.x + d.z * d.z) > maxD * maxD || std::abs(d.y) > maxD + 20.0f) return false;
        return ml.SphereVisible(p, rad);
    };

    // Collectibles batched into 1 draw call each (no shadow cast for tiny stars/rings)
    if (!shadowPass) {
        starBatch.Clear();
        DrawParams sp = DrawParams::Tex(0.85f, 64.0f);
        sp.emissive = 0.24f;
        for (size_t i = 0; i < stars.size(); ++i) {
            auto& s = stars[i];
            if (s.taken || !near(s.pos, 85.0f, 0.6f)) continue;
            float bob = std::sin(t * 3.2f + i * 1.3f) * 0.12f;
            Matrix xf = Xf({s.pos.x, s.pos.y + bob, s.pos.z}, {0.12f, t * 2.4f + i * 0.7f, 0.1f}, {1, 1, 1});
            for (auto& m : starMeshes) {
                if (!starBatch.TryAdd(m, xf)) {
                    starBatch.Flush(ml, M_RIND, sp);
                    starBatch.TryAdd(m, xf);
                }
            }
        }
        starBatch.Flush(ml, M_RIND, sp);

        ringBatch.Clear();
        DrawParams rp; rp.color = CColor(255, 245, 220); rp.spec = 1.2f; rp.shininess = 80.0f; rp.metal = 0.35f; rp.emissive = 0.38f; rp.bump = 0.0f;
        for (size_t i = 0; i < rings.size(); ++i) {
            auto& r = rings[i];
            if (!near(r.pos, 110.0f, r.radius)) continue;
            Color tint = (r.cooldown > 0.0f) ? CColor(165, 152, 130) : CColor(255, 255, 255);
            Matrix xf = Xf(r.pos, {0.0f, r.yaw, std::sin(t * 1.8f + i * 0.6f) * 0.10f}, {r.radius, r.radius, r.radius});
            for (auto& m : ringMeshes) {
                if (!ringBatch.TryAdd(m, xf, tint)) {
                    ringBatch.Flush(ml, M_GOLD, rp);
                    ringBatch.TryAdd(m, xf, tint);
                }
            }
        }
        ringBatch.Flush(ml, M_GOLD, rp);

        // Trophy on finish pedestal
        if (near(GetTrophyPos(), 120.0f, 2.5f)) {
            Vector3 tp = GetTrophyPos();
            float bob = std::sin(t * 1.6f) * 0.08f;
            Matrix tRoot = Xf({tp.x, tp.y + bob, tp.z}, {0.0f, t * 0.7f, 0.22f});
            ml.DrawMeshP(trophyMeshes[0], M_CHEESE_FACE, tRoot, DrawParams::Tex(0.35f, 40.0f));
            ml.DrawMeshP(trophyMeshes[1], M_CHEESE_BAND, tRoot, DrawParams::Tex(0.32f, 36.0f));
            ml.DrawMeshP(trophyMeshes[2], M_RIND, tRoot, DrawParams::Tex(0.32f, 34.0f));
        }

        // ---- Scenic hot air balloons gently drifting around the archipelago ----
        if (!balloonMeshesReady) {
            balloonMeshesReady = true;
            MeshBuilder eb;
            // Teardrop envelope revolve with gore stripes baked as vertex colors
            std::vector<Vector2> prof = {
                {0.001f, -2.9f}, {0.42f, -2.75f}, {0.85f, -2.2f}, {1.85f, -1.1f},
                {2.65f, 0.3f}, {2.85f, 1.7f}, {2.45f, 3.0f}, {1.5f, 4.0f}, {0.001f, 4.35f}
            };
            int segU = 32, segV = (int)prof.size();
            int np = segV;
            auto colAt = [](int seg) -> Color {
                static const Color cols[4] = {CColor(228, 42, 56), CColor(255, 240, 206), CColor(42, 118, 206), CColor(250, 200, 52)};
                return cols[seg % 4];
            };
            std::vector<Vector3> gridPos(np * (segU + 1));
            std::vector<Vector3> gridN(np * (segU + 1));
            for (int j = 0; j < np; ++j) {
                Vector2 p0 = prof[j > 0 ? j - 1 : 0];
                Vector2 p1 = prof[j < np - 1 ? j + 1 : np - 1];
                Vector2 nn = Vector2Normalize({p1.y - p0.y, -(p1.x - p0.x)});
                for (int i = 0; i <= segU; ++i) {
                    float a = (float)(i % segU) / segU * TAU_F;
                    float ca = std::cos(a), sa = std::sin(a);
                    gridPos[j * (segU + 1) + i] = {prof[j].x * ca, prof[j].y, prof[j].x * sa};
                    gridN[j * (segU + 1) + i] = Vector3Normalize({nn.x * ca, nn.y, nn.x * sa});
                }
            }
            for (int j = 0; j < np - 1; ++j) {
                for (int i = 0; i < segU; ++i) {
                    Color cc = colAt(i);
                    Vector3 a = gridPos[j * (segU + 1) + i], b = gridPos[j * (segU + 1) + i + 1];
                    Vector3 c2 = gridPos[(j + 1) * (segU + 1) + i + 1], d = gridPos[(j + 1) * (segU + 1) + i];
                    uint32_t ia = eb.AddVert(a, gridN[j * (segU + 1) + i], (float)i / segU, (float)j / (np - 1), cc);
                    uint32_t ib = eb.AddVert(b, gridN[j * (segU + 1) + i + 1], (float)(i + 1) / segU, (float)j / (np - 1), cc);
                    uint32_t ic = eb.AddVert(c2, gridN[(j + 1) * (segU + 1) + i + 1], (float)(i + 1) / segU, (float)(j + 1) / (np - 1), cc);
                    uint32_t id2 = eb.AddVert(d, gridN[(j + 1) * (segU + 1) + i], (float)i / segU, (float)(j + 1) / (np - 1), cc);
                    eb.PushTriIdx(ia, ib, ic);
                    eb.PushTriIdx(ia, ic, id2);
                }
            }
            balloonEnvMesh = eb.BuildOne();

            MeshBuilder kb;
            kb.AddBox({1.25f, 0.95f, 1.25f}, Xf({0, 0, 0}), CColor(150, 102, 58), GRAIN_Y);
            kb.AddBox({1.38f, 0.14f, 1.38f}, Xf({0, 0.5f, 0}), CColor(112, 72, 40), GRAIN_X);
            for (int sx : {-1, 1}) for (int sz : {-1, 1})
                kb.AddCylinderY(0.03f, 0.03f, 3.8f, 6, Xf({sx * 0.55f, 0.5f, sz * 0.55f}), CColor(92, 60, 36));
            balloonBasketMesh = kb.BuildOne();
        }

        balloonBatch.Clear(); basketBatch.Clear();
        DrawParams bEnvP = DrawParams::Smooth(CColor(255, 255, 255), 0.32f, 30.0f); bEnvP.wrap = 0.35f; bEnvP.bump = 0.0f;
        DrawParams bBasP = DrawParams::Smooth(CColor(255, 255, 255), 0.18f, 18.0f); bBasP.bump = 0.0f;
        // Fixed balloons: precomputed once in GenerateFixedBalloons(), drawn strictly from static transforms.
        // Zero RNG consumption per frame (so frustum culling can never shift neighbors' random stream) and zero t-drift.
        for (const auto& fb : fixedBalloons) {
            Vector3 bp = fb.pos;
            float sc = fb.scale;
            float yaw = fb.yaw;
            Color tint = fb.tint;
            if (!ml.SphereVisible(bp, 8.0f * sc) || Vector3Distance(bp, cam.position) > 310.0f) continue;
            Matrix envXf = Xf({bp.x, bp.y + 3.6f * sc, bp.z}, {0, yaw, 0}, {sc, sc, sc});
            if (!balloonBatch.TryAdd(balloonEnvMesh, envXf, tint)) {
                balloonBatch.Flush(ml, M_SMOOTH, bEnvP);
                balloonBatch.TryAdd(balloonEnvMesh, envXf, tint);
            }
            Matrix basXf = Xf({bp.x, bp.y - 0.5f * sc, bp.z}, {0, yaw, 0}, {sc, sc, sc});
            if (!basketBatch.TryAdd(balloonBasketMesh, basXf)) {
                basketBatch.Flush(ml, M_DARKWOOD, bBasP);
                basketBatch.TryAdd(balloonBasketMesh, basXf);
            }
        }
        balloonBatch.Flush(ml, M_SMOOTH, bEnvP);
        basketBatch.Flush(ml, M_DARKWOOD, bBasP);
    } else {
        if (near(GetTrophyPos(), 120.0f, 2.5f)) {
            Vector3 tp = GetTrophyPos();
            Matrix tRoot = Xf({tp.x, tp.y, tp.z}, {0.0f, t * 0.7f, 0.22f});
            ml.DrawMeshShadow(trophyMeshes[1], tRoot);
            ml.DrawMeshShadow(trophyMeshes[2], tRoot);
        }
    }

    // Crumble platforms (surfType == 2): solid -> shaking 0.80s -> fallen/hidden 3.2s -> pop rebuild
    if (!crumbleDeckMeshes.empty()) {
        for (auto& p : platforms) {
            if (p.surfType != 2 || p.respawnTimer > 0.0f) continue;
            if (!near({p.x, p.top, p.z}, 95.0f, std::max(p.w, p.d) * 0.55f)) continue;
            float jx = 0.0f, jz = 0.0f;
            float sinkY = 0.0f;
            if (p.crumbleTimer >= 0.0f) {
                // Subtle high-frequency warning vibration ONLY after stepped on (not idle animation) + slight settle
                float u = Clampf(p.crumbleTimer / 0.80f, 0.0f, 1.0f);
                jx = std::sin(t * 92.0f + p.z * 1.7f) * 0.045f * u;
                jz = std::cos(t * 107.0f + p.x * 2.3f) * 0.035f * u;
                sinkY = -0.04f * u;
            }
            float sc = (p.popScale > 0.05f) ? p.popScale : 1.0f;
            Matrix baseXf = Xf({p.x + jx, p.top + sinkY, p.z}, {0, 0, 0}, {p.w * sc, sc, p.d * sc});
            Matrix skirtXf = Xf({p.x + jx, p.top + sinkY, p.z}, {0, 0, 0}, {p.w * sc, p.thick * sc, p.d * sc});
            if (shadowPass) {
                ml.DrawMeshShadow(crumbleDeckMeshes[1], skirtXf);
            } else {
                ml.DrawMeshP(crumbleDeckMeshes[1], M_DARKWOOD, skirtXf, DrawParams::Tex(0.24f, 22.0f));
                ml.DrawMeshP(crumbleDeckMeshes[0], M_PAINT, baseXf, DrawParams::Tex(0.22f, 28.0f));
                DrawParams rp = DrawParams::Smooth(CColor(255, 255, 255), 0.4f, 20.0f);
                rp.emissive = (p.crumbleTimer >= 0.0f) ? (0.8f + 0.8f * std::sin(t * 38.0f)) : 0.25f;
                ml.DrawMeshP(crumbleDeckMeshes[2], M_PAINT, baseXf, rp);
            }
        }
    }

    // Dynamic obstacles (frustum + distance culled)
    for (auto& o : obstacles) {
        if (o.isStatic) continue;
        float cullR = (o.type == OB_PENDULUM) ? 6.5f : ((o.type == OB_SPINNER) ? o.w * 0.6f : 3.5f);
        if (!near(o.curPos, (o.type == OB_PENDULUM) ? 95.0f : 85.0f, cullR)) continue;

        switch (o.type) {
            case OB_PENDULUM: {
                float armLen = Vector3Distance(o.pivot, o.curPos) - 0.25f;
                Matrix armXf = Xf(o.pivot, {0, 0, o.angle}, {1.0f, armLen, 1.0f});
                if (shadowPass) {
                    ml.DrawMeshShadow(pendFrameMeshes[0], armXf);
                    ml.DrawMeshShadow(pendBallMeshes[0], Xf(o.curPos));
                } else {
                    ml.DrawMeshP(pendFrameMeshes[0], M_DARKWOOD, armXf, DrawParams::Tex(0.2f, 20.0f));
                    ml.DrawMeshP(pendBallMeshes[0], M_SMOOTH, Xf(o.curPos), DrawParams::Smooth(CColor(255, 255, 255), 0.95f, 90.0f));
                    ml.DrawMeshP(pendBallMeshes[1], M_GOLD, Xf(o.curPos), DrawParams::Smooth(CColor(255, 215, 110), 1.1f, 80.0f));
                }
                break;
            }
            case OB_SPINNER: {
                Vector3 barC = {o.x, o.y + o.h, o.z};
                Matrix armXf = Xf(barC, {0, o.angle, 0}, {o.w, 1.0f, 1.0f});
                if (shadowPass) {
                    ml.DrawMeshShadow(spinnerMeshes[0], armXf);
                    ml.DrawMeshShadow(spinnerMeshes[1], Xf({o.x, o.y, o.z}));
                } else {
                    ml.DrawMeshP(spinnerMeshes[0], M_SMOOTH, armXf, DrawParams::Smooth(CColor(255, 255, 255), 0.4f, 36.0f));
                    ml.DrawMeshP(spinnerMeshes[1], M_DARKWOOD, Xf({o.x, o.y, o.z}), DrawParams::Tex(0.2f, 22.0f));
                    ml.DrawMeshP(spinnerMeshes[2], M_GOLD, Xf({o.x, o.y, o.z}), DrawParams::Smooth(CColor(255, 215, 110), 1.0f, 80.0f));
                }
                break;
            }
            case OB_SLIDER: {
                Matrix xf = Xf(o.curPos, {0, 0, 0}, {o.h, o.h, o.h});
                if (shadowPass) {
                    ml.DrawMeshesShadow(sliderMeshes[0], xf);
                } else {
                    ml.DrawMeshesP(sliderMeshes[0], M_PAINT, xf, DrawParams::Tex(0.28f, 30.0f));
                    ml.DrawMeshesP(sliderMeshes[1], M_ICONS, xf, DrawParams::Tex(0.28f, 30.0f));
                }
                break;
            }
            case OB_BOUNCE_PAD: {
                float sy = 1.0f, sxz = 1.0f;
                if (o.extra > 0.0f) {
                    float dtB = t - o.extra;
                    if (dtB >= 0.0f && dtB < 1.4f) {
                        float spring = std::exp(-6.5f * dtB) * std::cos(24.0f * dtB);
                        sy = 1.0f - 0.42f * spring;
                        sxz = 1.0f + 0.22f * spring;
                    }
                }
                Matrix xf = Xf({o.x, o.y, o.z}, {0, 0, 0}, {sxz * (o.w / 2.5f), sy, sxz * (o.w / 2.5f)});
                if (shadowPass) ml.DrawMeshesShadow(padMeshes, xf);
                else ml.DrawMeshesP(padMeshes, M_RIND, xf, DrawParams::Tex(0.38f, 40.0f));
                break;
            }
            case OB_STEAM_VENT: {
                if (shadowPass) break;
                ml.DrawMeshP(pendFrameMeshes[1], M_GOLD, Xf({o.x, o.y, o.z}, {0, 0, 0}, {o.w * 0.45f, 1, o.w * 0.45f}), DrawParams::Smooth(CColor(210, 145, 80), 0.9f, 60.0f));
                if (o.extra > 0.03f) {
                    DrawParams st; st.color = CColor(255, 253, 250); st.cloud = 1.0f; st.spec = 0.05f;
                    for (int k = 0; k < 6; ++k) {
                        float pt = std::fmod(t * 2.4f + k * 0.1667f, 1.0f);
                        float sc = (0.45f + pt * 1.1f) * o.extra;
                        float py = o.y + 0.25f + pt * 3.6f;
                        float ox = std::sin(k * 2.1f + pt * 5.0f) * 0.25f * pt;
                        DrawParams sk = st;
                        sk.alpha = Clampf((1.0f - pt) * 0.85f * o.extra, 0.0f, 1.0f);
                        ml.DrawMeshP(steamPuffMesh, M_CLOUD, Xf({o.x + ox, py, o.z}, {0, pt * 3.0f, 0}, {sc, sc, sc}), sk);
                    }
                }
                break;
            }
            case OB_ROLL_CHEESE: {
                float s = o.radius / WHEEL_R;
                Matrix xf = Xf(o.curPos, {o.angle, PI_F * 0.5f, 0}, {s, s, s});
                if (shadowPass) {
                    ml.DrawMeshShadow(rollCheeseParts[0][0], xf);
                    ml.DrawMeshShadow(rollCheeseParts[1][0], xf);
                    ml.DrawMeshShadow(rollCheeseParts[2][0], xf);
                } else {
                    ml.DrawMeshP(rollCheeseParts[0][0], M_CHEESE_FACE, xf, DrawParams::Tex(0.38f, 44.0f));
                    ml.DrawMeshP(rollCheeseParts[1][0], M_CHEESE_BAND, xf, DrawParams::Tex(0.5f, 60.0f));
                    ml.DrawMeshP(rollCheeseParts[2][0], M_RIND, xf, DrawParams::Tex(0.4f, 42.0f));
                }
                break;
            }
            case OB_BOOST_PAD: {
                // Flat neon boost lane marker: no physical walls, just painted metal pad on ground
                Matrix xf = Xf({o.x, o.y, o.z}, {0, 0, 0}, {o.w, 1.0f, o.d});
                if (shadowPass) {
                    ml.DrawMeshShadow(boostPadMeshes[0], xf);
                } else {
                    ml.DrawMeshP(boostPadMeshes[0], M_SMOOTH, xf, DrawParams::Smooth(CColor(255, 255, 255), 0.45f, 40.0f));
                    DrawParams cp = DrawParams::Smooth(CColor(255, 255, 255), 0.25f, 60.0f);
                    float pulse = 0.5f + 0.5f * std::sin(t * 7.0f + o.z * 0.35f);
                    cp.emissive = (o.extra <= 0.0f) ? (1.15f + 0.75f * pulse) : 0.28f;
                    ml.DrawMeshP(boostPadMeshes[1], M_SMOOTH, xf, cp);
                }
                break;
            }
            case OB_SHIELD_PICKUP: {
                if (o.extra > 0.0f) break; // on respawn cooldown after being picked up
                float bobY = std::sin(t * 2.4f + o.z * 0.6f) * 0.14f;
                Matrix xf = Xf({o.x, o.y + 1.05f + bobY, o.z}, {0, t * 1.35f, 0}, {1, 1, 1});
                if (shadowPass) ml.DrawMeshShadow(shieldPickupMeshes[0], xf);
                else {
                    DrawParams sp = DrawParams::Smooth(CColor(255, 255, 255), 0.22f, 90.0f);
                    sp.emissive = 0.55f;
                    ml.DrawMeshP(shieldPickupMeshes[0], M_SMOOTH, xf, sp);
                }
                break;
            }
            case OB_GLIDER_PICKUP: {
                if (o.extra > 0.0f) break; // on respawn cooldown
                float bobY = std::sin(t * 2.1f + o.z * 0.5f) * 0.15f;
                Matrix xf = Xf({o.x, o.y + 1.25f + bobY, o.z}, {0.08f, t * 1.1f, 0}, {1, 1, 1});
                if (shadowPass) ml.DrawMeshShadow(gliderPickupMeshes[0], xf);
                else {
                    DrawParams gp2 = DrawParams::Smooth(CColor(255, 255, 255), 0.32f, 60.0f);
                    gp2.emissive = 0.42f;
                    ml.DrawMeshP(gliderPickupMeshes[0], M_SMOOTH, xf, gp2);
                }
                break;
            }
            default: break;
        }
    }

    // Soft additive warm halos batched into ONE draw call
    if (!shadowPass) {
        Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, {0, 1, 0}));
        Vector3 up = Vector3CrossProduct(right, fwd);
        Matrix rot = MatrixIdentity();
        rot.m0 = right.x; rot.m1 = right.y; rot.m2 = right.z;
        rot.m4 = up.x; rot.m5 = up.y; rot.m6 = up.z;
        rot.m8 = fwd.x; rot.m9 = fwd.y; rot.m10 = fwd.z;

        glowBatch.Clear();
        DrawParams gp; gp.color = CColor(255, 255, 255); gp.spec = 0.0f; gp.emissive = 1.2f; gp.alpha = 0.17f; gp.bump = 0.0f;
        for (auto& bp : bulbPositions) {
            if (Vector3Distance(bp, cam.position) > 85.0f || !ml.SphereVisible(bp, 0.8f)) continue;
            Matrix gxf = MatMulSeq(MatrixScale(0.36f, 0.36f, 1.0f), MatMulSeq(rot, MatrixTranslate(bp.x, bp.y, bp.z)));
            if (!glowBatch.TryAdd(glowQuadMesh, gxf, CColor(255, 214, 118))) {
                glowBatch.Flush(ml, M_GLOW, gp);
                glowBatch.TryAdd(glowQuadMesh, gxf, CColor(255, 214, 118));
            }
        }
        if (mode >= 1) {
            for (size_t i = 0; i < rings.size(); ++i) {
                auto& r = rings[i];
                if (r.cooldown > 0.0f || Vector3Distance(r.pos, cam.position) > 95.0f || !ml.SphereVisible(r.pos, r.radius * 1.3f)) continue;
                Matrix gxf = MatMulSeq(MatrixScale(r.radius * 2.4f, r.radius * 2.4f, 1.0f), MatMulSeq(rot, MatrixTranslate(r.pos.x, r.pos.y, r.pos.z)));
                if (!glowBatch.TryAdd(glowQuadMesh, gxf, CColor(255, 224, 130))) {
                    glowBatch.Flush(ml, M_GLOW, gp);
                    glowBatch.TryAdd(glowQuadMesh, gxf, CColor(255, 224, 130));
                }
            }
        }
        for (auto& o : obstacles) {
            if (o.type != OB_BOOST_PAD && o.type != OB_SHIELD_PICKUP && o.type != OB_GLIDER_PICKUP) continue;
            Vector3 gp3 = (o.type == OB_BOOST_PAD) ? Vector3{o.x, o.y + 0.15f, o.z} : Vector3{o.x, o.y + 1.15f, o.z};
            float gr = (o.type == OB_BOOST_PAD) ? o.w * 1.05f : 1.65f;
            if (Vector3Distance(gp3, cam.position) > 80.0f || !ml.SphereVisible(gp3, gr)) continue;
            Color hc = (o.type == OB_BOOST_PAD) ? CColor(90, 245, 255) : ((o.type == OB_SHIELD_PICKUP) ? CColor(120, 225, 255) : CColor(255, 210, 95));
            Matrix gxf = MatMulSeq(MatrixScale(gr * 2.0f, gr * 2.0f, 1.0f), MatMulSeq(rot, MatrixTranslate(gp3.x, gp3.y, gp3.z)));
            if (!glowBatch.TryAdd(glowQuadMesh, gxf, hc)) {
                glowBatch.Flush(ml, M_GLOW, gp);
                glowBatch.TryAdd(glowQuadMesh, gxf, hc);
            }
        }
        if (glowBatch.vertCount > 0) {
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();
            rlDisableBackfaceCulling();
            glowBatch.Flush(ml, M_GLOW, gp);
            rlEnableDepthMask();
            rlEnableBackfaceCulling();
            EndBlendMode();
        }
    }
}
