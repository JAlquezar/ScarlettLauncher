// SPDX-License-Identifier: Apache-2.0
// Clean-room data types for remote 3D peers in ScarlettNet.
#pragma once

#include "CopyWeapon.h"
#include "FootFollow.h"
#include "GameAbi.h"
#include "LiveBody.h"
#include "SessionRules.h"

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_set>
#include <vector>

namespace scarlett::peers {

constexpr uint32_t kVehFlagEngineOn   = 1u << 0;
constexpr uint32_t kVehFlagBrake      = 1u << 1;
constexpr uint32_t kVehFlagHandbrake  = 1u << 2;
constexpr uint32_t kVehFlagHeadlights = 1u << 3;
constexpr uint32_t kVehFlagHighbeams  = 1u << 4;
constexpr uint32_t kVehFlagSiren      = 1u << 5;
constexpr uint32_t kVehFlagThrottle   = 1u << 6;
constexpr uint32_t kVehFlagFlies      = 1u << 7;  // a plane, a helicopter or an airship: only for the server

enum class SpawnStage {
    Idle,
    WaitingSpawn,
    Active,
    DeadRespawnWait,
};

enum class FootTaskMode : uint8_t {
    Idle = 0,
    Move = 1,
    AimStand = 2,
    AimMove = 3,
    ShootStand = 4,
};

struct PendingRemoteShot {
    float sx = 0.0f;
    float sy = 0.0f;
    float sz = 0.0f;
    float ex = 0.0f;
    float ey = 0.0f;
    float ez = 0.0f;
    uint32_t weaponHash = 0;
    ULONGLONG rxMs = 0;
};

struct RemotePeer {
    live::Hold hold = live::Hold::None;  // the full synchronization is moving this copy
    bool posed = false;                  // it has the posture of its player, who was going like this at the instant that is shown
    double posedX = 0, posedY = 0, posedVx = 0, posedVy = 0;
    std::string id;
    std::string displayName;
    float targetX = 0.0f;
    float targetY = 0.0f;
    float targetZ = 0.0f;
    float targetHeadingRad = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;
    uint64_t vehModel = 0;
    uint64_t requestedModel64 = 0;
    uint64_t activeModel64 = 0;
    int32_t wantedLevel = 0;
    scarlett::rules::WantedShare wantedShare;
    ULONGLONG lastPacketMs = 0;
    bool departed = false;  // the server said this player is gone

    SpawnStage stage = SpawnStage::Idle;
    uint64_t asyncTaskPtr = 0;
    float spawnX = 0.0f;
    float spawnY = 0.0f;
    float spawnZ = 0.0f;
    ULONGLONG spawnReqMs = 0;
    ULONGLONG deadSinceMs = 0;
    ULONGLONG lastTaskMs = 0;
    ULONGLONG nextRetryMs = 0;
    ULONGLONG lastDiagLogMs = 0;
    ULONGLONG lastStateLogMs = 0;
    ULONGLONG lastW2sDiagMs = 0;
    int w2sDiagCount = 0;
    bool loggedW2sOk = false;
    float lastTaskTargetX = 0.0f;
    float lastTaskTargetY = 0.0f;
    float lastTaskTargetZ = 0.0f;
    int32_t cachedMaxHealth = 200;
    int32_t blipHandle = 0;
    bool blipIsCoord = false;
    bool avoidSampling = false;
    scarlett::abi::NativeHandle ped{};

