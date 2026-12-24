#include "mesh_builder.h"

namespace {
inline Matrix NormalMat(const Matrix& m) {
    Matrix inv = MatrixInvert(m);
    return MatrixTranspose(inv);
}
inline Vector3 TransformN(Vector3 v, const Matrix& nm) {
    // Transform direction by normal matrix (upper-left 3x3)
    float x = v.x, y = v.y, z = v.z;
    Vector3 r = {
        nm.m0 * x + nm.m4 * y + nm.m8 * z,
        nm.m1 * x + nm.m5 * y + nm.m9 * z,
        nm.m2 * x + nm.m6 * y + nm.m10 * z
    };
    float l = Vector3Length(r);
    return (l > 1e-8f) ? Vector3Scale(r, 1.0f / l) : r;
}
inline bool IsZeroColor(Color c) { return c.r == 0 && c.g == 0 && c.b == 0 && c.a == 0; }
}

void MeshBuilder::AddBox(Vector3 size, Matrix xf, Color col, BoxGrain grain, float kU, float kV, Color topTint) {
    Matrix nm = NormalMat(xf);
    float hx = size.x * 0.5f, hy = size.y * 0.5f, hz = size.z * 0.5f;
    struct FaceDef { Vector3 corners[4]; Vector3 n; Vector3 uAxis; Vector3 vAxis; float uLen; float vLen; int kind; };
    // kind 0 = X faces, 1 = Z faces, 2 = top/bottom Y faces
    FaceDef faces[6] = {
        // +X (viewed from +X, CCW: (-z,-y) -> (-z,+y)? We'll let PushTriIdx fix winding by normal!)
        {{{hx,-hy,hz}, {hx,-hy,-hz}, {hx,hy,-hz}, {hx,hy,hz}}, {1,0,0}, {0,0,1}, {0,1,0}, size.z, size.y, 0},
        // -X
        {{{-hx,-hy,-hz}, {-hx,-hy,hz}, {-hx,hy,hz}, {-hx,hy,-hz}}, {-1,0,0}, {0,0,1}, {0,1,0}, size.z, size.y, 0},
        // +Z
        {{{-hx,-hy,hz}, {hx,-hy,hz}, {hx,hy,hz}, {-hx,hy,hz}}, {0,0,1}, {1,0,0}, {0,1,0}, size.x, size.y, 1},
        // -Z
        {{{hx,-hy,-hz}, {-hx,-hy,-hz}, {-hx,hy,-hz}, {hx,hy,-hz}}, {0,0,-1}, {1,0,0}, {0,1,0}, size.x, size.y, 1},
        // +Y top
        {{{-hx,hy,hz}, {hx,hy,hz}, {hx,hy,-hz}, {-hx,hy,-hz}}, {0,1,0}, {1,0,0}, {0,0,1}, size.x, size.z, 2},
        // -Y bottom
        {{{-hx,-hy,-hz}, {hx,-hy,-hz}, {hx,-hy,hz}, {-hx,-hy,hz}}, {0,-1,0}, {1,0,0}, {0,0,1}, size.x, size.z, 2}
    };

    for (int f = 0; f < 6; ++f) {
        auto& fd = faces[f];
        Color cc = col;
        if (f == 4 && !IsZeroColor(topTint)) cc = topTint;
        Vector3 wp[4]; Vector2 uv4[4];
        for (int i = 0; i < 4; ++i) {
            Vector3 lp = fd.corners[i];
            wp[i] = Vector3Transform(lp, xf);
            // Texture U is plank-length (grain) direction; V is across planks.
            float u = 0, vv = 0;
            if (fd.kind == 2) {
                if (grain == GRAIN_Z) { u = lp.z * kU; vv = lp.x * kV; }
                else { u = lp.x * kU; vv = lp.z * kV; }
            } else {
                if (grain == GRAIN_Y) {
                    // vertical grain -> U follows height y
                    u = lp.y * kU;
                    vv = ((fd.kind == 0) ? lp.z : lp.x) * kV;
                } else if (grain == GRAIN_X) {
                    if (fd.kind == 1) { u = lp.x * kU; vv = lp.y * kV; }
                    else { u = lp.y * kU; vv = lp.z * kV; }
                } else { // GRAIN_Z
                    if (fd.kind == 0) { u = lp.z * kU; vv = lp.y * kV; }
                    else { u = lp.y * kU; vv = lp.x * kV; }
                }
            }
            uv4[i] = {u, vv};
        }
        Vector3 wn = TransformN(fd.n, nm);
        AddQuadExplicit(wp[0], wp[1], wp[2], wp[3], wn, wn, wn, wn, uv4[0], uv4[1], uv4[2], uv4[3], cc, cc, cc, cc);
    }
}

