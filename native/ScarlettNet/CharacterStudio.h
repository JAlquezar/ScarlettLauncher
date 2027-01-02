// SPDX-License-Identifier: Apache-2.0
// Clean-room Rooftop Character Creator Studio & Scripted Framing Camera for ScarlettNet.asi v2.23.0.
#pragma once

#include "GameAbi.h"
#include "WardrobeCatalog.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace scarlett::studio {

struct StudioSpot {
    float x = -822.0f;
    float y = -676.0f;
    float z = 82.26f;
    float headingRad = 3.14159265f;
};

enum class StudioPhase : uint8_t {
    Inactive = 0,
    EnteringRooftop = 1,
    Active = 2,
    ExitingToWorld = 3,
    SettlingWorld = 4,
};

class CharacterStudio {
public:
    bool IsActive() const { return phase_ != StudioPhase::Inactive; }
    StudioPhase Phase() const { return phase_; }
    /// Its menu is open only while there is something to choose: on the way out there is not.
    bool HasMenu() const { return phase_ == StudioPhase::EnteringRooftop || phase_ == StudioPhase::Active; }
    scarlett::wardrobe::StudioCamZone CamZone() const { return camZone_; }
    bool IsInitialCreation() const { return initialRequired_; }

    void BeginStudio(
        bool initialRequired,
        const StudioSpot& creatorSpot,
        const StudioSpot& worldSpot,
        const scarlett::abi::Vec3& returnPos,
        float returnHdg) {
        if (phase_ == StudioPhase::Active || phase_ == StudioPhase::EnteringRooftop) {
            return;
        }
        initialRequired_ = initialRequired;
        creatorSpot_ = creatorSpot;
        worldSpot_ = worldSpot;
        returnPos_ = returnPos;
        returnHdg_ = returnHdg;
        studioHdg_ = creatorSpot.headingRad;
        camZone_ = scarlett::wardrobe::StudioCamZone::FullBody;
        useWorldSpawnOnExit_ = initialRequired;
        phaseStartMs_ = GetTickCount64();
        lastEnvApplyMs_ = 0;
        snappedGround_ = false;
        resolvedZ_ = creatorSpot.z;
        phase_ = StudioPhase::EnteringRooftop;
    }

    void RequestExitToWorld(bool saveAndUseWorldSpawn) {
        if (phase_ != StudioPhase::Active && phase_ != StudioPhase::EnteringRooftop) return;
        useWorldSpawnOnExit_ = saveAndUseWorldSpawn && initialRequired_;
        phaseStartMs_ = GetTickCount64();
        phase_ = StudioPhase::ExitingToWorld;
    }

    void SetCamZone(scarlett::wardrobe::StudioCamZone z) { camZone_ = z; }

    void CycleCamZone() {
        int next = (static_cast<int>(camZone_) + 1) % 4;
        camZone_ = static_cast<scarlett::wardrobe::StudioCamZone>(next);
    }

    void AddYawDelta(float deltaRad) {
        studioHdg_ += deltaRad;
        while (studioHdg_ > 3.14159265f) studioHdg_ -= 6.28318530f;
        while (studioHdg_ < -3.14159265f) studioHdg_ += 6.28318530f;
    }

    bool ConsumeWorldRestoreFlag() {
        bool v = needWorldRestore_;
        needWorldRestore_ = false;
        return v;
    }

    void ForceReset(uintptr_t base) {
        CleanupCam(base);
        phase_ = StudioPhase::Inactive;
        needWorldRestore_ = false;
    }