    // Phase 5+7: OneSync-style prediction, vehicles, driver protection and weapon sync.
    float packetVelX = 0.0f;
    float packetVelY = 0.0f;
    float packetVelZ = 0.0f;
    bool hasWireVelocity = false;
    float quatW = 1.0f;
    float quatX = 0.0f;
    float quatY = 0.0f;
    float quatZ = 0.0f;
    int32_t seat = scarlett::abi::kNoSeat;
    uint32_t vehNetId = 0;
    uint32_t weaponHash = 0;
    live::HandWeapon hand;  // the weapon of the copy
    int32_t syncedHealth = 200;
    scarlett::abi::NativeHandle vehicle{};
    bool vehicleIsShared = false;
    bool vehicleFromRegistry = false;          // EntitySync creates and moves it
    scarlett::abi::NativeHandle rideBefore{};  // the local player was inside when the system changed
    uint64_t vehicleModel = 0;
    uint64_t vehSpawnTask = 0;
    float vehSpawnX = 0.0f;
    float vehSpawnY = 0.0f;
    float vehSpawnZ = 0.0f;
    ULONGLONG vehSpawnMs = 0;
    bool vehSpawnQueued = false;
    int32_t appliedSeat = scarlett::abi::kNoSeat;
    ULONGLONG lastSeatApplyMs = 0;
    int32_t appliedDriverDoorLock = 0;
    scarlett::abi::NativeHandle wheelHeldIn{};  // vehicle whose wheel is reserved for wheelHeldBy
    scarlett::abi::NativeHandle wheelHeldBy{};
    ULONGLONG wheelHeldMs = 0;
    ULONGLONG wheelYieldUntilMs = 0;           // this player is taking the car from them
    ULONGLONG lastFootNudgeMs = 0;
    float renderX = 0.0f;
    float renderY = 0.0f;
    float renderZ = 0.0f;
    float renderHdg = 0.0f;
    ULONGLONG lastRenderMs = 0;  // in a float it jumped 32 ms at a time after some days without restarting the PC
    bool hasRender = false;
    bool vehicleNeedsRespawn = false;
    bool vehicleNeedsSnap = false;
    bool vehModelRejected = false;
    uint64_t vehModelRejectedFor = 0;
    bool appliedInvincible = false;
    bool loggedPedModelInvalid = false;

    // Phase 6+7: Full rotation/velocity, authoritative PvP combat sync, armor & outfit sync.
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool hasRot3 = false;
    bool isShooting = false;
    bool isAiming = false;
    bool isSprinting = false;
    float aimX = 0.0f;
    float aimY = 0.0f;
    float aimZ = 0.0f;
    bool hasAimTarget = false;
    int32_t armour = 0;
    int32_t lastObservedHp = 200;
    int32_t probeBaselineHp = 200;
    ULONGLONG spawnedAtMs = 0;
    ULONGLONG lastHitSentMs = 0;
    ULONGLONG lastModelChangeMs = 0;
    ULONGLONG nextOutfitApplyMs = 0;
    bool loggedOutfitApply = false;
    bool loggedOutfitIgnored = false;
    std::vector<uint64_t> wornKeys;  // what its player wears, piece by piece
    uint64_t wornModel = 0;          // on which body
    int wornTries = 0;
    bool wornDone = false;
    bool wornStripped = false;       // what its player took off was already taken away once
    std::deque<uint64_t> pendingOutfitQueue;  // the piece, and its variant in the upper half
    std::unordered_set<uint32_t> appliedOutfitSet;
    float renderPitch = 0.0f;
    float renderRoll = 0.0f;
    float renderYaw = 0.0f;
    float smoothFootX = 0.0f;
    float smoothFootY = 0.0f;
    float smoothFootZ = 0.0f;
    float smoothFootHdg = 0.0f;
    bool hasSmoothFoot = false;
    ULONGLONG lastGaitTaskMs = 0;
    bool gaitTaskActive = false;
    float lastGaitDirX = 0.0f;
    float lastGaitDirY = 0.0f;
    FootTaskMode footTaskMode = FootTaskMode::Idle;
    bool again = false;  // it has to be made once more
    bool boards = false; // it gets into a vehicle or out of it with the task of the game: nobody seats it nor takes it out
    foot::Follower foot;  // with the full synchronization, who says how it walks
    foot::Patience aimBack;
    foot::Placer place;
    foot::Runaway runaway;
    uint32_t putOnFoot = 0;           // how many times it had to be put in its place
    ULONGLONG lastRunningLogMs = 0, kickMs = 0;  // when it was last put in a run, to see what came of it
    bool kickTook = false;
    uint8_t kickWay = 0;  // how it was helped to set off
    float kickOwn = -1.0f;  // its speed a moment later
    ULONGLONG shotSeenMs = 0;  // when the last shot of its player arrived
    int fireOrders = 0, fireLate = 0, fireFrames = 0, firesTold = 0;
    float aimBlend = 0.0f;  // pace of the last order to walk while it aims
    int kicksTold = 0;
    int gaitTier = 0;
    ULONGLONG idleSinceMs = 0;
    ULONGLONG footFarSinceMs = 0;
    ULONGLONG footFastSinceMs = 0;
    ULONGLONG lastAimTaskMs = 0;
    float lastAimX = 0.0f;
    float lastAimY = 0.0f;
    float lastAimZ = 0.0f;
    bool settleIssued = false;
    std::vector<PendingRemoteShot> pendingShots;

