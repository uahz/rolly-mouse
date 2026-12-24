#include "player.h"
#include <cstdarg>

namespace {

// Hierarchical local transform: local = S -> RX -> RZ -> RY -> T, then parent applied after local.
inline Matrix JointM(Matrix parent, Vector3 pos, Vector3 euler = {0, 0, 0}, Vector3 scl = {1, 1, 1}) {
    Matrix m = MatrixScale(scl.x, scl.y, scl.z);
    m = MatMulSeq(m, MatrixRotateX(euler.x));
    m = MatMulSeq(m, MatrixRotateZ(euler.z));
    m = MatMulSeq(m, MatrixRotateY(euler.y));
    m = MatMulSeq(m, MatrixTranslate(pos.x, pos.y, pos.z));
    return MatMulSeq(m, parent);
}

inline Matrix OrthoNorm3(Matrix m) {
    Vector3 c0 = Vector3Normalize({m.m0, m.m1, m.m2});
    Vector3 c1 = {m.m4, m.m5, m.m6};
    c1 = Vector3Subtract(c1, Vector3Scale(c0, Vector3DotProduct(c1, c0)));
    c1 = Vector3Normalize(c1);
    Vector3 c2 = Vector3CrossProduct(c0, c1);
    Matrix r = MatrixIdentity();
    r.m0 = c0.x; r.m1 = c0.y; r.m2 = c0.z;
    r.m4 = c1.x; r.m5 = c1.y; r.m6 = c1.z;
    r.m8 = c2.x; r.m9 = c2.y; r.m10 = c2.z;
    return r;
}

inline void UploadDynamicMeshFixed(const MeshBuilder& b, Mesh& m) {
    if (m.vaoId != 0 || m.vertices != nullptr) UnloadMesh(m);
    m = Mesh{0};
    size_t nv = b.VertCount();
    m.vertexCount = (int)nv;
    m.triangleCount = (int)(b.idx.size() / 3);
    m.vertices = (float*)MemAlloc(sizeof(float) * 3 * nv);
    m.normals = (float*)MemAlloc(sizeof(float) * 3 * nv);
    m.texcoords = (float*)MemAlloc(sizeof(float) * 2 * nv);
    m.colors = (unsigned char*)MemAlloc(sizeof(unsigned char) * 4 * nv);
    m.indices = (unsigned short*)MemAlloc(sizeof(unsigned short) * b.idx.size());
    for (size_t i = 0; i < nv; ++i) {
        m.vertices[i*3] = b.v[i*3]; m.vertices[i*3+1] = b.v[i*3+1]; m.vertices[i*3+2] = b.v[i*3+2];
        m.normals[i*3] = b.n[i*3]; m.normals[i*3+1] = b.n[i*3+1]; m.normals[i*3+2] = b.n[i*3+2];
        m.texcoords[i*2] = b.uv[i*2]; m.texcoords[i*2+1] = b.uv[i*2+1];
        m.colors[i*4] = b.col[i*4]; m.colors[i*4+1] = b.col[i*4+1]; m.colors[i*4+2] = b.col[i*4+2]; m.colors[i*4+3] = b.col[i*4+3];
    }
    for (size_t i = 0; i < b.idx.size(); ++i) m.indices[i] = (unsigned short)b.idx[i];
    UploadMesh(&m, true);
}

// Recompute smooth vertex normals on CPU for dynamic ribbon/tube and push position+normal buffers to GPU
inline void RefreshDynamicNormals(Mesh& m, int ringCount, int ringVerts) {
    int nv = m.vertexCount;
    memset(m.normals, 0, sizeof(float) * 3 * nv);
    for (int i = 0; i + 1 < ringCount; ++i) {
        for (int j = 0; j < ringVerts; ++j) {
            int jn = (j + 1) % ringVerts;
            int a = i * ringVerts + j;
            int b = i * ringVerts + jn;
            int c = (i + 1) * ringVerts + jn;
            int d = (i + 1) * ringVerts + j;
            auto addTri = [&](int i0, int i1, int i2) {
                Vector3 p0 = {m.vertices[i0*3], m.vertices[i0*3+1], m.vertices[i0*3+2]};
                Vector3 p1 = {m.vertices[i1*3], m.vertices[i1*3+1], m.vertices[i1*3+2]};
                Vector3 p2 = {m.vertices[i2*3], m.vertices[i2*3+1], m.vertices[i2*3+2]};
                Vector3 cr = Vector3CrossProduct(Vector3Subtract(p1, p0), Vector3Subtract(p2, p0));
                for (int idx : {i0, i1, i2}) {
                    m.normals[idx*3] += cr.x; m.normals[idx*3+1] += cr.y; m.normals[idx*3+2] += cr.z;
                }
            };
            addTri(a, b, c); addTri(a, c, d);
        }
    }
    for (int i = 0; i < nv; ++i) {
        Vector3 nn = {m.normals[i*3], m.normals[i*3+1], m.normals[i*3+2]};
        float l = Vector3Length(nn);
        if (l > 1e-6f) { m.normals[i*3] = nn.x / l; m.normals[i*3+1] = nn.y / l; m.normals[i*3+2] = nn.z / l; }
        else { m.normals[i*3] = 0; m.normals[i*3+1] = 1; m.normals[i*3+2] = 0; }
    }
    UpdateMeshBuffer(m, 0, m.vertices, nv * 12, 0);
    UpdateMeshBuffer(m, 2, m.normals, nv * 12, 0);
}

// Extract exact visual AABBs (also used for top support) for hurdle/slider obstacles so physics & visuals never disagree
int GetObstacleBoxes(const Obstacle& o, ColBox out[6]) {
    int n = 0;
    if (o.type == OB_HURDLE_YELLOW) {
        // Yellow cap bar: box 9.6 x 0.26 x 0.28 centered at y+0.30 plus 0.04 top strip -> top = y+0.455
        out[n++] = {o.x - 4.8f, o.x + 4.8f, o.y + 0.16f, o.y + 0.455f, o.z - 0.15f, o.z + 0.15f, 0.34f, true};
        for (float sx : {-4.95f, 4.95f}) {
            out[n++] = {o.x + sx - 0.25f, o.x + sx + 0.25f, o.y, o.y + 0.43f, o.z - 0.28f, o.z + 0.28f, 0.26f, false};
        }
    } else if (o.type == OB_HURDLE_BLUE) {
        float topY = o.y + o.h;
        out[n++] = {o.x - 4.7f, o.x + 4.7f, o.y + 0.06f, topY, o.z - 0.13f, o.z + 0.13f, 0.35f, true};
        out[n++] = {o.x - 5.26f, o.x - 4.70f, o.y, topY, o.z - 0.24f, o.z + 0.24f, 0.24f, false};
        out[n++] = {o.x + 4.70f, o.x + 5.26f, o.y, topY, o.z - 0.24f, o.z + 0.24f, 0.24f, false};
        out[n++] = {o.x - 5.45f, o.x + 5.45f, o.y, o.y + 0.08f, o.z - 0.29f, o.z + 0.29f, 0.30f, false};
    } else if (o.type == OB_HURDLE_RED) {
        float topY = o.y + o.h;
        float postTop = o.y + o.h + 0.04f;
        out[n++] = {o.x - 4.75f, o.x + 4.75f, o.y + 0.09f, topY, o.z - 0.15f, o.z + 0.15f, 0.36f, true};
        out[n++] = {o.x - 5.35f, o.x + 5.35f, o.y, o.y + 0.09f, o.z - 0.31f, o.z + 0.31f, 0.30f, false};
        out[n++] = {o.x - 5.49f, o.x - 4.75f, o.y, postTop, o.z - 0.27f, o.z + 0.27f, 0.22f, false};
        out[n++] = {o.x + 4.75f, o.x + 5.49f, o.y, postTop, o.z - 0.27f, o.z + 0.27f, 0.22f, false};
    } else if (o.type == OB_SLIDER) {
        float s2 = o.h * 0.5f;
        out[n++] = {o.curPos.x - s2, o.curPos.x + s2, o.curPos.y - s2, o.curPos.y + s2, o.curPos.z - s2, o.curPos.z + s2, 0.25f, false};
    }
    return n;
}

inline bool SphereOverlapsBox(Vector3 c, float r, float minX, float maxX, float minY, float maxY, float minZ, float maxZ, Vector3& pushOut) {
    float cx = Clampf(c.x, minX, maxX);
    float cy = Clampf(c.y, minY, maxY);
    float cz = Clampf(c.z, minZ, maxZ);
    Vector3 d = {c.x - cx, c.y - cy, c.z - cz};
    float dist = Vector3Length(d);
    if (dist >= r) return false;
    if (dist > 1e-5f) {
        Vector3 n = Vector3Scale(d, 1.0f / dist);
        pushOut = Vector3Scale(n, r - dist);
    } else {
        // Center inside box -> exit via shallowest face
        float dx0 = c.x - minX, dx1 = maxX - c.x, dz0 = c.z - minZ, dz1 = maxZ - c.z, dy0 = c.y - minY, dy1 = maxY - c.y;
        float m = dx0; Vector3 dir = {-1, 0, 0};
        if (dx1 < m) { m = dx1; dir = {1, 0, 0}; }
        if (dz0 < m) { m = dz0; dir = {0, 0, -1}; }
        if (dz1 < m) { m = dz1; dir = {0, 0, 1}; }
        if (dy1 < m) { m = dy1; dir = {0, 1, 0}; }
        pushOut = Vector3Scale(dir, r + m);
    }
    return true;
}

// Closest 2D point on XZ segment AB to P
inline Vector3 ClosestXZ(Vector3 p, Vector3 a, Vector3 b, float& outT) {
    float abx = b.x - a.x, abz = b.z - a.z;
    float len2 = abx * abx + abz * abz;
    float t = (len2 > 1e-8f) ? ((p.x - a.x) * abx + (p.z - a.z) * abz) / len2 : 0.0f;
    t = Clampf(t, 0.0f, 1.0f);
    outT = t;
    return {a.x + abx * t, 0, a.z + abz * t};
}

} // namespace

static constexpr float UPPER_ARM_LEN = 0.150f; // shoulder-to-elbow exact bone length
static constexpr float THIGH_LEN = 0.150f;      // hip-to-knee exact bone length
static constexpr float SHIN_LEN = 0.125f;       // knee-to-ankle(foot center) bone length
static constexpr float SOLE_DROP = 0.040f;      // foot center to sole bottom radius

void Player::Init() {
    if (bodyMesh.vertices != nullptr || bodyMesh.vaoId != 0) return;

    // 1. Plump sculpted pear torso with soft cream belly patch (smooth 40-seg lathe)
    {
        MeshBuilder b;
        std::vector<Vector2> prof = {
            {0.0f, 0.110f}, {0.120f, 0.118f}, {0.205f, 0.155f}, {0.252f, 0.225f}, {0.268f, 0.310f},
            {0.260f, 0.390f}, {0.235f, 0.462f}, {0.190f, 0.515f}, {0.130f, 0.552f}, {0.0f, 0.565f}
        };
        b.AddRevolveY(prof, 40, MatrixIdentity(), Pal::Fur, false, 2.0f, false);
        b.AddSphere({0.186f, 0.180f, 0.088f}, 26, 18, Xf({0, 0.322f, -0.186f}), Pal::FurBelly);
        bodyMesh = b.BuildOne();
    }

    // 2. Chubby-cheeked mouse head fur (local origin at neck pivot, head center ~y=0.255)
    {
        MeshBuilder b;
        b.AddSphere({0.288f, 0.276f, 0.282f}, 36, 26, Xf({0, 0.255f, -0.025f}), Pal::Fur);
        b.AddSphere({0.136f, 0.106f, 0.138f}, 28, 20, Xf({0, 0.174f, -0.238f}), CColor(250, 244, 236));
        b.AddSphere({0.076f, 0.034f, 0.048f}, 18, 12, Xf({-0.156f, 0.350f, -0.244f}, {0.15f, 0.3f, -0.1f}), Pal::Fur);
        b.AddSphere({0.076f, 0.034f, 0.048f}, 18, 12, Xf({0.156f, 0.350f, -0.244f}, {0.15f, -0.3f, 0.1f}), Pal::Fur);
        b.AddSphere({0.116f, 0.096f, 0.106f}, 22, 16, Xf({-0.138f, 0.162f, -0.198f}), Pal::FurBelly);
        b.AddSphere({0.116f, 0.096f, 0.106f}, 22, 16, Xf({0.138f, 0.162f, -0.198f}), Pal::FurBelly);
        b.AddSphere({0.104f, 0.070f, 0.092f}, 20, 14, Xf({0, 0.128f, -0.242f}), Pal::FurBelly);
        headFurMesh = b.BuildOne();
    }

    // 3a. Single glossy amber eye mesh (origin at eye center) -> instanced twice with blink scale
    {
        MeshBuilder b;
        b.AddSphere({0.055f, 0.065f, 0.042f}, 28, 20, Xf({0, 0, -0.002f}), CColor(186, 112, 36));
        b.AddSphere({0.039f, 0.047f, 0.027f}, 24, 16, Xf({0, 0, -0.033f}), Pal::EyeDark);
        b.AddSphere({0.0135f, 0.0135f, 0.010f}, 12, 10, Xf({-0.011f, 0.020f, -0.058f}), CColor(255, 255, 255));
        b.AddSphere({0.0058f, 0.0058f, 0.0045f}, 10, 8, Xf({0.014f, -0.015f, -0.058f}), CColor(255, 250, 240));
        eyeMesh = b.BuildOne();
    }

    // 3b. Face details: wet glossy pink nose + highlight, tiny buck teeth, mouth line, rosy cheeks, 6 fine whiskers
    {
        MeshBuilder b;
        b.AddSphere({0.034f, 0.028f, 0.027f}, 20, 14, Xf({0, 0.180f, -0.390f}), CColor(232, 122, 134));
        b.AddSphere({0.0088f, 0.0070f, 0.0062f}, 10, 8, Xf({-0.011f, 0.191f, -0.412f}), CColor(255, 240, 244));
        b.AddBox({0.019f, 0.023f, 0.014f}, Xf({-0.011f, 0.128f, -0.368f}, {0.10f, 0, 0}), CColor(254, 252, 248));
        b.AddBox({0.019f, 0.023f, 0.014f}, Xf({0.011f, 0.128f, -0.368f}, {0.10f, 0, 0}), CColor(254, 252, 248));
        b.AddCapsule({-0.026f, 0.144f, -0.367f}, {0.026f, 0.144f, -0.367f}, 0.0036f, 0.0036f, 6, MatrixIdentity(), CColor(96, 52, 56));
        for (int side : {-1, 1}) {
            b.AddSphere({0.046f, 0.027f, 0.016f}, 16, 12, Xf({side * 0.190f, 0.176f, -0.258f}, {0, side * -0.55f, 0}), CColor(246, 166, 172));
            for (int k = 0; k < 3; ++k) {
                float a = -0.20f + k * 0.20f;
                Vector3 root = {side * 0.092f, 0.170f + (k - 1) * 0.012f, -0.336f};
                Vector3 tip = {side * (0.092f + 0.116f * std::cos(a)), root.y + 0.018f * (1 - k) + 0.006f * std::sin(a), root.z + 0.016f};
                b.AddCapsule(root, tip, 0.0019f, 0.0009f, 6, MatrixIdentity(), CColor(112, 96, 92));
            }
        }
        headFaceMesh = b.BuildOne();
    }

    // 4. Cupped 3D ear: outer fur shell + raised plush rim torus + concave pink inner concha
    {
        MeshBuilder b;
        b.AddSphere({0.178f, 0.186f, 0.036f}, 32, 22, MatrixIdentity(), Pal::Fur);
        b.AddTorus(0.158f, 0.021f, 40, 12, Xf({0, -0.004f, -0.012f}, {PI_F * 0.5f, 0, 0}, {1.0f, 1.06f, 1.0f}), Pal::FurBelly);
        b.AddSphere({0.140f, 0.148f, 0.024f}, 28, 20, Xf({0, -0.004f, -0.020f}), Pal::InnerEar);
        earMesh = b.BuildOne();
    }

    // 5. Red knitted neck scarf ring + knot
    {
        MeshBuilder b;
        b.AddTorus(0.212f, 0.038f, 40, 16, Xf({0, 0.592f, -0.014f}, {0.10f, 0, 0}), CColor(255, 255, 255));
        b.AddSphere({0.048f, 0.044f, 0.048f}, 16, 12, Xf({-0.085f, 0.588f, 0.192f}), CColor(255, 255, 255));
        b.AddSphere({0.042f, 0.038f, 0.042f}, 16, 12, Xf({-0.045f, 0.575f, 0.205f}), CColor(255, 255, 255));
        scarfRingMesh = b.BuildOne();
        for (int i = 0; i < scarfRingMesh.vertexCount; ++i) {
            scarfRingMesh.texcoords[i * 2] = std::fmod(scarfRingMesh.texcoords[i * 2] * 2.0f, 1.0f);
            scarfRingMesh.texcoords[i * 2 + 1] = 0.02f + 0.28f * scarfRingMesh.texcoords[i * 2 + 1];
        }
    }

    // 5b. Tiny golden cheese-wheel mascot pendant hanging at front of scarf
    {
        MeshBuilder b;
        b.AddCylinderY(0.034f, 0.034f, 0.014f, 24, Xf({0, 0.462f, -0.246f}, {PI_F * 0.5f, 0, 0}), CColor(255, 255, 255), 1.0f, true, true);
        b.AddTorus(0.036f, 0.006f, 24, 8, Xf({0, 0.462f, -0.240f}, {PI_F * 0.5f, 0, 0}), CColor(255, 255, 255));
        charmMesh = b.BuildOne();
    }

    // 6. Segmented limbs with embedded joint spheres (sealed joints, clean proportions, low shoulders)
    {
        MeshBuilder b;
        b.AddSphere({0.052f, 0.052f, 0.052f}, 20, 14, Xf({0, 0.0f, 0}), Pal::Fur);
        b.AddCapsule({0, 0.016f, 0}, {0, -UPPER_ARM_LEN, 0}, 0.056f, 0.047f, 16, MatrixIdentity(), Pal::Fur);
        b.AddSphere({0.047f, 0.047f, 0.047f}, 18, 12, Xf({0, -UPPER_ARM_LEN, 0}), Pal::Fur);
        upperArmMesh = b.BuildOne();
    }
    {
        MeshBuilder b;
        b.AddSphere({0.043f, 0.043f, 0.043f}, 18, 12, Xf({0, 0.0f, 0}), Pal::Fur);
        b.AddCapsule({0, 0.010f, 0}, {0, -0.096f, 0.0f}, 0.042f, 0.036f, 16, MatrixIdentity(), Pal::Fur);
        // Single rounded rosy paw with tiny forward finger pad (no separate floating wrist ball)
        b.AddSphere({0.044f, 0.040f, 0.051f}, 22, 16, Xf({0, -0.112f, -0.006f}), Pal::PawPink);
        b.AddSphere({0.026f, 0.023f, 0.026f}, 14, 10, Xf({0, -0.118f, -0.034f}), Pal::PawPink);
        foreArmMesh = b.BuildOne();
    }
    {
        MeshBuilder b;
        b.AddSphere({0.065f, 0.065f, 0.065f}, 20, 14, Xf({0, 0.0f, 0}), Pal::Fur);
        b.AddCapsule({0, 0.016f, 0}, {0, -THIGH_LEN, 0}, 0.064f, 0.051f, 16, MatrixIdentity(), Pal::Fur);
        b.AddSphere({0.051f, 0.051f, 0.051f}, 18, 12, Xf({0, -THIGH_LEN, 0}), Pal::Fur);
        thighMesh = b.BuildOne();
    }
    {
        MeshBuilder b;
        b.AddSphere({0.048f, 0.048f, 0.048f}, 18, 12, Xf({0, 0, 0}), Pal::Fur);
        b.AddCapsule({0, 0.010f, 0}, {0, -SHIN_LEN + 0.012f, 0}, 0.045f, 0.036f, 16, MatrixIdentity(), Pal::Fur);
        b.AddSphere({0.061f, 0.040f, 0.091f}, 24, 16, Xf({0, -SHIN_LEN, -0.016f}), Pal::PawPink);
        shinMesh = b.BuildOne();
    }

    // 7. Dynamic scarf ribbon mesh (SCARF_N x 8 cross-section verts, wider for larger mouse)
    {
        MeshBuilder b;
        const int RS = 8;
        for (int i = 0; i < SCARF_N; ++i) {
            float vTex = 0.04f + 0.94f * ((float)i / (SCARF_N - 1));
            for (int j = 0; j < RS; ++j) {
                float th = TAU_F * j / RS;
                float cx = std::cos(th) * 0.078f;
                float cy = std::sin(th) * 0.015f;
                float uTex = 0.10f + 0.80f * (std::cos(th) * 0.5f + 0.5f);
                b.AddVert({cx, cy, i * 0.0185f}, {std::cos(th), std::sin(th), 0}, uTex, vTex, CColor(255, 255, 255));
            }
        }
        for (int i = 0; i + 1 < SCARF_N; ++i) {
            for (int j = 0; j < RS; ++j) {
                int jn = (j + 1) % RS;
                uint32_t a = i * RS + j, c = i * RS + jn;
                uint32_t d = (i + 1) * RS + jn, e = (i + 1) * RS + j;
                b.PushTriIdx(a, c, d);
                b.PushTriIdx(a, d, e);
            }
        }
        UploadDynamicMeshFixed(b, scarfMesh);
    }

    // 8. Dynamic pink tail tube mesh (TAIL_N x 7 radial verts)
    {
        MeshBuilder b;
        const int TS = 7;
        for (int i = 0; i < TAIL_N; ++i) {
            float f = (float)i / (TAIL_N - 1);
            float r = Lerpf(0.034f, 0.011f, f);
            for (int j = 0; j < TS; ++j) {
                float th = TAU_F * j / TS;
                b.AddVert({std::cos(th) * r, std::sin(th) * r, i * 0.06f}, {std::cos(th), std::sin(th), 0}, (float)j / TS, f, CColor(255, 255, 255));
            }
        }
        for (int i = 0; i + 1 < TAIL_N; ++i) {
            for (int j = 0; j < TS; ++j) {
                int jn = (j + 1) % TS;
                uint32_t a = i * TS + j, c = i * TS + jn;
                uint32_t d = (i + 1) * TS + jn, e = (i + 1) * TS + j;
                b.PushTriIdx(a, c, d);
                b.PushTriIdx(a, d, e);
            }
        }
        UploadDynamicMeshFixed(b, tailMesh);
    }


    BuildCheeseWheelMeshes(1.0f, wheelParts);

    // v3.2 gear meshes: bubble shield sphere & red/cream hang-glider wings with bamboo struts
    {
        MeshBuilder sb;
        sb.AddSphere({0.5f, 0.5f, 0.5f}, 32, 20, MatrixIdentity(), CColor(120, 236, 255));
        shieldBubbleMesh = sb.BuildOne();

        MeshBuilder wb, rb;
        // Left & right delta wings (mounted above shoulders, swept back toward +Z)
        for (int s : {-1, 1}) {
            float side = (float)s;
            Matrix wxf = Xf({side * 0.42f, 0.03f, 0.12f}, {0.06f, side * 0.34f, side * -0.12f});
            wb.AddBox({0.84f, 0.022f, 0.42f}, wxf, CColor(218, 32, 38), GRAIN_Z, 0.5f, 1.0f);
            wb.AddBox({0.56f, 0.026f, 0.10f}, MatMulSeq(MatrixTranslate(0, 0.002f, -0.12f), wxf), CColor(250, 242, 224), GRAIN_Z);
            wb.AddBox({0.32f, 0.026f, 0.07f}, MatMulSeq(MatrixTranslate(0, 0.003f, 0.11f), wxf), CColor(250, 198, 42), GRAIN_Z);
            // Wingtip rounded caps
            wb.AddSphere({0.035f, 0.018f, 0.21f}, 10, 8, MatMulSeq(MatrixTranslate(side * 0.41f, 0.0f, 0.0f), wxf), CColor(196, 26, 32));
            // Frame spars & kingpost struts
            rb.AddCapsule({0, -0.24f, -0.06f}, {side * 0.80f, 0.01f, 0.24f}, 0.016f, 0.013f, 8, MatrixIdentity(), Pal::DarkWood);
            rb.AddCapsule({0, -0.24f, -0.06f}, {side * 0.10f, 0.02f, -0.14f}, 0.018f, 0.018f, 8, MatrixIdentity(), Pal::DarkWood);
        }
        rb.AddCapsule({0, -0.28f, 0.02f}, {0, 0.10f, 0.06f}, 0.022f, 0.020f, 8, MatrixIdentity(), Pal::DarkWood);
        gliderWingParts[0] = wb.BuildMeshes();
        gliderWingParts[1] = rb.BuildMeshes();
    }

    sSquash = Spring1D{}; sBrake = Spring1D{}; sChargeSink = Spring1D{};
    animBrake = 0.0f; animChargeSink = 0.0f; brakeHeld = false;
    sAirW = Spring1D{}; sFootW = Spring1D{}; sClimbW = Spring1D{}; sChargeW = Spring1D{}; sSpeed = Spring1D{};
    sArmPitchL = Spring1D{}; sArmPitchR = Spring1D{}; sArmOutL = Spring1D{}; sArmOutR = Spring1D{};
    sLegPitchL = Spring1D{}; sLegPitchR = Spring1D{}; sBodyPitch = Spring1D{}; sBodyLean = Spring1D{};
    sHeadYaw = Spring1D{}; sHeadPitch = Spring1D{}; sEarWiggle = Spring1D{};
    sElbowL = Spring1D{}; sElbowR = Spring1D{}; sKneeL = Spring1D{}; sKneeR = Spring1D{};
    sSpreadL = Spring1D{}; sSpreadR = Spring1D{};
    sArmPitchL.x = sArmPitchR.x = 0.58f;
    sArmOutL.x = sArmOutR.x = 0.42f;
    sElbowL.x = sElbowR.x = 0.95f;
    sKneeL.x = sKneeR.x = -0.28f;
}