void MeshBuilder::AddCylinderY(float botR, float topR, float h, int segs, Matrix xf, Color sideCol, float uRepeat, bool capTop, bool capBot, Color capCol) {
    Matrix nm = NormalMat(xf);
    float slope = (botR - topR) / std::max(0.001f, h);
    std::vector<uint32_t> bIdx(segs), tIdx(segs);
    for (int i = 0; i < segs; ++i) {
        float u = (float)i / segs * uRepeat;
        float a = (float)i / segs * TAU_F;
        float ca = std::cos(a), sa = std::sin(a);
        Vector3 nLocal = Vector3Normalize({ca, slope, sa});
        bIdx[i] = AddVert(Vector3Transform({ca * botR, 0, sa * botR}, xf), TransformN(nLocal, nm), u, 1.0f, sideCol);
        tIdx[i] = AddVert(Vector3Transform({ca * topR, h, sa * topR}, xf), TransformN(nLocal, nm), u, 0.0f, sideCol);
    }
    for (int i = 0; i < segs; ++i) {
        int j = (i + 1) % segs;
        PushTriIdx(bIdx[i], bIdx[j], tIdx[j]);
        PushTriIdx(bIdx[i], tIdx[j], tIdx[i]);
    }
    Color tc = IsZeroColor(capCol) ? sideCol : capCol;
    if (capTop && topR > 1e-4f) {
        uint32_t c = AddVert(Vector3Transform({0, h, 0}, xf), TransformN({0, 1, 0}, nm), 0.5f, 0.5f, tc);
        std::vector<uint32_t> ring(segs);
        for (int i = 0; i < segs; ++i) {
            float a = (float)i / segs * TAU_F;
            float x = std::cos(a) * topR, z = std::sin(a) * topR;
            ring[i] = AddVert(Vector3Transform({x, h, z}, xf), TransformN({0, 1, 0}, nm), x / (2 * topR) + 0.5f, z / (2 * topR) + 0.5f, tc);
        }
        for (int i = 0; i < segs; ++i) PushTriIdx(c, ring[i], ring[(i + 1) % segs]);
    }
    if (capBot && botR > 1e-4f) {
        uint32_t c = AddVert(Vector3Transform({0, 0, 0}, xf), TransformN({0, -1, 0}, nm), 0.5f, 0.5f, tc);
        std::vector<uint32_t> ring(segs);
        for (int i = 0; i < segs; ++i) {
            float a = (float)i / segs * TAU_F;
            float x = std::cos(a) * botR, z = std::sin(a) * botR;
            ring[i] = AddVert(Vector3Transform({x, 0, z}, xf), TransformN({0, -1, 0}, nm), x / (2 * botR) + 0.5f, z / (2 * botR) + 0.5f, tc);
        }
        for (int i = 0; i < segs; ++i) PushTriIdx(c, ring[i], ring[(i + 1) % segs]);
    }
}

