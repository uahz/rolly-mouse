#pragma once
#include "common.h"
#include "materials.h"
#include <map>
#include <string>

class MeshBuilder;

struct Platform {
    float x = 0, z = 0;
    float w = 10, d = 10;
    float top = 0;
    float thick = 0.88f;
    int stripe = 0;      // 0 yellow, 1 blue, 2 red, 3 none
    bool isDeck = false;
    int surfType = 0;    // 0 normal wood, 1 ice (low friction), 2 crumble (shakes then breaks, respawns)
    float crumbleTimer = -1.0f; // <0 intact idle; >=0 shaking countdown (breaks at 0.80s)
    float respawnTimer = 0.0f;  // >0 fallen & hidden countdown until rebuild
    float popScale = 1.0f;      // spawn pop-in animation scale (1 = full size)
    bool IsSolid() const { return surfType != 2 || respawnTimer <= 0.0f; }
};

struct Ramp {
    float x = 0;
    float z0 = 0, z1 = -10;  // z0 near/low start, z1 far end
    float w = 9.6f;
    float y0 = 0, y1 = 1.85f;
    float HeightAt(float z) const {
        float t = Clampf((z - z0) / (z1 - z0), 0.0f, 1.0f);
        return y0 + (y1 - y0) * t;
    }
};

struct SolidBox {
    float minX, maxX, minY, maxY, minZ, maxZ;
};

enum ObsType {
    OB_BOLLARD = 0,
    OB_HURDLE_YELLOW = 1,
    OB_HURDLE_BLUE = 2,
    OB_HURDLE_RED = 3,
    OB_PENDULUM = 4,     // swinging red/gold ball hammer
    OB_SPINNER = 5,      // rotating horizontal sweep bar
    OB_SLIDER = 6,       // sliding icon block
    OB_BOUNCE_PAD = 7,   // squishy cheese bounce cushion
    OB_STEAM_VENT = 8,   // periodic upward steam jet / launch pad
    OB_ROLL_CHEESE = 9,  // large rolling cheese wheel/ball moving across path
    OB_BOOST_PAD = 10,   // neon chevron acceleration pad (extra cooldown timer in extra)
    OB_SHIELD_PICKUP = 11, // shield bubble pickup (respawn cooldown in extra, available when extra<=0)
    OB_GLIDER_PICKUP = 12  // glider wing pickup (respawn cooldown in extra, available when extra<=0)
};

struct Obstacle {
    ObsType type = OB_BOLLARD;
    bool isStatic = true;
    float x = 0, y = 0, z = 0;   // base position (for bollard/hurdle y=ground)
    float w = 1, d = 1, h = 1;   // dimensions
    float radius = 0.29f;
    float phase = 0, speed = 1.0f, amp = 1.0f;
    Vector3 curPos = {0, 0, 0};  // dynamic primary position (bob center / box center)
    Vector3 prevPos = {0, 0, 0};
    Vector3 vel = {0, 0, 0};
    Vector3 pivot = {0, 0, 0};   // pendulum pivot
    float angle = 0.0f;          // spinner angle / roll rotation
    float extra = 0.0f;          // steam burst intensity 0..1

    void Step(float t, float dt);
};

struct RopeSpan {
    Vector3 a, b;   // endpoints of rope segment (at rope height)
    float groundY;  // deck height below rope
};

struct IconCrate {
    float x, y, z, s;
    int kind;      // 0 mouse on Z, cheese on X; 1 cheese on Z, mouse on X; 2 both mouse; 3 both cheese
    float yaw;
};

struct CheeseStar {
    Vector3 pos;
    bool taken = false;
    float timer = 0.0f;
};

struct StarRing {
    Vector3 pos;
    float radius = 1.35f;
    float yaw = 0.0f;
    float cooldown = 0.0f;
};

struct Checkpoint {
    Vector3 wheelPos;   // wheel center spawn position (already includes R above platform top)
    float heading = 0.0f;
    float triggerZ = 0.0f;
    float triggerHalfW = 8.0f;
};

struct ChunkRender {
    Vector3 center;
    float radius = 10.0f;
    std::vector<Mesh> parts[MAT_COUNT];
};

// ---- World campaign metadata: 8 big worlds x 4 small levels = 32 sub-levels (96 stars) ----
constexpr int CAMPAIGN_WORLD_COUNT = 8;
constexpr int CAMPAIGN_SUBS_PER_WORLD = 4;
constexpr int CAMPAIGN_TOTAL_SUBS = CAMPAIGN_WORLD_COUNT * CAMPAIGN_SUBS_PER_WORLD;
constexpr int STANDALONE_MODE_COUNT = 6; // modes 0..5 (0..3 original/remix/ring/kitchen, 4 time-attack, 5 pursuit)
struct CampaignWorldDef {
    const char* name;
    const char* subtitle;
    const char* desc;
    Color themeColor;
    float sunset;
};
struct CampaignSubDef {
    const char* name;
    const char* desc;
    float goldTime;   // star 2 target time in seconds
    int starGoal;     // star 3 target cheese stars collected
    int difficulty;   // 1..5 (and higher for worlds 5-8 signature mix)
};
extern const CampaignWorldDef CAMPAIGN_WORLDS[CAMPAIGN_WORLD_COUNT];
extern const CampaignSubDef CAMPAIGN_SUBS[CAMPAIGN_WORLD_COUNT][CAMPAIGN_SUBS_PER_WORLD];
const char* CampaignSubCode(int w, int s);

