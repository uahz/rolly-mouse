#include "materials.h"
#include "shaders_src.h"
#include <cstring>
#include <cmath>

bool MaterialLib::s_frustumOrderChecked = false;
bool MaterialLib::s_mulViewFirst = true;

void Frustum::FromMatrix(Matrix m) {
    const float* e = &m.m0; // memory: {m0,m4,m8,m12, m1,m5,m9,m13, ...} => e[r*4 + c] is (row r, col c)
    auto row = [&](int r, float* out4) {
        out4[0] = e[r * 4 + 0]; out4[1] = e[r * 4 + 1];
        out4[2] = e[r * 4 + 2]; out4[3] = e[r * 4 + 3];
    };
    float r0[4], r1[4], r2[4], r3[4];
    row(0, r0); row(1, r1); row(2, r2); row(3, r3);
    float* P = &planes[0][0];
    auto setP = [&](int idx, const float a[4], const float b[4], float s) {
        float nx = a[0] + s * b[0], ny = a[1] + s * b[1], nz = a[2] + s * b[2], d = a[3] + s * b[3];
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-8f) len = 1.0f;
        planes[idx][0] = nx / len; planes[idx][1] = ny / len;
        planes[idx][2] = nz / len; planes[idx][3] = d / len;
    };
    (void)P;
    setP(0, r3, r0, +1.0f); // left
    setP(1, r3, r0, -1.0f); // right
    setP(2, r3, r1, +1.0f); // bottom
    setP(3, r3, r1, -1.0f); // top
    setP(4, r3, r2, +1.0f); // near
    setP(5, r3, r2, -1.0f); // far
    valid = true;
}

void MaterialLib::UpdateFrustumFromCurrentCamera(Frustum& out) const {
    // Column-vector OpenGL clip = P * V * pos. Empirically verified with raymath MatrixMultiply
    // on NVIDIA GL, Intel UHD and Mesa llvmpipe: MatrixMultiply(V, P) produces clip = P*V*pos.
    Matrix V = rlGetMatrixModelview();
    Matrix P = rlGetMatrixProjection();
    out.FromMatrix(MatrixMultiply(V, P));
}

RenderTexture2D CreateDepthFbo(int width, int height) {
    RenderTexture2D target = {0};
    target.id = rlLoadFramebuffer();
    target.texture.width = width;
    target.texture.height = height;
    target.texture.mipmaps = 1;
    if (target.id > 0) {
        rlEnableFramebuffer(target.id);
        target.depth.id = rlLoadTextureDepth(width, height, false);
        target.depth.width = width;
        target.depth.height = height;
        target.depth.format = 19;
        target.depth.mipmaps = 1;
        rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        if (!rlFramebufferComplete(target.id)) {
            TRACELOG(LOG_WARNING, "Shadow depth FBO incomplete!");
        }
        rlDisableFramebuffer();
        rlTextureParameters(target.depth.id, 0x2802, 0x812F); // GL_TEXTURE_WRAP_S = GL_CLAMP_TO_EDGE
        rlTextureParameters(target.depth.id, 0x2803, 0x812F); // GL_TEXTURE_WRAP_T = GL_CLAMP_TO_EDGE
    }
    return target;
}