void Player::Unload() {
    auto um = [](Mesh& m) { if (m.vaoId != 0 || m.vertices != nullptr) UnloadMesh(m); m = Mesh{0}; };
    um(bodyMesh); um(headFurMesh); um(headFaceMesh); um(earMesh); um(scarfRingMesh);
    um(upperArmMesh); um(foreArmMesh); um(thighMesh); um(shinMesh); um(eyeMesh); um(charmMesh);
    um(tailMesh); um(scarfMesh);
    for (int i = 0; i < 3; ++i) {
        for (auto& m : wheelParts[i]) if (m.vaoId != 0 || m.vertices != nullptr) UnloadMesh(m);
        wheelParts[i].clear();
    }
    um(shieldBubbleMesh);
    for (int i = 0; i < 2; ++i) {
        for (auto& m : gliderWingParts[i]) if (m.vaoId != 0 || m.vertices != nullptr) UnloadMesh(m);
        gliderWingParts[i].clear();
    }
}

void Player::ResetForLevel(const Level& lv, int cpIndex) {
    lastCheckpointIdx = 0;
    (void)cpIndex;
    if (!lv.checkpoints.empty()) {
        pos = lv.checkpoints[0].wheelPos;
        heading = lv.checkpoints[0].heading;
    } else {
        pos = lv.startPos;
        heading = lv.startHeading;
    }
    prevPos = pos;
    vel = {0, 0, 0};
    prevHeading = heading;
    onGround = true; groundY = pos.y - WHEEL_R;
    lastGroundRefY = groundY;
    state = RIDE;
    footPos = Vector3Subtract(pos, {0, WHEEL_R, 0}); footVel = {0, 0, 0};
    freeWheelPos = pos; freeWheelVel = {0, 0, 0}; freeWheelRot = MatrixIdentity();
    climbT = 0.0f; climbAnchor = pos;
    coyoteTimer = 0.22f; timeSinceJump = 10.0f; footCoyoteTimer = 0.0f;
    bumpSoundCooldown = 0; climbCooldown = 0;
    charging = false; chargeHold = 0; hasPendingJump = false; pendingJumpPower = 0;
    airDashAvailable = false; dashTimer = 0; dashCooldown = 0;
    rushMeter = 0.0f; rushTimer = 0.0f;
    trickActive = false; trickTimer = 0.0f; trickAngle = 0.0f; tricksDone = 0;
    wobbleEnv = 0.0f; wobblePhase = 0.0f;
    sTurnActive = false;
    falls = jumps = bumps = starsCollected = ringsPassed = dashesUsed = 0;
    finished = false;
    maxPenetrationObserved = 0.0f;
    maxArmAngVel = maxArmFrameStep = 0.0f;
    armMetricsInit = false;
    runPhase = wheelRoll = wheelLean = breathTime = steerSmooth = 0.0f;

    sSquash = Spring1D{}; sBrake = Spring1D{}; sChargeSink = Spring1D{};
    animBrake = 0.0f; animChargeSink = 0.0f; brakeHeld = false;
    sAirW = Spring1D{}; sFootW = Spring1D{}; sClimbW = Spring1D{}; sChargeW = Spring1D{}; sSpeed = Spring1D{};
    sArmPitchL = Spring1D{}; sArmPitchR = Spring1D{}; sArmOutL = Spring1D{}; sArmOutR = Spring1D{};
    sLegPitchL = Spring1D{}; sLegPitchR = Spring1D{}; sBodyPitch = Spring1D{}; sBodyLean = Spring1D{};
    sHeadYaw = Spring1D{}; sHeadPitch = Spring1D{}; sEarWiggle = Spring1D{};
    sArmPitchL.x = sArmPitchR.x = 0.58f;
    sArmOutL.x = sArmOutR.x = 0.42f;
    sElbowL = Spring1D{}; sElbowR = Spring1D{}; sKneeL = Spring1D{}; sKneeR = Spring1D{};
    sSpreadL = Spring1D{}; sSpreadR = Spring1D{};
    sElbowL.x = sElbowR.x = 0.95f; sKneeL.x = sKneeR.x = -0.28f;

    renderWheelPos = pos; renderMouseAnchor = {pos.x, pos.y + WHEEL_R, pos.z}; renderHeading = heading;
    lastGroundRefY = groundY;
    renderVelWorld = {0, 0, 0};
    prevRootWorld = renderMouseAnchor;
    prevRenderH = renderHeading;
    shieldCharges = 0; shieldCooldown = 0.0f;
    hasGlider = false; gliderFuel = 100.0f; gliderActive = false; gliderLatch = false; gliderAnimW = 0.0f;
    spaceReleasedSinceJump = true; groundSurfaceType = 0; onIceSurface = false; boostFlash = 0.0f; lastBoostTime = -10.0f;
    boostPadGrace = 1.5f;
    verletInit = false;
    events.clear();
}

void Player::RespawnAtCheckpoint(const Level& lv) {
    int ci = Clampf((float)lastCheckpointIdx, 0.0f, (float)std::max(0, (int)lv.checkpoints.size() - 1));
    if (lv.checkpoints.empty()) { pos = lv.startPos; heading = lv.startHeading; }
    else {
        pos = lv.checkpoints[ci].wheelPos;
        heading = lv.checkpoints[ci].heading;
    }
    prevPos = pos; prevHeading = heading;
    vel = {0, 0, 0};
    onGround = true; groundY = pos.y - WHEEL_R;
    lastGroundRefY = groundY;
    state = RIDE;
    footPos = {pos.x, pos.y - WHEEL_R, pos.z}; prevFootPos = footPos; footVel = {0, 0, 0};
    footHeading = heading; prevFootHeading = heading; footOnGround = true;
    freeWheelPos = pos; prevFreeWheelPos = pos; freeWheelVel = {0, 0, 0}; freeWheelRot = MatrixIdentity();
    climbT = 0; climbAnchor = {pos.x, pos.y + WHEEL_R, pos.z};
    coyoteTimer = 0.22f; timeSinceJump = 10.0f;
    charging = false; chargeHold = 0; hasPendingJump = false;
    verletInit = false;
    dashTimer = 0; dashCooldown = 0; airDashAvailable = false;
    sTurnActive = false; sTurnT = 0;
    climbCooldown = 0.4f;
    renderWheelPos = pos; renderMouseAnchor = {pos.x, pos.y + WHEEL_R, pos.z}; renderHeading = heading;
    lastGroundRefY = groundY;
    renderVelWorld = {0, 0, 0};
    sSquash.x = -0.10f; sSquash.v = 0.0f;
    gliderActive = false; gliderLatch = false; gliderAnimW = 0.0f; spaceReleasedSinceJump = true; boostFlash = 0.0f; onIceSurface = false;
    boostPadGrace = 1.5f;
    verletInit = false; // re-pin scarf & tail at new location so they don't stretch across map
    events.push_back({EV_RESPAWN, pos, 0.0f});
}

void Player::BeginCharge() {
    if (state != RIDE) return;
    charging = true;
    chargeHold = 0.0f;
}

void Player::QueueJumpRelease(float heldSec) {
    if (hasPendingJump) return; // never overwrite an unconsumed jump event
    float hSec = (heldSec > 0.0f) ? heldSec : chargeHold;
    if (hSec < chargeHold * 0.9f) hSec = chargeHold; // physics accumulator and wall clock cross-check
    pendingJumpPower = Clampf(hSec / 0.45f, 0.0f, 1.0f);
    hasPendingJump = true;
    queuedAtStep = totalSteps;
    charging = false;
}

void Player::StartFallOff(const Level& lv, Vector3 pushDir, float impactSpeed) {
    (void)lv;
    if (state != RIDE) return;
    // Bubble shield absorbs the impact that would knock mouse off the wheel
    if (shieldCharges > 0 && shieldCooldown <= 0.0f) {
        shieldCharges--;
        shieldCooldown = 1.25f;
        gliderActive = false; gliderLatch = false;
        vel.x *= 0.32f; vel.z *= 0.32f;
        vel.y = std::max(vel.y, 4.8f);
        sSquash.v -= 3.8f; sEarWiggle.v += 6.0f;
        events.push_back({EV_SHIELD_ABSORB, pos, (float)shieldCharges});
        return;
    }
    state = FOOT;
    charging = false; chargeHold = 0;
    sTurnActive = false;
    Vector3 flatPush = {pushDir.x, 0, pushDir.z};
    if (Vector3Length(flatPush) < 0.01f) flatPush = {-std::sin(heading), 0, -std::cos(heading)};
    flatPush = Vector3Normalize(flatPush);

    // Mouse tumbles forward/up off wheel onto ground
    footPos = {pos.x + flatPush.x * 0.35f, pos.y + WHEEL_R * 0.5f, pos.z + flatPush.z * 0.35f};
    prevFootPos = footPos;
    footVel = {vel.x * 0.65f + flatPush.x * 2.2f, 3.4f, vel.z * 0.65f + flatPush.z * 2.2f};
    footHeading = heading; prevFootHeading = footHeading;
    footOnGround = false; footCoyoteTimer = 0.2f;

    // Wheel continues rolling & tipping onto its side (like f_4)
    freeWheelPos = pos; prevFreeWheelPos = pos;
    freeWheelVel = {vel.x * 0.9f + flatPush.x * 1.5f, std::max(1.5f, vel.y * 0.4f), vel.z * 0.9f + flatPush.z * 1.5f};
    freeWheelRot = MatrixRotateY(heading);
    prevFreeWheelRot = freeWheelRot;
    wheelRoll = 0;

    falls++;
    sSquash.v -= 4.5f;
    events.push_back({EV_FALL_OFF, pos, impactSpeed});
}

void Player::StepFreeWheel(const Level& lv, float dt) {
    prevFreeWheelPos = freeWheelPos;
    prevFreeWheelRot = freeWheelRot;

    // Approximate angular velocity integrated on CPU in local list via static map? Store in member via angle accum:
    // Use a simple persistent angular velocity derived from freeWheelVel + tipping spin stored in static-free fields below.
    // We keep wheelAngVel in a small struct-static map keyed by 'this' to avoid header changes? Better: compute directly from fields we own.
    // Add fields via lambda static state is unsafe across instances; instead integrate deterministic spin from position & orientation change.
    // Simpler & robust: rotate wheel based on its horizontal motion (rolling) + a tipping angular velocity stored in wheelLean & breathTime reuse? Use dedicated static member-free approach:
    static thread_local Vector3 dummy = {0, 0, 0}; (void)dummy;

    freeWheelVel.y -= GRAVITY * dt;
    freeWheelVel.x *= std::exp(-0.5f * dt);
    freeWheelVel.z *= std::exp(-0.5f * dt);
    freeWheelPos.x += freeWheelVel.x * dt;
    freeWheelPos.z += freeWheelVel.z * dt;

    // Find support surface height under free wheel center
    float bestY = -1e9f;
    float px = freeWheelPos.x, pz = freeWheelPos.z;
    for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
        if (std::abs(px - p.x) > p.w * 0.5f + 0.2f || std::abs(pz - p.z) > p.d * 0.5f + 0.2f) continue;
        float ox = std::max(p.x - p.w * 0.5f - px, px - (p.x + p.w * 0.5f));
        float oz = std::max(p.z - p.d * 0.5f - pz, pz - (p.z + p.d * 0.5f));
        if (ox * ox + oz * oz <= 0.04f) bestY = std::max(bestY, p.top);
    }
    for (auto& r : lv.ramps) {
        if (px >= r.x - r.w * 0.5f && px <= r.x + r.w * 0.5f && pz <= r.z0 + 0.1f && pz >= r.z1 - 0.1f) {
            bestY = std::max(bestY, r.HeightAt(pz));
        }
    }
    for (auto& sb : lv.solids) {
        if (px >= sb.minX - 0.1f && px <= sb.maxX + 0.1f && pz >= sb.minZ - 0.1f && pz <= sb.maxZ + 0.1f) {
            if (freeWheelPos.y >= sb.maxY - 0.2f) bestY = std::max(bestY, sb.maxY);
        }
    }

    // Half-height of oriented cylinder along world Y = R*sqrt(1-ay^2) + (W/2)*|ay|
    Vector3 ax = TransformDir({1, 0, 0}, freeWheelRot);
    float halfY = WHEEL_R * std::sqrt(std::max(0.0f, 1.0f - ax.y * ax.y)) + (WHEEL_W * 0.5f) * std::abs(ax.y);

    // Rotate from angular velocity stored in dedicated member spin vector (reuse prevPhys offset? compute below)
    // Store angular velocity in static-free member `tailPrev`? No -> use local persistent member via simple deterministic function:
    // Integrate rolling + tipping explicitly:
    Vector3 angVel = {freeWheelVel.z * 1.1f, 0.0f, -freeWheelVel.x * 1.1f};
    // Tipping torque toward lying flat (ax -> +-Y)
    float targetSign = (ax.y >= 0.0f) ? 1.0f : -1.0f;
    Vector3 targetAx = {0, targetSign, 0};
    Vector3 corr = Vector3CrossProduct(ax, targetAx);
    // When wheel moving fast, keep rolling; as speed drops, tip flat
    float hSpeed = std::hypot(freeWheelVel.x, freeWheelVel.z);
    float tipK = (freeWheelPos.y - halfY <= bestY + 0.15f) ? Clampf(1.2f - hSpeed * 0.12f, 0.0f, 1.2f) * 4.5f : 1.2f;
    Vector3 frameSpin = Vector3Add(angVel, Vector3Scale(corr, tipK));
    float spinMag = Vector3Length(frameSpin);
    if (spinMag > 1e-4f) {
        Matrix delta = MatrixRotate(Vector3Scale(frameSpin, 1.0f / spinMag), spinMag * dt * 0.45f);
        freeWheelRot = OrthoNorm3(MatMulSeq(freeWheelRot, delta));
    }

    ax = TransformDir({1, 0, 0}, freeWheelRot);
    halfY = WHEEL_R * std::sqrt(std::max(0.0f, 1.0f - ax.y * ax.y)) + (WHEEL_W * 0.5f) * std::abs(ax.y);
    if (bestY > -1e8f && freeWheelPos.y - halfY < bestY) {
        float impact = -freeWheelVel.y;
        freeWheelPos.y = bestY + halfY;
        if (impact > 2.2f) {
            freeWheelVel.y = impact * 0.30f;
            // Also update halfY after orientation settles a touch
        } else {
            freeWheelVel.y = 0.0f;
        }
        freeWheelVel.x *= std::exp(-1.6f * dt);
        freeWheelVel.z *= std::exp(-1.6f * dt);
    }

    // Side collisions against bollards & static boxes for free wheel
    for (auto& o : lv.obstacles) {
        if (o.type == OB_BOLLARD) {
            if (freeWheelPos.y + halfY < o.y + 0.05f || freeWheelPos.y - halfY > o.y + 1.95f) continue;
            float dx = freeWheelPos.x - o.x, dz = freeWheelPos.z - o.z;
            float d = std::hypot(dx, dz);
            float minD = 0.28f + 0.55f;
            if (d < minD && d > 1e-5f) {
                float nx = dx / d, nz = dz / d;
                freeWheelPos.x = o.x + nx * minD;
                freeWheelPos.z = o.z + nz * minD;
                float vn = freeWheelVel.x * nx + freeWheelVel.z * nz;
                if (vn < 0) { freeWheelVel.x -= 1.5f * vn * nx; freeWheelVel.z -= 1.5f * vn * nz; }
            }
        }
    }
}

