#pragma once
#include "common.h"
#include "textures.h"
#include "mesh_builder.h"

enum MatId {
    M_PLANK = 0,      // wood planks
    M_DARKWOOD,       // dark brown wood beams / posts
    M_PAINT_RED,      // red chipped paint
    M_PAINT,          // weathered paint (tintable)
    M_RIND,           // golden cheese rind grain
    M_CHEESE_FACE,    // cheese end face
    M_CHEESE_BAND,    // ROLLY label band
    M_ICONS,          // icon atlas
    M_ROPE,           // hemp rope
    M_SCARF,          // red scarf tail knit
    M_SMOOTH,         // smooth surface (white tex; color via uColor/vertexColor)
    M_GOLD,           // metallic gold/brass
    M_FUR,            // plush fur velvet shader
    M_CLOUD,          // cloud puffs
    M_SKY,            // sky dome
    M_GLOW,           // unlit glow sprite (texture alpha)
    MAT_COUNT
};

struct DrawParams {
    Color color = CColor(255, 255, 255);
    float spec = 0.35f;
    float shininess = 32.0f;
    float wrap = 0.0f;
    float metal = 0.0f;
    float fur = 0.0f;
    float cloud = 0.0f;
    float emissive = 0.0f;
    float sky = 0.0f;
    float alpha = 1.0f;
    float bump = -1.0f;      // <0 -> material default bump strength; 0 disables normal map

    static DrawParams Smooth(Color c, float spec = 0.45f, float shin = 36.0f) {
        DrawParams p; p.color = c; p.spec = spec; p.shininess = shin; p.bump = 0.0f; return p;
    }
    static DrawParams Tex(float spec = 0.25f, float shin = 24.0f) {
        DrawParams p; p.spec = spec; p.shininess = shin; return p;
    }
    static DrawParams FurC(Color c) {
        DrawParams p; p.color = c; p.spec = 0.06f; p.shininess = 12.0f; p.wrap = 0.72f; p.fur = 1.0f; return p;
    }
};

// 6-plane Gribb-Hartmann view frustum for fast object culling
struct Frustum {
    float planes[6][4];
    bool valid = false;

    void FromMatrix(Matrix m);
    bool Sphere(Vector3 c, float r) const {
        if (!valid) return true;
        for (int i = 0; i < 6; ++i) {
            if (planes[i][0] * c.x + planes[i][1] * c.y + planes[i][2] * c.z + planes[i][3] < -r) return false;
        }
        return true;
    }
};

struct MaterialLib {
    Shader mainShader = {0};
    Shader depthShader = {0};
    Material mats[MAT_COUNT];
    Material depthMat = {0};

    // Uniform locations for mainShader
    int locColor = -1, locSpec = -1, locShin = -1, locWrap = -1, locMetal = -1;
    int locFur = -1, locCloud = -1, locEmissive = -1, locSky = -1, locAlpha = -1;
    int locLightDir = -1, locViewPos = -1, locLightVP = -1, locShadowMap = -1, locTime = -1, locSunset = -1;
    int locMatModel = -1, locMatNormal = -1;
    int locNormalMap = -1, locBumpStrength = -1, locShadowTexel = -1, locShadowStrength = -1;
    float shadowStrength = 1.0f;
    bool flatNormalsOnly = false;   // disable normal maps in selftest (no InitGraphics)

    Texture2D normalTex[MAT_COUNT] = {};
    float defaultBump[MAT_COUNT] = {};

    Frustum mainFrustum, shadowFrustum;
    const Frustum* activeFrustum = &mainFrustum;
    bool cullingEnabled = true;
    static bool s_frustumOrderChecked;
    static bool s_mulViewFirst;

    // Shadow FBO
    RenderTexture2D shadowFbo = {0};
    int shadowRes = 2048;
    mutable int statDraws = 0;
    mutable long long statTris = 0;
    mutable int statSetParams = 0;
    void ResetStats() const { statDraws = 0; statTris = 0; statSetParams = 0; }

    void Init(int shadowResolution = 2048);
    void BindTextures(TexLib& tx);
    void Unload();
    void SetFrameUniforms(Vector3 viewPos, Vector3 lightDir, Matrix lightVP, float time, float sunset = 0.0f);
    void BindShadowTex();
    void UnbindShadowTex();

    void UpdateFrustumFromCurrentCamera(Frustum& out) const;
    void UseMainFrustum() { activeFrustum = &mainFrustum; }
    void UseShadowFrustum() { activeFrustum = &shadowFrustum; }
    bool SphereVisible(Vector3 c, float r) const { return !cullingEnabled || activeFrustum->Sphere(c, r); }

    void SetParams(int matId, const DrawParams& p);
    void DrawMeshP(Mesh m, int matId, Matrix xf, const DrawParams& p);
    void DrawMeshesP(const std::vector<Mesh>& ms, int matId, Matrix xf, const DrawParams& p);
    void DrawMeshShadow(Mesh m, Matrix xf);
    void DrawMeshesShadow(const std::vector<Mesh>& ms, Matrix xf);
};

// CPU vertex-batch accumulator to merge hundreds of small dynamic draws into 1-2 draw calls.
// Expands source meshes into non-indexed triangles; sequentially indexed uint16 GPU mesh (<=60000 verts).
struct MeshBatch {
    Mesh mesh = {0};
    static constexpr int CAP_VERTS = 60000;
    int vertCount = 0;
    std::vector<float> pos, nrm, uv;
    std::vector<unsigned char> col;

    void Init();
    void Unload();
    void Clear() { vertCount = 0; pos.clear(); nrm.clear(); uv.clear(); col.clear(); }
    bool TryAdd(const Mesh& m, Matrix xf, Color tint = CColor(255, 255, 255));
    void Flush(MaterialLib& ml, int matId, const DrawParams& p);
};

RenderTexture2D CreateDepthFbo(int width, int height);