void MaterialLib::Init(int shadowResolution) {
    shadowRes = shadowResolution;
    mainShader = LoadShaderFromMemory(MAIN_VS_SRC, MAIN_FS_SRC);
    depthShader = LoadShaderFromMemory(DEPTH_VS_SRC, DEPTH_FS_SRC);

    mainShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(mainShader, "mvp");
    mainShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(mainShader, "matModel");
    mainShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(mainShader, "matNormal");
    mainShader.locs[SHADER_LOC_MATRIX_VIEW] = GetShaderLocation(mainShader, "matView");
    mainShader.locs[SHADER_LOC_MATRIX_PROJECTION] = GetShaderLocation(mainShader, "matProjection");
    mainShader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(mainShader, "viewPos");
    mainShader.locs[SHADER_LOC_MAP_ALBEDO] = GetShaderLocation(mainShader, "texture0");
    mainShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(mainShader, "colDiffuse");
    mainShader.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocation(mainShader, "vertexPosition");
    mainShader.locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocation(mainShader, "vertexTexCoord");
    mainShader.locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocation(mainShader, "vertexNormal");
    mainShader.locs[SHADER_LOC_VERTEX_COLOR] = GetShaderLocation(mainShader, "vertexColor");

    depthShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(depthShader, "mvp");
    depthShader.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocation(depthShader, "vertexPosition");
    depthShader.locs[SHADER_LOC_MATRIX_MODEL] = -1;
    depthShader.locs[SHADER_LOC_MATRIX_NORMAL] = -1;
    depthShader.locs[SHADER_LOC_MATRIX_VIEW] = -1;
    depthShader.locs[SHADER_LOC_MATRIX_PROJECTION] = -1;

    locColor = GetShaderLocation(mainShader, "uColor");
    locSpec = GetShaderLocation(mainShader, "uSpec");
    locShin = GetShaderLocation(mainShader, "uShininess");
    locWrap = GetShaderLocation(mainShader, "uWrap");
    locMetal = GetShaderLocation(mainShader, "uMetal");
    locFur = GetShaderLocation(mainShader, "uFur");
    locCloud = GetShaderLocation(mainShader, "uCloud");
    locEmissive = GetShaderLocation(mainShader, "uEmissive");
    locSky = GetShaderLocation(mainShader, "uSkyMode");
    locAlpha = GetShaderLocation(mainShader, "uAlpha");
    locLightDir = GetShaderLocation(mainShader, "lightDir");
    locViewPos = GetShaderLocation(mainShader, "viewPos");
    locLightVP = GetShaderLocation(mainShader, "lightVP");
    locShadowMap = GetShaderLocation(mainShader, "shadowMap");
    locTime = GetShaderLocation(mainShader, "uTime");
    locSunset = GetShaderLocation(mainShader, "uSunset");
    locNormalMap = GetShaderLocation(mainShader, "uNormalMap");
    locBumpStrength = GetShaderLocation(mainShader, "uBumpStrength");
    locShadowTexel = GetShaderLocation(mainShader, "uShadowTexel");
    locShadowStrength = GetShaderLocation(mainShader, "uShadowStrength");

    // Permanently bind shadowMap sampler to slot 10 and uNormalMap sampler to slot 9
    rlEnableShader(mainShader.id);
    int slot10 = 10, slot9 = 9;
    rlSetUniform(locShadowMap, &slot10, SHADER_UNIFORM_INT, 1);
    rlSetUniform(locNormalMap, &slot9, SHADER_UNIFORM_INT, 1);
    rlDisableShader();

    for (int i = 0; i < MAT_COUNT; ++i) {
        mats[i] = LoadMaterialDefault();
        mats[i].shader = mainShader;
        // Only let DrawMesh bind diffuse albedo on slot 0; never touch other texture slots
        for (int m = 1; m < 12; ++m) mats[i].shader.locs[SHADER_LOC_MAP_ALBEDO + m] = -1;
        mats[i].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
        normalTex[i] = {0};
        defaultBump[i] = 0.0f;
    }
    depthMat = LoadMaterialDefault();
    depthMat.shader = depthShader;

    shadowFbo = CreateDepthFbo(shadowRes, shadowRes);
}