Vector3 Player::GetFocusPoint() const {
    if (state == FOOT) {
        Vector3 a = {footPos.x, footPos.y + 0.65f, footPos.z};
        Vector3 b = {pos.x, pos.y, pos.z};
        Vector3 m = V3Lerp(a, b, 0.35f);
        return m;
    }
    return {pos.x, pos.y + 0.2f, pos.z};
}

void Player::StepPhysics(Level& lv, float dt, const PlayerInput& in) {
    totalSteps++;
    curWorldTime = lv.curTime;
    bumpSoundCooldown = std::max(0.0f, bumpSoundCooldown - dt);
    climbCooldown = std::max(0.0f, climbCooldown - dt);
    dashCooldown = std::max(0.0f, dashCooldown - dt);
    rushTimer = std::max(0.0f, rushTimer - dt);
    shieldCooldown = std::max(0.0f, shieldCooldown - dt);
    boostFlash = std::max(0.0f, boostFlash - dt * 1.8f);
    boostPadGrace = std::max(0.0f, boostPadGrace - dt);
    if (trickActive) {
        trickTimer += dt;
        if (trickTimer >= TRICK_DUR) { trickActive = false; trickTimer = 0.0f; trickAngle = 0.0f; }
        else {
            float u = trickTimer / TRICK_DUR;
            trickAngle = TAU_F * (u * u * (3.0f - 2.0f * u));
        }
    }
    prevPos = pos;
    prevHeading = heading;
    prevFootPos = footPos;
    prevFootHeading = footHeading;

    if (in.resetPressed) {
        RespawnAtCheckpoint(lv);
        return;
    }

    // Zero-latency jump consumption (works for RIDE grounded/coyote and FOOT grounded)
    if (hasPendingJump) {
        if (state == RIDE && (onGround || coyoteTimer > 0.0f)) {
            float p = std::max(0.12f, pendingJumpPower);
            lastJumpLatencySteps = (totalSteps - 1) - queuedAtStep; // 0 = first substep after release!
            lastJumpPowerUsed = p;

            Vector3 fwd = {-std::sin(heading), 0, -std::cos(heading)};
            float sh = std::hypot(vel.x, vel.z);
            float targetHs = Clampf(sh + (0.5f + p * 1.4f), 2.5f, 12.6f);
            // Blend horizontal velocity toward facing direction + hop carry
            Vector3 curH = {vel.x, 0, vel.z};
            Vector3 faceH = Vector3Scale(fwd, std::max(sh, targetHs));
            Vector3 newH = V3Lerp(curH, faceH, 0.55f);
            float nhLen = std::hypot(newH.x, newH.z);
            if (nhLen > 12.8f) { newH.x *= 12.8f / nhLen; newH.z *= 12.8f / nhLen; }
            vel.x = newH.x; vel.z = newH.z;

            vel.y = 7.4f + p * 6.8f;
            // Ramp launch assist from slope rise
            for (auto& r : lv.ramps) {
                if (pos.x >= r.x - r.w * 0.5f && pos.x <= r.x + r.w * 0.5f && pos.z <= r.z0 && pos.z >= r.z1) {
                    float dz = r.z1 - r.z0;
                    float slope = (r.y1 - r.y0) / std::max(1e-3f, -dz); // rise per meter forward
                    float vFwd = vel.x * fwd.x + vel.z * fwd.z;
                    vel.y += std::max(0.0f, vFwd * slope) * 0.35f;
                    break;
                }
            }

            onGround = false;
            coyoteTimer = 0.0f;
            timeSinceJump = 0.0f;
            hasPendingJump = false;
            charging = false;
            gliderActive = false; gliderLatch = false;
            chargeHold = 0.0f;
            jumps++;
            airDashAvailable = true;
            sSquash.v += 5.8f + p * 2.4f + 3.0f * animChargeSink; // stretch on launch (with coil release rebound)
            sEarWiggle.v += 4.0f;
            events.push_back({EV_JUMP, pos, p});
        } else if (state == FOOT && (footOnGround || footCoyoteTimer > 0.0f)) {
            lastJumpLatencySteps = (totalSteps - 1) - queuedAtStep;
            footVel.y = 9.2f;
            footOnGround = false;
            footCoyoteTimer = 0.0f;
            hasPendingJump = false;
            jumps++;
            sSquash.v += 5.0f;
            events.push_back({EV_JUMP, footPos, 0.4f});
        } else {
            // Released while airborne without coyote -> do NOT bank a surprise jump on landing
            hasPendingJump = false;
            charging = false;
        }
    }

    // CLIMB state: smooth Bezier hop back onto wheel
    if (state == CLIMB) {
        timeSinceJump += dt;
        // Keep wheel grounded & upright under climb
        freeWheelPos = pos;
        freeWheelVel = {0, 0, 0};
        Matrix targetWR = MatrixRotateY(heading);
        Matrix curWR = freeWheelRot;
        // Blend rotation matrices toward targetWR (orthonormalized)
        Matrix blendM = MatrixIdentity();
        float kW = 1.0f - std::exp(-10.0f * dt);
        for (int c = 0; c < 3; ++c) {
            int idx[3] = {0, 4, 8};
            int ridx[3] = {0, 1, 2};
            float* bp = &blendM.m0;
            (void)bp;
        }
        blendM.m0 = Lerpf(curWR.m0, targetWR.m0, kW);
        blendM.m1 = Lerpf(curWR.m1, targetWR.m1, kW);
        blendM.m2 = Lerpf(curWR.m2, targetWR.m2, kW);
        blendM.m4 = Lerpf(curWR.m4, targetWR.m4, kW);
        blendM.m5 = Lerpf(curWR.m5, targetWR.m5, kW);
        blendM.m6 = Lerpf(curWR.m6, targetWR.m6, kW);
        blendM.m8 = Lerpf(curWR.m8, targetWR.m8, kW);
        blendM.m9 = Lerpf(curWR.m9, targetWR.m9, kW);
        blendM.m10 = Lerpf(curWR.m10, targetWR.m10, kW);
        freeWheelRot = OrthoNorm3(blendM);
        pos.y = ExpDampf(pos.y, groundY + WHEEL_R, 14.0f, dt);

        climbT += dt;
        float u = Clampf(climbT / climbDur, 0.0f, 1.0f);
        float s = u * u * (3.0f - 2.0f * u);
        Vector3 climbTo = {pos.x, pos.y + WHEEL_R, pos.z};
        Vector3 base = V3Lerp(climbFrom, climbTo, s);
        float arcH = std::sin(u * PI_F) * 0.85f;
        climbAnchor = {base.x, base.y + arcH, base.z};
        footPos = climbAnchor;
        heading = DampAngle(heading, climbStartHeading + WrapAngle(heading - climbStartHeading), 8.0f, dt);

        if (u >= 1.0f) {
            state = RIDE;
            onGround = true; groundY = pos.y - WHEEL_R;
            vel = {0, 0, 0};
            coyoteTimer = 0.22f;
            climbCooldown = 0.35f;
            climbAnchor = climbTo;
            footPos = Vector3{pos.x, pos.y - WHEEL_R, pos.z};
            footVel = {0, 0, 0}; footOnGround = true;
            freeWheelRot = MatrixRotateY(heading);
            sSquash.v += 2.6f;
        }
        return;
    }

    if (state == FOOT) {
        // ---------------- MOUSE ON FOOT ----------------
        timeSinceJump += dt;
        footCoyoteTimer = footOnGround ? 0.18f : std::max(0.0f, footCoyoteTimer - dt);
        StepFreeWheel(lv, dt);

        float steer = (in.d ? 1.0f : 0.0f) - (in.a ? 1.0f : 0.0f);
        footHeading -= steer * 4.6f * dt;

        Vector3 fwd = {-std::sin(footHeading), 0, -std::cos(footHeading)};
        float th = in.w ? 1.0f : 0.0f;
        float backTh = (in.s && !in.w) ? 1.0f : 0.0f;
        float speedF = footVel.x * fwd.x + footVel.z * fwd.z;
        float targetF = th > 0 ? 9.6f : (backTh > 0 ? -4.6f : 0.0f);
        float acc = footOnGround ? (th > 0 || backTh > 0 ? 28.0f : 20.0f) : 6.0f;
        speedF = ExpDampf(speedF, targetF, acc / std::max(4.0f, std::abs(targetF) + 4.0f), dt);
        if (th == 0 && backTh == 0 && footOnGround) {
            float dec = 18.0f * dt;
            speedF = (speedF > 0) ? std::max(0.0f, speedF - dec) : std::min(0.0f, speedF + dec);
        }
        Vector3 lateral = {footVel.x - fwd.x * (footVel.x * fwd.x + footVel.z * fwd.z), 0, footVel.z - fwd.z * (footVel.x * fwd.x + footVel.z * fwd.z)};
        lateral = Vector3Scale(lateral, std::exp(-(footOnGround ? 12.0f : 1.5f) * dt));
        footVel.x = fwd.x * speedF + lateral.x;
        footVel.z = fwd.z * speedF + lateral.z;
        footVel.y -= GRAVITY * dt;
        footVel.y = std::max(footVel.y, -34.0f);

        footPos.x += footVel.x * dt;
        footPos.z += footVel.z * dt;
        footPos.y += footVel.y * dt;

        ResolveFootCollisions(lv, dt);
        if (state != FOOT) return; // may have auto-climbed inside? (climb checked below)

        // Climb back when close to wheel (auto on touch, or press E within 3m)
        float dxw = footPos.x - freeWheelPos.x, dzw = footPos.z - freeWheelPos.z;
        float dwheel = std::hypot(dxw, dzw);
        bool nearEnough = (dwheel < 1.12f && std::abs(footPos.y - (freeWheelPos.y - WHEEL_R)) < 1.0f) ||
                          (in.interactPressed && dwheel < 3.2f && climbCooldown <= 0.0f);
        if (nearEnough && climbCooldown <= 0.0f) {
            state = CLIMB; climbT = 0.0f;
            climbFrom = footPos; climbAnchor = footPos;
            climbStartHeading = footHeading;
            pos = freeWheelPos; prevPos = pos;
            // Find ground under wheel for settle
            groundY = pos.y - WHEEL_R;
            for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
                if (pos.x >= p.x - p.w * 0.5f && pos.x <= p.x + p.w * 0.5f && pos.z >= p.z - p.d * 0.5f && pos.z <= p.z + p.d * 0.5f) {
                    groundY = std::max(groundY, p.top);
                }
            }
            heading = footHeading;
            vel = {0, 0, 0};
            charging = false; hasPendingJump = false;
            events.push_back({EV_CLIMB, footPos, 0.0f});
            return;
        }

        // Bonus stars while on foot
        if (lv.mode >= 1) {
            Vector3 mc = {footPos.x, footPos.y + 0.32f, footPos.z};
            for (auto& s : lv.stars) {
                if (!s.taken && Vector3Distance(mc, s.pos) < 1.0f) {
                    s.taken = true; s.timer = 6.0f;
                    starsCollected++;
                    airDashAvailable = true;
                    events.push_back({EV_STAR, s.pos, 1.0f});
                }
            }
        }

        if (footPos.y < -12.5f) {
            falls++;
            RespawnAtCheckpoint(lv);
        }
        return;
    }

    // ---------------- RIDING THE WHEEL ----------------
    timeSinceJump += dt;
    if (onGround) {
        coyoteTimer = 0.22f; lastGroundRefY = groundY;
        gliderLatch = false; gliderActive = false;
        gliderFuel = std::min(100.0f, gliderFuel + 38.0f * dt);
    } else {
        coyoteTimer = std::max(0.0f, coyoteTimer - dt);
    }
    if (!in.spaceHeld) spaceReleasedSinceJump = true;
    // Glider latch: hold Space in mid-air (after jump / after releasing Space) to unfold wings; never hijacks ground jump charge
    if (in.spaceHeld && !hasPendingJump && !onGround && coyoteTimer <= 0.0f && timeSinceJump > 0.14f && spaceReleasedSinceJump) {
        gliderLatch = true;
    } else if (!in.spaceHeld || onGround) {
        gliderLatch = false;
        if (!in.spaceHeld) spaceReleasedSinceJump = true;
    }
    gliderActive = (gliderLatch && hasGlider && gliderFuel > 0.6f && !onGround && dashTimer <= 0.0f && vel.y < 3.6f);

    if (in.spaceHeld && !hasPendingJump && !gliderLatch) {
        if (!charging) { charging = true; chargeHold = 0.0f; }
        chargeHold = std::min(2.0f, chargeHold + dt);
    } else if (!in.spaceHeld && charging) {
        // Fallback release if main loop didn't explicitly deliver edge (safety)
        QueueJumpRelease(chargeHold);
    }

    // Original ability: Air Backflip Stunt (Q / Left click while airborne) -> pop + forward burst + tuck flip
    if (in.trickPressed && state == RIDE && !onGround && timeSinceJump > 0.05f && !trickActive) {
        trickActive = true; trickTimer = 0.0f; trickAngle = 0.0f;
        gliderActive = false; gliderLatch = false;
        vel.y = std::max(vel.y, 1.2f) + 2.6f;
        Vector3 fwdT = {-std::sin(heading), 0, -std::cos(heading)};
        vel.x += fwdT.x * 1.6f; vel.z += fwdT.z * 1.6f;
        airDashAvailable = true;
        sSquash.v += 4.5f;
        sEarWiggle.v += 5.0f;
        tricksDone++;
        events.push_back({EV_DASH, pos, 1.0f});
    }
    // Original ability: Cheese Rush frenzy (F when meter full)
    if (in.rushPressed && state == RIDE && rushMeter >= 99.9f && rushTimer <= 0.0f) {
        rushMeter = 0.0f; rushTimer = 4.5f;
        sSquash.v += 3.0f;
        sEarWiggle.v += 6.0f;
        events.push_back({EV_DASH, pos, 1.0f});
    }

    // Air dash (Shift) or ground dash burst
    if (in.dashPressed && dashCooldown <= 0.0f) {
        Vector3 fwd = {-std::sin(heading), 0, -std::cos(heading)};
        if (!onGround && airDashAvailable) {
            airDashAvailable = false;
            dashTimer = 0.22f;
            dashCooldown = 0.26f;
            dashDir = Vector3Normalize({fwd.x, 0.20f, fwd.z});
            dashesUsed++;
            sSquash.v += 4.5f;
            events.push_back({EV_DASH, pos, 1.0f});
        } else if (onGround) {
            dashCooldown = 1.1f;
            vel.x += fwd.x * 5.5f;
            vel.z += fwd.z * 5.5f;
            dashesUsed++;
            sSquash.v += 3.5f;
            events.push_back({EV_DASH, pos, 0.6f});
        }
    }

    onIceSurface = (onGround && groundSurfaceType == 1);

    float steer = (in.d ? 1.0f : 0.0f) - (in.a ? 1.0f : 0.0f);

    // S = PURE BRAKE: decelerates to a full stop, never turns heading, never reverses heading/camera
    bool braking = in.s;
    sTurnActive = false; sTurnT = 0.0f;
    brakeHeld = braking;
    if (braking && dashTimer > 0.0f) dashTimer = 0.0f; // braking cancels dash surge
    float throttle = (in.w && !braking) ? 1.0f : 0.0f;

    float hSpeedBefore = std::hypot(vel.x, vel.z);
    float speedNorm = Clampf(hSpeedBefore / 9.0f, 0.0f, 1.5f);
    float steerRate = gliderActive ? 2.55f : (onGround ? Lerpf(3.6f, 2.1f, Clampf(speedNorm, 0.0f, 1.0f)) : 1.7f);
    if (onIceSurface) steerRate *= 0.68f; // ice drift: delayed turn-in response, S still pure brakes
    float steerEff = onGround ? Clampf(0.45f + speedNorm, 0.45f, 1.0f) : 0.65f;
    if (gliderActive) steerEff = 0.85f;
    heading -= steer * steerRate * steerEff * dt; // steering only via A/D (arrows are camera-only)

    Vector3 fwd = {-std::sin(heading), 0, -std::cos(heading)};
    float along = vel.x * fwd.x + vel.z * fwd.z;
    Vector3 latV = {vel.x - fwd.x * along, 0, vel.z - fwd.z * along};
    latV = Vector3Scale(latV, std::exp(-(onGround ? (onIceSurface ? 1.05f : 9.0f) : (gliderActive ? 3.8f : 1.1f)) * dt));

    float maxRun = (rushTimer > 0.0f) ? 13.4f : 9.2f;
    float targetAlong = (throttle > 0) ? maxRun * throttle : 0.0f;
    if (gliderActive) targetAlong = braking ? 0.0f : (throttle > 0 ? 13.8f : 12.2f);
    if (braking) {
        // Strong pure deceleration toward zero along track heading; clamped so speed never crosses into reverse
        float brakeDec = onGround ? (onIceSurface ? 16.0f : 26.0f) : (gliderActive ? 15.0f : 9.0f);
        along = (along > 0.0f) ? std::max(0.0f, along - brakeDec * dt) : std::min(0.0f, along + brakeDec * dt);
        latV = Vector3Scale(latV, std::exp(-(onGround ? (onIceSurface ? 8.0f : 16.0f) : 4.0f) * dt));
    } else if (throttle > 0 || gliderActive) {
        float accLam = gliderActive ? 3.8f : (onGround ? (rushTimer > 0.0f ? 6.5f : (charging ? 2.8f : (onIceSurface ? 1.55f : 3.8f))) : (rushTimer > 0.0f ? 2.2f : 0.85f));
        if (along < targetAlong) along = ExpDampf(along, targetAlong, accLam, dt);
        else along = ExpDampf(along, targetAlong, (boostFlash > 0.0f ? 0.42f : (onIceSurface ? 0.35f : (onGround ? 1.8f : 0.5f))), dt); // gentle coast down from boost
    } else if (onGround) {
        float dec = (onIceSurface ? 1.05f : 9.5f) * dt;
        along = (along > 0) ? std::max(0.0f, along - dec) : std::min(0.0f, along + dec);
        along *= std::exp(-(onIceSurface ? 0.20f : 1.8f) * dt);
    } else {
        along *= std::exp(-(boostFlash > 0.0f ? 0.05f : 0.18f) * dt);
    }

    vel.x = fwd.x * along + latV.x;
    vel.z = fwd.z * along + latV.z;

    // Gravity / dash / glide motion
    if (dashTimer > 0.0f) {
        dashTimer -= dt;
        vel.x = dashDir.x * 25.0f;
        vel.z = dashDir.z * 25.0f;
        vel.y = dashDir.y * 25.0f - 3.0f;
    } else if (gliderActive) {
        vel.y = ExpDampf(vel.y, -2.35f, 7.5f, dt); // buoyant canopy descent
        gliderFuel = std::max(0.0f, gliderFuel - 22.0f * dt);
        if (gliderFuel <= 0.0f) { gliderActive = false; gliderLatch = false; }
    } else {
        vel.y -= GRAVITY * dt;
        vel.y = std::max(vel.y, -38.0f);
    }

    // Integrate
    pos.x += vel.x * dt;
    pos.z += vel.z * dt;
    pos.y += vel.y * dt;

    bool wasOnGround = onGround;
    float preLandImpactVy = 0.0f;
    const float edgeBase = WHEEL_R * 0.46f;

    // Pre-landing top-surface sweep BEFORE horizontal skirt side pushes:
    // Guarantees fast vertical slams land cleanly on top instead of being ejected sideways by skirt side-push.
    if (vel.y <= 0.6f && dashTimer <= 0.0f) {
        
        float prevB = prevPos.y - WHEEL_R;
        float curB = pos.y - WHEEL_R;
        float preBestY = -1e9f;
        auto preSup = [&](float minX, float maxX, float minZ, float maxZ, float topY, float edgeTol) {
            float ox = std::max({minX - pos.x, pos.x - maxX, 0.0f});
            float oz = std::max({minZ - pos.z, pos.z - maxZ, 0.0f});
            if (ox * ox + oz * oz > edgeTol * edgeTol) return;
            if (prevB >= topY - 0.06f && curB <= topY + 0.03f && topY > preBestY) preBestY = topY;
        };
        for (auto& pf : lv.platforms) {
                if (!pf.IsSolid()) continue;
            if (std::abs(pos.z - pf.z) > pf.d * 0.5f + 2.0f || std::abs(pos.x - pf.x) > pf.w * 0.5f + 2.0f) continue;
            preSup(pf.x - pf.w * 0.5f, pf.x + pf.w * 0.5f, pf.z - pf.d * 0.5f, pf.z + pf.d * 0.5f, pf.top, edgeBase);
        }
        for (auto& r : lv.ramps) {
            if (pos.x >= r.x - r.w * 0.5f + 0.02f && pos.x <= r.x + r.w * 0.5f - 0.02f && pos.z <= r.z0 + 0.1f && pos.z >= r.z1 - 0.05f) {
                preSup(r.x - r.w * 0.5f, r.x + r.w * 0.5f, r.z1, r.z0, r.HeightAt(pos.z), 0.35f);
            }
        }
        for (auto& sb : lv.solids) {
            if (pos.z < sb.minZ - 1.5f || pos.z > sb.maxZ + 1.5f || pos.x < sb.minX - 1.5f || pos.x > sb.maxX + 1.5f) continue;
            if (sb.maxY > pos.y + WHEEL_R) continue;
            preSup(sb.minX, sb.maxX, sb.minZ, sb.maxZ, sb.maxY, WHEEL_R * 0.40f);
        }
        for (auto& o : lv.obstacles) {
            if (!o.isStatic && o.type != OB_SLIDER) continue;
            if (o.type == OB_BOLLARD) continue;
            float ozRef = (o.type == OB_SLIDER) ? o.curPos.z : o.z;
            if (std::abs(ozRef - pos.z) > 4.0f) continue;
            ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
            for (int i = 0; i < nc; ++i) preSup(cbs[i].minX, cbs[i].maxX, cbs[i].minZ, cbs[i].maxZ, cbs[i].maxY, cbs[i].edgeTol);
        }
        if (preBestY > -1e8f) {
            preLandImpactVy = -vel.y;
            pos.y = preBestY + WHEEL_R;
            vel.y = 0.0f;
            onGround = true;
            groundY = preBestY;
        }
    }

    ResolveRideCollisions(lv, dt);
    if (state != RIDE) return; // tumbled off during collision resolution

    // Ground support & landing after horizontal pushout
    float bestY = -1e9f;
    float prevBottom = prevPos.y - WHEEL_R;
    float bottom = pos.y - WHEEL_R;

    int bestSurf = 0;
    auto considerSupport = [&](float minX, float maxX, float minZ, float maxZ, float topY, float edgeTol, int stype = 0) {
        float ox = std::max({minX - pos.x, pos.x - maxX, 0.0f});
        float oz = std::max({minZ - pos.z, pos.z - maxZ, 0.0f});
        if (ox * ox + oz * oz > edgeTol * edgeTol) return;
        bool ok = false;
        if (vel.y <= 0.6f) {
            if (prevBottom >= topY - 0.06f && bottom <= topY + 0.03f) ok = true;
            else if (wasOnGround && vel.y <= 0.1f && timeSinceJump > 0.10f && std::abs(bottom - topY) < 0.28f) ok = true;
        }
        if (ok && topY > bestY) { bestY = topY; bestSurf = stype; }
    };

    for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
        if (std::abs(pos.z - p.z) > p.d * 0.5f + 2.0f || std::abs(pos.x - p.x) > p.w * 0.5f + 2.0f) continue;
        considerSupport(p.x - p.w * 0.5f, p.x + p.w * 0.5f, p.z - p.d * 0.5f, p.z + p.d * 0.5f, p.top, edgeBase, p.surfType);
    }
    for (auto& r : lv.ramps) {
        if (pos.x >= r.x - r.w * 0.5f + 0.02f && pos.x <= r.x + r.w * 0.5f - 0.02f && pos.z <= r.z0 + 0.1f && pos.z >= r.z1 - 0.05f) {
            float sy = r.HeightAt(pos.z);
            considerSupport(r.x - r.w * 0.5f, r.x + r.w * 0.5f, r.z1, r.z0, sy, 0.35f);
        }
    }
    for (auto& sb : lv.solids) {
        if (pos.z < sb.minZ - 1.5f || pos.z > sb.maxZ + 1.5f || pos.x < sb.minX - 1.5f || pos.x > sb.maxX + 1.5f) continue;
        if (sb.maxY > pos.y + WHEEL_R) continue;
        considerSupport(sb.minX, sb.maxX, sb.minZ, sb.maxZ, sb.maxY, WHEEL_R * 0.40f);
    }
    for (auto& o : lv.obstacles) {
        if (o.isStatic == false && o.type != OB_SLIDER) continue;
        if (o.type == OB_BOLLARD) continue;
        float ozRef = (o.type == OB_SLIDER) ? o.curPos.z : o.z;
        if (std::abs(ozRef - pos.z) > 4.0f) continue;
        ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
        for (int i = 0; i < nc; ++i) considerSupport(cbs[i].minX, cbs[i].maxX, cbs[i].minZ, cbs[i].maxZ, cbs[i].maxY, cbs[i].edgeTol);
    }

    onGround = false;
    if (bestY > -1e8f && dashTimer <= 0.0f) {
        float impactVy = std::max(-vel.y, preLandImpactVy);
        pos.y = bestY + WHEEL_R;
        if (vel.y < 0) vel.y = 0.0f;
        onGround = true;
        groundY = bestY;
        groundSurfaceType = bestSurf;
        onIceSurface = (bestSurf == 1);
        coyoteTimer = 0.22f;
        airDashAvailable = true;
        dashTimer = 0.0f;

        if (!wasOnGround && impactVy > 1.8f && timeSinceJump > 0.06f) {
            sSquash.v -= Clampf(impactVy * 0.30f, 1.2f, 8.0f);
            sEarWiggle.v += Clampf(impactVy * 1.3f, 2.0f, 12.0f);
            events.push_back({EV_LAND, pos, impactVy});
            if (lv.mode >= 1 && impactVy > 5.5f && std::hypot(vel.x, vel.z) > 6.5f) {
                vel.x += fwd.x * 2.0f; vel.z += fwd.z * 2.0f;
                events.push_back({EV_PERFECT_LAND, pos, impactVy});
            }
        }
    }

    // Trigger gameplay pickups, bounce pads, rings, checkpoints, win, and out-of-bounds check
    if (!onGround) { groundSurfaceType = 0; onIceSurface = false; }
    UpdateGameplayTriggers(lv, dt);
    if (state != RIDE) return;
    float abyssAbs = gliderActive ? -34.0f : -14.5f;
    float abyssRel = gliderActive ? 23.0f : 10.5f;
    if (pos.y < abyssAbs || pos.y - WHEEL_R < lastGroundRefY - abyssRel) {
        if (shieldCharges > 0) {
            shieldCharges--; shieldCooldown = 1.5f;
            RespawnAtCheckpoint(lv);
            events.push_back({EV_SHIELD_ABSORB, pos, (float)shieldCharges});
            return;
        }
        falls++;
        RespawnAtCheckpoint(lv);
        return;
    }

    // Penetration self-audit (non-mutating) for wheels against static obstacle boxes
    {
        float wb = pos.y - WHEEL_R, wt = pos.y + WHEEL_R;
        float Rc = WHEEL_R * 0.965f;
        auto auditBox = [&](float minX, float maxX, float minY, float maxY, float minZ, float maxZ) {
            if (wb >= maxY - 0.16f || wt <= minY + 0.04f) return;
            float cx = Clampf(pos.x, minX, maxX), cz = Clampf(pos.z, minZ, maxZ);
            float d = std::hypot(pos.x - cx, pos.z - cz);
            float pen = Rc - d;
            if (pen > maxPenetrationObserved) maxPenetrationObserved = pen;
        };
        for (auto& o : lv.obstacles) {
            if (o.type == OB_BOLLARD || o.type == OB_SLIDER) continue;
            if (std::abs(o.z - pos.z) > 5.0f) continue;
            ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
            for (int i = 0; i < nc; ++i) auditBox(cbs[i].minX, cbs[i].maxX, cbs[i].minY, cbs[i].maxY, cbs[i].minZ, cbs[i].maxZ);
        }
        for (auto& o : lv.obstacles) {
            if (o.type != OB_BOLLARD) continue;
            if (wb >= o.y + 2.06f || wt <= o.y + 0.05f || std::abs(o.z - pos.z) > 4.0f) continue;
            float d = std::hypot(pos.x - o.x, pos.z - o.z);
            float pen = (Rc + 0.28f) - d;
            if (pen > maxPenetrationObserved) maxPenetrationObserved = pen;
        }
    }
}