struct FixedBalloon {
    Vector3 pos;
    float scale = 1.0f;
    float yaw = 0.0f;
    Color tint = WHITE;
};

struct Level {
    int mode = 0;               // standalone 0..5 (see STANDALONE_MODE_COUNT), 4 internally for campaign track skin
    int campaignWorld = -1;     // -1 = standalone mode 0..5, 0..7 = campaign world index
    int campaignSub = 0;        // 0..3 sub-level index within world
    bool IsCampaign() const { return campaignWorld >= 0; }
    float curTime = 0.0f;
    Vector3 startPos = {0, WHEEL_R, 2.0f};
    float startHeading = 0.0f;
    float finishZ = -218.0f;
    float finishGroundY = 5.2f;
    Vector3 lightDir = {-0.55f, 0.74f, -0.38f};
    float sunset = 0.0f;

    std::vector<Platform> platforms;
    std::vector<Ramp> ramps;
    std::vector<SolidBox> solids;
    std::vector<Obstacle> obstacles;
    std::vector<RopeSpan> ropes;
    std::vector<Checkpoint> checkpoints;
    std::vector<CheeseStar> stars;
    std::vector<StarRing> rings;

    std::vector<ChunkRender> staticChunks;
    std::vector<ChunkRender> cloudChunks;
    std::vector<std::vector<Mesh>> bulbGlassMeshes; // per chunk meshes of emissive bulbs (draw with M_SMOOTH, emissive high)
    std::vector<int> bulbGlassCz;
    Mesh glowQuadMesh = {0};

    std::vector<Vector3> bulbPositions; // for warm glow halos

    // Shared dynamic meshes
    Mesh skyMesh = {0};
    std::vector<Mesh> starMeshes;
    std::vector<Mesh> ringMeshes;
    std::vector<Mesh> trophyMeshes;     // [0] rind wedge/wheel, [1] gold parts
    std::vector<Mesh> pendBallMeshes;   // red ball + arm
    std::vector<Mesh> pendFrameMeshes;  // gantry frame static? built into static or drawn with pendulum
    std::vector<Mesh> spinnerMeshes;    // rotating bar + hub
    std::vector<Mesh> sliderMeshes[4];  // box parts for sliding icon crate
    std::vector<Mesh> padMeshes;        // bounce cushion
    std::vector<Mesh> rollCheeseParts[3]; // rolling cheese parts
    Mesh steamPuffMesh = {0};

    // Batched dynamic meshes & scenic hot air balloons (lazy-initialized on GPU thread)
    MeshBatch starBatch, ringBatch, glowBatch, balloonBatch, basketBatch;
    Mesh balloonEnvMesh = {0};
    Mesh balloonBasketMesh = {0};
    bool balloonMeshesReady = false;

    // New v3.2 mechanic dynamic meshes & fixed scenic balloon placements
    std::vector<Mesh> crumbleDeckMeshes;  // [0] plank slab w/ cracks, [1] dark skirt, [2] red hazard rim
    std::vector<Mesh> boostPadMeshes;     // [0] pad base + side rails, [1] neon chevron arrows (M_SMOOTH)
    std::vector<Mesh> shieldPickupMeshes; // [0] floating shield crystal drawn with M_SMOOTH
    std::vector<Mesh> gliderPickupMeshes; // [0] wing glider pickup drawn with M_SMOOTH
    std::vector<FixedBalloon> fixedBalloons; // precomputed once per Build — never animated/jittered!
    std::vector<std::pair<int, Vector3>> mechEvents; // level->gameplay mech events: 1=break, 2=rebuild, 3=shake-start

    void Build(int modeId, int campaignW = -1, int campaignSub = 0);
    void BuildCampaignTrack(int world, int sub, std::map<int, MeshBuilder>& builders);
    void Unload();
    void ResetCollectibles();
    void ResetMechanics();
    void GenerateFixedBalloons();
    void Update(float t, float dt);

    // Draw static chunks, clouds, sky (separate phases)
    void DrawStatic(MaterialLib& ml, Vector3 focusPos);
    void DrawClouds(MaterialLib& ml, Vector3 camPos);
    void DrawDynamicProps(MaterialLib& ml, Vector3 focusPos, float t, bool shadowPass, Camera3D cam);

    Vector3 GetTrophyPos() const { return Vector3{0, finishGroundY + 2.2f, finishZ - 9.0f}; }
};

// Builds the 3-part ROLLY cheese wheel (parts[0]=M_CHEESE_FACE, [1]=M_CHEESE_BAND, [2]=M_RIND) centered at origin with axle along X.
void BuildCheeseWheelMeshes(float radiusScale, std::vector<Mesh> outParts[3]);