void MeshBuilder::AddRevolveY(const std::vector<Vector2>& profile, int segs, Matrix xf, Color col, bool closedProfile, float uRepeat, bool verticalU) {
    if (profile.size() < 2) return;
    Matrix nm = NormalMat(xf);
    int np = (int)profile.size();
    int rows = closedProfile ? np : np - 1;
    std::vector<float> arc(np, 0.0f);
    for (int i = 1; i < np; ++i) arc[i] = arc[i - 1] + Vector2Distance(profile[i], profile[i - 1]);

    std::vector<std::vector<uint32_t>> grid(np, std::vector<uint32_t>(segs));
    for (int j = 0; j < np; ++j) {
        Vector2 p0 = profile[j > 0 ? j - 1 : (closedProfile ? np - 1 : 0)];
        Vector2 p1 = profile[j < np - 1 ? j + 1 : (closedProfile ? 0 : np - 1)];
        float dr = p1.x - p0.x, dy = p1.y - p0.y;
        Vector2 nn2 = Vector2Normalize({dy, -dr});
        if (nn2.x == 0 && nn2.y == 0) nn2 = {1, 0};
        float vCoord = closedProfile ? (arc[j] / std::max(0.001f, arc.back() + Vector2Distance(profile.back(), profile[0]))) : (arc[j] / std::max(0.001f, arc.back()));
        for (int i = 0; i < segs; ++i) {
            float a = (float)i / segs * TAU_F;
            float ca = std::cos(a), sa = std::sin(a);
            Vector3 lp = {profile[j].x * ca, profile[j].y, profile[j].x * sa};
            Vector3 ln = {nn2.x * ca, nn2.y, nn2.x * sa};
            float uu = verticalU ? vCoord : ((float)i / segs * uRepeat);
            float vv = verticalU ? ((float)i / segs * uRepeat) : vCoord;
            grid[j][i] = AddVert(Vector3Transform(lp, xf), TransformN(ln, nm), uu, vv, col);
        }
    }
    for (int j = 0; j < rows; ++j) {
        int jn = (j + 1) % np;
        for (int i = 0; i < segs; ++i) {
            int in = (i + 1) % segs;
            PushTriIdx(grid[j][i], grid[j][in], grid[jn][in]);
            PushTriIdx(grid[j][i], grid[jn][in], grid[jn][i]);
        }
    }
}

void MeshBuilder::AddTorus(float R, float r, int segU, int segV, Matrix xf, Color col) {
    std::vector<Vector2> prof;
    for (int j = 0; j < segV; ++j) {
        float a = (float)j / segV * TAU_F;
        prof.push_back({R + std::cos(a) * r, std::sin(a) * r});
    }
    AddRevolveY(prof, segU, xf, col, true, 1.0f);
}

void MeshBuilder::AddSphere(Vector3 radii, int segU, int segV, Matrix xf, Color col, Color botCol) {
    Matrix nm = NormalMat(xf);
    bool grad = !IsZeroColor(botCol);
    std::vector<std::vector<uint32_t>> grid(segV + 1, std::vector<uint32_t>(segU + 1));
    for (int j = 0; j <= segV; ++j) {
        float v = (float)j / segV;      // 0 top -> 1 bottom
        float phi = v * PI_F;           // 0..PI
        float sp = std::sin(phi), cp = std::cos(phi);
        Color c = grad ? Color{ (unsigned char)Lerp(col.r, botCol.r, v), (unsigned char)Lerp(col.g, botCol.g, v), (unsigned char)Lerp(col.b, botCol.b, v), 255 } : col;
        for (int i = 0; i <= segU; ++i) {
            float u = (float)i / segU;
            float th = u * TAU_F;
            float x = sp * std::cos(th), y = cp, z = sp * std::sin(th);
            Vector3 lp = {x * radii.x, y * radii.y, z * radii.z};
            Vector3 ln = Vector3Normalize({x / std::max(0.001f, radii.x), y / std::max(0.001f, radii.y), z / std::max(0.001f, radii.z)});
            grid[j][i] = AddVert(Vector3Transform(lp, xf), TransformN(ln, nm), u, v, c);
        }
    }
    for (int j = 0; j < segV; ++j) {
        for (int i = 0; i < segU; ++i) {
            PushTriIdx(grid[j][i], grid[j + 1][i], grid[j + 1][i + 1]);
            PushTriIdx(grid[j][i], grid[j + 1][i + 1], grid[j][i + 1]);
        }
    }
}