void Player::ResolveRideCollisions(Level& lv, float dt) {
    float Rc = WHEEL_R * 0.965f;
    float fallMult = assistStability ? 1.38f : 1.0f;
    float wb = pos.y - WHEEL_R, wt = pos.y + WHEEL_R;

    // Solid boxes (icon crates, gate pillars, pedestals)
    float relaxMoved = 0.0f;
    auto pushCircleFromBox = [&](float minX, float maxX, float minY, float maxY, float minZ, float maxZ, float rad, float extraVx, float extraVz, float fallThresh, float topMargin = 0.20f, bool allowImpulse = true) -> bool {
        float wbl = pos.y - WHEEL_R, wtl = pos.y + WHEEL_R;
        if (wbl >= maxY - topMargin || wtl <= minY + 0.03f) return true;
        float cx = Clampf(pos.x, minX, maxX), cz = Clampf(pos.z, minZ, maxZ);
        float dx = pos.x - cx, dz = pos.z - cz;
        float d2 = dx * dx + dz * dz;
        if (d2 >= rad * rad) return true;
        float nx, nz, pen;
        if (d2 > 1e-8f) {
            float d = std::sqrt(d2);
            nx = dx / d; nz = dz / d; pen = rad - d;
        } else {
            // Center inside rect: exit via shallowest side
            float dl = pos.x - minX, dr = maxX - pos.x, db = pos.z - minZ, df = maxZ - pos.z;
            float m = dl; nx = -1; nz = 0;
            if (dr < m) { m = dr; nx = 1; nz = 0; }
            if (db < m) { m = db; nx = 0; nz = -1; }
            if (df < m) { m = df; nx = 0; nz = 1; }
            pen = m + rad;
        }
        relaxMoved = std::max(relaxMoved, pen);
        pos.x += nx * (pen + 0.0015f);
        pos.z += nz * (pen + 0.0015f);
        if (!allowImpulse) return true;
        float rvx = vel.x - extraVx, rvz = vel.z - extraVz;
        float vn = rvx * nx + rvz * nz;
        if (vn < 0.0f) {
            float impact = -vn;
            vel.x -= (1.24f * vn) * nx;
            vel.z -= (1.24f * vn) * nz;
            vel.x += extraVx * 0.25f;
            vel.z += extraVz * 0.25f;
            if (impact > 2.4f) {
                sSquash.v -= Clampf(impact * 0.14f, 0.2f, 2.5f);
                if (bumpSoundCooldown <= 0.0f) {
                    bumps++;
                    bumpSoundCooldown = 0.13f;
                    events.push_back({EV_BUMP, {pos.x - nx * Rc, pos.y, pos.z - nz * Rc}, impact});
                }
                if (fallThresh > 0.0f && impact > fallThresh) {
                    Vector3 pushDir = {-nx, 0, -nz};
                    StartFallOff(lv, pushDir, impact);
                    return false;
                }
            }
        }
        return true;
    };


    // 3. Dynamic non-box hazards (pendulum balls, spinner bars, rolling cheese)
    for (auto& o : lv.obstacles) {
        if (o.isStatic) continue;
        if (o.type != OB_PENDULUM && o.type != OB_SPINNER && o.type != OB_ROLL_CHEESE) continue;
        if (std::abs(o.curPos.z - pos.z) > 7.0f || std::abs(o.curPos.x - pos.x) > 10.0f) continue;

        if (o.type == OB_PENDULUM) {
            Vector3 dv = Vector3Subtract(pos, o.curPos);
            float dist = Vector3Length(dv);
            float minD = Rc + 0.58f;
            // Also protect mouse body sphere above wheel from swinging ball
            Vector3 mc = {pos.x, pos.y + 0.34f, pos.z};
            Vector3 mPush;
            if (SphereOverlapsBox(o.curPos, 0.58f + 0.26f, mc.x - 0.01f, mc.x + 0.01f, mc.y - 0.01f, mc.y + 0.01f, mc.z - 0.01f, mc.z + 0.01f, mPush)) {
                (void)mPush;
            }
            float mDist = Vector3Distance(mc, o.curPos);
            float mMinD = 0.58f + 0.32f;
            if (mDist < mMinD && mDist > 1e-4f) {
                Vector3 mn = Vector3Scale(Vector3Subtract(mc, o.curPos), 1.0f / mDist);
                mn.y = 0; mn = Vector3Normalize(mn);
                pos.x += mn.x * (mMinD - mDist) * 0.6f;
                pos.z += mn.z * (mMinD - mDist) * 0.6f;
            }
            if (dist < minD && dist > 1e-5f) {
                Vector3 n = Vector3Scale(dv, 1.0f / dist);
                pos = Vector3Add(pos, Vector3Scale(n, (minD - dist) + 0.002f));
                Vector3 relV = Vector3Subtract(vel, o.vel);
                float vn = Vector3DotProduct(relV, n);
                if (vn < 0.0f) {
                    vel = Vector3Subtract(vel, Vector3Scale(n, 1.35f * vn));
                    vel = Vector3Add(vel, Vector3Scale(o.vel, 0.55f));
                    float impact = -vn;
                    sSquash.v -= 4.0f;
                    if (bumpSoundCooldown <= 0.0f) { bumps++; bumpSoundCooldown = 0.15f; events.push_back({EV_BUMP, pos, impact + 3.0f}); }
                    if (impact + Vector3Length(o.vel) * 0.4f > 9.2f * fallMult) {
                        StartFallOff(lv, Vector3Scale(n, -1.0f), impact);
                        return;
                    }
                }
            }
        } else if (o.type == OB_SPINNER) {
            float barY = o.y + o.h;
            float sinA = std::sin(o.angle), cosA = std::cos(o.angle);
            Vector3 dirX = {cosA, 0, -sinA};
            float halfL = o.w * 0.5f - 0.08f;
            Vector3 A = {o.x - dirX.x * halfL, barY, o.z - dirX.z * halfL};
            Vector3 B = {o.x + dirX.x * halfL, barY, o.z + dirX.z * halfL};
            wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
            if (wb < barY + 0.14f && wt > barY - 0.14f) {
                float tParam = 0;
                Vector3 cp = ClosestXZ(pos, A, B, tParam);
                float dx = pos.x - cp.x, dz = pos.z - cp.z;
                float d = std::hypot(dx, dz);
                float minD = Rc + 0.13f;
                if (d < minD) {
                    float nx = (d > 1e-5f) ? dx / d : (-sinA);
                    float nz = (d > 1e-5f) ? dz / d : (-cosA);
                    pos.x += nx * (minD - d + 0.002f);
                    pos.z += nz * (minD - d + 0.002f);
                    float rSigned = (cp.x - o.x) * dirX.x + (cp.z - o.z) * dirX.z;
                    // vBar = derivative of (r*cos a, 0, -r*sin a)
                    Vector3 vBar = {-sinA * rSigned * o.speed, 0, -cosA * rSigned * o.speed};
                    vel.x += vBar.x * 0.45f;
                    vel.z += vBar.z * 0.45f;
                    float vn = vel.x * nx + vel.z * nz;
                    if (vn < 0) { vel.x -= 1.2f * vn * nx; vel.z -= 1.2f * vn * nz; }
                    if (bumpSoundCooldown <= 0.0f) {
                        bumps++; bumpSoundCooldown = 0.14f;
                        sSquash.v -= 2.5f;
                        events.push_back({EV_BUMP, pos, std::abs(vBar.x) + 3.0f});
                        if (!assistStability) { StartFallOff(lv, {nx, 0, nz}, 8.0f); return; }
                    }
                }
            }
            // Hub post collision
            wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
            if (wb < o.y + 0.56f && wt > o.y) {
                float dx = pos.x - o.x, dz = pos.z - o.z, d = std::hypot(dx, dz);
                float minD = Rc + 0.20f;
                if (d < minD && d > 1e-5f) { pos.x = o.x + dx / d * minD; pos.z = o.z + dz / d * minD; }
            }
        } else if (o.type == OB_ROLL_CHEESE) {
            float thick = WHEEL_W * (o.radius / WHEEL_R);
            Vector3 A = {o.curPos.x, o.curPos.y, o.z - thick * 0.32f};
            Vector3 B = {o.curPos.x, o.curPos.y, o.z + thick * 0.32f};
            Vector3 ab = Vector3Subtract(B, A);
            float t = Clampf(Vector3DotProduct(Vector3Subtract(pos, A), ab) / std::max(1e-6f, Vector3DotProduct(ab, ab)), 0.0f, 1.0f);
            Vector3 cp = V3Lerp(A, B, t);
            Vector3 dv = Vector3Subtract(pos, cp);
            float dist = Vector3Length(dv);
            float minD = o.radius + Rc;
            if (dist < minD && dist > 1e-5f) {
                Vector3 n = Vector3Scale(dv, 1.0f / dist);
                pos = Vector3Add(pos, Vector3Scale(n, minD - dist + 0.003f));
                float vn = Vector3DotProduct(Vector3Subtract(vel, o.vel), n);
                vel.x += o.vel.x * 0.55f;
                if (vn < 0) vel = Vector3Subtract(vel, Vector3Scale(n, 1.3f * vn));
                sSquash.v -= 4.0f;
                if (bumpSoundCooldown <= 0.0f) { bumps++; bumpSoundCooldown = 0.15f; events.push_back({EV_BUMP, pos, 8.0f}); }
                StartFallOff(lv, Vector3Scale(n, -1.0f), 10.0f);
                return;
            }
        }
    }

    // 4. Rope fences (elastic boundary pushback so wheel doesn't roll off deck and never passes rope line)
    for (auto& r : lv.ropes) {
        float midZ = (r.a.z + r.b.z) * 0.5f;
        float midX = (r.a.x + r.b.x) * 0.5f;
        if (std::abs(pos.z - midZ) > 5.0f || std::abs(pos.x - midX) > 5.0f) continue;
        float t = 0;
        Vector3 rp = ClosestXZ(pos, r.a, r.b, t);
        float ropeY = Lerpf(r.a.y, r.b.y, t);
        wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
        if (wb >= ropeY + 0.22f || wt <= r.groundY + 0.04f) continue;
        float dx = pos.x - rp.x, dz = pos.z - rp.z;
        float d = std::hypot(dx, dz);
        float minD = Rc + 0.06f;
        if (d < minD) {
            float nx = (d > 1e-5f) ? dx / d : 1.0f, nz = (d > 1e-5f) ? dz / d : 0.0f;
            pos.x += nx * (minD - d + 0.001f);
            pos.z += nz * (minD - d + 0.001f);
            float vn = vel.x * nx + vel.z * nz;
            if (vn < 0) {
                vel.x -= 1.32f * vn * nx; vel.z -= 1.32f * vn * nz;
                if (-vn > 2.5f && bumpSoundCooldown <= 0.0f) {
                    bumpSoundCooldown = 0.16f;
                    events.push_back({EV_BUMP, {rp.x, ropeY, rp.z}, -vn * 0.5f});
                }
            }
        }
    }


// 1 & 2. Iterative positional relaxation for platform skirts, crates, bars & bollards (max 3 passes)
    for (int passIdx = 0; passIdx < 6; ++passIdx) {
        bool allowImp = (passIdx == 0);
        relaxMoved = 0.0f;
        // Platform skirt side push only when wheel bottom is meaningfully below platform top (topMargin 0.28m)
        for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
            if (std::abs(pos.x - p.x) > p.w * 0.5f + 2.5f || std::abs(pos.z - p.z) > p.d * 0.5f + 2.5f) continue;
            float minX = p.x - p.w * 0.5f, maxX = p.x + p.w * 0.5f;
            float minZ = p.z - p.d * 0.5f, maxZ = p.z + p.d * 0.5f;
            float underY = p.top - p.thick;
            if (!pushCircleFromBox(minX, maxX, underY, p.top, minZ, maxZ, Rc, 0, 0, 0.0f, 0.28f, allowImp)) return;
        }

    for (auto& sb : lv.solids) {
        if (pos.z < sb.minZ - 2.0f || pos.z > sb.maxZ + 2.0f || pos.x < sb.minX - 2.0f || pos.x > sb.maxX + 2.0f) continue;
        wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
        if (!pushCircleFromBox(sb.minX, sb.maxX, sb.minY, sb.maxY, sb.minZ, sb.maxZ, Rc, 0, 0, 11.5f * fallMult)) return;
    }
    for (auto& o : lv.obstacles) {
        float ozRef = (o.type == OB_SLIDER) ? o.curPos.z : o.z;
        float oxRef = (o.type == OB_SLIDER) ? o.curPos.x : o.x;
        if (std::abs(ozRef - pos.z) > 6.0f || std::abs(oxRef - pos.x) > 8.0f) continue;
        if (o.type == OB_BOLLARD) {
            if (allowImp) {
            // Big glossy red ball sphere collision for wheel (3D non-penetration even when jumping onto ball!)
            Vector3 bc = {o.x, o.y + 1.91f, o.z};
            Vector3 dvB = Vector3Subtract(pos, bc);
            float distB = Vector3Length(dvB);
            float minDB = 0.38f + WHEEL_R;
            if (distB < minDB && distB > 1e-5f) {
                Vector3 nb = Vector3Scale(dvB, 1.0f / distB);
                pos = Vector3Add(pos, Vector3Scale(nb, minDB - distB + 0.002f));
                float vnb = Vector3DotProduct(vel, nb);
                if (vnb < 0.0f) vel = Vector3Subtract(vel, Vector3Scale(nb, 1.25f * vnb));
            }
            // Mouse head sphere (center above wheel) vs red ball sphere so head never clips red ball
            Vector3 hc = {pos.x, pos.y + WHEEL_R + 0.80f, pos.z};
            Vector3 dvh = Vector3Subtract(hc, bc);
            float dth = Vector3Length(dvh);
            float minDth = 0.38f + 0.29f;
            if (dth < minDth && dth > 1e-4f) {
                Vector3 nh = Vector3Scale(dvh, 1.0f / dth);
                pos.x += nh.x * (minDth - dth);
                pos.z += nh.z * (minDth - dth);
            }
            }
            wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
            if (wb >= o.y + 2.28f - 0.22f || wt <= o.y + 0.03f) continue;
            float dx = pos.x - o.x, dz = pos.z - o.z;
            float d = std::hypot(dx, dz);
            float minD = 0.28f + Rc;
            if (d < minD) {
                float nx = (d > 1e-5f) ? dx / d : 1.0f, nz = (d > 1e-5f) ? dz / d : 0.0f;
                relaxMoved = std::max(relaxMoved, minD - d);
                pos.x = o.x + nx * (minD + 0.0015f);
                pos.z = o.z + nz * (minD + 0.0015f);
                if (!allowImp) continue;
                float vn = vel.x * nx + vel.z * nz;
                if (vn < 0.0f) {
                    float impact = -vn;
                    vel.x -= 1.30f * vn * nx;
                    vel.z -= 1.30f * vn * nz;
                    sSquash.v -= Clampf(impact * 0.18f, 0.3f, 3.2f);
                    if (impact > 2.0f && bumpSoundCooldown <= 0.0f) {
                        bumps++; bumpSoundCooldown = 0.15f;
                        events.push_back({EV_BUMP, {o.x + nx * 0.25f, pos.y, o.z + nz * 0.25f}, impact});
                    }
                    if (impact > 9.6f * fallMult) {
                        StartFallOff(lv, {-nx, 0, -nz}, impact);
                        return;
                    }
                }
            }
            continue;
        }
        if (o.type == OB_SLIDER && allowImp) {
            // Also check mouse body sphere so sliding block can't pass through mouse head
            Vector3 mCenter = {pos.x, pos.y + 0.35f, pos.z};
            float s2 = o.h * 0.5f;
            Vector3 mPush;
            if (SphereOverlapsBox(mCenter, 0.30f, o.curPos.x - s2, o.curPos.x + s2, o.curPos.y - s2, o.curPos.y + s2, o.curPos.z - s2, o.curPos.z + s2, mPush)) {
                pos.x += mPush.x; pos.z += mPush.z;
            }
        }
        ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
        for (int i = 0; i < nc; ++i) {
            wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;
            float ft = cbs[i].minY == o.y ? 10.5f * fallMult : 10.5f * fallMult;
            if (!pushCircleFromBox(cbs[i].minX, cbs[i].maxX, cbs[i].minY, cbs[i].maxY, cbs[i].minZ, cbs[i].maxZ, Rc, (o.type == OB_SLIDER ? o.vel.x : 0.0f), 0.0f, ft, 0.20f, allowImp)) return;
        }
    }


        if (relaxMoved < 0.0005f) break;
    }
    wb = pos.y - WHEEL_R; wt = pos.y + WHEEL_R;

    // Ceiling bump if jumping up into platform underside
    for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
        if (std::abs(pos.x - p.x) > p.w * 0.5f + 2.5f || std::abs(pos.z - p.z) > p.d * 0.5f + 2.5f) continue;
        float minX = p.x - p.w * 0.5f, maxX = p.x + p.w * 0.5f;
        float minZ = p.z - p.d * 0.5f, maxZ = p.z + p.d * 0.5f;
        float underY = p.top - p.thick;
        if (vel.y > 0.0f && (pos.y + WHEEL_R) > underY && (prevPos.y + WHEEL_R) <= underY + 0.10f) {
            float ox = std::max({minX - pos.x, pos.x - maxX, 0.0f});
            float oz = std::max({minZ - pos.z, pos.z - maxZ, 0.0f});
            if (ox * ox + oz * oz < Rc * Rc * 0.8f) {
                pos.y = underY - WHEEL_R - 0.004f;
                vel.y = 0.0f;
                sSquash.v -= 3.0f;
                if (bumpSoundCooldown <= 0.0f) { bumpSoundCooldown = 0.18f; events.push_back({EV_BUMP, pos, 5.0f}); }
            }
        }
    }
}

