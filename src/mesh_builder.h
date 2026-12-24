#pragma once
#include "common.h"

inline Matrix MatMulSeq(Matrix first, Matrix second) { return MatrixMultiply(first, second); } // apply first, then second

inline Matrix Xf(Vector3 pos = {0, 0, 0}, Vector3 eulerRad = {0, 0, 0}, Vector3 scl = {1, 1, 1}, Matrix parent = MatrixIdentity()) {
    Matrix m = MatrixScale(scl.x, scl.y, scl.z);
    m = MatMulSeq(m, MatrixRotateX(eulerRad.x));
    m = MatMulSeq(m, MatrixRotateY(eulerRad.y));
    m = MatMulSeq(m, MatrixRotateZ(eulerRad.z));
    m = MatMulSeq(m, MatrixTranslate(pos.x, pos.y, pos.z));
    m = MatMulSeq(m, parent);
    return m;
}

enum BoxGrain { GRAIN_Y = 0, GRAIN_X = 1, GRAIN_Z = 2 };

struct MeshBuilder {
    std::vector<float> v;      // x,y,z
    std::vector<float> n;      // nx,ny,nz
    std::vector<float> uv;     // u,v
    std::vector<unsigned char> col; // r,g,b,a
    std::vector<uint32_t> idx;

    size_t VertCount() const { return v.size() / 3; }

    uint32_t AddVert(Vector3 p, Vector3 nn, float u, float vv, Color c) {
        uint32_t i = (uint32_t)(v.size() / 3);
        v.push_back(p.x); v.push_back(p.y); v.push_back(p.z);
        n.push_back(nn.x); n.push_back(nn.y); n.push_back(nn.z);
        uv.push_back(u); uv.push_back(vv);
        col.push_back(c.r); col.push_back(c.g); col.push_back(c.b); col.push_back(c.a);
        return i;
    }

    void PushTriIdx(uint32_t a, uint32_t b, uint32_t c) {
        // Ensure winding (b-a)x(c-a) agrees with stored normal at a (avoids all inverted-face bugs)
        Vector3 p0 = {v[a*3], v[a*3+1], v[a*3+2]};
        Vector3 p1 = {v[b*3], v[b*3+1], v[b*3+2]};
        Vector3 p2 = {v[c*3], v[c*3+1], v[c*3+2]};
        Vector3 cr = Vector3CrossProduct(Vector3Subtract(p1, p0), Vector3Subtract(p2, p0));
        Vector3 nn = {n[a*3], n[a*3+1], n[a*3+2]};
        if (Vector3DotProduct(cr, nn) < 0.0f) std::swap(b, c);
        idx.push_back(a); idx.push_back(b); idx.push_back(c);
    }

    // Generic quad with 4 explicit world positions & outward normals & UVs & per-vertex colors
    void AddQuadExplicit(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3,
                         Vector3 n0, Vector3 n1, Vector3 n2, Vector3 n3,
                         Vector2 t0, Vector2 t1, Vector2 t2, Vector2 t3,
                         Color c0, Color c1, Color c2, Color c3) {
        uint32_t a = AddVert(p0, n0, t0.x, t0.y, c0);
        uint32_t b = AddVert(p1, n1, t1.x, t1.y, c1);
        uint32_t c = AddVert(p2, n2, t2.x, t2.y, c2);
        uint32_t d = AddVert(p3, n3, t3.x, t3.y, c3);
        PushTriIdx(a, b, c); PushTriIdx(a, c, d);
    }

    // Box centered at local origin with size (sx,sy,sz); UV k = repeats per meter (grain along U)
    void AddBox(Vector3 size, Matrix xf, Color col, BoxGrain grain = GRAIN_Z, float kU = 0.125f, float kV = 0.125f, Color topTint = {0,0,0,0});

    // Cylinder / frustum along local Y from y=0 to y=h
    void AddCylinderY(float botR, float topR, float h, int segs, Matrix xf, Color sideCol, float uRepeat = 1.0f,
                      bool capTop = true, bool capBot = true, Color capCol = {0,0,0,0});

    // Lathe profile (r, y) around Y axis
    void AddRevolveY(const std::vector<Vector2>& profile, int segs, Matrix xf, Color col, bool closedProfile, float uRepeat = 1.0f, bool verticalU = false);

    // Torus in XZ plane around Y axis, center at local origin
    void AddTorus(float R, float r, int segU, int segV, Matrix xf, Color col);

    // Ellipsoid centered at local origin
    void AddSphere(Vector3 radii, int segU, int segV, Matrix xf, Color col, Color botCol = {0,0,0,0});

    // Smooth tube along polyline points with parallel-transport frames
    void AddTube(const std::vector<Vector3>& pts, float r0, float r1, int radialSegs, Matrix xf, Color col, float uRepeatPerMeter = 4.0f, bool capEnds = true);

    // Capsule along segment from A to B (rounded ends)
    void AddCapsule(Vector3 a, Vector3 b, float ra, float rb, int segs, Matrix xf, Color col);

    // Wedge / slope slab mesh: rectangular span [x0..x1]x[z0..z1], top from yTopZ0 at z0 to yTopZ1 at z1.
    // Bottom follows yBase at z0 and yBaseZ1 at z1 (defaults to yBase when omitted -> constant-thickness slope slab).
    // All face normals are outward; upN.y is always positive for non-vertical slopes.
    void AddRampSolid(float x0, float x1, float z0, float z1, float yBase, float yTopZ0, float yTopZ1, Matrix xf, Color topCol, Color sideCol, float kU = 0.125f, float kV = 0.125f, float yBaseZ1 = -1e9f);

    // Upload all geometry as a list of Meshes (splits into <=60000 vertex chunks safely)
    std::vector<Mesh> BuildMeshes() const;

    // Convenience: build one mesh (assumes reasonable vertex count, splits if needed by caller)
    Mesh BuildOne() const;
};