void MeshBuilder::AddTube(const std::vector<Vector3>& ptsIn, float r0, float r1, int radialSegs, Matrix xf, Color col, float uRepeatPerMeter, bool capEnds) {
    if (ptsIn.size() < 2) return;
    Matrix nm = NormalMat(xf);
    // Densify smooth Catmull-Rom curve through control points for silky ropes/tails
    std::vector<Vector3> pts;
    if (ptsIn.size() >= 3) {
        for (size_t i = 0; i + 1 < ptsIn.size(); ++i) {
            Vector3 p0 = ptsIn[i > 0 ? i - 1 : i];
            Vector3 p1 = ptsIn[i];
            Vector3 p2 = ptsIn[i + 1];
            Vector3 p3 = ptsIn[i + 2 < ptsIn.size() ? i + 2 : i + 1];
            for (int s = 0; s < 4; ++s) {
                float t = s / 4.0f;
                Vector3 a = Vector3Scale(p0, -0.5f * t + 1.0f * t * t - 0.5f * t * t * t);
                Vector3 b = Vector3Scale(p1, 1.0f - 2.5f * t * t + 1.5f * t * t * t);
                Vector3 c = Vector3Scale(p2, 0.5f * t + 2.0f * t * t - 1.5f * t * t * t);
                Vector3 d = Vector3Scale(p3, -0.5f * t * t + 0.5f * t * t * t);
                Vector3 sum = Vector3Add(Vector3Add(a, b), Vector3Add(c, d));
                pts.push_back(sum);
            }
        }
        pts.push_back(ptsIn.back());
    } else pts = ptsIn;

    int np = (int)pts.size();
    std::vector<float> arc(np, 0.0f);
    for (int i = 1; i < np; ++i) arc[i] = arc[i - 1] + Vector3Distance(pts[i], pts[i - 1]);
    float totalLen = std::max(0.001f, arc.back());

    std::vector<Vector3> tanV(np), normV(np), binV(np);
    for (int i = 0; i < np; ++i) {
        Vector3 pPrev = pts[i > 0 ? i - 1 : i];
        Vector3 pNext = pts[i < np - 1 ? i + 1 : i];
        Vector3 t = Vector3Subtract(pNext, pPrev);
        tanV[i] = (Vector3Length(t) > 1e-6f) ? Vector3Normalize(t) : Vector3{0, 0, -1};
    }
    // Initial normal
    Vector3 upRef = (std::abs(tanV[0].y) < 0.9f) ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
    normV[0] = Vector3Normalize(Vector3CrossProduct(upRef, tanV[0]));
    binV[0] = Vector3CrossProduct(tanV[0], normV[0]);
    for (int i = 1; i < np; ++i) {
        Vector3 prevT = tanV[i - 1], curT = tanV[i];
        Vector3 axis = Vector3CrossProduct(prevT, curT);
        if (Vector3Length(axis) > 1e-6f) {
            float ang = std::acos(Clampf(Vector3DotProduct(prevT, curT), -1.0f, 1.0f));
            Matrix rot = MatrixRotate(Vector3Normalize(axis), ang);
            normV[i] = Vector3Normalize(Vector3Transform(normV[i - 1], rot));
        } else normV[i] = normV[i - 1];
        binV[i] = Vector3Normalize(Vector3CrossProduct(curT, normV[i]));
        normV[i] = Vector3Normalize(Vector3CrossProduct(binV[i], curT));
    }

    std::vector<std::vector<uint32_t>> grid(np, std::vector<uint32_t>(radialSegs));
    for (int i = 0; i < np; ++i) {
        float t = arc[i] / totalLen;
        float r = Lerpf(r0, r1, t);
        float u = arc[i] * uRepeatPerMeter;
        for (int j = 0; j < radialSegs; ++j) {
            float a = (float)j / radialSegs * TAU_F;
            Vector3 radial = Vector3Add(Vector3Scale(normV[i], std::cos(a)), Vector3Scale(binV[i], std::sin(a)));
            Vector3 lp = Vector3Add(pts[i], Vector3Scale(radial, r));
            grid[i][j] = AddVert(Vector3Transform(lp, xf), TransformN(radial, nm), u, (float)j / radialSegs, col);
        }
    }
    for (int i = 0; i + 1 < np; ++i) {
        for (int j = 0; j < radialSegs; ++j) {
            int jn = (j + 1) % radialSegs;
            PushTriIdx(grid[i][j], grid[i][jn], grid[i + 1][jn]);
            PushTriIdx(grid[i][j], grid[i + 1][jn], grid[i + 1][j]);
        }
    }
    if (capEnds) {
        uint32_t c0 = AddVert(Vector3Transform(pts[0], xf), TransformN(Vector3Scale(tanV[0], -1), nm), 0.5f, 0.5f, col);
        uint32_t c1 = AddVert(Vector3Transform(pts.back(), xf), TransformN(tanV.back(), nm), 0.5f, 0.5f, col);
        for (int j = 0; j < radialSegs; ++j) {
            int jn = (j + 1) % radialSegs;
            PushTriIdx(c0, grid[0][j], grid[0][jn]);
            PushTriIdx(c1, grid[np - 1][jn], grid[np - 1][j]);
        }
    }
}

