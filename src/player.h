#pragma once
#include "common.h"
#include "level.h"

enum GameEventType {
    EV_JUMP = 0,
    EV_LAND,
    EV_BUMP,
    EV_FALL_OFF,
    EV_CLIMB,
    EV_STAR,
    EV_RING,
    EV_CHECKPOINT,
    EV_WIN,
    EV_BOUNCE_PAD,
    EV_DASH,
    EV_RESPAWN,
    EV_PERFECT_LAND,
    EV_SHIELD_PICKUP,   // picked up bubble shield charge (value = new charges)
    EV_SHIELD_ABSORB,   // shield absorbed an impact/fall (value = remaining charges)
    EV_GLIDER_PICKUP,   // picked up glider wing (value = gliderFuel)
    EV_BOOST_PAD        // crossed neon acceleration pad (value = boost strength)
};

struct EventMsg {
    GameEventType type;
    Vector3 pos;
    float value = 0.0f;
};

struct PlayerInput {
    bool w = false, s = false, a = false, d = false;
    bool sPressed = false;
    bool spaceHeld = false;
    bool spacePressedEdge = false;
    bool spaceReleasedEdge = false;
    float releasedHoldSec = 0.0f;
    bool dashPressed = false;
    bool interactPressed = false;
    bool resetPressed = false;
    bool trickPressed = false;      // Q / Left Mouse: mid-air backflip stunt
    bool rushPressed = false;       // F: Cheese Rush when meter full
};

struct ColBox {
    float minX, maxX, minY, maxY, minZ, maxZ;
    float edgeTol = 0.32f; // horizontal overhang tolerance for standing on top
    bool isBarTop = false;
};

struct Player {
    // --- Physical state (fixed 120Hz step) ---
    Vector3 pos = {0, WHEEL_R, 2.0f};        // wheel center
    Vector3 prevPos = {0, WHEEL_R, 2.0f};
    Vector3 vel = {0, 0, 0};
    float heading = 0.0f;
    float prevHeading = 0.0f;
    bool onGround = false;
    float groundY = 0.0f;
    float lastGroundRefY = 0.0f; // last grounded surface Y for relative fall respawn

    enum State { RIDE = 0, FOOT = 1, CLIMB = 2 };
    State state = RIDE;

    // Mouse on foot
    Vector3 footPos = {0, 0, 2.0f};
    Vector3 prevFootPos = {0, 0, 2.0f};
    Vector3 footVel = {0, 0, 0};
    float footHeading = 0.0f, prevFootHeading = 0.0f;
    bool footOnGround = false;

    // Free wheel when mouse is off it
    Vector3 freeWheelPos = {0, WHEEL_R, 2.0f}, prevFreeWheelPos = {0, WHEEL_R, 2.0f};
    Vector3 freeWheelVel = {0, 0, 0};
    Matrix freeWheelRot = MatrixIdentity(), prevFreeWheelRot = MatrixIdentity();

    // Climb
    float climbT = 0.0f, climbDur = 0.55f;
    Vector3 climbFrom = {0, 0, 0}, climbAnchor = {0, WHEEL_R, 0};
    float climbStartHeading = 0.0f;

    // Timers
    float coyoteTimer = 0.0f;
    float timeSinceJump = 10.0f;
    float footCoyoteTimer = 0.0f;
    float bumpSoundCooldown = 0.0f;
    float climbCooldown = 0.0f;
    float curWorldTime = 0.0f;

    // Charge & jump zero-latency queue
    bool charging = false;
    float chargeHold = 0.0f;
    bool hasPendingJump = false;
    float pendingJumpPower = 0.0f;
    int queuedAtStep = 0;
    int totalSteps = 0;
    int lastJumpLatencySteps = -1;   // 0 means executed on very first physics substep after release
    float lastJumpPowerUsed = 0.0f;

    // Abilities
    bool airDashAvailable = false;
    float dashTimer = 0.0f;
    Vector3 dashDir = {0, 0, -1};
    float dashCooldown = 0.0f;

    // Original abilities: Air Backflip Stunt & Cheese Rush frenzy
    float rushMeter = 0.0f;         // 0..100, filled by cheese stars
    float rushTimer = 0.0f;         // >0 while Cheese Rush active
    bool trickActive = false;
    float trickTimer = 0.0f;
    float trickAngle = 0.0f;        // radians 0..2pi smooth backflip
    int tricksDone = 0;
    static constexpr float TRICK_DUR = 0.58f;

    // S turn-around-and-run-back state
    bool sTurnActive = false;
    float sTurnT = 0.0f, sTurnFrom = 0.0f;
    float sTurnDir = 1.0f;

    // Stats & progression
    int falls = 0, jumps = 0, bumps = 0, starsCollected = 0, ringsPassed = 0, dashesUsed = 0;
    int lastCheckpointIdx = 0;
    bool finished = false;
    bool assistStability = true;

    // Self-test audit metrics
    float maxPenetrationObserved = 0.0f;

    // --- Animation / visual springs (stepped per render frame with analytic integration) ---
    Spring1D sSquash, sBrake, sChargeSink;
    Spring1D sAirW, sFootW, sClimbW, sChargeW, sSpeed;
    Spring1D sArmPitchL, sArmPitchR, sArmOutL, sArmOutR;
    Spring1D sLegPitchL, sLegPitchR, sBodyPitch, sBodyLean, sHeadYaw, sHeadPitch, sEarWiggle;
    Spring1D sElbowL, sElbowR, sKneeL, sKneeR, sSpreadL, sSpreadR;
    float wobbleEnv = 0.0f, wobblePhase = 0.0f;
    float runPhase = 0.0f;
    float wheelRoll = 0.0f;
    float wheelLean = 0.0f;
    float breathTime = 0.0f;
    float steerSmooth = 0.0f;