void MaterialLib::BindTextures(TexLib& tx) {
    SetMaterialTexture(&mats[M_PLANK], MATERIAL_MAP_DIFFUSE, tx.plank);
    SetMaterialTexture(&mats[M_DARKWOOD], MATERIAL_MAP_DIFFUSE, tx.darkWood);
    SetMaterialTexture(&mats[M_PAINT_RED], MATERIAL_MAP_DIFFUSE, tx.paintRed);
    SetMaterialTexture(&mats[M_PAINT], MATERIAL_MAP_DIFFUSE, tx.paint);
    SetMaterialTexture(&mats[M_RIND], MATERIAL_MAP_DIFFUSE, tx.rind);
    SetMaterialTexture(&mats[M_CHEESE_FACE], MATERIAL_MAP_DIFFUSE, tx.cheeseFace);
    SetMaterialTexture(&mats[M_CHEESE_BAND], MATERIAL_MAP_DIFFUSE, tx.cheeseBand);
    SetMaterialTexture(&mats[M_ICONS], MATERIAL_MAP_DIFFUSE, tx.iconAtlas);
    SetMaterialTexture(&mats[M_ROPE], MATERIAL_MAP_DIFFUSE, tx.rope);
    SetMaterialTexture(&mats[M_SCARF], MATERIAL_MAP_DIFFUSE, tx.scarf);
    SetMaterialTexture(&mats[M_SMOOTH], MATERIAL_MAP_DIFFUSE, tx.white);
    SetMaterialTexture(&mats[M_GOLD], MATERIAL_MAP_DIFFUSE, tx.white);
    SetMaterialTexture(&mats[M_FUR], MATERIAL_MAP_DIFFUSE, tx.fur);
    SetMaterialTexture(&mats[M_CLOUD], MATERIAL_MAP_DIFFUSE, tx.white);
    SetMaterialTexture(&mats[M_SKY], MATERIAL_MAP_DIFFUSE, tx.white);
    SetMaterialTexture(&mats[M_GLOW], MATERIAL_MAP_DIFFUSE, tx.glow);
    SetMaterialTexture(&depthMat, MATERIAL_MAP_DIFFUSE, tx.white);

    for (int i = 0; i < MAT_COUNT; ++i) normalTex[i] = tx.white;
    normalTex[M_PLANK] = tx.plankN;        defaultBump[M_PLANK] = 0.68f;
    normalTex[M_DARKWOOD] = tx.plankN;     defaultBump[M_DARKWOOD] = 0.60f;
    normalTex[M_RIND] = tx.rindN;          defaultBump[M_RIND] = 0.28f;
    normalTex[M_CHEESE_FACE] = tx.cheeseFaceN; defaultBump[M_CHEESE_FACE] = 0.75f;
    normalTex[M_CHEESE_BAND] = tx.cheeseBandN; defaultBump[M_CHEESE_BAND] = 0.38f;
    normalTex[M_ICONS] = tx.iconN;         defaultBump[M_ICONS] = 0.85f;
    normalTex[M_FUR] = tx.furN;            defaultBump[M_FUR] = 0.20f;
}

void MaterialLib::Unload() {
    if (shadowFbo.id > 0) {
        rlUnloadFramebuffer(shadowFbo.id);
        shadowFbo.id = 0;
    }
    for (int i = 0; i < MAT_COUNT; ++i) {
        if (mats[i].maps) MemFree(mats[i].maps);
        mats[i].maps = (MaterialMap*)0;
    }
    if (depthMat.maps) MemFree(depthMat.maps);
    depthMat.maps = (MaterialMap*)0;
    UnloadShader(mainShader);
    UnloadShader(depthShader);
}