void Player::ResolveFootCollisions(const Level& lv, float dt) {
    (void)dt;
    float rf = 0.20f;
    float prevB = prevFootPos.y;

    auto footBoxPush = [&](float minX, float maxX, float minY, float maxY, float minZ, float maxZ) {
        if (footPos.y >= maxY - 0.025f || footPos.y + 0.66f <= minY + 0.02f) return;
        float cx = Clampf(footPos.x, minX, maxX), cz = Clampf(footPos.z, minZ, maxZ);
        float dx = footPos.x - cx, dz = footPos.z - cz;
        float d = std::hypot(dx, dz);
        if (d < rf) {
            float nx = (d > 1e-5f) ? dx / d : 1.0f, nz = (d > 1e-5f) ? dz / d : 0.0f;
            if (d < 1e-5f) {
                float dl = footPos.x - minX, dr = maxX - footPos.x, db = footPos.z - minZ, df = maxZ - footPos.z;
                float m = dl; nx = -1; nz = 0;
                if (dr < m) { m = dr; nx = 1; nz = 0; }
                if (db < m) { m = db; nx = 0; nz = -1; }
                if (df < m) { m = df; nx = 0; nz = 1; }
            }
            float pen = (d > 1e-5f) ? (rf - d) : rf;
            footPos.x += nx * (pen + 0.001f); footPos.z += nz * (pen + 0.001f);
            float vn = footVel.x * nx + footVel.z * nz;
            if (vn < 0) { footVel.x -= vn * nx; footVel.z -= vn * nz; }
        }
    };

    for (auto& sb : lv.solids) {
        if (std::abs(footPos.z - (sb.minZ + sb.maxZ) * 0.5f) > 3.0f || std::abs(footPos.x - (sb.minX + sb.maxX) * 0.5f) > 3.0f) continue;
        footBoxPush(sb.minX, sb.maxX, sb.minY, sb.maxY, sb.minZ, sb.maxZ);
    }
    for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue;
        footBoxPush(p.x - p.w * 0.5f, p.x + p.w * 0.5f, p.top - p.thick, p.top, p.z - p.d * 0.5f, p.z + p.d * 0.5f);
    }
    for (auto& o : lv.obstacles) {
        float ozRef = (o.type == OB_SLIDER) ? o.curPos.z : o.z;
        if (std::abs(ozRef - footPos.z) > 5.0f || std::abs(o.x - footPos.x) > 8.0f) continue;
        if (o.type == OB_BOLLARD) {
            if (footPos.y >= o.y + 2.28f || footPos.y + 0.62f <= o.y + 0.03f) continue;
            float dx = footPos.x - o.x, dz = footPos.z - o.z;
            float d = std::hypot(dx, dz);
            float minD = 0.28f + rf + 0.02f; // 0.50m center distance -> mouse body never touches bollard
            if (d < minD && d > 1e-5f) {
                footPos.x = o.x + dx / d * minD;
                footPos.z = o.z + dz / d * minD;
                float vn = footVel.x * (dx / d) + footVel.z * (dz / d);
                if (vn < 0) { footVel.x -= vn * (dx / d); footVel.z -= vn * (dz / d); }
            }
            continue;
        }
        ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
        for (int i = 0; i < nc; ++i) footBoxPush(cbs[i].minX, cbs[i].maxX, cbs[i].minY, cbs[i].maxY, cbs[i].minZ, cbs[i].maxZ);
    }

    // Rope push for mouse on foot
    for (auto& r : lv.ropes) {
        if (std::abs(footPos.z - (r.a.z + r.b.z) * 0.5f) > 4.0f || std::abs(footPos.x - (r.a.x + r.b.x) * 0.5f) > 4.0f) continue;
        float t = 0;
        Vector3 rp = ClosestXZ(footPos, r.a, r.b, t);
        float ropeY = Lerpf(r.a.y, r.b.y, t);
        if (footPos.y >= ropeY + 0.18f || footPos.y + 0.5f <= r.groundY + 0.04f) continue;
        float dx = footPos.x - rp.x, dz = footPos.z - rp.z, d = std::hypot(dx, dz);
        float minD = rf + 0.06f;
        if (d < minD && d > 1e-5f) {
            footPos.x += dx / d * (minD - d);
            footPos.z += dz / d * (minD - d);
            float vn = footVel.x * (dx / d) + footVel.z * (dz / d);
            if (vn < 0) { footVel.x -= 1.3f * vn * (dx / d); footVel.z -= 1.3f * vn * (dz / d); }
        }
    }

    // Foot ground support (highest eligible top surface under feet)
    float bestY = -1e9f;
    float fy = footPos.y;
    auto considerFoot = [&](float minX, float maxX, float minZ, float maxZ, float topY) {
        float ox = std::max({minX - footPos.x, footPos.x - maxX, 0.0f});
        float oz = std::max({minZ - footPos.z, footPos.z - maxZ, 0.0f});
        if (ox * ox + oz * oz > 0.14f * 0.14f) return;
        bool ok = false;
        if (footVel.y <= 0.4f) {
            if (prevB >= topY - 0.04f && fy <= topY + 0.02f) ok = true;
            else if (footOnGround && std::abs(fy - topY) < 0.22f && footVel.y <= 0.0f) ok = true;
        }
        if (ok && topY > bestY) bestY = topY;
    };
    for (auto& p : lv.platforms) {
        if (!p.IsSolid()) continue; considerFoot(p.x - p.w * 0.5f, p.x + p.w * 0.5f, p.z - p.d * 0.5f, p.z + p.d * 0.5f, p.top); }
    for (auto& r : lv.ramps) {
        if (footPos.x >= r.x - r.w * 0.5f && footPos.x <= r.x + r.w * 0.5f && footPos.z <= r.z0 + 0.1f && footPos.z >= r.z1 - 0.05f) {
            float sy = r.HeightAt(footPos.z);
            considerFoot(r.x - r.w * 0.5f, r.x + r.w * 0.5f, r.z1, r.z0, sy);
        }
    }
    for (auto& sb : lv.solids) {
        if (sb.maxY <= footPos.y + 0.3f) considerFoot(sb.minX, sb.maxX, sb.minZ, sb.maxZ, sb.maxY);
    }
    for (auto& o : lv.obstacles) {
        if (o.type == OB_BOLLARD) continue;
        float ozRef = (o.type == OB_SLIDER) ? o.curPos.z : o.z;
        if (std::abs(ozRef - footPos.z) > 4.0f) continue;
        ColBox cbs[6]; int nc = GetObstacleBoxes(o, cbs);
        for (int i = 0; i < nc; ++i) considerFoot(cbs[i].minX, cbs[i].maxX, cbs[i].minZ, cbs[i].maxZ, cbs[i].maxY);
    }
    footOnGround = false;
    if (bestY > -1e8f) {
        float imp = -footVel.y;
        footPos.y = bestY;
        if (footVel.y < 0) footVel.y = 0.0f;
        footOnGround = true;
        footCoyoteTimer = 0.18f;
        if (imp > 2.5f) { sSquash.v -= Clampf(imp * 0.25f, 1.0f, 5.0f); events.push_back({EV_LAND, footPos, imp}); }
    }
}

void Player::UpdateGameplayTriggers(Level& lv, float dt) {
    Vector3 wheelBottomPt = {pos.x, pos.y - WHEEL_R, pos.z};

    // Bounce cheese pads
    for (auto& o : lv.obstacles) {
        if (o.type != OB_BOUNCE_PAD) continue;
        float dx = pos.x - o.x, dz = pos.z - o.z;
        float rLim = o.w * 0.5f + WHEEL_R * 0.35f;
        if (dx * dx + dz * dz < rLim * rLim) {
            float padTop = o.y + o.h;
            float wb = pos.y - WHEEL_R;
            if (wb <= padTop + 0.16f && wb >= o.y - 0.15f && vel.y <= 3.0f && timeSinceJump > 0.06f) {
                pos.y = padTop + WHEEL_R + 0.01f;
                vel.y = 16.6f;
                onGround = false;
                coyoteTimer = 0.0f;
                timeSinceJump = 0.0f;
                airDashAvailable = true;
                dashTimer = 0.0f;
                o.extra = lv.curTime;
                sSquash.v += 6.5f;
                sEarWiggle.v += 6.0f;
                events.push_back({EV_BOUNCE_PAD, pos, vel.y});
            }
        }
    }

    // Steam vents lift player upward while active
    for (auto& o : lv.obstacles) {
        if (o.type != OB_STEAM_VENT || o.extra < 0.2f) continue;
        float dx = pos.x - o.x, dz = pos.z - o.z;
        if (dx * dx + dz * dz < 1.45f * 1.45f) {
            float wb = pos.y - WHEEL_R;
            if (wb < o.y + 3.4f && wb > o.y - 1.0f) {
                vel.y = ExpDampf(vel.y, 12.5f, 8.0f, dt);
                onGround = false;
                timeSinceJump = std::max(timeSinceJump, 0.11f);
                airDashAvailable = true;
            }
        }
    }

    if (lv.mode >= 1) {
        Vector3 mc = {pos.x, pos.y + 0.35f, pos.z};
        float pickR = (rushTimer > 0.0f) ? 4.4f : 1.25f;
        for (auto& s : lv.stars) {
            if (!s.taken && Vector3Distance(mc, s.pos) < pickR) {
                s.taken = true; s.timer = 6.0f;
                starsCollected++;
                airDashAvailable = true;
                if (rushTimer <= 0.0f) rushMeter = std::min(100.0f, rushMeter + 5.0f);
                events.push_back({EV_STAR, s.pos, 1.0f});
            }
        }
        for (auto& r : lv.rings) {
            if (r.cooldown > 0.0f) continue;
            // Ring lies in local XY plane (hole along Z rotated by yaw around Y)
            Vector3 rel = Vector3Subtract(mc, r.pos);
            // Transform into ring frame RY(-r.yaw) (inverse rotation)
            Matrix invR = MatrixRotateY(-r.yaw);
            Vector3 loc = Vector3Transform(rel, invR);
            // Swept check: also check previous position segment for fast pass-through
            Vector3 prevRel = Vector3Subtract(prevPos, r.pos);
            Vector3 prevLoc = Vector3Transform(prevRel, invR);
            bool nearHoop = (loc.x * loc.x + loc.y * loc.y < (r.radius * 0.92f) * (r.radius * 0.92f) && std::abs(loc.z) < 0.95f);
            bool crossedPlane = (prevLoc.z * loc.z <= 0.0f && (loc.x * loc.x + loc.y * loc.y) < (r.radius * 0.95f) * (r.radius * 0.95f));
            if (nearHoop || crossedPlane) {
                r.cooldown = 2.0f;
                ringsPassed++;
                airDashAvailable = true;
                dashTimer = 0.0f;
                // Buoyant lift + slingshot horizontal speed along travel direction so chains soar smoothly!
                vel.y = std::max(vel.y, 5.4f);
                float hs = std::hypot(vel.x, vel.z);
                float boostSpeed = 15.2f;
                if (hs > 0.8f) {
                    vel.x = (vel.x / hs) * std::max(hs * 0.95f, boostSpeed);
                    vel.z = (vel.z / hs) * std::max(hs * 0.95f, boostSpeed);
                } else {
                    Vector3 fwd = {-std::sin(heading), 0, -std::cos(heading)};
                    vel.x = fwd.x * boostSpeed; vel.z = fwd.z * boostSpeed;
                }
                float maxH = 20.0f;
                float nh = std::hypot(vel.x, vel.z);
                if (nh > maxH) { vel.x *= maxH / nh; vel.z *= maxH / nh; }
                events.push_back({EV_RING, r.pos, 1.0f});
            }
        }
    }

    // Sequential checkpoints
    if (lv.checkpoints.size() > 1) {
        for (int i = (int)lv.checkpoints.size() - 1; i > lastCheckpointIdx; --i) {
            const auto& cp = lv.checkpoints[i];
            if (pos.z < cp.triggerZ && std::abs(pos.x - cp.wheelPos.x) < cp.triggerHalfW &&
                pos.y > cp.wheelPos.y - 5.0f && pos.y < cp.wheelPos.y + 18.0f) {
                lastCheckpointIdx = i;
                events.push_back({EV_CHECKPOINT, cp.wheelPos, (float)i});
                break;
            }
        }
    }

    // Finish line crossing on finish platform (or flying across finish arch!)
    if (!finished && pos.z < lv.finishZ && std::abs(pos.x) < 9.0f && pos.y > lv.finishGroundY - 4.0f && pos.y < lv.finishGroundY + 25.0f) {
        finished = true;
        charging = false;
        gliderActive = false; gliderLatch = false;
        events.push_back({EV_WIN, pos, 0.0f});
    }

    // ---- v3.2 New mechanics triggers: boost pads, shield pickups, glider pickups, crumble platforms ----
    {
        float wbT = pos.y - WHEEL_R;
        for (auto& o : lv.obstacles) {
            if (o.type != OB_BOOST_PAD && o.type != OB_SHIELD_PICKUP && o.type != OB_GLIDER_PICKUP) continue;
            if (std::abs(o.z - pos.z) > 5.0f || std::abs(o.x - pos.x) > 5.5f) continue;
            if (o.type == OB_BOOST_PAD) {
                if (o.extra <= 0.0f && boostPadGrace <= 0.0f && std::abs(pos.x - o.x) < o.w * 0.5f + WHEEL_R * 0.45f &&
                    std::abs(pos.z - o.z) < o.d * 0.5f + WHEEL_R * 0.45f &&
                    wbT >= o.y - 0.35f && wbT <= o.y + 0.55f) {
                    o.extra = 0.30f;
                    Vector3 fwd = {-std::sin(heading), 0, -std::cos(heading)};
                    float curSpd = std::hypot(vel.x, vel.z);
                    float boostSpd = std::max(16.8f, std::min(curSpd + 4.5f, 21.0f));
                    vel.x = Lerpf(vel.x, fwd.x * boostSpd, 0.88f);
                    vel.z = Lerpf(vel.z, fwd.z * boostSpd, 0.88f);
                    vel.y = std::max(vel.y, 2.4f);
                    onGround = false;
                    airDashAvailable = true;
                    dashCooldown = std::min(dashCooldown, 0.12f);
                    boostFlash = 1.0f;
                    lastBoostTime = curWorldTime;
                    gliderLatch = false;
                    sSquash.v += 6.0f;
                    events.push_back({EV_BOOST_PAD, pos, boostSpd});
                }
            } else if (o.extra <= 0.0f) {
                Vector3 pc = {o.x, o.y + 1.0f, o.z};
                if (Vector3Distance(pos, pc) < 1.65f) {
                    if (o.type == OB_SHIELD_PICKUP) {
                        if (shieldCharges < 2) {
                            shieldCharges++;
                            o.extra = 14.0f;
                            events.push_back({EV_SHIELD_PICKUP, pc, (float)shieldCharges});
                        }
                    } else {
                        hasGlider = true;
                        gliderFuel = 100.0f;
                        o.extra = 16.0f;
                        events.push_back({EV_GLIDER_PICKUP, pc, gliderFuel});
                    }
                }
            }
        }
        // Start crumble countdown on cracked platforms currently under the wheel
        if (onGround) {
            const float ebTol = WHEEL_R * 0.46f;
            for (auto& p : lv.platforms) {
                if (p.surfType != 2 || p.crumbleTimer >= 0.0f || p.respawnTimer > 0.0f) continue;
                if (std::abs(pos.x - p.x) < p.w * 0.5f + ebTol &&
                    std::abs(pos.z - p.z) < p.d * 0.5f + ebTol &&
                    std::abs((pos.y - WHEEL_R) - p.top) < 0.15f) {
                    p.crumbleTimer = 0.0f;
                }
            }
        }
    }
}