void MeshBuilder::AddCapsule(Vector3 a, Vector3 b, float ra, float rb, int segs, Matrix xf, Color col) {
    // Build along local Y from a to b: cylinder + two hemisphere caps via revolve profile
    Vector3 dir = Vector3Subtract(b, a);
    float len = Vector3Length(dir);
    if (len < 1e-5f) { AddSphere({ra, ra, ra}, segs * 2, segs, xf, col); return; }
    Vector3 dn = Vector3Scale(dir, 1.0f / len);
    Quaternion q = QuaternionFromVector3ToVector3({0, 1, 0}, dn);
    Matrix rot = QuaternionToMatrix(q);
    Matrix local = MatMulSeq(rot, MatMulSeq(MatrixTranslate(a.x, a.y, a.z), xf));

    std::vector<Vector2> prof;
    // Bottom hemisphere from bottom pole (-ra) to equator (0)
    int hemi = 6;
    for (int i = 0; i <= hemi; ++i) {
        float ang = -PI_F * 0.5f + (float)i / hemi * (PI_F * 0.5f);
        prof.push_back({std::cos(ang) * ra, std::sin(ang) * ra});
    }
    // Top hemisphere from equator (len) to top pole (len + rb)
    for (int i = 0; i <= hemi; ++i) {
        float ang = (float)i / hemi * (PI_F * 0.5f);
        prof.push_back({std::cos(ang) * rb, len + std::sin(ang) * rb});
    }
    AddRevolveY(prof, segs, local, col, false, 1.0f);
}