    float animBrake = 0.0f, animChargeSink = 0.0f;
    bool brakeHeld = false;
    float animArmPitchL = 0, animArmPitchR = 0, animArmOutL = 0, animArmOutR = 0;
    float animElbowL = 0.8f, animElbowR = 0.8f, animKneeL = -0.3f, animKneeR = -0.3f;
    float animHipSpreadL = 0.08f, animHipSpreadR = 0.08f;
    float animLegPitchL = 0, animLegPitchR = 0, animBodyPitch = 0, animBodyLean = 0, animHeadYaw = 0, animHeadPitch = 0, animEarWig = 0;

    // Anti-twitch self-test metrics
    float maxArmAngVel = 0.0f;      // max |d(theta)/dt| rad/s
    float maxArmFrameStep = 0.0f;   // max |delta theta| in one render frame (rad)
    float prevArmSample = 0.0f, prevArmVelSample = 0.0f, prevArmSampleR = 0.0f;
    bool armMetricsInit = false;
    Matrix renderFreeWheelM = MatrixIdentity();
    float prevRenderH = 0.0f;

    // Render interpolated state
    Vector3 renderWheelPos = {0, WHEEL_R, 2.0f};
    Vector3 renderMouseAnchor = {0, WHEEL_R * 2.0f, 2.0f};
    float renderHeading = 0.0f, renderFootHeading = 0.0f;
    Vector3 renderVelWorld = {0, 0, 0};
    Vector3 prevRootWorld = {0, WHEEL_R * 2.0f, 2.0f};
    bool verletInit = false;

    // Verlet chains (world space)
    std::vector<Vector3> scarfPts, scarfPrev;
    std::vector<Vector3> tailPts, tailPrev;
    static constexpr int SCARF_N = 11;
    static constexpr int TAIL_N = 14;

    // Meshes
    Mesh bodyMesh = {0}, headFurMesh = {0}, headFaceMesh = {0}, earMesh = {0}, scarfRingMesh = {0};
    Mesh upperArmMesh = {0}, foreArmMesh = {0}, thighMesh = {0}, shinMesh = {0};
    Mesh eyeMesh = {0}, charmMesh = {0};
    Mesh tailMesh = {0}, scarfMesh = {0};
    std::vector<Mesh> wheelParts[3];

    // v3.2 new mechanics & power-ups state
    int shieldCharges = 0;           // 0..2 bubble shield charges (absorbs hard impacts / knock-offs)
    float shieldCooldown = 0.0f;     // brief i-frame after a shield absorbs a hit
    bool hasGlider = false;          // unlocked for this run once glider pickup collected
    float gliderFuel = 100.0f;       // 0..100 stamina for gliding (recharges on ground)
    bool gliderActive = false;       // currently gliding in air
    bool gliderLatch = false;        // true while Space is held to glide (not charging a ground jump)
    float gliderAnimW = 0.0f;        // smooth 0..1 wing unfold animation (no snapping!)
    bool spaceReleasedSinceJump = true; // must release Space after jump before holding to glide
    int groundSurfaceType = 0;       // surfType of platform under wheel (0 wood, 1 ice)
    bool onIceSurface = false;       // grounded on ice right now
    float boostFlash = 0.0f;         // 0..1 visual speed feedback after boost pad
    float boostPadGrace = 0.0f;      // >0 right after spawn/respawn: boost pads won't fling a resting player
    float lastBoostTime = -10.0f;

    Mesh shieldBubbleMesh = {0};          // unit-radius-0.5 sphere for bubble shield
    std::vector<Mesh> gliderWingParts[2]; // [0] fabric wings (M_PAINT), [1] frame rods (M_DARKWOOD)

    std::vector<EventMsg> events;

    void Init();
    void Unload();
    void ResetForLevel(const Level& lv, int cpIndex = 0);
    void RespawnAtCheckpoint(const Level& lv);

    float ChargePower01() const { return charging ? Clampf(chargeHold / 0.45f, 0.0f, 1.0f) : 0.0f; }
    void BeginCharge();
    void QueueJumpRelease(float heldSec);
    void StartFallOff(const Level& lv, Vector3 pushDir, float impactSpeed); // knock-off impact entry (shield-aware)
    void StepPhysics(Level& lv, float dt, const PlayerInput& in);
    void UpdateVisuals(const Level& lv, float dt, float alpha);
    void Draw(MaterialLib& ml, bool shadowPass);

    Vector3 GetFocusPoint() const; // camera target / culling focus point

    // World-space limb landmarks for pose/anti-clip self-test auditing
    void ComputePoseAudit(Vector3& pawL, Vector3& pawR, Vector3& soleL, Vector3& soleR,
                          Vector3& hipMid, Vector3& headTop) const;
    float GetTailWheelMinClearance() const; // min tail-to-wheel-wrapper radial gap (m) for points over wheel width

private:
    void StepFreeWheel(const Level& lv, float dt);
    void ResolveRideCollisions(Level& lv, float dt);
    void ResolveFootCollisions(const Level& lv, float dt);
    void UpdateGameplayTriggers(Level& lv, float dt);
    void SnapVerletToPose(const Matrix& mRoot);
    void StepVerletSubstep(const Level& lv, const Matrix& mRoot, const Matrix& mWheel, Vector3 mouseVel, Vector3 rootPos, float dt);
    void WriteScarfMesh();
    void WriteTailMesh();
    void DrawGearAttachments(MaterialLib& ml);
};