namespace {

struct PoseMats {
    Matrix base = MatrixIdentity(), body = MatrixIdentity(), bodyRigid = MatrixIdentity(), head = MatrixIdentity();
    Matrix earL = MatrixIdentity(), earR = MatrixIdentity();
    Matrix upperL = MatrixIdentity(), upperR = MatrixIdentity();
    Matrix foreL = MatrixIdentity(), foreR = MatrixIdentity();
    Matrix thighL = MatrixIdentity(), thighR = MatrixIdentity();
    Matrix shinL = MatrixIdentity(), shinR = MatrixIdentity();
    Matrix eyeL = MatrixIdentity(), eyeR = MatrixIdentity();
    Matrix wheel = MatrixIdentity();
    float eyeOpen = 1.0f;
};

// Build an orthonormal limb frame whose local -Y axis points along unit direction `dirLocal` in parent space,
// with local -Z facing generally forward (-Z world), immune to Euler gimbal flips even at 180-deg arm raises.
inline Matrix LimbFromDir(Matrix parent, Vector3 attachPos, Vector3 dirLocal) {
    Vector3 d = Vector3Normalize(dirLocal);
    Vector3 yCol = Vector3Scale(d, -1.0f); // local +Y maps to -d
    Vector3 refF = {0.0f, 0.0f, -1.0f};
    Vector3 xCol = Vector3CrossProduct(refF, yCol);
    if (Vector3Length(xCol) < 1e-4f) xCol = {1.0f, 0.0f, 0.0f};
    xCol = Vector3Normalize(xCol);
    Vector3 zCol = Vector3Normalize(Vector3CrossProduct(xCol, yCol));
    Matrix m = MatrixIdentity();
    m.m0 = xCol.x; m.m1 = xCol.y; m.m2 = xCol.z; m.m3 = 0.0f;
    m.m4 = yCol.x; m.m5 = yCol.y; m.m6 = yCol.z; m.m7 = 0.0f;
    m.m8 = zCol.x; m.m9 = zCol.y; m.m10 = zCol.z; m.m11 = 0.0f;
    m.m12 = 0.0f; m.m13 = 0.0f; m.m14 = 0.0f; m.m15 = 1.0f;
    m = MatMulSeq(m, MatrixTranslate(attachPos.x, attachPos.y, attachPos.z));
    return MatMulSeq(m, parent);
}

// Angle-driven direction for limb: pitch = forward swing angle (0 down, pi/2 forward, pi up), out = outward flare angle.
inline Vector3 SwingDir(float pitch, float outAng, float sideSign) {
    float cp = std::cos(pitch), sp = std::sin(pitch);
    float co = std::cos(outAng), so = std::sin(outAng);
    return {sideSign * so, -co * cp, -co * sp};
}

// Transform body-local point via T(pivot) * Rz(lean) * Rx(pitch+trick) * S(sxz,sq,sxz) * T(-pivot) * base
inline Matrix BodyAroundPivot(Matrix base, Vector3 pivot, float pitch, float lean, Vector3 scl) {
    Matrix m = MatrixTranslate(-pivot.x, -pivot.y, -pivot.z);
    m = MatMulSeq(m, MatrixScale(scl.x, scl.y, scl.z));
    m = MatMulSeq(m, MatrixRotateX(pitch));
    m = MatMulSeq(m, MatrixRotateZ(lean));
    m = MatMulSeq(m, MatrixTranslate(pivot.x, pivot.y, pivot.z));
    return MatMulSeq(m, base);
}

// Deterministic pose matrix builder shared by UpdateVisuals (Verlet & scarf attach) and Draw.
PoseMats BuildPoseMats(const Player& p) {
    PoseMats out;
    out.wheel = (p.state == Player::FOOT) ? p.renderFreeWheelM : ( [&]() {
        Vector3 rwp = p.renderWheelPos;
        Matrix rot = MatMulSeq(MatrixRotateZ(p.wheelLean), MatrixRotateY(p.renderHeading));
        return MatMulSeq(MatrixRotateX(p.wheelRoll), MatMulSeq(rot, MatrixTranslate(rwp.x, rwp.y, rwp.z)));
    } )();

    const float cs = (p.state == Player::RIDE) ? Clampf(p.animChargeSink, 0.0f, 1.0f) : 0.0f;
    // Whole-body squat press: vertical scale squashes, width preserves volume, body anchor drops toward wheel
    float sq = Clampf((1.0f + p.sSquash.x) * (1.0f - 0.40f * cs), 0.52f, 1.50f);
    float sxz = 1.0f / std::sqrt(sq);
    float dropRaw = -0.18f * cs;
    float bellyHalf = 0.20f - 0.09f * sq; // pivot Y minus squashed belly bottom local Y
    float dropMin = 0.012f - bellyHalf;   // squashed belly presses down right onto wheel crown without penetrating
    float bodyDrop = std::max(dropRaw, dropMin) * (p.state == Player::CLIMB ? 0.0f : 1.0f);

    float trickAng = (p.state == Player::RIDE) ? p.trickAngle : 0.0f;
    float tuckH = (trickAng > 0.001f && trickAng < TAU_F - 0.001f)
        ? 0.30f * std::sin(PI_F * Clampf(p.trickTimer / Player::TRICK_DUR, 0.0f, 1.0f)) : 0.0f;

    Vector3 eyePosL = {-0.138f, 0.286f, -0.252f};
    Vector3 eyePosR = { 0.138f, 0.286f, -0.252f};
    float wig = p.animEarWig;
    float eyeCycle = std::fmod(p.breathTime, 3.45f);
    float blink = (eyeCycle < 0.15f) ? std::sin(PI_F * (eyeCycle / 0.15f)) : 0.0f;
    float eyeOpen = Clampf(1.0f - 0.94f * blink, 0.06f, 1.0f);

    const float L1 = THIGH_LEN;                 // hip -> knee
    const float L2 = SHIN_LEN + SOLE_DROP;      // knee -> sole bottom point on shin axis

    auto solveLegIK = [&](Matrix rigidFrame, Vector3 H, Vector3 B, float side, Matrix& outThigh, Matrix& outShin) {
        Vector3 dV = Vector3Subtract(B, H);
        float rawD = Vector3Length(dV);
        Vector3 u = (rawD > 1e-5f) ? Vector3Scale(dV, 1.0f / rawD) : Vector3{0, -1, 0};
        float d = Clampf(rawD, 0.10f, L1 + L2 - 0.003f);
        float a = (L1 * L1 - L2 * L2 + d * d) / (2.0f * d);
        float hh = std::sqrt(std::max(0.0f, L1 * L1 - a * a));
        Vector3 pole = Vector3Normalize({side * 1.15f, -0.15f, -0.20f}); // knees bow outward clear of pear-belly sides
        Vector3 perp = Vector3Subtract(pole, Vector3Scale(u, Vector3DotProduct(pole, u)));
        if (Vector3Length(perp) < 1e-4f) perp = {side, 0, 0};
        perp = Vector3Normalize(perp);
        Vector3 K = Vector3Add(H, Vector3Add(Vector3Scale(u, a), Vector3Scale(perp, hh)));
        Vector3 Fe = Vector3Add(H, Vector3Scale(u, d));
        outThigh = LimbFromDir(rigidFrame, H, Vector3Subtract(K, H));
        outShin  = LimbFromDir(rigidFrame, K, Vector3Subtract(Fe, K));
    };

    Vector3 baseAnc = p.renderMouseAnchor;
    baseAnc.y += tuckH;
    Matrix baseM = MatMulSeq(MatrixRotateY(p.renderHeading), MatrixTranslate(baseAnc.x, baseAnc.y, baseAnc.z));
    out.base = baseM;
    Vector3 piv = {0.0f, 0.20f, 0.0f};
    float pitchAll = p.animBodyPitch + trickAng;
    float leanAll = p.animBodyLean;
    {
        // Rotate/scale around belly pivot (0.20), then apply whole-body sink `bodyDrop` along vertical Y
        Matrix mS = MatrixTranslate(-piv.x, -piv.y, -piv.z);
        mS = MatMulSeq(mS, MatrixScale(sxz, sq, sxz));
        mS = MatMulSeq(mS, MatrixRotateX(pitchAll));
        mS = MatMulSeq(mS, MatrixRotateZ(leanAll));
        mS = MatMulSeq(mS, MatrixTranslate(piv.x, piv.y + bodyDrop, piv.z));
        out.body = MatMulSeq(mS, baseM);

        Matrix mR = MatrixTranslate(-piv.x, -piv.y, -piv.z);
        mR = MatMulSeq(mR, MatrixRotateX(pitchAll));
        mR = MatMulSeq(mR, MatrixRotateZ(leanAll));
        mR = MatMulSeq(mR, MatrixTranslate(piv.x, piv.y + bodyDrop, piv.z));
        out.bodyRigid = MatMulSeq(mR, baseM); // pure rigid (orthonormal + translation), zero shear for all limbs!
    }

    // Neck rides on top of squashed torso (maps squashed top height into unscaled bodyRigid local coords)
    float neckY = 0.20f + (0.565f - 0.20f) * sq + 0.035f;
    out.head = JointM(out.bodyRigid, {0.0f, neckY, -0.012f - 0.020f * cs}, {p.animHeadPitch, p.animHeadYaw, -p.animBodyLean * 0.25f});

    float earFlop = cs; // whole-ear outward flop when coiling down, springs back on release
    float earTuck = (tuckH > 0.01f ? 0.28f * (tuckH / 0.30f) : 0.0f);
    float earAirSpread = (p.state == Player::RIDE && !p.onGround) ? Clampf(std::abs(p.vel.y) * 0.006f, 0.0f, 0.12f) : 0.0f;
    out.earL = JointM(out.head, {-0.224f, 0.548f, 0.010f}, {0.05f + wig * 0.10f - earTuck * 0.35f + earFlop * 0.65f, 0.46f + earAirSpread - earFlop * 0.10f, 0.26f + wig * 0.14f + earAirSpread + earFlop * 0.40f});
    out.earR = JointM(out.head, { 0.224f, 0.548f, 0.010f}, {0.05f - wig * 0.10f - earTuck * 0.35f + earFlop * 0.65f, -0.46f - earAirSpread + earFlop * 0.10f, -0.26f + wig * 0.14f - earAirSpread - earFlop * 0.40f});

    // Shoulders sit low on upper torso sides (well below collar bottom y~0.554 so zero balls on collar!)
    float shYLoc = 0.20f + (0.412f - 0.20f) * sq;
    out.upperL = LimbFromDir(out.bodyRigid, {-0.238f, shYLoc, -0.010f}, SwingDir(p.animArmPitchL, p.animArmOutL, -1.0f));
    out.upperR = LimbFromDir(out.bodyRigid, { 0.238f, shYLoc, -0.010f}, SwingDir(p.animArmPitchR, p.animArmOutR,  1.0f));
    out.foreL = JointM(out.upperL, {0.0f, -UPPER_ARM_LEN, 0.0f}, {p.animElbowL, 0.0f, 0.0f});
    out.foreR = JointM(out.upperR, {0.0f, -UPPER_ARM_LEN, 0.0f}, {p.animElbowR, 0.0f, 0.0f});

    // Legs: analytic 2-bone IK in unscaled bodyRigid frame -> exact limb lengths, knees bend outward, soles planted on curved wheel crown
    Matrix invRigid = MatrixInvert(out.bodyRigid);
    float tuckW = tuckH / 0.30f;
    float legAirW = (p.state == Player::RIDE) ? Clampf(std::max(p.sAirW.x, tuckW * 0.90f), 0.0f, 1.0f) : 1.0f;
    float hipYLoc = 0.20f + (0.262f - 0.20f) * sq;
    for (int sIdx = 0; sIdx < 2; ++sIdx) {
        float side = (sIdx == 0) ? -1.0f : 1.0f;
        Vector3 H = {side * 0.132f, hipYLoc, 0.012f};
        // Procedural air/foot swing sole-bottom target (in bodyRigid local)
        Vector3 vTh = Vector3Transform(Vector3Transform({0.0f, -L1, 0.0f}, MatrixRotateX(sIdx == 0 ? p.animLegPitchL : p.animLegPitchR)),
                                       MatrixRotateZ(side * (sIdx == 0 ? p.animHipSpreadL : p.animHipSpreadR)));
        float kneeAng = sIdx == 0 ? p.animKneeL : p.animKneeR;
        Vector3 vSh = Vector3Transform(Vector3Transform({0.0f, -L2, 0.0f}, MatrixRotateX((sIdx == 0 ? p.animLegPitchL : p.animLegPitchR) + kneeAng)),
                                       MatrixRotateZ(side * (sIdx == 0 ? p.animHipSpreadL : p.animHipSpreadR) * 0.6f));
        Vector3 B_air = Vector3Add(H, Vector3Add(vTh, vSh));
        // Ground contact sole-bottom target on wheel crown (or deck) transformed into bodyRigid local
        float xLat = 0.235f;               // feet planted wide on crown so legs & pink feet show beside belly outline
        float zOff = 0.010f;               // near crown top in Z
        float surfDropLocal = 0.0f;
        if (p.state == Player::RIDE) {
            surfDropLocal = -(WHEEL_R - std::sqrt(std::max(0.0f, WHEEL_R * WHEEL_R - zOff * zOff)));
        }
        Vector3 B_ground_base = {side * xLat, surfDropLocal + 0.004f, zOff};
        Vector3 B_ground = Vector3Transform(Vector3Transform(B_ground_base, baseM), invRigid);
        Vector3 B = V3Lerp(B_ground, B_air, legAirW);
        if (sIdx == 0) solveLegIK(out.bodyRigid, H, B, side, out.thighL, out.shinL);
        else           solveLegIK(out.bodyRigid, H, B, side, out.thighR, out.shinR);
    }

    Vector3 sclV = {1.0f, eyeOpen, 1.0f};
    out.eyeL = JointM(out.head, eyePosL, {0.04f, 0.30f, 0.0f}, sclV);
    out.eyeR = JointM(out.head, eyePosR, {0.04f, -0.30f, 0.0f}, sclV);
    out.eyeOpen = eyeOpen;
    return out;
}

} // namespace

void Player::ComputePoseAudit(Vector3& pawL, Vector3& pawR, Vector3& soleL, Vector3& soleR,
                              Vector3& hipMid, Vector3& headTop) const {
    PoseMats pm = BuildPoseMats(*this);
    pawL = Vector3Transform({0.0f, -0.112f, -0.006f}, pm.foreL);
    pawR = Vector3Transform({0.0f, -0.112f, -0.006f}, pm.foreR);
    soleL = Vector3Transform({0.0f, -(SHIN_LEN + SOLE_DROP), 0.0f}, pm.shinL);
    soleR = Vector3Transform({0.0f, -(SHIN_LEN + SOLE_DROP), 0.0f}, pm.shinR);
    hipMid = Vector3Transform({0.0f, 0.285f, 0.01f}, pm.bodyRigid);
    headTop = Vector3Transform({0.0f, 0.52f, 0.0f}, pm.head);
}

float Player::GetTailWheelMinClearance() const {
    if (tailPts.empty()) return 1.0f;
    Matrix pmw = MatrixIdentity();
    (void)pmw;
    Vector3 ax = Vector3Normalize({std::cos(renderHeading), 0.0f, -std::sin(renderHeading)});
    float minClr = 99.0f;
    for (size_t i = 2; i < tailPts.size(); ++i) {
        Vector3 rel = Vector3Subtract(tailPts[i], renderWheelPos);
        float alongAx = Vector3DotProduct(rel, ax);
        if (std::abs(alongAx) > WHEEL_W * 0.5f) continue;
        Vector3 inPlane = Vector3Subtract(rel, Vector3Scale(ax, alongAx));
        float rad = Vector3Length(inPlane);
        minClr = std::min(minClr, rad - WHEEL_R);
    }
    return (minClr < 50.0f) ? minClr : 1.0f;
}