void MeshBuilder::AddRampSolid(float x0, float x1, float z0, float z1, float yBase, float yTopZ0, float yTopZ1, Matrix xf, Color topCol, Color sideCol, float kU, float kV, float yBaseZ1) {
    Matrix nm = NormalMat(xf);
    const float yb1 = (yBaseZ1 > -1e8f) ? yBaseZ1 : yBase;
    const float dz = (std::abs(z1 - z0) > 1e-4f) ? (z1 - z0) : -1e-4f;
    // Slope plane satisfies y = y0 + slope*(z - z0), so outward top normal is (0, 1, -slope) -> always points UP!
    const Vector3 upN = Vector3Normalize({0.0f, 1.0f, -(yTopZ1 - yTopZ0) / dz});
    const Vector3 dnN = Vector3Scale(upN, -1.0f);
    const Vector3 z0OutN = Vector3Normalize({0.0f, 0.0f, z0 - z1});
    const Vector3 z1OutN = Vector3Scale(z0OutN, -1.0f);
    auto V = [&](Vector3 p, Vector3 n, float u, float vv, Color c) { return AddVert(Vector3Transform(p, xf), Vector3Normalize(TransformN(n, nm)), u, vv, c); };

    // Top slope quad (normal points upward; PushTriIdx aligns CCW winding to upN so never backface-culled from above)
    uint32_t a = V({x0, yTopZ0, z0}, upN, z0 * kU, x0 * kV, topCol);
    uint32_t b = V({x1, yTopZ0, z0}, upN, z0 * kU, x1 * kV, topCol);
    uint32_t c = V({x1, yTopZ1, z1}, upN, z1 * kU, x1 * kV, topCol);
    uint32_t d = V({x0, yTopZ1, z1}, upN, z1 * kU, x0 * kV, topCol);
    PushTriIdx(a, b, c); PushTriIdx(a, c, d);

    // Side left (-X) and right (+X) — constant-thickness slab with per-end bottom height (yBase at z0, yb1 at z1)
    uint32_t l0 = V({x0, yBase, z0}, {-1,0,0}, z0 * kU, yBase * kV, sideCol);
    uint32_t l1 = V({x0, yb1, z1}, {-1,0,0}, z1 * kU, yb1 * kV, sideCol);
    uint32_t l2 = V({x0, yTopZ1, z1}, {-1,0,0}, z1 * kU, yTopZ1 * kV, sideCol);
    uint32_t l3 = V({x0, yTopZ0, z0}, {-1,0,0}, z0 * kU, yTopZ0 * kV, sideCol);
    PushTriIdx(l0, l1, l2); PushTriIdx(l0, l2, l3);

    uint32_t r0 = V({x1, yBase, z0}, {1,0,0}, z0 * kU, yBase * kV, sideCol);
    uint32_t r1 = V({x1, yb1, z1}, {1,0,0}, z1 * kU, yb1 * kV, sideCol);
    uint32_t r2 = V({x1, yTopZ1, z1}, {1,0,0}, z1 * kU, yTopZ1 * kV, sideCol);
    uint32_t r3 = V({x1, yTopZ0, z0}, {1,0,0}, z0 * kU, yTopZ0 * kV, sideCol);
    PushTriIdx(r0, r1, r2); PushTriIdx(r0, r2, r3);

    // End cap at z0 (outward away from z1) & end cap at z1 (outward away from z0)
    uint32_t f0 = V({x0, yBase, z0}, z0OutN, x0 * kU, yBase * kV, sideCol);
    uint32_t f1 = V({x1, yBase, z0}, z0OutN, x1 * kU, yBase * kV, sideCol);
    uint32_t f2 = V({x1, yTopZ0, z0}, z0OutN, x1 * kU, yTopZ0 * kV, sideCol);
    uint32_t f3 = V({x0, yTopZ0, z0}, z0OutN, x0 * kU, yTopZ0 * kV, sideCol);
    PushTriIdx(f0, f1, f2); PushTriIdx(f0, f2, f3);

    uint32_t k0 = V({x0, yb1, z1}, z1OutN, x0 * kU, yb1 * kV, sideCol);
    uint32_t k1 = V({x1, yb1, z1}, z1OutN, x1 * kU, yb1 * kV, sideCol);
    uint32_t k2 = V({x1, yTopZ1, z1}, z1OutN, x1 * kU, yTopZ1 * kV, sideCol);
    uint32_t k3 = V({x0, yTopZ1, z1}, z1OutN, x0 * kU, yTopZ1 * kV, sideCol);
    PushTriIdx(k0, k1, k2); PushTriIdx(k0, k2, k3);

    // Bottom face (parallel to slope, pointing down)
    uint32_t b0 = V({x0, yBase, z0}, dnN, 0, 0, sideCol);
    uint32_t b1 = V({x1, yBase, z0}, dnN, 1, 0, sideCol);
    uint32_t b2 = V({x1, yb1, z1}, dnN, 1, 1, sideCol);
    uint32_t b3 = V({x0, yb1, z1}, dnN, 0, 1, sideCol);
    PushTriIdx(b0, b1, b2); PushTriIdx(b0, b2, b3);
}