void MaterialLib::SetFrameUniforms(Vector3 viewPos, Vector3 lightDir, Matrix lightVP, float time, float sunset) {
    Vector3 ld = Vector3Normalize(lightDir);
    float st = 1.0f / (float)shadowRes;
    rlEnableShader(mainShader.id);
    rlSetUniform(locLightDir, &ld, SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(locViewPos, &viewPos, SHADER_UNIFORM_VEC3, 1);
    rlSetUniformMatrix(locLightVP, lightVP);
    rlSetUniform(locTime, &time, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locSunset, &sunset, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locShadowTexel, &st, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locShadowStrength, &shadowStrength, SHADER_UNIFORM_FLOAT, 1);
    rlDisableShader();
}

void MaterialLib::BindShadowTex() {
    rlActiveTextureSlot(10);
    rlEnableTexture(shadowFbo.depth.id);
    rlActiveTextureSlot(0);
}

void MaterialLib::UnbindShadowTex() {
    rlActiveTextureSlot(10);
    rlDisableTexture();
    rlActiveTextureSlot(9);
    rlDisableTexture();
    rlActiveTextureSlot(0);
}

void MaterialLib::SetParams(int matId, const DrawParams& p) {
    statSetParams++;
    mats[matId].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    Vector4 c = {p.color.r / 255.0f, p.color.g / 255.0f, p.color.b / 255.0f, 1.0f};
    float alpha = p.alpha;
    float bump = (p.bump >= 0.0f) ? p.bump : defaultBump[matId];
    if (flatNormalsOnly || matId == M_SKY || matId == M_GLOW || matId == M_CLOUD) bump = 0.0f;
    rlEnableShader(mainShader.id);
    rlSetUniform(locColor, &c, SHADER_UNIFORM_VEC4, 1);
    rlSetUniform(locSpec, &p.spec, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locShin, &p.shininess, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locWrap, &p.wrap, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locMetal, &p.metal, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locFur, &p.fur, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locCloud, &p.cloud, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locEmissive, &p.emissive, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locSky, &p.sky, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locAlpha, &alpha, SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(locBumpStrength, &bump, SHADER_UNIFORM_FLOAT, 1);
    if (bump > 0.001f && normalTex[matId].id > 0) {
        rlActiveTextureSlot(9);
        rlEnableTexture(normalTex[matId].id);
        rlActiveTextureSlot(0);
    }
}

void MaterialLib::DrawMeshP(Mesh m, int matId, Matrix xf, const DrawParams& p) {
    if (m.vaoId == 0) return;
    statDraws++; statTris += m.triangleCount;
    mats[matId].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    SetParams(matId, p);
    DrawMesh(m, mats[matId], xf);
}

void MaterialLib::DrawMeshesP(const std::vector<Mesh>& ms, int matId, Matrix xf, const DrawParams& p) {
    for (auto& m : ms) if (m.vaoId != 0) { statDraws++; statTris += m.triangleCount; }
    if (ms.empty()) return;
    SetParams(matId, p);
    for (auto& m : ms) if (m.vaoId != 0) DrawMesh(m, mats[matId], xf);
}

void MaterialLib::DrawMeshShadow(Mesh m, Matrix xf) {
    if (m.vaoId != 0) { statDraws++; statTris += m.triangleCount; }
    if (m.vaoId == 0) return;
    DrawMesh(m, depthMat, xf);
}

void MaterialLib::DrawMeshesShadow(const std::vector<Mesh>& ms, Matrix xf) {
    for (auto& m : ms) if (m.vaoId != 0) { statDraws++; statTris += m.triangleCount; }
    for (auto& m : ms) if (m.vaoId != 0) DrawMesh(m, depthMat, xf);
}

void MeshBatch::Init() {
    if (mesh.vaoId != 0) return;
    memset(&mesh, 0, sizeof(Mesh));
    mesh.vertexCount = CAP_VERTS;
    mesh.triangleCount = CAP_VERTS / 3;
    mesh.vertices = (float*)MemAlloc(sizeof(float) * 3 * CAP_VERTS);
    mesh.normals = (float*)MemAlloc(sizeof(float) * 3 * CAP_VERTS);
    mesh.texcoords = (float*)MemAlloc(sizeof(float) * 2 * CAP_VERTS);
    mesh.colors = (unsigned char*)MemAlloc(sizeof(unsigned char) * 4 * CAP_VERTS);
    mesh.indices = (unsigned short*)MemAlloc(sizeof(unsigned short) * CAP_VERTS);
    for (int i = 0; i < CAP_VERTS; ++i) {
        mesh.vertices[i * 3 + 1] = -1000.0f;
        mesh.normals[i * 3 + 1] = 1.0f;
        mesh.colors[i * 4] = 255; mesh.colors[i * 4 + 1] = 255; mesh.colors[i * 4 + 2] = 255; mesh.colors[i * 4 + 3] = 255;
        mesh.indices[i] = (unsigned short)i;
    }
    UploadMesh(&mesh, true);
    pos.reserve(CAP_VERTS * 3);
    nrm.reserve(CAP_VERTS * 3);
    uv.reserve(CAP_VERTS * 2);
    col.reserve(CAP_VERTS * 4);
}

void MeshBatch::Unload() {
    if (mesh.vaoId != 0 || mesh.vertices != nullptr) UnloadMesh(mesh);
    memset(&mesh, 0, sizeof(Mesh));
    vertCount = 0;
    pos.clear(); nrm.clear(); uv.clear(); col.clear();
}

bool MeshBatch::TryAdd(const Mesh& m, Matrix xf, Color tint) {
    if (m.vertexCount <= 0 || m.vertices == nullptr) return true;
    int triIdxCount = m.indices ? (m.triangleCount * 3) : m.vertexCount;
    int need = triIdxCount; // expanded vertices
    if (vertCount + need > CAP_VERTS) return false;
    Vector3 originW = Vector3Transform({0, 0, 0}, xf);
    for (int k = 0; k < triIdxCount; ++k) {
        int vi = m.indices ? (int)m.indices[k] : k;
        if (vi < 0 || vi >= m.vertexCount) continue;
        const float* vp = &m.vertices[vi * 3];
        Vector3 wp = Vector3Transform({vp[0], vp[1], vp[2]}, xf);
        pos.push_back(wp.x); pos.push_back(wp.y); pos.push_back(wp.z);
        if (m.normals) {
            const float* vn = &m.normals[vi * 3];
            Vector3 wn = Vector3Subtract(Vector3Transform({vn[0], vn[1], vn[2]}, xf), originW);
            wn = Vector3Normalize(wn);
            nrm.push_back(wn.x); nrm.push_back(wn.y); nrm.push_back(wn.z);
        } else {
            nrm.push_back(0); nrm.push_back(1); nrm.push_back(0);
        }
        if (m.texcoords) {
            uv.push_back(m.texcoords[vi * 2]); uv.push_back(m.texcoords[vi * 2 + 1]);
        } else {
            uv.push_back(0.0f); uv.push_back(0.0f);
        }
        if (m.colors) {
            const unsigned char* vc = &m.colors[vi * 4];
            col.push_back((unsigned char)(vc[0] * tint.r / 255));
            col.push_back((unsigned char)(vc[1] * tint.g / 255));
            col.push_back((unsigned char)(vc[2] * tint.b / 255));
            col.push_back((unsigned char)(vc[3] * tint.a / 255));
        } else {
            col.push_back(tint.r); col.push_back(tint.g); col.push_back(tint.b); col.push_back(tint.a);
        }
    }
    vertCount = (int)(pos.size() / 3);
    return true;
}

void MeshBatch::Flush(MaterialLib& ml, int matId, const DrawParams& p) {
    if (vertCount <= 0) { Clear(); return; }
    Init();
    UpdateMeshBuffer(mesh, 0, pos.data(), (int)(pos.size() * sizeof(float)), 0);
    UpdateMeshBuffer(mesh, 1, uv.data(), (int)(uv.size() * sizeof(float)), 0);
    UpdateMeshBuffer(mesh, 2, nrm.data(), (int)(nrm.size() * sizeof(float)), 0);
    UpdateMeshBuffer(mesh, 3, col.data(), (int)(col.size() * sizeof(unsigned char)), 0);
    int savedTri = mesh.triangleCount, savedVert = mesh.vertexCount;
    mesh.triangleCount = vertCount / 3;
    mesh.vertexCount = vertCount;
    ml.DrawMeshP(mesh, matId, MatrixIdentity(), p);
    mesh.triangleCount = savedTri;
    mesh.vertexCount = savedVert;
    Clear();
}