    void Tick(
        uintptr_t base,
        scarlett::abi::NativeHandle ped,
        bool godMode,
        ULONGLONG nowMs,
        std::vector<std::string>& logs) {
        if (!base || !ped.IsValid() || phase_ == StudioPhase::Inactive) return;

        if (phase_ == StudioPhase::EnteringRooftop) {
            ULONGLONG elapsed = (nowMs >= phaseStartMs_) ? (nowMs - phaseStartMs_) : 0ULL;
            scarlett::abi::SetPlayerControl(base, false, 0);
            scarlett::abi::SetEntityInvincible(base, ped, true);
            // Keep unfrozen for first 220 ms across the map teleport so RAGE 9 updates drawables & collision.
            scarlett::abi::FreezeEntityPosition(base, ped, elapsed >= 220ULL);
            scarlett::abi::SetEntityCollision(base, ped, true, true, false);
            scarlett::abi::SetEntityVisible(base, ped, true);
            scarlett::abi::ResetEntityAlpha(base, ped);
            scarlett::abi::ClearPedTasksImmediately(base, ped);

            float groundZ = 0.0f;
            if (scarlett::abi::GetGroundZAndNormal(base, creatorSpot_.x, creatorSpot_.y, creatorSpot_.z + 8.0f, groundZ)) {
                if (groundZ >= creatorSpot_.z - 3.0f && groundZ <= creatorSpot_.z + 2.0f) {
                    resolvedZ_ = groundZ + 1.05f;
                    snappedGround_ = true;
                }
            }
            float targetZ = snappedGround_ ? resolvedZ_ : creatorSpot_.z;
            scarlett::abi::SetEntityCoordsNoOffset(base, ped, creatorSpot_.x, creatorSpot_.y, targetZ);
            scarlett::abi::SetEntityHeading(base, ped, studioHdg_);

            if ((snappedGround_ && elapsed >= 500ULL) || elapsed >= 1200ULL) {
                studioHdg_ += 0.002f;
                scarlett::abi::FreezeEntityPosition(base, ped, true);
                scarlett::abi::SetEntityVisible(base, ped, true);
                scarlett::abi::ResetEntityAlpha(base, ped);
                scarlett::abi::SetEntityCoordsNoOffset(base, ped, creatorSpot_.x, creatorSpot_.y, targetZ);
                scarlett::abi::SetEntityHeading(base, ped, studioHdg_);
                EnsureStudioCamera(base, targetZ);
                UpdateCameraFraming(base, creatorSpot_.x, creatorSpot_.y, targetZ);
                phase_ = StudioPhase::Active;
                phaseStartMs_ = nowMs;
                lastEnvApplyMs_ = 0;
                char buf[160];
                std::snprintf(buf, sizeof(buf),
                    "CharacterStudio rooftop active at (%.1f, %.1f, %.2f) groundHit=%d cam=%d",
                    creatorSpot_.x, creatorSpot_.y, targetZ, snappedGround_ ? 1 : 0, camHandle_);
                logs.push_back(buf);
            }
            return;
        }

        if (phase_ == StudioPhase::Active) {
            scarlett::abi::SetPlayerControl(base, false, 0);
            scarlett::abi::SetEntityInvincible(base, ped, true);
            scarlett::abi::FreezeEntityPosition(base, ped, true);
            scarlett::abi::SetEntityVisible(base, ped, true);
            scarlett::abi::ResetEntityAlpha(base, ped);
            float zUse = snappedGround_ ? resolvedZ_ : creatorSpot_.z;

            // Keep clear midday front-lighting crisp without resetting weather 30 times/sec.
            if (lastEnvApplyMs_ == 0 || (nowMs - lastEnvApplyMs_) >= 4000ULL) {
                lastEnvApplyMs_ = nowMs;
                scarlett::abi::SetClockTime(base, 13, 0, 0);
                scarlett::abi::SetWeatherType(base, "clear");
            }

            scarlett::abi::Vec3 cur = scarlett::abi::GetEntityCoords(base, ped, true);
            if (std::fabs(cur.x - creatorSpot_.x) > 0.25f || std::fabs(cur.y - creatorSpot_.y) > 0.25f || std::fabs(cur.z - zUse) > 0.35f) {
                scarlett::abi::SetEntityCoordsNoOffset(base, ped, creatorSpot_.x, creatorSpot_.y, zUse);
            }
            scarlett::abi::SetEntityHeading(base, ped, studioHdg_);
            UpdateCameraFraming(base, creatorSpot_.x, creatorSpot_.y, zUse);
            return;
        }

        if (phase_ == StudioPhase::ExitingToWorld) {
            CleanupCam(base);
            exitDstX_ = useWorldSpawnOnExit_ ? worldSpot_.x : returnPos_.x;
            exitDstY_ = useWorldSpawnOnExit_ ? worldSpot_.y : returnPos_.y;
            exitDstZ_ = useWorldSpawnOnExit_ ? worldSpot_.z : returnPos_.z;
            exitDstH_ = useWorldSpawnOnExit_ ? worldSpot_.headingRad : returnHdg_;

            scarlett::abi::FreezeEntityPosition(base, ped, true);
            scarlett::abi::SetEntityCollision(base, ped, true, true, false);
            scarlett::abi::SetEntityVisible(base, ped, true);
            scarlett::abi::ResetEntityAlpha(base, ped);
            scarlett::abi::SetEntityCoordsNoOffset(base, ped, exitDstX_, exitDstY_, exitDstZ_);
            scarlett::abi::SetEntityHeading(base, ped, exitDstH_);
            phaseStartMs_ = nowMs;
            phase_ = StudioPhase::SettlingWorld;
            return;
        }

        if (phase_ == StudioPhase::SettlingWorld) {
            float gz = 0.0f;
            bool groundHit = scarlett::abi::GetGroundZAndNormal(base, exitDstX_, exitDstY_, exitDstZ_ + 12.0f, gz);
            ULONGLONG elapsed = (nowMs >= phaseStartMs_) ? (nowMs - phaseStartMs_) : 0ULL;
            if (!groundHit && elapsed < 650ULL) {
                scarlett::abi::SetPlayerControl(base, false, 0);
                scarlett::abi::FreezeEntityPosition(base, ped, true);
                scarlett::abi::SetEntityCoordsNoOffset(base, ped, exitDstX_, exitDstY_, exitDstZ_);
                return;
            }
            if (groundHit) {
                exitDstZ_ = gz + 1.05f;
                scarlett::abi::SetEntityCoordsNoOffset(base, ped, exitDstX_, exitDstY_, exitDstZ_);
            }
            scarlett::abi::SetEntityCollision(base, ped, true, true, false);
            scarlett::abi::SetEntityVisible(base, ped, true);
            scarlett::abi::ResetEntityAlpha(base, ped);
            scarlett::abi::FreezeEntityPosition(base, ped, false);
            scarlett::abi::SetEntityInvincible(base, ped, godMode);
            scarlett::abi::SetEntityHeading(base, ped, exitDstH_);
            scarlett::abi::SetPlayerControl(base, true, 0);

            phase_ = StudioPhase::Inactive;
            needWorldRestore_ = true;
            char buf[160];
            std::snprintf(buf, sizeof(buf),
                "CharacterStudio exited -> world (%.1f, %.1f, %.2f, worldSpawn=%d, groundHit=%d)",
                exitDstX_, exitDstY_, exitDstZ_, useWorldSpawnOnExit_ ? 1 : 0, groundHit ? 1 : 0);
            logs.push_back(buf);
        }
    }

private:
    StudioPhase phase_ = StudioPhase::Inactive;
    bool initialRequired_ = false;
    bool useWorldSpawnOnExit_ = false;
    bool snappedGround_ = false;
    bool needWorldRestore_ = false;
    float resolvedZ_ = 82.26f;
    float studioHdg_ = 3.14159265f;
    float returnHdg_ = 0.0f;
    scarlett::abi::Vec3 returnPos_{};
    StudioSpot creatorSpot_{};
    StudioSpot worldSpot_{};
    scarlett::wardrobe::StudioCamZone camZone_ = scarlett::wardrobe::StudioCamZone::FullBody;
    int32_t camHandle_ = -1;
    ULONGLONG phaseStartMs_ = 0;
    ULONGLONG lastEnvApplyMs_ = 0;
    float exitDstX_ = 0.0f;
    float exitDstY_ = 0.0f;
    float exitDstZ_ = 4.2f;
    float exitDstH_ = 0.0f;