std::vector<Mesh> MeshBuilder::BuildMeshes() const {
    std::vector<Mesh> out;
    const size_t maxVerts = 60000;
    size_t total = VertCount();
    if (total == 0 || idx.empty()) return out;

    std::vector<int32_t> g2l(total, -1);
    std::vector<uint32_t> l2g;
    std::vector<uint32_t> curIdx;
    l2g.reserve(16000);
    curIdx.reserve(32000);

    auto makeMesh = [&]() {
        if (l2g.empty() || curIdx.empty()) return;
        Mesh m = {0};
        size_t nv = l2g.size();
        m.vertexCount = (int)nv;
        m.triangleCount = (int)(curIdx.size() / 3);
        m.vertices = (float*)MemAlloc(sizeof(float) * 3 * nv);
        m.normals = (float*)MemAlloc(sizeof(float) * 3 * nv);
        m.texcoords = (float*)MemAlloc(sizeof(float) * 2 * nv);
        m.colors = (unsigned char*)MemAlloc(sizeof(unsigned char) * 4 * nv);
        m.indices = (unsigned short*)MemAlloc(sizeof(unsigned short) * curIdx.size());
        for (size_t k = 0; k < nv; ++k) {
            size_t src = l2g[k];
            m.vertices[k*3] = v[src*3]; m.vertices[k*3+1] = v[src*3+1]; m.vertices[k*3+2] = v[src*3+2];
            m.normals[k*3] = n[src*3]; m.normals[k*3+1] = n[src*3+1]; m.normals[k*3+2] = n[src*3+2];
            m.texcoords[k*2] = uv[src*2]; m.texcoords[k*2+1] = uv[src*2+1];
            m.colors[k*4] = col[src*4]; m.colors[k*4+1] = col[src*4+1]; m.colors[k*4+2] = col[src*4+2]; m.colors[k*4+3] = col[src*4+3];
        }
        for (size_t k = 0; k < curIdx.size(); ++k) m.indices[k] = (unsigned short)curIdx[k];
        UploadMesh(&m, false);
        out.push_back(m);
    };

    for (size_t t = 0; t + 2 < idx.size(); t += 3) {
        uint32_t a = idx[t], b = idx[t + 1], c = idx[t + 2];
        size_t newN = 0;
        if (g2l[a] < 0) newN++;
        if (g2l[b] < 0 && b != a) newN++;
        if (g2l[c] < 0 && c != a && c != b) newN++;
        if (l2g.size() + newN > maxVerts && !l2g.empty()) {
            makeMesh();
            std::fill(g2l.begin(), g2l.end(), -1);
            l2g.clear();
            curIdx.clear();
        }
        auto mapV = [&](uint32_t ov) -> uint32_t {
            if (g2l[ov] < 0) {
                uint32_t li = (uint32_t)l2g.size();
                g2l[ov] = (int32_t)li;
                l2g.push_back(ov);
                return li;
            }
            return (uint32_t)g2l[ov];
        };
        uint32_t la = mapV(a), lb = mapV(b), lc = mapV(c);
        curIdx.push_back(la); curIdx.push_back(lb); curIdx.push_back(lc);
    }
    makeMesh();
    return out;
}

Mesh MeshBuilder::BuildOne() const {
    auto list = BuildMeshes();
    if (list.size() == 1) return list[0];
    Mesh empty = {0};
    if (!list.empty()) return list[0]; // all dynamic meshes are kept well below 60000 verts
    return empty;
}