    // ScarlettSync Phase 1 (v2.17.0): vehicle controls, steering, wheel speed & lights.
    float vehSteer = 0.0f;
    float vehFwdSpeed = 0.0f;
    uint32_t vehFlags = 0;
    bool hasVehDynamics = false;
    float renderSteer = 0.0f;
    float prevTargetHdg = 0.0f;
    ULONGLONG prevTargetHdgMs = 0;
    bool appliedEngineOn = false;
    bool appliedBrakeLights = false;
    bool appliedHandbrake = false;
    int32_t appliedLightMode = -1;
    bool appliedHighbeams = false;
    bool appliedSiren = false;
    ULONGLONG lastVehStateApplyMs = 0;

    // ScarlettSync Phase 4 + Layer 1: remote vehicle damage, tyres, doors, windows & deformation sync.
    int32_t dmgEngHp = 1000;
    int32_t dmgBodyHp = 1000;
    uint8_t dmgTyreMask = 0;
    uint8_t dmgDoorMask = 0;
    uint8_t dmgWinMask = 0;
    uint8_t dmgDeformZones[8]{};
    bool hasVehDamage = false;
    int32_t appliedEngHp = 1000;
    int32_t appliedBodyHp = 1000;
    uint8_t appliedTyreMask = 0;
    uint8_t appliedDoorMask = 0;
    uint8_t appliedWinMask = 0;
    uint8_t appliedDeformZones[8]{};
    ULONGLONG smoothRecoveryUntilMs = 0;

    // v2.23.2: remote-driven vehicle collision protection & continuous aiming stability.
    bool appliedVehInvincible = false;
    ULONGLONG lastVehDmgAuditMs = 0;
    ULONGLONG lastVehDmgAuditLogMs = 0;
    ULONGLONG lastAimActiveMs = 0;
    bool loggedFirstAim = false;
    bool needsImmediateTaskClear = false;
    ULONGLONG lastRunawayStopMs = 0;
    ULONGLONG lastRunawayLogMs = 0;

    // v2.27.0: GC-aware spawn state tracking + vehicle look sync.
    uint8_t pedSpawnPeakState = 0;
    uint8_t vehSpawnPeakState = 0;
    uint64_t appliedVehLookHash = 0;
    bool appliedSirenParts = false;
    uint32_t appliedVehPreset = 0;
};

struct PeerSyncSample {
    std::string id;
    std::string displayName;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float headingRad = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;
    float quatW = 1.0f;
    float quatX = 0.0f;
    float quatY = 0.0f;
    float quatZ = 0.0f;
    uint64_t vehModel = 0;
    uint64_t pedModel = 0;
    int32_t wantedLevel = 0;
    int32_t seat = scarlett::abi::kNoSeat;
    uint32_t vehNetId = 0;
    uint32_t weaponHash = 0;
    int32_t health = 200;
    bool hasWireVelocity = false;
    bool hasVehicleFields = false;
    float rotPitch = 0.0f;
    float rotRoll = 0.0f;
    float rotYaw = 0.0f;
    bool hasRot3 = false;
    bool isShooting = false;
    bool isAiming = false;
    bool isSprinting = false;
    float aimX = 0.0f;
    float aimY = 0.0f;
    float aimZ = 0.0f;
    bool hasAimTarget = false;
    int32_t armour = 0;
    float vehSteer = 0.0f;
    float vehFwdSpeed = 0.0f;
    uint32_t vehFlags = 0;
    bool hasVehDynamics = false;
    ULONGLONG nowMs = 0;
};

struct PeerHitOut {
    std::string victimId;
    uint32_t weaponHash = 0;
    int32_t damage = 0;
    int32_t bone = -1;  // where it went in
};

struct PeerEvent {
    std::string kind;
    std::string text;
};

struct OrphanPedTask {
    uint64_t taskPtr = 0;
    ULONGLONG queuedMs = 0;
    uint64_t expectedModel64 = 0;
    uint32_t turn = 0;  // of its slot: another request may be using it by now
};

struct OrphanVehTask {
    uint64_t taskPtr = 0;
    ULONGLONG queuedMs = 0;
    uint64_t expectedModel64 = 0;
    uint32_t turn = 0;
};

struct WorldTagSnapshot {
    std::string id;
    std::string label;
    float wx = 0.0f;
    float wy = 0.0f;
    float wz = 0.0f;
    float healthFrac = 1.0f;
    float armourFrac = 0.0f;
    bool dead = false;
    bool speaking = false;
};

}  // namespace scarlett::peers