    void EnsureStudioCamera(uintptr_t base, float pedZ) {
        if (camHandle_ >= 0 && scarlett::abi::DoesCamExist(base, camHandle_)) return;
        float camYaw = creatorSpot_.headingRad;
        float fwdX = -std::sin(camYaw);
        float fwdY = std::cos(camYaw);
        float camRightX = -fwdY;
        float camRightY = fwdX;
        float initX = creatorSpot_.x + fwdX * 2.55f - camRightX * 0.42f;
        float initY = creatorSpot_.y + fwdY * 2.55f - camRightY * 0.42f;
        camHandle_ = scarlett::abi::CreateScriptedCamera(base, initX, initY, pedZ + 0.28f, 42.0f, true);
        if (camHandle_ >= 0) {
            scarlett::abi::SetCamActive(base, camHandle_, true);
            scarlett::abi::RenderScriptCams(base, true, false, 0);
        }
    }

    void UpdateCameraFraming(uintptr_t base, float pedX, float pedY, float pedZ) {
        if (camHandle_ < 0 || !scarlett::abi::DoesCamExist(base, camHandle_)) {
            EnsureStudioCamera(base, pedZ);
            if (camHandle_ < 0) return;
        }

        // Fixed camera azimuth pointing cleanly against skyline while ped rotates inside studio;
        // shifting camera LEFT along camRight moves the ped to the RIGHT, clear of the left UI sidebar.
        float dist = 2.55f;
        float camDz = 0.28f;
        float lookDz = 0.05f;
        float sideOffset = 0.42f;
        float fov = 42.0f;

        switch (camZone_) {
            case scarlett::wardrobe::StudioCamZone::Face:
                dist = 0.92f; camDz = 0.66f; lookDz = 0.62f; sideOffset = 0.16f; fov = 33.0f;
                break;
            case scarlett::wardrobe::StudioCamZone::Upper:
                dist = 1.62f; camDz = 0.40f; lookDz = 0.25f; sideOffset = 0.28f; fov = 38.0f;
                break;
            case scarlett::wardrobe::StudioCamZone::Lower:
                dist = 1.80f; camDz = -0.25f; lookDz = -0.45f; sideOffset = 0.30f; fov = 40.0f;
                break;
            default:
                break;
        }

        float camYaw = creatorSpot_.headingRad;
        float fwdX = -std::sin(camYaw);
        float fwdY = std::cos(camYaw);
        // Camera faces -fwd; in Z-up RH coordinates, camera-right is (-fwdY, fwdX).
        float camRightX = -fwdY;
        float camRightY = fwdX;

        float camX = pedX + fwdX * dist - camRightX * sideOffset;
        float camY = pedY + fwdY * dist - camRightY * sideOffset;
        float camZ = pedZ + camDz;

        float lookX = pedX - camRightX * sideOffset;
        float lookY = pedY - camRightY * sideOffset;
        float lookZ = pedZ + lookDz;

        scarlett::abi::SetCamCoord(base, camHandle_, camX, camY, camZ);
        scarlett::abi::PointCamAtCoord(base, camHandle_, lookX, lookY, lookZ);
        scarlett::abi::SetCamFov(base, camHandle_, fov);
    }

    void CleanupCam(uintptr_t base) {
        if (camHandle_ >= 0) {
            if (base) {
                scarlett::abi::RenderScriptCams(base, false, false, 0);
                if (scarlett::abi::DoesCamExist(base, camHandle_)) {
                    scarlett::abi::DestroyCam(base, camHandle_);
                }
            }
            camHandle_ = -1;
        }
    }
};

}  // namespace scarlett::studio