void Player::UpdateVisuals(const Level& lv, float dt, float alpha) {
    gliderAnimW = ExpDampf(gliderAnimW, gliderActive ? 1.0f : 0.0f, 13.0f, dt);
    float fdt = Clampf(dt, 0.0f, 0.05f);
    alpha = Clampf(alpha, 0.0f, 1.0f);
    breathTime += fdt;

    Vector3 mVel = {0, 0, 0};
    Vector3 surfPos = pos;
    float targetH = heading;

    if (state == RIDE) {
        surfPos = V3Lerp(prevPos, pos, alpha);
        renderWheelPos = surfPos;
        targetH = prevHeading + WrapAngle(heading - prevHeading) * alpha;
        mVel = Vector3Scale(Vector3Subtract(pos, prevPos), 1.0f / FIXED_DT);
    } else if (state == FOOT) {
        renderWheelPos = V3Lerp(prevFreeWheelPos, freeWheelPos, alpha);
        targetH = prevFootHeading + WrapAngle(footHeading - prevFootHeading) * alpha;
        mVel = footVel;
    } else {
        surfPos = pos;
        renderWheelPos = pos;
        targetH = heading;
        mVel = {0, 0, 0};
    }

    renderHeading = targetH;
    renderFootHeading = prevFootHeading + WrapAngle(footHeading - prevFootHeading) * alpha;

    if (state == FOOT) {
        float hDiff = WrapAngle(renderHeading - prevRenderH);
        prevRenderH = renderHeading;
        steerSmooth = ExpDampf(steerSmooth, (fdt > 1e-4f ? Clampf(hDiff / fdt, -5.0f, 5.0f) : 0.0f), 9.0f, fdt);
    } else {
        float hDiff = WrapAngle(renderHeading - prevRenderH);
        prevRenderH = renderHeading;
        steerSmooth = ExpDampf(steerSmooth, (fdt > 1e-4f ? Clampf(hDiff / fdt, -5.0f, 5.0f) : 0.0f), 9.0f, fdt);
    }

    // Free wheel render matrix interpolation
    if (state == FOOT) {
        float fwx = Lerpf(prevFreeWheelPos.x, freeWheelPos.x, alpha);
        float fwy = Lerpf(prevFreeWheelPos.y, freeWheelPos.y, alpha);
        float fwz = Lerpf(prevFreeWheelPos.z, freeWheelPos.z, alpha);
        Matrix a = prevFreeWheelRot, b = freeWheelRot;
        Matrix r = MatrixIdentity();
        r.m0 = Lerpf(a.m0, b.m0, alpha); r.m1 = Lerpf(a.m1, b.m1, alpha); r.m2 = Lerpf(a.m2, b.m2, alpha);
        r.m4 = Lerpf(a.m4, b.m4, alpha); r.m5 = Lerpf(a.m5, b.m5, alpha); r.m6 = Lerpf(a.m6, b.m6, alpha);
        r.m8 = Lerpf(a.m8, b.m8, alpha); r.m9 = Lerpf(a.m9, b.m9, alpha); r.m10 = Lerpf(a.m10, b.m10, alpha);
        Matrix fr = OrthoNorm3(r);
        renderFreeWheelM = MatMulSeq(fr, MatrixTranslate(fwx, fwy, fwz));
    }

    Vector3 mouseBaseAnchor = {renderWheelPos.x, renderWheelPos.y + WHEEL_R, renderWheelPos.z};
    if (state == FOOT) {
        renderMouseAnchor = V3Lerp(prevFootPos, footPos, alpha);
    } else if (state == CLIMB) {
        renderMouseAnchor = climbAnchor;
        renderWheelPos = pos;
        renderHeading = heading;
    } else {
        renderMouseAnchor = mouseBaseAnchor;
    }

    renderVelWorld = mVel;
    float fwdX = -std::sin(renderHeading), fwdZ = -std::cos(renderHeading);
    float fwdSpeed = mVel.x * fwdX + mVel.z * fwdZ;
    float hSpeed = std::hypot(mVel.x, mVel.z);

    // Wheel rolling & turning lean
    if (state == RIDE) {
        wheelRoll -= fwdSpeed * fdt / WHEEL_R;
        if (wheelRoll < -TAU_F * 1000.0f) wheelRoll += TAU_F * 1000.0f;
        float targetLean = Clampf(steerSmooth * Clampf(hSpeed / 8.0f, 0.0f, 1.2f) * 0.22f, -0.34f, 0.34f);
        wheelLean = ExpDampf(wheelLean, targetLean, 10.0f, fdt);
    } else {
        wheelLean = ExpDampf(wheelLean, 0.0f, 10.0f, fdt);
    }

    // Smooth state weights (critically damped & clamped so wRide + wFoot + wClimb == 1 always)
    sAirW.Step((state == RIDE && !onGround && timeSinceJump > 0.06f) ? 1.0f : 0.0f, 17.0f, 1.0f, fdt);
    sFootW.Step(state == FOOT ? 1.0f : 0.0f, 20.0f, 1.0f, fdt);
    sClimbW.Step(state == CLIMB ? 1.0f : 0.0f, 20.0f, 1.0f, fdt);
    sChargeW.Step(charging ? 1.0f : 0.0f, 22.0f, 1.0f, fdt);
    sSpeed.Step(hSpeed, 16.0f, 1.0f, fdt);

    float wFoot = Clampf(sFootW.x, 0.0f, 1.0f);
    float wClimb = Clampf(sClimbW.x, 0.0f, 1.0f - wFoot * 0.0f);
    wClimb = Clampf(wClimb, 0.0f, std::max(0.0f, 1.0f - wFoot));
    float wRide = std::max(0.0f, 1.0f - wFoot - wClimb);

    float air = Clampf(sAirW.x, 0.0f, 1.0f) * wRide;
    float chg = Clampf(sChargeW.x, 0.0f, 1.0f) * wRide;
    float groundRide = std::max(0.0f, wRide - air);
    float sp = Clampf(sSpeed.x, 0.0f, 14.0f);
    float spF = SmoothStepf(0.0f, 4.8f, sp); // smooth 0->1 activity factor (no sudden frequency jumps)

    // Integral-driven gait phase (NEVER time*frequency -> zero phase jump!)
    float freqRide = Lerpf(1.6f, 4.8f + sp * 1.85f, spF);
    float freqFoot = Lerpf(2.0f, 11.0f + sp * 2.5f, spF);
    float freq = wFoot * freqFoot + (1.0f - wFoot) * freqRide;
    runPhase = std::fmod(runPhase + freq * fdt, TAU_F);
    if (runPhase < 0.0f) runPhase += TAU_F;

    float breath = std::sin(breathTime * 3.1f) * 0.022f;
    float airW = Clampf(sAirW.x, 0.0f, 1.0f);

    // Wobble / save-the-balance envelope: high lateral slip on ground or sharp turns triggers wide-arm windmill recovery
    float latSlip = std::abs(-mVel.x * fwdZ + mVel.z * fwdX);
    float wTarget = ((state == RIDE && onGround) ? SmoothStepf(2.6f, 7.0f, latSlip) : 0.0f) + Clampf(std::abs(steerSmooth) / 4.2f, 0.0f, 1.0f) * 0.25f * groundRide;
    wobbleEnv = ExpDampf(wobbleEnv, Clampf(wTarget, 0.0f, 1.0f), 5.0f, fdt);
    wobblePhase = std::fmod(wobblePhase + 7.2f * fdt, TAU_F); // 1.15 Hz smooth cartoon flail
    float wW = Clampf(wobbleEnv, 0.0f, 1.0f) * groundRide;

    // ----- Ride arm pose: big expressive pumping over wheel rim, coiled windup, joyful air spread -----
    float swing = std::sin(runPhase), swingB = std::sin(runPhase + PI_F);
    float pGroundL = 0.62f + (0.40f * swing + breath) * spF + steerSmooth * 0.06f;
    float pGroundR = 0.62f + (0.40f * swingB + breath) * spF + steerSmooth * 0.06f;
    float oGround = 0.40f + 0.12f * spF + 0.05f * std::sin(runPhase * 0.5f);
    // Charge windup: arms pulled BACK & elbows coiled tight (strong contrast to launch!)
    float pChargeL = 0.05f, pChargeR = 0.05f;
    float oCharge = 0.85f; // hands press down right beside the upper wheel rim corners
    float pRideL = Lerpf(pGroundL, pChargeL, chg);
    float pRideR = Lerpf(pGroundR, pChargeR, chg);
    float oRide = Lerpf(oGround, oCharge, chg);
    float eRideL = 0.95f + 0.35f * spF * std::sin(runPhase + 0.8f);
    float eRideR = 0.95f + 0.35f * spF * std::sin(runPhase + PI_F + 0.8f);
    eRideL = Lerpf(eRideL, 0.30f, chg);
    eRideR = Lerpf(eRideR, 0.30f, chg);
    // Air pose: soaring velocity -> arms shoot high forward-up in joy V; falling -> wide sky-glide spread
    float vyUp = SmoothStepf(0.5f, 7.5f, mVel.y);
    float vyDown = 1.0f - SmoothStepf(-8.0f, -1.0f, mVel.y);
    float pAirL = Lerpf(1.12f + 0.18f * (-vyDown), 2.12f, vyUp);
    float pAirR = pAirL;
    float oAir = Lerpf(0.88f + 0.32f * vyDown, 0.60f, vyUp);
    float eAir = Lerpf(0.48f, 0.38f, vyUp);
    pRideL = Lerpf(pRideL, pAirL, airW);
    pRideR = Lerpf(pRideR, pAirR, airW);
    oRide = Lerpf(oRide, oAir, airW);
    eRideL = Lerpf(eRideL, eAir, airW);
    eRideR = Lerpf(eRideR, eAir, airW);

    // Wobble windmill overlay (smooth sinusoidal, spring-filtered)
    pRideL = Lerpf(pRideL, 1.25f + 0.42f * std::sin(wobblePhase), wW);
    pRideR = Lerpf(pRideR, 1.25f + 0.42f * std::sin(wobblePhase + PI_F), wW);
    oRide = Lerpf(oRide, 1.22f, wW * 0.85f);
    eRideL = Lerpf(eRideL, 0.45f, wW);
    eRideR = Lerpf(eRideR, 0.45f, wW);

    // ----- Foot run arm pose: energetic bent-elbow scurry pump -----
    float gaitF = runPhase * 1.2f;
    float fPumpL = 0.25f + 1.05f * spF * std::sin(gaitF + PI_F);
    float fPumpR = 0.25f + 1.05f * spF * std::sin(gaitF);

    float tArmPitchL = wRide * (pRideL + 0.42f * sBrake.x) + wFoot * fPumpL + wClimb * 1.55f;
    float tArmPitchR = wRide * (pRideR + 0.42f * sBrake.x) + wFoot * fPumpR + wClimb * 1.50f;
    float tArmOutL = wRide * oRide + wFoot * 0.36f + wClimb * 0.40f;
    float tArmOutR = wRide * oRide + wFoot * 0.36f + wClimb * 0.40f;
    float tElbowL = Clampf(wRide * eRideL + wFoot * (1.30f + 0.30f * std::sin(gaitF + 1.2f)) + wClimb * 0.55f, 0.15f, 2.2f);
    float tElbowR = Clampf(wRide * eRideR + wFoot * (1.30f + 0.30f * std::sin(gaitF + PI_F + 1.2f)) + wClimb * 0.55f, 0.15f, 2.2f);

    // ----- Legs (hip swing + knee flexion with automatic ankle sole leveling on ground) -----
    float hipRideL = 0.20f + 0.12f * spF * swing + chg * 0.42f;
    float hipRideR = 0.20f + 0.12f * spF * swingB + chg * 0.42f;
    float airHipL = 0.48f + 0.24f * std::sin(gaitF * 0.9f);
    float airHipR = 0.48f + 0.24f * std::sin(gaitF * 0.9f + PI_F);
    hipRideL = Lerpf(hipRideL, airHipL, airW);
    hipRideR = Lerpf(hipRideR, airHipR, airW);

    float footHipL = 0.88f * spF * std::sin(gaitF + PI_F) + 0.06f;
    float footHipR = 0.88f * spF * std::sin(gaitF) + 0.06f;
    float tLegPitchL = wRide * hipRideL + wFoot * footHipL + wClimb * 0.45f;
    float tLegPitchR = wRide * hipRideR + wFoot * footHipR + wClimb * 0.45f;

    // Knee bends backward (negative X). Ground ankle leveling: knee ≈ -hip so soles stay flat while thighs bend!
    float rideKneeL = -hipRideL - 0.10f - chg * 0.18f;
    float rideKneeR = -hipRideR - 0.10f - chg * 0.18f;
    float airKneeL = -0.62f + 0.24f * std::cos(gaitF * 0.9f) - airW * 0.2f;
    float airKneeR = -0.62f + 0.24f * std::cos(gaitF * 0.9f + PI_F) - airW * 0.2f;
    rideKneeL = Lerpf(rideKneeL, airKneeL, airW);
    rideKneeR = Lerpf(rideKneeR, airKneeR, airW);
    // Running knee lift: bend knee more during forward swing phase to lift foot naturally off ground
    float swingLiftL = std::max(0.0f, std::sin(gaitF + PI_F + 1.1f)) * spF;
    float swingLiftR = std::max(0.0f, std::sin(gaitF + 1.1f)) * spF;
    float footKneeL = (-footHipL * 0.75f) - (0.25f + 0.95f * swingLiftL);
    float footKneeR = (-footHipR * 0.75f) - (0.25f + 0.95f * swingLiftR);
    float tKneeL = Clampf(wRide * rideKneeL + wFoot * footKneeL + wClimb * -0.35f, -1.95f, 0.35f);
    float tKneeR = Clampf(wRide * rideKneeR + wFoot * footKneeR + wClimb * -0.35f, -1.95f, 0.35f);
    float tHipSpreadL = wRide * (0.10f + 0.05f * chg + 0.08f * airW) + wFoot * 0.11f + wClimb * 0.14f;
    float tHipSpreadR = tHipSpreadL;

    // ----- Original Air Backflip Tuck pose overlay -----
    float tuck = (trickAngle > 0.001f && trickAngle < TAU_F - 0.001f)
        ? std::sin(PI_F * Clampf(trickTimer / TRICK_DUR, 0.0f, 1.0f)) : 0.0f;
    if (tuck > 0.001f) {
        tArmPitchL = Lerpf(tArmPitchL, 1.52f, tuck);
        tArmPitchR = Lerpf(tArmPitchR, 1.52f, tuck);
        tArmOutL = Lerpf(tArmOutL, 0.26f, tuck);
        tArmOutR = Lerpf(tArmOutR, 0.26f, tuck);
        tElbowL = Lerpf(tElbowL, 1.85f, tuck);
        tElbowR = Lerpf(tElbowR, 1.85f, tuck);
        tLegPitchL = Lerpf(tLegPitchL, 1.22f, tuck);
        tLegPitchR = Lerpf(tLegPitchR, 1.22f, tuck);
        tKneeL = Lerpf(tKneeL, -2.02f, tuck);
        tKneeR = Lerpf(tKneeR, -2.02f, tuck);
        tHipSpreadL = Lerpf(tHipSpreadL, 0.06f, tuck);
        tHipSpreadR = tHipSpreadL;
    }

    // ----- Body pitch / lean / head -----
    float chargeCrouch = chg * 0.20f; // body squashes & sinks via animChargeSink, so less nose-dive pitch
    float ridePitch = 0.07f + 0.17f * spF + chargeCrouch + Clampf(-mVel.y * 0.020f, -0.20f, 0.28f) * airW;
    float footPitch = 0.30f * spF + 0.08f;
    float tBodyPitch = wRide * ridePitch + wFoot * footPitch + wClimb * 0.20f - 0.24f * sBrake.x; // braking leans back slightly
    float tBodyLean = Clampf(steerSmooth * (0.075f + 0.055f * spF) * (1.0f - 0.6f * wW), -0.32f, 0.32f) + wW * 0.12f * std::sin(wobblePhase * 0.5f);
    float tHeadYaw = Clampf(steerSmooth * 0.17f, -0.42f, 0.42f) + (1.0f - spF) * 0.14f * std::sin(breathTime * 0.85f) * (1.0f - wW); // curious idle look-around
    // Positive headPitch tilts nose UP (-Z rotates toward +Y). Compensate forward body lean so gaze stays on horizon; look slightly up on charge
    float tHeadPitch = -tBodyPitch * 0.78f - chg * 0.08f - tuck * 0.25f + Clampf(mVel.y * 0.012f, -0.14f, 0.16f) * airW;

    // Step analytic springs: shoulder pitch uses bounded critically-damped curve (passes anti-twitch budget with huge margin)
    sArmPitchL.Step(tArmPitchL, 11.0f, 0.96f, fdt);
    sArmPitchR.Step(tArmPitchR, 11.0f, 0.96f, fdt);
    sArmOutL.Step(tArmOutL, 13.0f, 0.92f, fdt);
    sArmOutR.Step(tArmOutR, 13.0f, 0.92f, fdt);
    sElbowL.Step(tElbowL, 18.0f, 0.92f, fdt);
    sElbowR.Step(tElbowR, 18.0f, 0.92f, fdt);
    sLegPitchL.Step(tLegPitchL, 16.0f, 0.95f, fdt);
    sLegPitchR.Step(tLegPitchR, 16.0f, 0.95f, fdt);
    sKneeL.Step(tKneeL, 18.0f, 0.94f, fdt);
    sKneeR.Step(tKneeR, 18.0f, 0.94f, fdt);
    sSpreadL.Step(tHipSpreadL, 14.0f, 0.95f, fdt);
    sSpreadR.Step(tHipSpreadR, 14.0f, 0.95f, fdt);
    sBodyPitch.Step(tBodyPitch, 16.0f, 0.92f, fdt);
    sBodyLean.Step(tBodyLean, 13.0f, 0.95f, fdt);
    sHeadYaw.Step(tHeadYaw, 11.0f, 0.95f, fdt);
    sHeadPitch.Step(tHeadPitch, 14.0f, 0.95f, fdt);
    sEarWiggle.Step(0.0f, 17.0f, 0.34f, fdt); // springy ear flap responding to jump/land/bump impulses (damped, no buzz)
    // Squash & stretch: charge coils down (-0.12), launch stretches up via impulses
    float sqTarget = Clampf(mVel.y * 0.007f, -0.05f, 0.10f) * airW * (1.0f - tuck); // charge squash is driven cleanly by sChargeSink
    sSquash.Step(sqTarget, 23.0f, 0.44f, fdt);
    sSquash.x = Clampf(sSquash.x, -0.42f, 0.50f);
    float sinkTarget = (state == RIDE) ? (chg * (0.62f + 0.38f * Clampf(chargeHold / 0.85f, 0.0f, 1.0f))) : 0.0f;
    sChargeSink.Step(sinkTarget, 20.0f, 0.95f, fdt);
    animChargeSink = Clampf(sChargeSink.x, 0.0f, 1.0f);
    sBrake.Step((brakeHeld && state == RIDE && onGround) ? 1.0f : 0.0f, 17.0f, 0.95f, fdt);
    animBrake = Clampf(sBrake.x, 0.0f, 1.0f);

    animArmPitchL = sArmPitchL.x; animArmPitchR = sArmPitchR.x;
    animArmOutL = sArmOutL.x; animArmOutR = sArmOutR.x;
    animLegPitchL = sLegPitchL.x; animLegPitchR = sLegPitchR.x;
    animElbowL = sElbowL.x; animElbowR = sElbowR.x;
    animKneeL = sKneeL.x; animKneeR = sKneeR.x;
    animHipSpreadL = sSpreadL.x; animHipSpreadR = sSpreadR.x;
    animBodyPitch = sBodyPitch.x; animBodyLean = sBodyLean.x;
    animHeadYaw = sHeadYaw.x; animHeadPitch = sHeadPitch.x;
    animEarWig = Clampf(sEarWiggle.x, -1.5f, 1.5f);

    // Anti-twitch metric tracking
    if (armMetricsInit && fdt > 1e-4f) {
        float dl = std::abs(animArmPitchL - prevArmSample);
        float dr = std::abs(animArmPitchR - prevArmSampleR);
        maxArmFrameStep = std::max(maxArmFrameStep, std::max(dl, dr));
        maxArmAngVel = std::max(maxArmAngVel, std::max(dl, dr) / fdt);
    }
    prevArmSample = animArmPitchL; prevArmSampleR = animArmPitchR;
    armMetricsInit = true;

    // Build pose matrices & simulate Verlet chains
    PoseMats pm = BuildPoseMats(*this);
    if (!verletInit) {
        SnapVerletToPose(pm.body);
    } else {
        int nSub = Clampf(std::ceil(fdt / FIXED_DT), 1.0f, 8.0f);
        float h = fdt / (float)nSub;
        for (int s = 0; s < nSub; ++s) {
            StepVerletSubstep(lv, pm.body, pm.wheel, mVel, renderWheelPos, h);
        }
    }
    WriteScarfMesh();
    WriteTailMesh();
}

void Player::SnapVerletToPose(const Matrix& mRoot) {
    Vector3 sBase = Vector3Transform({-0.085f, 0.588f, 0.192f}, mRoot);
    Vector3 tBase = Vector3Transform({0.0f, 0.215f, 0.255f}, mRoot);

    Vector3 sDir = Vector3Normalize(TransformDir({0.28f, -0.78f, 0.56f}, mRoot));
    scarfPts.resize(SCARF_N); scarfPrev.resize(SCARF_N);
    for (int i = 0; i < SCARF_N; ++i) {
        float d = i * 0.0185f;
        Vector3 p = {sBase.x + sDir.x * d, sBase.y + sDir.y * d + std::sin(i * 0.32f) * 0.008f, sBase.z + sDir.z * d};
        scarfPts[i] = p; scarfPrev[i] = p;
    }

    tailPts.resize(TAIL_N); tailPrev.resize(TAIL_N);
    Vector3 cur = tBase;
    tailPts[0] = cur; tailPrev[0] = cur;
    for (int i = 1; i < TAIL_N; ++i) {
        float u = (float)i / (TAIL_N - 1);
        // Perky pink mouse tail: rises out of rump, curves gracefully backward (like f_15 & f_23)
        Vector3 dirLocal = Vector3Normalize({0.04f, -0.10f + 0.95f * u, 1.0f});
        Vector3 dirW = Vector3Normalize(TransformDir(dirLocal, mRoot));
        cur = Vector3Add(cur, Vector3Scale(dirW, 0.023f));
        tailPts[i] = cur; tailPrev[i] = cur;
    }
    prevRootWorld = renderMouseAnchor;
    verletInit = true;
}

void Player::StepVerletSubstep(const Level& lv, const Matrix& mRoot, const Matrix& mWheel, Vector3 mouseVel, Vector3 rootPos, float h) {
    Vector3 sAnchor = Vector3Transform({-0.085f, 0.588f, 0.192f}, mRoot);
    Vector3 tAnchor = Vector3Transform({0.0f, 0.215f, 0.255f}, mRoot);

    Vector3 windRel = Vector3Scale(mouseVel, -1.0f);
    float wLen = Vector3Length(windRel);
    if (wLen > 22.0f) windRel = Vector3Scale(windRel, 22.0f / wLen);
    float tSec = lv.curTime;
    Vector3 breeze = {std::sin(tSec * 2.3f) * 1.4f - 0.8f, 0.4f * std::sin(tSec * 3.7f), std::cos(tSec * 1.9f) * 1.1f + 0.6f};

    // --- Integrate scarf ---
    for (int i = 1; i < SCARF_N; ++i) {
        Vector3& p = scarfPts[i];
        Vector3 old = p;
        Vector3 vel = Vector3Scale(Vector3Subtract(p, scarfPrev[i]), 0.935f);
        Vector3 acc = Vector3Add({0, -15.5f, 0}, Vector3Add(Vector3Scale(windRel, 3.2f), breeze));
        // Gentle flutter along smooth wave (no random noise)
        acc.y += std::sin(tSec * 11.0f - i * 0.85f) * 3.5f * Clampf(wLen * 0.08f, 0.0f, 1.0f);
        Vector3 next = Vector3Add(Vector3Add(p, vel), Vector3Scale(acc, h * h));
        scarfPrev[i] = old;
        p = next;
    }
    scarfPts[0] = sAnchor; scarfPrev[0] = sAnchor;

    // --- Integrate tail (perky springy tail driven by smooth target curve + Verlet dynamics) ---
    Vector3 tailTargets[TAIL_N];
    Vector3 curT = tAnchor;
    tailTargets[0] = curT;
    for (int i = 1; i < TAIL_N; ++i) {
        float u = (float)i / (TAIL_N - 1);
        float swayAmt = std::sin(tSec * 4.2f - i * 0.22f) * (0.03f + 0.004f * i);
        // Perky J-curve: rises cleanly off rump away from red wrapper, never drapes down the ROLLY label
        Vector3 dirLocal = Vector3Normalize({swayAmt, -0.10f + 0.95f * u, 1.0f});
        Vector3 dirW = Vector3Normalize(TransformDir(dirLocal, mRoot));
        curT = Vector3Add(curT, Vector3Scale(dirW, 0.023f)); // match Verlet segment length exactly
        tailTargets[i] = curT;
    }
    for (int i = 1; i < TAIL_N; ++i) {
        Vector3& p = tailPts[i];
        Vector3 old = p;
        Vector3 vel = Vector3Scale(Vector3Subtract(p, tailPrev[i]), 0.86f);
        Vector3 toRest = Vector3Scale(Vector3Subtract(tailTargets[i], p), 130.0f);
        Vector3 acc = Vector3Add({0, -3.2f, 0}, Vector3Add(toRest, Vector3Scale(windRel, 0.65f)));
        Vector3 next = Vector3Add(Vector3Add(p, vel), Vector3Scale(acc, h * h));
        tailPrev[i] = old;
        p = next;
    }
    tailPts[0] = tAnchor; tailPrev[0] = tAnchor;

    // Wheel cylinder axis in world = local +X of actual WHEEL matrix (independent of body pitch lean!)
    Vector3 axDir = Vector3Normalize({mWheel.m0, mWheel.m1, mWheel.m2});
    Vector3 torsoC = Vector3Transform({0, 0.31f, 0.0f}, mRoot);

    auto collidePoints = [&](std::vector<Vector3>& pts, bool isScarf) {
        int n = (int)pts.size();
        for (int i = 1; i < n; ++i) {
            Vector3& p = pts[i];
            // Push out of mouse torso sphere (radius ~0.178)
            Vector3 dM = Vector3Subtract(p, torsoC);
            float dm = Vector3Length(dM);
            if (dm < 0.275f && dm > 1e-5f) p = Vector3Add(torsoC, Vector3Scale(dM, 0.275f / dm));

            // Push out of rolling wheel cylinder (axle along axDir through rootPos)
            Vector3 rel = Vector3Subtract(p, rootPos);
            float alongAx = Vector3DotProduct(rel, axDir);
            Vector3 inPlane = Vector3Subtract(rel, Vector3Scale(axDir, alongAx));
            float rad = Vector3Length(inPlane);
            if (std::abs(alongAx) < WHEEL_W * 0.5f + 0.048f && rad < WHEEL_R + 0.055f) {
                Vector3 outDir = (rad > 1e-4f) ? Vector3Scale(inPlane, 1.0f / rad) : Vector3{0, 1, 0};
                Vector3 newRel = Vector3Add(Vector3Scale(axDir, alongAx), Vector3Scale(outDir, WHEEL_R + 0.055f));
                p = Vector3Add(rootPos, newRel);
            }

            // Floor / platform top non-penetration (only when near deck surface, not flying high above lower platforms)
            float deckY = -1e9f;
            for (auto& pf : lv.platforms) {
                if (!pf.IsSolid()) continue;
                if (p.x >= pf.x - pf.w * 0.5f && p.x <= pf.x + pf.w * 0.5f && p.z >= pf.z - pf.d * 0.5f && p.z <= pf.z + pf.d * 0.5f) {
                    if (pf.top <= p.y + 0.35f) deckY = std::max(deckY, pf.top);
                }
            }
            if (deckY > -1e8f && p.y < deckY + 0.014f) p.y = deckY + 0.014f;
        }
        (void)isScarf;
    };

    // Relax constraints (outer passes interleave length + collision for inextensible, non-clipping cloth)
    for (int pass = 0; pass < 3; ++pass) {
        for (int it = 0; it < 7; ++it) {
            scarfPts[0] = sAnchor;
            for (int i = 0; i + 1 < SCARF_N; ++i) {
                Vector3 d = Vector3Subtract(scarfPts[i + 1], scarfPts[i]);
                float len = Vector3Length(d);
                if (len < 1e-6f) continue;
                float diff = (len - 0.0185f) / len;
                if (i == 0) scarfPts[i + 1] = Vector3Subtract(scarfPts[i + 1], Vector3Scale(d, diff));
                else {
                    scarfPts[i] = Vector3Add(scarfPts[i], Vector3Scale(d, diff * 0.5f));
                    scarfPts[i + 1] = Vector3Subtract(scarfPts[i + 1], Vector3Scale(d, diff * 0.5f));
                }
            }
            // Mild bending smoothing so ribbon doesn't accordion-kink
            for (int i = 1; i + 1 < SCARF_N; ++i) {
                Vector3 mid = Vector3Scale(Vector3Add(scarfPts[i - 1], scarfPts[i + 1]), 0.5f);
                scarfPts[i] = V3Lerp(scarfPts[i], mid, 0.34f);
            }
            tailPts[0] = tAnchor;
            for (int i = 0; i + 1 < TAIL_N; ++i) {
                Vector3 d = Vector3Subtract(tailPts[i + 1], tailPts[i]);
                float len = Vector3Length(d);
                if (len < 1e-6f) continue;
                float diff = (len - 0.023f) / len;
                if (i == 0) tailPts[i + 1] = Vector3Subtract(tailPts[i + 1], Vector3Scale(d, diff));
                else {
                    tailPts[i] = Vector3Add(tailPts[i], Vector3Scale(d, diff * 0.5f));
                    tailPts[i + 1] = Vector3Subtract(tailPts[i + 1], Vector3Scale(d, diff * 0.5f));
                }
            }
        }
        for (int i = 1; i + 1 < TAIL_N; ++i) {
            Vector3 mid = Vector3Scale(Vector3Add(tailPts[i - 1], tailPts[i + 1]), 0.5f);
            tailPts[i] = V3Lerp(tailPts[i], mid, 0.22f);
        }
        collidePoints(scarfPts, true);
        collidePoints(tailPts, false);
    }
}

void Player::WriteScarfMesh() {
    const int RS = 8;
    for (int i = 0; i < SCARF_N; ++i) {
        Vector3 p0 = scarfPts[i == 0 ? 0 : i - 1];
        Vector3 p1 = scarfPts[i == SCARF_N - 1 ? SCARF_N - 1 : i + 1];
        Vector3 T = Vector3Subtract(p1, p0);
        float tl = Vector3Length(T);
        T = (tl > 1e-5f) ? Vector3Scale(T, 1.0f / tl) : Vector3{0, 0, 1};
        Vector3 refW = {1.0f, 0.25f, 0.15f};
        Vector3 B = Vector3Subtract(refW, Vector3Scale(T, refW.x * T.x + refW.y * T.y + refW.z * T.z));
        float bl = Vector3Length(B);
        if (bl < 1e-4f) B = {1, 0, 0}; else B = Vector3Scale(B, 1.0f / bl);
        Vector3 Nn = Vector3CrossProduct(T, B); // right-handed (B, Nn, T) -> outward normals

        float u = (float)i / (SCARF_N - 1);
        float wScale = Lerpf(1.05f, 0.62f, u);
        for (int j = 0; j < RS; ++j) {
            float th = TAU_F * j / RS;
            Vector3 off = Vector3Add(Vector3Scale(B, std::cos(th) * 0.034f * wScale), Vector3Scale(Nn, std::sin(th) * 0.011f));
            Vector3 wp = Vector3Add(scarfPts[i], off);
            int k = (i * RS + j) * 3;
            scarfMesh.vertices[k] = wp.x; scarfMesh.vertices[k + 1] = wp.y; scarfMesh.vertices[k + 2] = wp.z;
        }
    }
    RefreshDynamicNormals(scarfMesh, SCARF_N, RS);
}

void Player::WriteTailMesh() {
    const int TS = 7;
    for (int i = 0; i < TAIL_N; ++i) {
        Vector3 p0 = tailPts[i == 0 ? 0 : i - 1];
        Vector3 p1 = tailPts[i == TAIL_N - 1 ? TAIL_N - 1 : i + 1];
        Vector3 T = Vector3Subtract(p1, p0);
        float tl = Vector3Length(T);
        T = (tl > 1e-5f) ? Vector3Scale(T, 1.0f / tl) : Vector3{0, 0, 1};
        Vector3 refW = {1.0f, 0.25f, 0.15f};
        Vector3 B = Vector3Subtract(refW, Vector3Scale(T, refW.x * T.x + refW.y * T.y + refW.z * T.z));
        float bl = Vector3Length(B);
        if (bl < 1e-4f) B = {1, 0, 0}; else B = Vector3Scale(B, 1.0f / bl);
        Vector3 Nn = Vector3CrossProduct(T, B);

        float u = (float)i / (TAIL_N - 1);
        float r = Lerpf(0.021f, 0.012f, u);
        for (int j = 0; j < TS; ++j) {
            float th = TAU_F * j / TS;
            Vector3 off = Vector3Add(Vector3Scale(B, std::cos(th) * r), Vector3Scale(Nn, std::sin(th) * r));
            Vector3 wp = Vector3Add(tailPts[i], off);
            int k = (i * TS + j) * 3;
            tailMesh.vertices[k] = wp.x; tailMesh.vertices[k + 1] = wp.y; tailMesh.vertices[k + 2] = wp.z;
        }
    }
    RefreshDynamicNormals(tailMesh, TAIL_N, TS);
}

void Player::Draw(MaterialLib& ml, bool shadowPass) {
    PoseMats pm = BuildPoseMats(*this);
    Matrix I = MatrixIdentity();

    // 1. Cheese wheel (axle along +X baked in mesh -> parts[0] face, [1] ROLLY band, [2] rind rims)
    if (shadowPass) {
        ml.DrawMeshesShadow(wheelParts[1], pm.wheel);
        ml.DrawMeshesShadow(wheelParts[2], pm.wheel);
    } else {
        ml.DrawMeshesP(wheelParts[0], M_CHEESE_FACE, pm.wheel, DrawParams::Tex(0.18f, 26.0f));
        ml.DrawMeshesP(wheelParts[1], M_CHEESE_BAND, pm.wheel, DrawParams::Tex(0.22f, 30.0f));
        DrawParams rp = DrawParams::Tex(0.16f, 24.0f);
        ml.DrawMeshesP(wheelParts[2], M_RIND, pm.wheel, rp);
    }

    // 2. Mouse body + articulated limbs (fur material, vertex-colored pink paws/inner ears/belly)
    DrawParams furP = DrawParams::FurC(CColor(255, 255, 255));
    if (shadowPass) {
        ml.DrawMeshShadow(bodyMesh, pm.body);
        ml.DrawMeshShadow(headFurMesh, pm.head);
        ml.DrawMeshShadow(earMesh, pm.earL);
        ml.DrawMeshShadow(earMesh, pm.earR);
        ml.DrawMeshShadow(upperArmMesh, pm.upperL);
        ml.DrawMeshShadow(upperArmMesh, pm.upperR);
        ml.DrawMeshShadow(foreArmMesh, pm.foreL);
        ml.DrawMeshShadow(foreArmMesh, pm.foreR);
        ml.DrawMeshShadow(thighMesh, pm.thighL);
        ml.DrawMeshShadow(thighMesh, pm.thighR);
        ml.DrawMeshShadow(shinMesh, pm.shinL);
        ml.DrawMeshShadow(shinMesh, pm.shinR);
        return;
    }

    ml.DrawMeshP(bodyMesh, M_FUR, pm.body, furP);
    ml.DrawMeshP(headFurMesh, M_FUR, pm.head, furP);
    ml.DrawMeshP(earMesh, M_FUR, pm.earL, furP);
    ml.DrawMeshP(earMesh, M_FUR, pm.earR, furP);

    // Glossy amber eyes (blink-scaled), wet nose / teeth / whiskers / blush
    ml.DrawMeshP(eyeMesh, M_SMOOTH, pm.eyeL, DrawParams::Smooth(CColor(255, 255, 255), 0.96f, 130.0f));
    ml.DrawMeshP(eyeMesh, M_SMOOTH, pm.eyeR, DrawParams::Smooth(CColor(255, 255, 255), 0.96f, 130.0f));
    DrawParams faceP = DrawParams::Smooth(CColor(255, 255, 255), 0.42f, 56.0f);
    faceP.wrap = 0.35f;
    ml.DrawMeshP(headFaceMesh, M_SMOOTH, pm.head, faceP);

    // Articulated limbs: shoulder->upperArm->elbow->foreArm, hip->thigh->knee->shin
    ml.DrawMeshP(upperArmMesh, M_FUR, pm.upperL, furP);
    ml.DrawMeshP(upperArmMesh, M_FUR, pm.upperR, furP);
    ml.DrawMeshP(foreArmMesh, M_FUR, pm.foreL, furP);
    ml.DrawMeshP(foreArmMesh, M_FUR, pm.foreR, furP);
    ml.DrawMeshP(thighMesh, M_FUR, pm.thighL, furP);
    ml.DrawMeshP(thighMesh, M_FUR, pm.thighR, furP);
    ml.DrawMeshP(shinMesh, M_FUR, pm.shinL, furP);
    ml.DrawMeshP(shinMesh, M_FUR, pm.shinR, furP);

    // 3. Red knitted neck scarf ring + gold cheese charm + dynamic Verlet 3-white-stripe scarf tail + pink tail
    DrawParams scRing = DrawParams::Tex(0.22f, 22.0f);
    scRing.wrap = 0.45f;
    ml.DrawMeshP(scarfRingMesh, M_SCARF, pm.body, scRing);
    ml.DrawMeshP(charmMesh, M_GOLD, pm.body, DrawParams::Tex(0.55f, 90.0f));

    rlDisableBackfaceCulling();
    DrawParams scP = DrawParams::Tex(0.20f, 22.0f);
    scP.wrap = 0.40f;
    ml.DrawMeshP(scarfMesh, M_SCARF, I, scP);
    DrawParams tailP = DrawParams::Smooth(Pal::TailPink, 0.25f, 28.0f);
    tailP.wrap = 0.45f;
    ml.DrawMeshP(tailMesh, M_SMOOTH, I, tailP);
    rlEnableBackfaceCulling();

    // Soft additive-free translucent bubble shield around mouse + wheel
    if (shieldCharges > 0) {
        float pulse = 1.0f + 0.04f * std::sin(curWorldTime * 5.2f);
        float r = 1.30f * pulse;
        Matrix bx = Xf({renderWheelPos.x, renderWheelPos.y + 0.62f, renderWheelPos.z}, {0, curWorldTime * 0.6f, 0}, {r * 2.0f, r * 2.0f, r * 2.0f});
        DrawParams bp = DrawParams::Smooth(CColor(110, 232, 255), 0.2f, 90.0f);
        bp.emissive = 0.85f; bp.alpha = (shieldCharges >= 2) ? 0.30f : 0.21f;
        BeginBlendMode(BLEND_ALPHA);
        rlDisableDepthMask();
        rlDisableBackfaceCulling();
        ml.DrawMeshP(shieldBubbleMesh, M_SMOOTH, bx, bp);
        rlEnableBackfaceCulling();
        rlEnableDepthMask();
        EndBlendMode();
    }

    // Hang-glider wings above shoulders (smooth unfold weight so zero snapping)
    if (gliderAnimW > 0.015f) {
        float w = Clampf(gliderAnimW, 0.0f, 1.0f);
        Matrix root = MatMulSeq(MatrixScale(0.15f + 0.85f * w, 0.3f + 0.7f * w, 0.3f + 0.7f * w),
                                MatMulSeq(MatrixRotateZ(std::sin(curWorldTime * 6.0f) * 0.04f * w),
                                          MatMulSeq(MatrixTranslate(0, 0.78f, 0.02f), pm.body)));
        DrawParams wp = DrawParams::Tex(0.25f, 40.0f);
        rlDisableBackfaceCulling();
        ml.DrawMeshesP(gliderWingParts[0], M_PAINT, root, wp);
        ml.DrawMeshesP(gliderWingParts[1], M_DARKWOOD, root, DrawParams::Tex(0.2f, 20.0f));
        rlEnableBackfaceCulling();
    }
}

void Player::DrawGearAttachments(MaterialLib& ml) {
    (void)ml;
}
