// SPDX-License-Identifier: Apache-2.0
// Clean-room RAGE 9 / Build 1.0.2.1 ABI helpers for ScarlettNet.asi.
#pragma once

#include <windows.h>
#include <psapi.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "BoneTags.h"
#include "CallGuard.h"
#include "GameWeather.h"
#include "ModelGate.h"
#include "ModelKey.h"
#include "TaskSlots.h"

namespace scarlett::abi {

// Verified RVAs relative to game_scarlett_master.exe base (Build 1.0.2.1)
constexpr uintptr_t kPreferredBase               = 0x140000000ULL;
constexpr uintptr_t kRvaLockScriptHeap             = 0x00671590ULL;
constexpr uintptr_t kRvaUnlockScriptHeap           = 0x00671B00ULL;
constexpr uintptr_t kRvaGetCurrentScriptHandler    = 0x00A54D90ULL;
constexpr uintptr_t kRvaResolveRedirectedScrType   = 0x03345820ULL;
constexpr uintptr_t kRvaScriptTickCallSite         = 0x03DE204FULL;
constexpr uintptr_t kRvaScriptTickThunk            = 0x03DE2540ULL;
constexpr uintptr_t kRvaScriptTick                 = 0x03DE2550ULL;
constexpr uintptr_t kRvaLoadingScreenActive        = 0x07453ED0ULL;
constexpr uintptr_t kRvaSysPause                   = 0x07446278ULL;
constexpr uintptr_t kRvaLocalPlayer                = 0x0AB56E38ULL;
constexpr uint64_t  kHashTaskInt64                 = 0x5FA266B68FCB8861ULL;

// Verified RAGE 9 native handler RVAs (Build 1.0.2.1)
constexpr uintptr_t kNatPlayerPedId          = 0x04504480ULL; // -> h (16B)
constexpr uintptr_t kNatGetEntityCoords      = 0x03C09D00ULL; // h, b -> v3
constexpr uintptr_t kNatGetEntityHeading     = 0x03C09ED0ULL; // h -> f32 (radians)
constexpr uintptr_t kNatGetEntitySpeed       = 0x03C0A900ULL; // h -> f32
constexpr uintptr_t kNatGetEntityVelocity    = 0x03C0AAB0ULL; // h, i32(-1) -> v3 (3 cells)
constexpr uintptr_t kNatGetEntitySpeedVector = 0x03C0A880ULL; // h, b relative -> v3 (3 cells)
constexpr uintptr_t kNatGetEntityRotation    = 0x03C0A7B0ULL; // h, i32 rotOrder -> v3 (3 cells)
constexpr uintptr_t kNatSetEntityVelocity    = 0x03C14F10ULL; // h, packed v3 -> (4 cells)
constexpr uintptr_t kNatSetEntityAngularVel  = 0x03C12E90ULL; // h, packed v3 rad/s -> (4 cells)
constexpr uintptr_t kNatSetEntityRotation    = 0x03C14D00ULL; // h, packed v3, i32 rotOrder, b -> (6 cells)
constexpr uintptr_t kNatSetEntityCanBeDamaged = 0x03C13310ULL; // h, b -> (3 cells)
constexpr uintptr_t kNatGetEntityModel       = 0x03C0A460ULL; // h -> u64 (MM3-64)
constexpr uintptr_t kNatGetEntityHealth      = 0x03C09F50ULL; // h -> i32
constexpr uintptr_t kNatDoesEntityExist      = 0x03C07510ULL; // h -> b
constexpr uintptr_t kNatSetEntityCollision   = 0x03C134D0ULL; // h, b, b, b ->
constexpr uintptr_t kNatSetEntityVisible     = 0x03C14F80ULL; // h, b ->
constexpr uintptr_t kNatGetScreenCoordFromWorld = 0x03C0C570ULL; // v3, f32*, f32* -> b
constexpr uintptr_t kNatSetEntityCoordsNoOff = 0x03C136D0ULL; // h, v3, b, b, b, f32 ->
constexpr uintptr_t kNatSetEntityHeading     = 0x03C13B80ULL; // h, f32(rad) ->
constexpr uintptr_t kNatSetEntityHealth      = 0x03C13BE0ULL; // h, i32, h, b, b ->
constexpr uintptr_t kNatSetEntityInvincible  = 0x03C14370ULL; // h, b ->
constexpr uintptr_t kNatSetEntityAlpha       = 0x03C12E30ULL; // h, i32, b -> (4 cells)
constexpr uintptr_t kNatResetEntityAlpha     = 0x03C11D20ULL; // h -> (2 cells)
constexpr uintptr_t kNatFreezeEntityPosition = 0x03C08A00ULL; // h, b ->
constexpr uintptr_t kNatSetEntityAsMission   = 0x03C12F00ULL; // h, b, b ->
constexpr uintptr_t kNatIsPedInAnyVehicle    = 0x04BF5E90ULL; // h, b, b, b -> b
constexpr uintptr_t kNatGetVehiclePedIsIn    = 0x04BF5050ULL; // h, b -> h
constexpr uintptr_t kNatSetPedIntoVehicle    = 0x04BF8EA0ULL; // h, h, i32 ->
constexpr uintptr_t kNatGetSeatPedIsUsing    = 0x04BF4CF0ULL; // h -> i32 (2 cells; -1=driver, 0+=passenger, -3=none)
constexpr uintptr_t kNatGetPedInVehicleSeat  = 0x04A85110ULL; // veh, i32 seat -> h (3 cells)
constexpr uintptr_t kNatGetClosestVehicle    = 0x04A824C0ULL; // (x,y), z, r, modelHash64, flags -> h (5 cells)
constexpr uintptr_t kNatIsVehicleSeatFree    = 0x04A8A720ULL; // h, i32 -> b (3 cells)
constexpr uintptr_t kNatGetVehMaxPassengers  = 0x04A84370ULL; // h -> i32 (2 cells)
constexpr uintptr_t kNatGetVehPedIsEntering  = 0x04BF4FC0ULL; // h, b -> h (3 cells)
constexpr uintptr_t kNatGetSeatTryingEnter   = 0x04BCE880ULL; // h -> i32 (2 cells)
constexpr uintptr_t kNatSetVehExclDriver     = 0x04A931D0ULL; // veh, ped, i32 -> (5 cells)
constexpr uintptr_t kNatSetVehIndivDoorLock  = 0x04A93910ULL; // veh, i32 door, i32 state -> (4 cells)
constexpr uintptr_t kNatGetIsVehEngineRunning = 0x04A839C0ULL; // veh -> b (2 cells)
constexpr uintptr_t kNatIsVehicleSirenOn      = 0x04A8A7E0ULL; // veh -> b (2 cells)
constexpr uintptr_t kNatSetVehicleBrakeLights = 0x04A92030ULL; // veh, b -> (3 cells)
constexpr uintptr_t kNatSetVehicleEngineOn    = 0x04A93160ULL; // veh, b val, b inst, b noAuto -> (5 cells)
constexpr uintptr_t kNatSetVehicleForwardSpeed = 0x04A933C0ULL; // veh, f32, b -> (4 cells)
constexpr uintptr_t kNatSetVehicleFullbeam    = 0x04A93480ULL; // veh, b -> (3 cells)
constexpr uintptr_t kNatSetVehicleHandbrake   = 0x04A93540ULL; // veh, b -> (3 cells)
constexpr uintptr_t kNatSetVehicleIndicator   = 0x04A938A0ULL; // veh, b, b -> (4 cells)
constexpr uintptr_t kNatSetVehicleLights      = 0x04A93C10ULL; // veh, i32 -> (3 cells)
constexpr uintptr_t kNatSetVehicleSiren       = 0x04A94780ULL; // veh, b -> (3 cells)
constexpr uintptr_t kNatSetVehicleSteerBias   = 0x04A94900ULL; // veh, f32 [-1..1] -> (3 cells)
constexpr uintptr_t kNatTaskEnterVehicle     = 0x04BFA020ULL; // ped, veh, timeout, seat, speed, flags -> (8 cells)
constexpr uintptr_t kNatTaskWarpPedIntoVeh   = 0x04BFA240ULL; // ped, veh, seat -> (5 cells)
constexpr uintptr_t kNatGetPedBoneCoords     = 0x04BCBF70ULL; // h, i32, packed v3 -> v3 (5 cells)
constexpr uintptr_t kNatGetCurrentPedWeapon  = 0x04A82950ULL; // h, u32*, i32, b -> b (5 cells)
constexpr uintptr_t kNatGetPedCurrentHeldWpn = 0x04A85C40ULL; // h -> u32 (2 cells)
constexpr uintptr_t kNatHasPedGotWeapon      = 0x04A881D0ULL; // h, u32, i32, b -> b (5 cells)
constexpr uintptr_t kNatSetCurrentPedWeapon  = 0x04A8ECA0ULL; // h, u32, b, i32, b, b, i32 -> (8 cells)
constexpr uintptr_t kNatGetGameplayCamCoord  = 0x03CD1E40ULL; // -> v3 (0 cells)
constexpr uintptr_t kNatGetGameplayCamRot    = 0x03CD1FC0ULL; // i32 -> v3 (1 cell)
constexpr uintptr_t kNatIsPlayerFreeAiming   = 0x04503140ULL; // i32 -> b (1 cell)
constexpr uintptr_t kNatShootSingleBulletIgn = 0x03E843B0ULL; // 16 cells ->
constexpr uintptr_t kNatTaskForceShootCoord  = 0x044C59B0ULL; // 7 cells ->
constexpr int32_t   kBoneHead                 = bones::kHead;  // SKEL_Head: the number of GTA V, 0x796E, is nothing here
constexpr int32_t   kNoBone                   = -1;
constexpr int32_t   kNoSeat                   = -1;            // wire value: -1=on foot, 0=driver, 1+=passenger
constexpr int32_t   kNativeNoSeat             = -3;            // RAGE 9 native GET_SEAT_PED_IS_USING when on foot
constexpr uintptr_t kNatRequestModel         = 0x04461060ULL; // u64 ->
constexpr uintptr_t kNatHasModelLoaded       = 0x044695E0ULL; // u64 -> b
constexpr uintptr_t kNatModelNoLonger        = 0x04460770ULL; // u64 ->
constexpr uintptr_t kNatIsModelValid         = 0x0445F9B0ULL; // u64 -> b
constexpr uintptr_t kNatIsModelAPed          = 0x044604E0ULL; // u64 -> b
constexpr uintptr_t kNatIsModelAVehicle      = 0x04460540ULL; // u64 -> b
constexpr uintptr_t kNatIsModelInCdImage     = 0x044699E0ULL; // u64 -> b
constexpr uintptr_t kNatBlipAddForCoords     = 0x044BBFE0ULL; // u32, v3 -> i32
constexpr uintptr_t kNatBlipAddForEntity     = 0x044BC040ULL; // u32, h, u32, i32, v3, b -> i32
constexpr uintptr_t kNatRemoveBlip           = 0x044C2080ULL; // i32* ->
constexpr uintptr_t kNatSetBlipCoords        = 0x044C28C0ULL; // i32, v3 -> b
constexpr uintptr_t kNatCreatePedOutfit      = 0x04BC8DC0ULL; // 13 cells -> u64 async handle
constexpr uintptr_t kNatGetClosestPed        = 0x04BCA8C0ULL; // 10 cells -> b
constexpr uintptr_t kNatDeletePed            = 0x04BC9280ULL; // h* ->
constexpr uintptr_t kNatClearPedTasksImmed   = 0x044BD5C0ULL; // h, b, b ->
constexpr uintptr_t kNatClearPedTasks        = 0x044BD630ULL; // h, b ->
constexpr uintptr_t kNatResurrectPed         = 0x04BD5550ULL; // h -> (2 cells)
constexpr uintptr_t kNatGetPedMaxHealth      = 0x04BCD2C0ULL; // h -> i32
constexpr uintptr_t kNatSetPedMaxHealth      = 0x04BD9830ULL; // h, i32 ->
constexpr uintptr_t kNatHasDamagedByEntity   = 0x03C0D1A0ULL; // h, h, b, b -> b (6 cells)
constexpr uintptr_t kNatClearLastDamageEnt   = 0x03C063A0ULL; // h -> (2 cells)
constexpr uintptr_t kNatIsPedInMeleeCombat   = 0x04BD0AF0ULL; // h -> b (2 cells)
constexpr uintptr_t kNatGetPedMoney          = 0x04BCD440ULL; // h -> u32
constexpr uintptr_t kNatIsPedDeadOrDying     = 0x04BD0030ULL; // h, b -> b
constexpr uintptr_t kNatIsPedShooting        = 0x04BD1930ULL; // h -> b (2 cells)
constexpr uintptr_t kNatApplyDamageToPed     = 0x04BD88B0ULL; // h, i32 dmg, i32 bone (-1 none), h instigator, b, u32 wpn -> (8 cells)
constexpr uintptr_t kNatGetPedLastDamageBone = 0x04BDCFE0ULL; // h, i32* -> b (3 cells)
constexpr uintptr_t kNatSetPedFleeAttr       = 0x04BD8D60ULL; // h, i32, b -> (4 cells)
constexpr uintptr_t kNatSetPedCombatAttr     = 0x03CD7A40ULL; // h, i32, b -> (4 cells)
constexpr uintptr_t kNatSetPedDiesWhenInjured = 0x04BD8AC0ULL; // h, b -> (3 cells)
constexpr uintptr_t kNatSetPedCanRagdoll     = 0x04BD83B0ULL; // h, b -> (3 cells)
constexpr uintptr_t kNatIsPedFleeing          = 0x04BD05E0ULL; // h -> b (2 cells)
constexpr uintptr_t kNatIsPedHuman             = 0x04BD0A10ULL; // h -> b (2 cells)
constexpr uintptr_t kNatIsPedRagdoll           = 0x04BD1410ULL; // h -> b (2 cells)
constexpr uintptr_t kNatIsPedActiveInScenario = 0x0445FAB0ULL; // h, b -> b (3 cells)
constexpr uintptr_t kNatGetPedScenarioType    = 0x0445F1E0ULL; // h -> u32 (2 cells)
constexpr uintptr_t kNatTaskStartScenario     = 0x044C85F0ULL; // h + 6 cells ->
constexpr uintptr_t kNatTaskFleePed            = 0x044C5260ULL; // h, h, i32, u64 ->
constexpr uintptr_t kNatSetPedMoveRateOverride = 0x04BD6370ULL; // h, f32 -> (3 cells)
constexpr uintptr_t kNatSetPedDesiredMoveBlendRatio = 0x044C3900ULL; // h, f32 -> (3 cells)
constexpr uintptr_t kNatAddRelGroup          = 0x04BC66A0ULL; // u32 hash, u32* outHash -> b (2 cells)
constexpr uintptr_t kNatGetPedRelGroupHash   = 0x04BCD6A0ULL; // h -> u32 (2 cells)
constexpr uintptr_t kNatSetPedRelGroupHash   = 0x04BDA5D0ULL; // h, u32 -> (3 cells)
constexpr uintptr_t kNatSetRelBetweenGroups  = 0x04BDB410ULL; // i32 relType, u32 grp1, u32 grp2 -> (3 cells)
constexpr uintptr_t kNatSetBlockingNonTemp   = 0x04BD5CB0ULL; // h, b ->
constexpr uintptr_t kNatGetPedArmourAttr     = 0x04BCB960ULL; // h, i32 slot -> f32 (3 cells)
constexpr uintptr_t kNatSetPedArmourAttr     = 0x04BD79E0ULL; // h, f32, i32 ->
constexpr uintptr_t kNatSetPedMoney          = 0x04BDA140ULL; // h, i32 ->
constexpr uintptr_t kNatTaskGoStraightToCoord = 0x044C5BE0ULL; // h + 80B packed ->
constexpr uintptr_t kNatIsScreenFadedIn       = 0x03CD48C0ULL; // -> b
constexpr uintptr_t kNatGetPauseStateFlags    = 0x03E86BE0ULL; // -> u32
constexpr uintptr_t kNatClearPlayerWantedLevel = 0x03E83400ULL; // h ->
constexpr uintptr_t kNatGetPlayerWantedLevel  = 0x03E885A0ULL; // h -> i32
constexpr uintptr_t kNatSetGamePaused         = 0x03E906E0ULL; // b ->
constexpr uintptr_t kNatSetMaxWantedLevel     = 0x03E90B70ULL; // i32 ->
constexpr uintptr_t kNatSetPoliceIgnorePlayer = 0x03E90FF0ULL; // h, b ->
constexpr uintptr_t kNatSetPlayerControl      = 0x04507D60ULL; // i32, b, i32 ->
constexpr uintptr_t kNatSetPlayerModel        = 0x044FCDC0ULL; // DEAD write-only ring buffer in Build 1.0.2.1; do NOT use for morphing
constexpr uintptr_t kNatChangePlayerToPed     = 0x044FCEA0ULL; // i32, Ped, b, b, b -> b
constexpr uintptr_t kNatChangePlayerPersChar  = 0x044FCE20ULL; // u32, b, b, b, u64, i32(0) -> u64
constexpr uintptr_t kNatGetPlayerCharacterHash = 0x04500A90ULL; // u8 -> u32
constexpr uintptr_t kNatGetPartnerPed         = 0x04500980ULL; // -> Ped
constexpr uintptr_t kNatSetThisScriptCanPause = 0x03E82970ULL; // b ->
constexpr uintptr_t kNatRequestOutfitColl     = 0x03E8F4A0ULL; // -> u32
constexpr uintptr_t kNatCopyPedOutfitToColl   = 0x03E83710ULL; // Ped, u32 -> b
constexpr uintptr_t kNatCopyAppearToColl      = 0x03E835F0ULL; // Ped, u32 -> b
constexpr uintptr_t kNatInsertOutfitCollItem  = 0x03E82810ULL; // u32, u64 -> b
constexpr uintptr_t kNatForceApplyOutfitColl  = 0x03E84630ULL; // u32, u64, Ped, u32 -> b
constexpr uintptr_t kNatForceApplyOutfitOvColl = 0x03E845B0ULL; // u32, u64, Ped, u64, u64, u32 -> b
constexpr uintptr_t kNatReleaseOutfitColl     = 0x03E8EE50ULL; // u32 ->
constexpr uintptr_t kNatSetOutfitDirtLevel    = 0x04BD7530ULL; // Ped, f32 ->
constexpr uintptr_t kNatSetOutfitWetnessLevel = 0x04BD75C0ULL; // Ped, f32 ->
constexpr uintptr_t kNatKnockOffPedProp       = 0x04BD25E0ULL; // Ped, u64(0), b, b, b ->
constexpr uintptr_t kNatResetAllPedPropsVis   = 0x03C11BD0ULL; // Ped ->

// Verified Build 1.0.2.1 live look-inventory RVAs (MIT credit: ACDevkit/Kerosene & letilav0/VISE)
constexpr uintptr_t kRvaPedResolve              = 0x0526E340ULL;
constexpr uintptr_t kRvaPedPoolPtr              = 0x0ABB6918ULL;
constexpr uintptr_t kRvaOutfitCollectionRequest = 0x027993D0ULL;
constexpr uintptr_t kRvaOutfitLookup           = 0x02772490ULL;
constexpr uintptr_t kRvaOutfitLockEnter        = 0x00004B40ULL;
constexpr uintptr_t kRvaOutfitLockLeave        = 0x04D9DAB0ULL;
constexpr uintptr_t kOutfitPoolLockAddress      = 0x07895AB8ULL;
// Asks for an outfit of the game to be loaded: (out 12 bytes, asked 12 bytes, who asks, 16 bytes, two callbacks that may be empty).
constexpr uintptr_t kRvaStreamOutfit            = 0x007A0E80ULL;
constexpr uint8_t kStreamOutfitHead[16] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00, 0x00};
constexpr uintptr_t kRvaLookNewInv              = 0x01AD8D40ULL;
constexpr uintptr_t kRvaLookAttachPed           = 0x01AD8A60ULL;
constexpr uintptr_t kRvaLookFillItem            = 0x02772770ULL;
constexpr uintptr_t kRvaLookOnBuilt             = 0x0384FD20ULL;
constexpr uintptr_t kRvaLookCopy20              = 0x02FA9450ULL;
constexpr uintptr_t kRvaLookOnFailedFree        = 0x02799220ULL;
constexpr uintptr_t kRvaLookCopy4               = 0x013B41F0ULL;
constexpr uintptr_t kRvaLookDestroyNop          = 0x00004380ULL;
constexpr uintptr_t kNatSetCreateRandomCops  = 0x04BD5F60ULL; // b -> (1 cell)
constexpr uintptr_t kNatDisableAmbientRoadPop = 0x044FE260ULL; // b, b -> (2 cells)
constexpr uintptr_t kNatEnableAmbientRoadPop  = 0x044FE670ULL; // -> (0 cells)
constexpr uintptr_t kNatSetVehDensityMult     = 0x04A92990ULL; // f32 -> (1 cell)
constexpr uintptr_t kNatSetRandomVehDensity   = 0x04A90FD0ULL; // f32 -> (1 cell)
constexpr uintptr_t kNatSetParkedVehDensity   = 0x04A908C0ULL; // f32 -> (1 cell)
constexpr uintptr_t kNatSetPedDensityMult     = 0x04BD8960ULL; // f32 -> (1 cell)
constexpr uintptr_t kNatSetScenarioPedDensity = 0x04BDB5E0ULL; // f32 -> (1 cell)
constexpr uintptr_t kNatSetPlayerWantedLevel  = 0x03E91DB0ULL; // h, i32 ->
constexpr uintptr_t kNatSetClockTime          = 0x03CD69A0ULL; // i32, i32, i32, b ->
constexpr uintptr_t kNatPauseClock            = 0x03CD53C0ULL; // b ->
constexpr uintptr_t kNatSetWeatherType        = 0x03E920D0ULL; // u32, b, b, b, f32, b, b ->
constexpr uintptr_t kWeatherPlaceFn           = 0x01CD5210ULL; // hash -> its place in the list, or -1
constexpr uintptr_t kWeatherShorts            = 0x0AB45ED4ULL; // u32 count, then the list of {short name, own name}
constexpr uintptr_t kWeatherTypes             = 0x0AB45E80ULL; // u32 count; the list is at +0x38, 0x38 bytes each
constexpr uintptr_t kWeatherPair              = 0x0AB46190ULL; // the place of the one that goes, and of the one that comes
constexpr uintptr_t kNatCreateVehicle         = 0x04A80260ULL; // 0x60B struct + u64 + i32 -> u64
constexpr uintptr_t kNatDeleteVehicle         = 0x04A80530ULL; // h* ->
constexpr uintptr_t kNatSetVehicleFixed       = 0x04A93300ULL; // h ->
constexpr uintptr_t kNatCreateObject         = 0x04C129C0ULL; // u64, v3, b, b, i32, b, b, i32, u64, i32 -> u64
constexpr uintptr_t kNatGiveWeaponToPed      = 0x04A87F20ULL; // h + 0x30B struct + u64 + i32 -> u64
constexpr uintptr_t kNatIsWeaponValid        = 0x04A8BA90ULL; // u32 -> b
constexpr uintptr_t kNatRefillAmmoCurrentWeapon = 0x04A8CA20ULL; // h -> b
constexpr uintptr_t kNatSetPedInfiniteAmmoAll = 0x04A90BD0ULL; // h, b ->
constexpr uint32_t  kBlipStyleDebugPink      = 0x9A7FB0BFU;

// Verified Build 1.0.2.1 spatial grid enumeration & lock RVAs (ScarlettSync Phase 3)
constexpr uintptr_t kRvaScriptEntityMutex    = 0x0AAD44E0ULL;
constexpr uintptr_t kRvaScriptMutexLock      = 0x00004B40ULL;
constexpr uintptr_t kRvaScriptMutexUnlock    = 0x04D9DAB0ULL;
constexpr uintptr_t kRvaVehicleSpatialGrid   = 0x0A9EC940ULL;
constexpr uintptr_t kRvaPedSpatialGrid       = 0x0AB72E08ULL;
constexpr uintptr_t kRvaSpatialFindInSphere  = 0x04F8D270ULL;
constexpr uintptr_t kRvaCreateVehHandle      = 0x01FBBAC0ULL;
constexpr uintptr_t kRvaCreatePedHandle      = 0x002A6520ULL;

// Verified Build 1.0.2.1 vehicle damage & ambient inspection native RVAs (ScarlettSync Phase 4 + Capa 1)
constexpr uintptr_t kNatGetVehicleBodyHealth       = 0x04A86150ULL; // h -> f32 (2 cells)
constexpr uintptr_t kNatGetVehicleEngineHealth     = 0x04A865D0ULL; // h -> f32 (2 cells)
constexpr uintptr_t kNatSetVehicleBodyHealth       = 0x04A91FD0ULL; // h, f32 -> (3 cells)
constexpr uintptr_t kNatSetVehicleEngineHealth     = 0x04A93100ULL; // h, f32 -> (3 cells; 0x04A90D90 was _SET_PETROL_LEVEL_FRACTION)
constexpr uintptr_t kNatIsVehicleTyreBurst         = 0x04A8AAF0ULL; // h, i32, b -> b (4 cells)
constexpr uintptr_t kNatSetVehicleTyreBurst        = 0x04A94C70ULL; // h, i32, b, f32 -> (5 cells)
constexpr uintptr_t kNatSetVehicleTyreFixed        = 0x04A94CE0ULL; // h, i32 -> (3 cells)
constexpr uintptr_t kNatSetVehicleDoorBroken       = 0x04A92BC0ULL; // h, i32, b -> (4 cells)
constexpr uintptr_t kNatSetVehicleDoorOpen         = 0x04A92E20ULL; // h, i32, b, b -> (5 cells)
constexpr uintptr_t kNatSetVehicleDoorsShut        = 0x04A93040ULL; // h, b -> (3 cells)
constexpr uintptr_t kNatSmashVehicleWindow         = 0x04A95660ULL; // h, i32 -> (3 cells)
constexpr uintptr_t kNatIsVehicleDoorDamaged       = 0x04A89F80ULL; // h, i32 -> b (3 cells); also yes for one that is only open
constexpr uintptr_t kNatIsVehicleDoorBroken        = 0x04A89F20ULL; // h, i32 -> b (3 cells, hash 0xFD52CBFD168644A9); it came off
constexpr uintptr_t kNatIsVehicleWindowIntact      = 0x04A8ABD0ULL; // h, i32 -> b (3 cells)
constexpr uintptr_t kNatGetVehiclePermanentDeform  = 0x04A86F50ULL; // h -> f32 (2 cells)
constexpr uintptr_t kNatGetVehicleBodyDamageLevel  = 0x02B78CE0ULL; // h -> f32 (2 cells)
constexpr uintptr_t kNatGetVehicleEngineDamageLevel= 0x02B78D50ULL; // h -> f32 (2 cells)
constexpr uintptr_t kNatGetVehiclePartGroupDamage  = 0x02B78DC0ULL; // h, u32 group -> f32 (3 cells)
constexpr uintptr_t kNatSetVehiclePartGroupDamage  = 0x02B79510ULL; // h, u32 group, f32 dmg, b, b, h instigator, i32 -> (9 cells)
constexpr uintptr_t kNatGetVehiclePartRelDamage    = 0x02B79000ULL; // h, u32 part -> f32 (3 cells)
constexpr uintptr_t kNatSetVehiclePartDamage       = 0x02B79400ULL; // h, u32 part, f32 dmg, b, b, h instigator, i32 -> (9 cells)
constexpr uintptr_t kNatSetClearVehicleDamage      = 0x04A8EAB0ULL; // h -> (2 cells)
constexpr uintptr_t kNatGetIsLeftHeadlightDamaged  = 0x04A838A0ULL; // h -> b (2 cells)
constexpr uintptr_t kNatGetIsRightHeadlightDamaged = 0x04A83900ULL; // h -> b (2 cells)
constexpr uint32_t  kVehDmgGroupEngine             = 0xC647B0E0U;
constexpr uint32_t  kVehDmgGroupBody               = 0x7570E9F7U;
constexpr uint32_t  kVehDmgGroupPetrolTank         = 0x1A5B72CCU;
constexpr uintptr_t kNatIsEntityAMissionEntity     = 0x03C0D820ULL; // h -> b (2 cells)
constexpr uintptr_t kNatIsEntityDead               = 0x03C0DDB0ULL; // h -> b (2 cells)
constexpr uintptr_t kNatIsPedAPlayer               = 0x04BCFB50ULL; // h -> b (2 cells)

// Verified Build 1.0.2.1 Online Pause & Story Purge native RVAs (Tanda 35)
constexpr uintptr_t kNatIsPlayerSwitchInProgress   = 0x0445FE00ULL; // -> b (0 cells)
constexpr uintptr_t kNatStopPlayerSwitch           = 0x04464E70ULL; // -> (0 cells)
constexpr uintptr_t kNatIsSwitchPartnerActive      = 0x04503D50ULL; // -> b (0 cells)
constexpr uintptr_t kNatSetIsSwitchPartnerActive   = 0x04506590ULL; // b -> (1 cell)
constexpr uintptr_t kNatDisableControlAction       = 0x04BC94F0ULL; // i32, u32, b -> (3 cells)
constexpr uintptr_t kNatIsSpecialAbilityActive     = 0x045038E0ULL; // h, i32 slot -> b (3 cells)
constexpr uintptr_t kNatEndSpecialAbility          = 0x04509250ULL; // h, i32 slot, b -> (4 cells)
constexpr uintptr_t kNatSetMissionHudTrackerEnabled= 0x044CDFC0ULL; // b -> (1 cell)
constexpr uintptr_t kNatSetMissionHudObjectiveVis  = 0x044CDBF0ULL; // b -> (1 cell)
constexpr uintptr_t kNatSetMissionHudNotifVisible  = 0x044CDBA0ULL; // b -> (1 cell)
constexpr uintptr_t kNatSetMissionHudListVisible   = 0x044CDB00ULL; // b -> (1 cell)
constexpr uintptr_t kNatDisablePendingItemsFrame   = 0x03E83BE0ULL; // -> (0 cells)
constexpr uintptr_t kNatPauseAllPerscharSpawning   = 0x04BD2BA0ULL; // -> (0 cells)
constexpr uintptr_t kNatIsCutscenePlaying          = 0x04BF56C0ULL; // -> b (0 cells)
constexpr uintptr_t kNatCloseAllUiApps             = 0x044BC860ULL; // -> b (0 cells)

// Verified Build 1.0.2.1 Scripted Camera & Ground Probe RVAs (Tanda 32 Character Studio)
constexpr uintptr_t kNatCreateCameraWithParams = 0x03CCFEE0ULL; // u32, v3, v3, f32, b, i32 -> i32 (8 cells)
constexpr uintptr_t kNatDestroyCam             = 0x03CD00E0ULL; // i32, b -> (2 cells)
constexpr uintptr_t kNatDoesCamExist           = 0x03CD0250ULL; // i32 -> b (1 cell)
constexpr uintptr_t kNatPointCamAtCoord        = 0x03CD5500ULL; // i32, v3 -> (3 cells)
constexpr uintptr_t kNatRenderScriptCams       = 0x03CD5EE0ULL; // b, b, i32, b, b, i32 -> (6 cells)
constexpr uintptr_t kNatSetCamActive           = 0x03CD64A0ULL; // i32, b -> (2 cells)
constexpr uintptr_t kNatStartShapeTestRay    = 0x04462E00ULL; // v3, v3, i32, h, i32 -> i32 (8 cells), made at once
constexpr uintptr_t kNatGetShapeTestResult   = 0x0445F390ULL; // i32, i32*, v3*, v3*, h*, b -> i32: 2 is ready (6 cells)
constexpr uintptr_t kNatSetCamCoord            = 0x03CD6540ULL; // i32, v3, b -> (4 cells)
constexpr uintptr_t kNatSetCamFov              = 0x03CD6640ULL; // i32, f32 -> (2 cells)
constexpr uintptr_t kNatGetGroundZAndNormal    = 0x03E85910ULL; // v3, f32*, v3* -> b (4 cells)

// Verified Build 1.0.2.1 Vehicle Customization / Color / Livery / Police Extras RVAs
constexpr uintptr_t kRvaVehicleResolve         = 0x00D35050ULL; // const NativeHandle* -> CVehicle*
constexpr uintptr_t kRvaVehicleControls        = 0x04EC2D10ULL; // u32 entityId -> what the driver does with it, or null
constexpr uintptr_t kRvaGetVehCustomComp       = 0x04E68150ULL; // u32 entityId -> CVehicleCustomization*
constexpr uintptr_t kNatApplyVehModItem        = 0x04A7E390ULL; // veh, u32 itemHash -> (3 cells, hash 0xF8D9720AB9633C40)
constexpr uintptr_t kNatRemoveVehModItem       = 0x04A8CF40ULL; // veh, u32 itemHash -> (3 cells, hash 0xBAF45734DD937C4E)
constexpr uintptr_t kNatGetVehPresetHash       = 0x04A86E10ULL; // veh -> u32 (2 cells, hash 0x987CB4E695EEC1BF)
constexpr uintptr_t kNatApplyVehPreset         = 0x04A7E950ULL; // veh, u32 preset (3 cells, hash 0x6641A3E95C5A9BCF)
constexpr uintptr_t kNatAttachVehToTrailer     = 0x04A7F030ULL; // veh, trailer, f32 (5 cells)
constexpr uintptr_t kNatGetVehTrailerVehicle   = 0x04A87240ULL; // veh, NativeHandle* out (3 cells)

struct RageNativeCallCtx {
    uint64_t* args;
    uint64_t* ret;
    int32_t   argCount;
    int32_t   pad;
};

struct alignas(16) NativeHandle {
    uint64_t lo = 0;
    uint64_t hi = 0;
    bool IsValid() const { return lo != 0 || hi != 0; }
    bool operator==(const NativeHandle& o) const { return lo == o.lo && hi == o.hi; }
    bool operator!=(const NativeHandle& o) const { return !(*this == o); }
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

using NativeHandlerFn = void(__fastcall*)(RageNativeCallCtx* ctx);

inline uint32_t FloatToU32(float f) {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    return bits;
}

inline float U32ToFloat(uint64_t slot) {
    uint32_t bits = static_cast<uint32_t>(slot & 0xFFFFFFFFULL);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

inline uint64_t ElapsedMs(uint64_t nowMs, uint64_t prevMs) noexcept {
    return (nowMs > prevMs) ? (nowMs - prevMs) : 0ULL;
}

inline uint32_t JoaatLower(const char* s) {
    uint32_t h = 0;
    if (!s) return 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        h += static_cast<unsigned char>(c);
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}




inline void InvokeNative(uintptr_t base, uintptr_t rva, uint64_t* args, int32_t argCount, uint64_t* ret) {
    uint64_t dummyArgs[2]{};
    uint64_t dummyRet[4]{};
    RageNativeCallCtx ctx{};
    ctx.args = args ? args : dummyArgs;
    ctx.ret = ret ? ret : dummyRet;
    ctx.argCount = argCount;
    ctx.pad = 0;
    calls::Run(rva, reinterpret_cast<void(__fastcall*)(void*)>(base + rva), &ctx, ctx.args, argCount, ret == nullptr);
}

inline void LockScriptHeap(uintptr_t base) {
    if (!base) return;
    auto fn = reinterpret_cast<void(__fastcall*)()>(base + kRvaLockScriptHeap);
    fn();
}

inline void UnlockScriptHeap(uintptr_t base) {
    if (!base) return;
    auto fn = reinterpret_cast<void(__fastcall*)()>(base + kRvaUnlockScriptHeap);
    fn();
}

inline void InvokeNativeWithScriptHeapLock(uintptr_t base, uintptr_t rva, uint64_t* args, int32_t argCount, uint64_t* ret) {
    if (!base) return;
    LockScriptHeap(base);
    __try {
        InvokeNative(base, rva, args, argCount, ret);
    } __finally {
        UnlockScriptHeap(base);
    }
}

inline void* GetScriptProgram(void* scrVmContext) {
    if (!scrVmContext) return nullptr;
    void** vtbl = *reinterpret_cast<void***>(scrVmContext);
    if (!vtbl || !vtbl[4]) return nullptr;
    auto fn = reinterpret_cast<void*(__fastcall*)(void*)>(vtbl[4]);
    return fn(scrVmContext);
}

struct PedTaskTypeInfo {
    int32_t  typeId = -1;
    uint64_t typeHash = 0;
    uint64_t gcWord = 0;
    uint32_t kind = 0;
    uint16_t payloadSize = 0;
    uint8_t  alignShift = 0;
    uint8_t  pad = 0;
    uint64_t gcSpan = 0;
    bool     wasRedirected = false;
    uint32_t totalTypesScanned = 0;
    uint32_t redirectedCount = 0;
    uint32_t kindCounts[8]{};
    uint32_t taskLikeByKind[8]{};
    bool     sawTaskInt64 = false;
    uint64_t taskInt64Gc = 0;
    uint16_t taskInt64Pay = 0;
    uint8_t  taskInt64Al = 0;
    uint8_t  taskInt64Pad = 0;
    uint64_t sampleGcWord = 0;
    uint16_t samplePayload = 0;
    uint8_t  sampleAlign = 0;
    uint8_t  samplePad = 0;
    bool     hasBestExactAligned = false;
};

inline const uint8_t* ResolveScrType(uintptr_t base, const uint8_t* rawType, bool& outWasRedirected) {
    outWasRedirected = false;
    if (!rawType) return nullptr;
    if (*reinterpret_cast<const int32_t*>(rawType + 0x6C) >= 0) {
        return rawType;
    }
    if (!base) return nullptr;
    auto fn = reinterpret_cast<const uint8_t*(__fastcall*)(const void*)>(base + kRvaResolveRedirectedScrType);
    const uint8_t* entry = fn(rawType);
    if (!entry) return nullptr;
    outWasRedirected = true;
    return *reinterpret_cast<const uint8_t* const*>(entry + 0x08);
}

inline uint64_t ComputeGcSpanAligned(uint64_t gcWord) {
    const uint32_t kind = static_cast<uint32_t>(gcWord & 7ULL);
    uint64_t raw = 0;
    switch (kind) {
        case 6: raw = (gcWord >> 3); break;
        case 5: {
            const uint64_t qwords = (gcWord >> 3) & 0x1FFULL;
            if (qwords == 0) return 0;
            return ((qwords * 8ULL + 0x18ULL + 7ULL) & ~7ULL);
        }
        case 1: raw = ((gcWord >> 3) & 0x0FFFFFFFFFFFFFFFULL); break;
        case 2: raw = (gcWord & 0x7FFFFFFFFFFFFFF8ULL); break;
        case 3: raw = (gcWord & 0xFF8ULL); break;
        case 4: raw = (gcWord & 0xFFF8ULL); break;
        default: return 0;
    }
    return ((raw + 8ULL + 7ULL) & ~7ULL);
}

/// How many groups of types a program has loaded.
inline uint32_t TypeGroupsOf(const void* scrProgram) { return *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(scrProgram) + 0x144); }

inline int32_t FindPedTaskTypeId(uintptr_t base, void* scrProgram, PedTaskTypeInfo& outInfo) {
    outInfo = PedTaskTypeInfo{};
    if (!scrProgram) return -1;

    const auto* prog = reinterpret_cast<const uint8_t*>(scrProgram);
    const uint32_t rangeCount = *reinterpret_cast<const uint32_t*>(prog + 0x144);
    const auto* ranges = *reinterpret_cast<const uint8_t* const*>(prog + 0x148);
    if (!ranges || rangeCount == 0 || rangeCount > 4096U) return -1;

    PedTaskTypeInfo bestExact0x3025{};
    PedTaskTypeInfo bestTask16{};
    PedTaskTypeInfo bestKind5Cap16{};
    PedTaskTypeInfo bestFallback{};

    for (uint32_t r = 0; r < rangeCount; ++r) {
        const uint8_t* entry = ranges + static_cast<size_t>(r) * 0x18U;
        const auto* mod = *reinterpret_cast<const uint8_t* const*>(entry + 0x00);
        const uint32_t baseId = *reinterpret_cast<const uint32_t*>(entry + 0x10);
        const uint32_t endId = *reinterpret_cast<const uint32_t*>(entry + 0x14);
        if (!mod || endId <= baseId) continue;

        const uint32_t modTypeCount = *reinterpret_cast<const uint32_t*>(mod + 0x2C);
        const auto* types = *reinterpret_cast<const uint8_t* const*>(mod + 0x30);
        if (!types) continue;

        uint32_t count = endId - baseId;
        if (modTypeCount > 0 && modTypeCount < count) count = modTypeCount;
        if (count > 65536U) count = 65536U;

        for (uint32_t i = 0; i < count; ++i) {
            bool wasRedirected = false;
            const uint8_t* t = ResolveScrType(base, types + static_cast<size_t>(i) * 0x88U, wasRedirected);
            if (!t) continue;
            if (wasRedirected) ++outInfo.redirectedCount;

            const uint64_t gcWord = *reinterpret_cast<const uint64_t*>(t + 0x08);
            const uint32_t kind = static_cast<uint32_t>(gcWord & 7ULL);
            ++outInfo.totalTypesScanned;
            ++outInfo.kindCounts[kind];

            const uint64_t typeHash = *reinterpret_cast<const uint64_t*>(t + 0x10);
            const uint16_t payloadSize = *reinterpret_cast<const uint16_t*>(t + 0x70);
            const uint8_t alignShift = *reinterpret_cast<const uint8_t*>(t + 0x72);
            const uint8_t pad = *reinterpret_cast<const uint8_t*>(t + 0x73);

            if (typeHash == kHashTaskInt64 && !outInfo.sawTaskInt64) {
                outInfo.sawTaskInt64 = true;
                outInfo.taskInt64Gc = gcWord;
                outInfo.taskInt64Pay = payloadSize;
                outInfo.taskInt64Al = alignShift;
                outInfo.taskInt64Pad = pad;
            }
            if (payloadSize >= 16U && outInfo.sampleGcWord == 0) {
                outInfo.sampleGcWord = gcWord;
                outInfo.samplePayload = payloadSize;
                outInfo.sampleAlign = alignShift;
                outInfo.samplePad = pad;
            }

            const uint64_t allocSizeAligned = (0x18ULL + payloadSize + 7ULL) & ~7ULL;
            const uint64_t gcSpan = ComputeGcSpanAligned(gcWord);
            if (gcSpan == allocSizeAligned) {
                ++outInfo.taskLikeByKind[kind];
            } else {
                continue;
            }

            if (kind != 5U) continue;
            const uint64_t qwords = (gcWord >> 3) & 0x1FFULL;
            if (qwords == 0) continue;
            if (alignShift > 4U) continue;
            const uint32_t headerPad = (alignShift == 3U) ? 16U : (1U << alignShift);
            if (payloadSize < static_cast<uint32_t>(pad) + headerPad + 16U) continue;

            const uint64_t bitmap = (gcWord >> 12);
            const uint32_t resultStartSlot = headerPad / 8U;
            const uint64_t resultMask = (3ULL << resultStartSlot);
            if (resultStartSlot >= 50U || (bitmap & resultMask) != 0ULL) continue;

            const uint32_t capacity = (static_cast<uint32_t>(payloadSize) - pad) - headerPad;
            PedTaskTypeInfo cand{};
            cand.typeId = static_cast<int32_t>(baseId + i);
            cand.typeHash = typeHash;
            cand.gcWord = gcWord;
            cand.kind = kind;
            cand.payloadSize = payloadSize;
            cand.alignShift = alignShift;
            cand.pad = pad;
            cand.gcSpan = gcSpan;
            cand.wasRedirected = wasRedirected;

            const bool isAligned16 = (alignShift == 3U || alignShift == 4U);
            if (gcWord == 0x3025ULL && capacity == 16U && alignShift == 3U && pad == 0 &&
                bestExact0x3025.typeId < 0) {
                bestExact0x3025 = cand;
            } else if (bitmap == 0x3ULL && capacity == 16U && isAligned16 && bestTask16.typeId < 0) {
                bestTask16 = cand;
            } else if (capacity == 16U && isAligned16 && bestKind5Cap16.typeId < 0) {
                bestKind5Cap16 = cand;
            } else if (capacity >= 16U && payloadSize <= 128U && bestFallback.typeId < 0) {
                bestFallback = cand;
            }
        }
    }

    const PedTaskTypeInfo* chosen = nullptr;
    if (bestExact0x3025.typeId >= 0) chosen = &bestExact0x3025;
    else if (bestTask16.typeId >= 0) chosen = &bestTask16;
    else if (bestKind5Cap16.typeId >= 0) chosen = &bestKind5Cap16;
    else if (bestFallback.typeId >= 0) chosen = &bestFallback;

    if (chosen) {
        outInfo.typeId = chosen->typeId;
        outInfo.typeHash = chosen->typeHash;
        outInfo.gcWord = chosen->gcWord;
        outInfo.kind = chosen->kind;
        outInfo.payloadSize = chosen->payloadSize;
        outInfo.alignShift = chosen->alignShift;
        outInfo.pad = chosen->pad;
        outInfo.gcSpan = chosen->gcSpan;
        outInfo.wasRedirected = chosen->wasRedirected;
    }
    return outInfo.typeId;
}

inline void* GetCurrentScriptHandler(uintptr_t base) {
    if (!base) return nullptr;
    auto fn = reinterpret_cast<void*(__fastcall*)()>(base + kRvaGetCurrentScriptHandler);
    return fn();
}

inline bool IsLoadingScreenActive(uintptr_t base) {
    if (!base) return true;
    return *reinterpret_cast<const volatile uint32_t*>(base + kRvaLoadingScreenActive) != 0;
}

inline bool IsInGameplay(uintptr_t base) {
    if (!base) return false;
    uint64_t localPlayer = *reinterpret_cast<const volatile uint64_t*>(base + kRvaLocalPlayer);
    return localPlayer != 0;
}

inline bool IsScreenFadedIn(uintptr_t base) {
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsScreenFadedIn, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsGamePaused(uintptr_t base) {
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPauseStateFlags, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void ClearPauseFlags(uintptr_t base) {
    if (!base) return;
    uint64_t args[2] = {0ULL, 0ULL};
    InvokeNative(base, kNatSetGamePaused, args, 1, nullptr);
}

inline NativeHandle GetLocalPlayerPed(uintptr_t base) {
    uint64_t ret[4]{};
    InvokeNative(base, kNatPlayerPedId, nullptr, 0, ret);
    return NativeHandle{ret[0], ret[1]};
}

inline Vec3 GetEntityCoords(uintptr_t base, NativeHandle h, bool alive = true) {
    uint64_t args[3] = {h.lo, h.hi, alive ? 1ULL : 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityCoords, args, 3, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline float GetEntityHeading(uintptr_t base, NativeHandle h) {
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityHeading, args, 2, ret);
    return U32ToFloat(ret[0]);
}

inline float GetEntitySpeed(uintptr_t base, NativeHandle h) {
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntitySpeed, args, 2, ret);
    return U32ToFloat(ret[0]);
}

inline Vec3 GetEntityVelocity(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return Vec3{};
    uint64_t args[3] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(-1)),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityVelocity, args, 3, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline Vec3 GetEntityRotation(uintptr_t base, NativeHandle h, int32_t rotOrder = 2) {
    if (!base || !h.IsValid()) return Vec3{};
    uint64_t args[3] = {h.lo, h.hi, static_cast<uint64_t>(static_cast<uint32_t>(rotOrder))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityRotation, args, 3, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline void SetEntityVelocity(uintptr_t base, NativeHandle h, float vx, float vy, float vz) {
    if (!base || !h.IsValid()) return;
    uint64_t args[4] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(FloatToU32(vx)) | (static_cast<uint64_t>(FloatToU32(vy)) << 32),
        static_cast<uint64_t>(FloatToU32(vz)),
    };
    InvokeNative(base, kNatSetEntityVelocity, args, 4, nullptr);
}

inline void SetEntityRotation(
    uintptr_t base,
    NativeHandle h,
    float pitch,
    float roll,
    float yaw,
    int32_t rotOrder = 2) {
    if (!base || !h.IsValid()) return;
    uint64_t args[6] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(FloatToU32(pitch)) | (static_cast<uint64_t>(FloatToU32(roll)) << 32),
        static_cast<uint64_t>(FloatToU32(yaw)),
        static_cast<uint64_t>(static_cast<uint32_t>(rotOrder)),
        1ULL,
    };
    InvokeNative(base, kNatSetEntityRotation, args, 6, nullptr);
}

inline void SetEntityCanBeDamaged(uintptr_t base, NativeHandle h, bool toggle) {
    if (!base || !h.IsValid()) return;
    uint64_t args[3] = {h.lo, h.hi, toggle ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetEntityCanBeDamaged, args, 3, nullptr);
}

inline bool IsPedShooting(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return false;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedShooting, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void ApplyDamageToPed(
    uintptr_t base,
    NativeHandle victim,
    int32_t damage,
    NativeHandle instigator,
    uint32_t weaponHash = 0,
    int32_t bone = kNoBone) {
    if (!base || !victim.IsValid() || damage <= 0) return;
    uint64_t args[8] = {
        victim.lo,
        victim.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(damage)),
        static_cast<uint64_t>(static_cast<uint32_t>(bone)),
        instigator.lo,
        instigator.hi,
        0ULL,
        static_cast<uint64_t>(weaponHash),
    };
    InvokeNative(base, kNatApplyDamageToPed, args, 8, nullptr);
}

/// Where the game says that it was hit the last time, or kNoBone.
inline int32_t GetPedLastDamageBone(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return kNoBone;
    alignas(16) uint64_t out[2]{};
    uint64_t args[3] = {h.lo, h.hi, reinterpret_cast<uint64_t>(out)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedLastDamageBone, args, 3, ret);
    const int32_t bone = static_cast<int32_t>(static_cast<uint32_t>(out[0]));
    return (ret[0] & 0xFF) != 0 && bone > 0 && bone <= 0xFFFF ? bone : kNoBone;
}

inline int32_t GetPedArmour(uintptr_t base, NativeHandle ped, int32_t slot = 0) {
    if (!base || !ped.IsValid()) return 0;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(static_cast<uint32_t>(slot))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedArmourAttr, args, 3, ret);
    float f = U32ToFloat(ret[0]);
    return (f > 0.0f) ? static_cast<int32_t>(f + 0.5f) : 0;
}

inline Vec3 GetPedBoneCoords(
    uintptr_t base,
    NativeHandle h,
    int32_t boneId,
    float offsetX,
    float offsetY,
    float offsetZ) {
    if (!base || !h.IsValid()) return Vec3{};
    uint64_t args[5] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(boneId)),
        static_cast<uint64_t>(FloatToU32(offsetX)) | (static_cast<uint64_t>(FloatToU32(offsetY)) << 32),
        static_cast<uint64_t>(FloatToU32(offsetZ)),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedBoneCoords, args, 5, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline int32_t GetSeatPedIsUsing(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return kNativeNoSeat;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetSeatPedIsUsing, args, 2, ret);
    int32_t seat = static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
    return (seat >= -1 && seat <= 15) ? seat : kNativeNoSeat;
}

inline NativeHandle GetPedInVehicleSeat(uintptr_t base, NativeHandle veh, int32_t nativeSeat) {
    if (!base || !veh.IsValid()) return NativeHandle{};
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(nativeSeat))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedInVehicleSeat, args, 3, ret);
    return NativeHandle{ret[0], ret[1]};
}

inline bool IsVehicleSeatFree(uintptr_t base, NativeHandle veh, int32_t nativeSeat) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(nativeSeat))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleSeatFree, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline int32_t GetVehicleMaxNumberOfPassengers(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 0;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehMaxPassengers, args, 2, ret);
    int32_t n = static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
    return (n > 0 && n <= 16) ? n : 0;
}

inline NativeHandle GetVehiclePedIsEntering(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return NativeHandle{};
    uint64_t args[3] = {ped.lo, ped.hi, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehPedIsEntering, args, 3, ret);
    return NativeHandle{ret[0], ret[1]};
}

inline int32_t GetSeatPedIsTryingToEnter(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return kNativeNoSeat;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetSeatTryingEnter, args, 2, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void SetVehicleExclusiveDriver(uintptr_t base, NativeHandle veh, NativeHandle ped, int32_t index = 0) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[5] = {
        veh.lo,
        veh.hi,
        ped.lo,
        ped.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(index)),
    };
    InvokeNative(base, kNatSetVehExclDriver, args, 5, nullptr);
}

inline void SetVehicleIndividualDoorsLocked(uintptr_t base, NativeHandle veh, int32_t doorIdx, int32_t lockState) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[4] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(doorIdx)),
        static_cast<uint64_t>(static_cast<uint32_t>(lockState)),
    };
    InvokeNative(base, kNatSetVehIndivDoorLock, args, 4, nullptr);
}

inline Vec3 GetEntitySpeedVector(uintptr_t base, NativeHandle h, bool relative = true) {
    if (!base || !h.IsValid()) return Vec3{};
    uint64_t args[3] = {h.lo, h.hi, relative ? 1ULL : 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntitySpeedVector, args, 3, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline void SetEntityAngularVelocity(uintptr_t base, NativeHandle h, float wx, float wy, float wz) {
    if (!base || !h.IsValid()) return;
    uint64_t args[4] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(FloatToU32(wx)) | (static_cast<uint64_t>(FloatToU32(wy)) << 32),
        static_cast<uint64_t>(FloatToU32(wz)),
    };
    InvokeNative(base, kNatSetEntityAngularVel, args, 4, nullptr);
}

inline bool GetIsVehicleEngineRunning(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetIsVehEngineRunning, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsVehicleSirenOn(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleSirenOn, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetVehicleBrakeLights(uintptr_t base, NativeHandle veh, bool on) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {veh.lo, veh.hi, on ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleBrakeLights, args, 3, nullptr);
}

inline void SetVehicleEngineOn(
    uintptr_t base,
    NativeHandle veh,
    bool value,
    bool instantly = true,
    bool disableAutoStart = false) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[5] = {
        veh.lo,
        veh.hi,
        value ? 1ULL : 0ULL,
        instantly ? 1ULL : 0ULL,
        disableAutoStart ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetVehicleEngineOn, args, 5, nullptr);
}

inline void SetVehicleForwardSpeed(uintptr_t base, NativeHandle veh, float speed, bool flag = false) {
    if (!base || !veh.IsValid()) return;
    float s = (speed == speed) ? speed : 0.0f;
    uint64_t args[4] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(FloatToU32(s)),
        flag ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetVehicleForwardSpeed, args, 4, nullptr);
}

inline void SetVehicleFullbeam(uintptr_t base, NativeHandle veh, bool on) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {veh.lo, veh.hi, on ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleFullbeam, args, 3, nullptr);
}

/// The steering and the handbrake of a vehicle are in a store that not all of them have. The natives that use it do not look, and
/// they break holding a lock of the game: it waits for that lock and closes half a minute later (2026-12-25).
inline bool HasVehicleControls(uintptr_t base, NativeHandle veh) noexcept {
    if (!base || !veh.IsValid()) return false;
    alignas(16) NativeHandle h = veh;
    __try {
        const uintptr_t v = reinterpret_cast<uintptr_t(__fastcall*)(const NativeHandle*)>(base + kRvaVehicleResolve)(&h);
        return v != 0 && reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(base + kRvaVehicleControls)(*reinterpret_cast<const uint32_t*>(v + 0x9C)) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline void SetVehicleHandbrake(uintptr_t base, NativeHandle veh, bool on) {
    if (!HasVehicleControls(base, veh)) return;
    uint64_t args[3] = {veh.lo, veh.hi, on ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleHandbrake, args, 3, nullptr);
}

inline void SetVehicleIndicatorLights(uintptr_t base, NativeHandle veh, bool leftSignal, bool on) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[4] = {veh.lo, veh.hi, leftSignal ? 1ULL : 0ULL, on ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleIndicator, args, 4, nullptr);
}

inline void SetVehicleLights(uintptr_t base, NativeHandle veh, int32_t state) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(state))};
    InvokeNative(base, kNatSetVehicleLights, args, 3, nullptr);
}

inline void SetVehicleSiren(uintptr_t base, NativeHandle veh, bool on) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {veh.lo, veh.hi, on ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleSiren, args, 3, nullptr);
}

inline void SetVehicleSteerBias(uintptr_t base, NativeHandle veh, float bias) {
    if (!HasVehicleControls(base, veh)) return;
    float b = (bias == bias) ? bias : 0.0f;
    if (b < -1.0f) b = -1.0f;
    if (b > 1.0f) b = 1.0f;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(FloatToU32(b))};
    InvokeNative(base, kNatSetVehicleSteerBias, args, 3, nullptr);
}

inline void TaskEnterVehicle(
    uintptr_t base,
    NativeHandle ped,
    NativeHandle veh,
    int32_t timeoutMs,
    int32_t nativeSeat,
    float speed = 2.0f,
    int32_t flags = 1) {
    if (!base || !ped.IsValid() || !veh.IsValid()) return;
    uint64_t args[8] = {
        ped.lo,
        ped.hi,
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(timeoutMs)),
        static_cast<uint64_t>(static_cast<uint32_t>(nativeSeat)),
        static_cast<uint64_t>(FloatToU32(speed)),
        static_cast<uint64_t>(static_cast<uint32_t>(flags)),
    };
    InvokeNative(base, kNatTaskEnterVehicle, args, 8, nullptr);
}

inline void TaskWarpPedIntoVehicle(uintptr_t base, NativeHandle ped, NativeHandle veh, int32_t nativeSeat) {
    if (!base || !ped.IsValid() || !veh.IsValid()) return;
    uint64_t args[5] = {
        ped.lo,
        ped.hi,
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(nativeSeat)),
    };
    InvokeNative(base, kNatTaskWarpPedIntoVeh, args, 5, nullptr);
}

inline Vec3 GetGameplayCamCoord(uintptr_t base) {
    if (!base) return Vec3{};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetGameplayCamCoord, nullptr, 0, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

/// What a line between two points meets first. Made at once, in the same call.
/// @returns -1 when the game does not say, 0 with nothing in the way, 1 when something is
inline int FirstInTheWay(uintptr_t base, const Vec3& from, const Vec3& to, NativeHandle ignore, Vec3& at, NativeHandle& what) {
    at = Vec3{}; what = NativeHandle{};
    if (!base) return -1;
    uint64_t args[8] = {
        static_cast<uint64_t>(FloatToU32(from.x)) | (static_cast<uint64_t>(FloatToU32(from.y)) << 32), static_cast<uint64_t>(FloatToU32(from.z)),
        static_cast<uint64_t>(FloatToU32(to.x)) | (static_cast<uint64_t>(FloatToU32(to.y)) << 32), static_cast<uint64_t>(FloatToU32(to.z)),
        0xFFFFFFFFULL,  // the map, cars, people, things and plants
        ignore.lo, ignore.hi, 7};  // not glass, nor what can be walked through
    uint64_t test[4]{};
    InvokeNative(base, kNatStartShapeTestRay, args, 8, test);
    if (static_cast<uint32_t>(test[0]) == 0) return -1;
    // The game writes these sixteen bytes at a time and closes if they are not aligned.
    alignas(16) uint32_t hit[4]{};
    alignas(16) float end[4]{};
    alignas(16) float normal[4]{};
    alignas(16) uint64_t entity[2]{};
    uint64_t ask[6] = {static_cast<uint32_t>(test[0]), reinterpret_cast<uint64_t>(hit), reinterpret_cast<uint64_t>(end), reinterpret_cast<uint64_t>(normal), reinterpret_cast<uint64_t>(entity), 0};
    uint64_t ready[4]{};
    InvokeNative(base, kNatGetShapeTestResult, ask, 6, ready);
    if (static_cast<uint32_t>(ready[0]) != 2) return -1;
    if (hit[0] == 0) return 0;
    at = Vec3{end[0], end[1], end[2], 0.0f};
    what.lo = entity[0]; what.hi = entity[1];
    return 1;
}

inline Vec3 GetGameplayCamRot(uintptr_t base, int32_t rotOrder = 2) {
    if (!base) return Vec3{};
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(rotOrder)), 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetGameplayCamRot, args, 1, ret);
    return Vec3{U32ToFloat(ret[0]), U32ToFloat(ret[0] >> 32), U32ToFloat(ret[1]), 0.0f};
}

inline bool IsPlayerFreeAiming(uintptr_t base, int32_t playerIdx = 0) {
    if (!base) return false;
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(playerIdx)), 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPlayerFreeAiming, args, 1, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void ShootSingleBulletBetweenCoordsIgnore(
    uintptr_t base,
    const Vec3& start,
    const Vec3& end,
    int32_t damage,
    uint32_t weaponHash,
    NativeHandle ownerPed,
    NativeHandle ignoreEntity) {
    if (!base || weaponHash == 0) return;
    uint64_t args[16] = {
        static_cast<uint64_t>(FloatToU32(start.x)) | (static_cast<uint64_t>(FloatToU32(start.y)) << 32),
        static_cast<uint64_t>(FloatToU32(start.z)),
        static_cast<uint64_t>(FloatToU32(end.x)) | (static_cast<uint64_t>(FloatToU32(end.y)) << 32),
        static_cast<uint64_t>(FloatToU32(end.z)),
        static_cast<uint64_t>(static_cast<uint32_t>(damage)),
        1ULL,
        static_cast<uint64_t>(weaponHash),
        ownerPed.lo,
        ownerPed.hi,
        1ULL,
        static_cast<uint64_t>(FloatToU32(-1.0f)),
        0ULL,
        ignoreEntity.lo,
        ignoreEntity.hi,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatShootSingleBulletIgn, args, 16, nullptr);
}

inline void TaskForceShootAtCoord(
    uintptr_t base,
    NativeHandle ped,
    const Vec3& target,
    int32_t durationMs = 350,
    uint32_t firingPatternHash = 0x5D60E4E0U,
    bool force = true) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[7] = {
        ped.lo,
        ped.hi,
        static_cast<uint64_t>(FloatToU32(target.x)) | (static_cast<uint64_t>(FloatToU32(target.y)) << 32),
        static_cast<uint64_t>(FloatToU32(target.z)),
        static_cast<uint64_t>(static_cast<uint32_t>(durationMs)),
        static_cast<uint64_t>(firingPatternHash),
        force ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatTaskForceShootCoord, args, 7, nullptr);
}

inline uint32_t GetCurrentPedWeapon(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return 0;
    uint32_t weaponHash = 0;
    uint64_t args[5] = {
        h.lo,
        h.hi,
        reinterpret_cast<uint64_t>(&weaponHash),
        0ULL,
        0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetCurrentPedWeapon, args, 5, ret);
    if ((ret[0] & 0xFFFFFFFFULL) != 0 && weaponHash != 0)
        return weaponHash;

    uint64_t heldArgs[2] = {h.lo, h.hi};
    uint64_t heldRet[4]{};
    InvokeNative(base, kNatGetPedCurrentHeldWpn, heldArgs, 2, heldRet);
    return static_cast<uint32_t>(heldRet[0] & 0xFFFFFFFFULL);
}

inline bool HasPedGotWeapon(uintptr_t base, NativeHandle h, uint32_t weaponHash) {
    if (!base || !h.IsValid() || weaponHash == 0) return false;
    uint64_t args[5] = {h.lo, h.hi, static_cast<uint64_t>(weaponHash), 0ULL, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatHasPedGotWeapon, args, 5, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetCurrentPedWeapon(uintptr_t base, NativeHandle h, uint32_t weaponHash, bool equipNow) {
    if (!base || !h.IsValid() || weaponHash == 0) return;
    uint64_t args[8] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(weaponHash),
        equipNow ? 1ULL : 0ULL,
        0ULL,
        0ULL,
        0ULL,
        4ULL,
    };
    InvokeNative(base, kNatSetCurrentPedWeapon, args, 8, nullptr);
}

inline uint64_t GetEntityModel(uintptr_t base, NativeHandle h) {
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityModel, args, 2, ret);
    return ret[0];
}

inline int32_t GetEntityHealth(uintptr_t base, NativeHandle h) {
    if (!h.IsValid()) return 0;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetEntityHealth, args, 2, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline int32_t GetPedMaxHealth(uintptr_t base, NativeHandle h) {
    if (!h.IsValid()) return 0;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedMaxHealth, args, 2, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void SetPedMaxHealth(uintptr_t base, NativeHandle ped, int32_t value) {
    if (!base || !ped.IsValid() || value <= 0) return;
    uint64_t args[3] = {
        ped.lo,
        ped.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(value)),
    };
    InvokeNative(base, kNatSetPedMaxHealth, args, 3, nullptr);
}

inline bool HasEntityBeenDamagedByEntity(
    uintptr_t base,
    NativeHandle entity,
    NativeHandle damager,
    bool p2 = true,
    bool p3 = true) {
    if (!base || !entity.IsValid() || !damager.IsValid()) return false;
    uint64_t args[6] = {
        entity.lo,
        entity.hi,
        damager.lo,
        damager.hi,
        p2 ? 1ULL : 0ULL,
        p3 ? 1ULL : 0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatHasDamagedByEntity, args, 6, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void ClearEntityLastDamageEntity(uintptr_t base, NativeHandle entity) {
    if (!base || !entity.IsValid()) return;
    uint64_t args[2] = {entity.lo, entity.hi};
    InvokeNative(base, kNatClearLastDamageEnt, args, 2, nullptr);
}

inline bool IsPedInMeleeCombat(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedInMeleeCombat, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPedDeadOrDying(uintptr_t base, NativeHandle h) {
    if (!h.IsValid()) return true;
    uint64_t args[3] = {h.lo, h.hi, 1ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedDeadOrDying, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool GetScreenCoordFromWorldCoord(
    uintptr_t base,
    float x,
    float y,
    float z,
    float& outSx,
    float& outSy) {
    float sx = -1.0f;
    float sy = -1.0f;
    uint64_t args[4] = {
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        reinterpret_cast<uint64_t>(&sx),
        reinterpret_cast<uint64_t>(&sy),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetScreenCoordFromWorld, args, 4, ret);
    outSx = sx;
    outSy = sy;
    if ((ret[0] & 0xFFFFFFFFULL) == 0) {
        return false;
    }
    // Edge-clamp slightly out-of-range NDC values so near-edge tags are not dropped.
    if (!(sx >= -0.15f && sx <= 1.15f && sy >= -0.15f && sy <= 1.15f)) {
        return false;
    }
    outSx = (sx < 0.0f) ? 0.0f : ((sx > 1.0f) ? 1.0f : sx);
    outSy = (sy < 0.0f) ? 0.0f : ((sy > 1.0f) ? 1.0f : sy);
    return true;
}

inline bool IsPedInAnyVehicle(uintptr_t base, NativeHandle ped) {
    uint64_t args[5] = {ped.lo, ped.hi, 0ULL, 0ULL, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedInAnyVehicle, args, 5, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline NativeHandle GetVehiclePedIsIn(uintptr_t base, NativeHandle ped) {
    uint64_t args[3] = {ped.lo, ped.hi, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehiclePedIsIn, args, 3, ret);
    return NativeHandle{ret[0], ret[1]};
}

inline void SetEntityCoordsNoOffset(uintptr_t base, NativeHandle h, float x, float y, float z) {
    uint64_t args[8] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatSetEntityCoordsNoOff, args, 8, nullptr);
}

inline bool DoesEntityExist(uintptr_t base, NativeHandle h) {
    if (!h.IsValid()) return false;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatDoesEntityExist, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetEntityHeading(uintptr_t base, NativeHandle h, float headingRad) {
    uint64_t args[3] = {h.lo, h.hi, static_cast<uint64_t>(FloatToU32(headingRad))};
    InvokeNative(base, kNatSetEntityHeading, args, 3, nullptr);
}

inline void SetEntityInvincible(uintptr_t base, NativeHandle h, bool invincible) {
    uint64_t args[3] = {h.lo, h.hi, invincible ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetEntityInvincible, args, 3, nullptr);
}

inline void SetEntityAlpha(uintptr_t base, NativeHandle h, int32_t alphaLevel, bool skin = false) {
    if (!base || !h.IsValid()) return;
    int32_t a = (alphaLevel < 0) ? 0 : ((alphaLevel > 255) ? 255 : alphaLevel);
    uint64_t args[4] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(a)),
        skin ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetEntityAlpha, args, 4, nullptr);
}

inline void ResetEntityAlpha(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return;
    uint64_t args[2] = {h.lo, h.hi};
    InvokeNative(base, kNatResetEntityAlpha, args, 2, nullptr);
}

inline float ClampDensityMult(float mult) {
    float v = (mult == mult) ? mult : 1.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.5f) v = 1.5f;
    return v;
}

inline void DisableAmbientRoadPopulation(uintptr_t base, bool disableVehicles = true, bool disablePeds = true) {
    if (!base) return;
    uint64_t args[2] = {disableVehicles ? 1ULL : 0ULL, disablePeds ? 1ULL : 0ULL};
    InvokeNative(base, kNatDisableAmbientRoadPop, args, 2, nullptr);
}

inline void EnableAmbientRoadPopulation(uintptr_t base) {
    if (!base) return;
    InvokeNative(base, kNatEnableAmbientRoadPop, nullptr, 0, nullptr);
}

inline void SetVehicleDensityMultiplierThisFrame(uintptr_t base, float mult) {
    if (!base) return;
    uint64_t args[1] = {static_cast<uint64_t>(FloatToU32(ClampDensityMult(mult)))};
    InvokeNative(base, kNatSetVehDensityMult, args, 1, nullptr);
}

inline void SetRandomVehicleDensityMultiplierThisFrame(uintptr_t base, float mult) {
    if (!base) return;
    uint64_t args[1] = {static_cast<uint64_t>(FloatToU32(ClampDensityMult(mult)))};
    InvokeNative(base, kNatSetRandomVehDensity, args, 1, nullptr);
}

inline void SetParkedVehicleDensityMultiplierThisFrame(uintptr_t base, float mult) {
    if (!base) return;
    uint64_t args[1] = {static_cast<uint64_t>(FloatToU32(ClampDensityMult(mult)))};
    InvokeNative(base, kNatSetParkedVehDensity, args, 1, nullptr);
}

inline void SetPedDensityMultiplierThisFrame(uintptr_t base, float mult) {
    if (!base) return;
    uint64_t args[1] = {static_cast<uint64_t>(FloatToU32(ClampDensityMult(mult)))};
    InvokeNative(base, kNatSetPedDensityMult, args, 1, nullptr);
}

inline void SetScenarioPedDensityMultiplierThisFrame(uintptr_t base, float mult) {
    if (!base) return;
    uint64_t args[1] = {static_cast<uint64_t>(FloatToU32(ClampDensityMult(mult)))};
    InvokeNative(base, kNatSetScenarioPedDensity, args, 1, nullptr);
}

inline void SetCreateRandomCops(uintptr_t base, bool enable) {
    if (!base) return;
    uint64_t args[1] = {enable ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetCreateRandomCops, args, 1, nullptr);
}

inline void FreezeEntityPosition(uintptr_t base, NativeHandle h, bool freeze) {
    uint64_t args[3] = {h.lo, h.hi, freeze ? 1ULL : 0ULL};
    InvokeNative(base, kNatFreezeEntityPosition, args, 3, nullptr);
}

inline void SetEntityAsMissionEntity(uintptr_t base, NativeHandle h, bool scriptHost, bool grab) {
    uint64_t args[4] = {h.lo, h.hi, scriptHost ? 1ULL : 0ULL, grab ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetEntityAsMission, args, 4, nullptr);
}

inline void SetBlockingOfNonTemporaryEvents(uintptr_t base, NativeHandle h, bool toggle) {
    uint64_t args[3] = {h.lo, h.hi, toggle ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetBlockingNonTemp, args, 3, nullptr);
}

inline void SetPedFleeAttributes(uintptr_t base, NativeHandle h, int32_t attrFlags, bool toggle) {
    if (!base || !h.IsValid()) return;
    uint64_t args[4] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(attrFlags)),
        toggle ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetPedFleeAttr, args, 4, nullptr);
}

inline void SetPedCombatAttributes(uintptr_t base, NativeHandle h, int32_t attrIdx, bool toggle) {
    if (!base || !h.IsValid()) return;
    uint64_t args[4] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(attrIdx)),
        toggle ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetPedCombatAttr, args, 4, nullptr);
}

inline void SetPedDiesWhenInjured(uintptr_t base, NativeHandle h, bool toggle) {
    if (!base || !h.IsValid()) return;
    uint64_t args[3] = {h.lo, h.hi, toggle ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetPedDiesWhenInjured, args, 3, nullptr);
}

inline void SetPedCanRagdoll(uintptr_t base, NativeHandle h, bool toggle) {
    if (!base || !h.IsValid()) return;
    uint64_t args[3] = {h.lo, h.hi, toggle ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetPedCanRagdoll, args, 3, nullptr);
}

inline bool AddRelationshipGroup(uintptr_t base, uint32_t nameHash, uint32_t& outGroupHash) {
    outGroupHash = 0;
    if (!base || nameHash == 0) return false;
    uint32_t localOut = 0;
    uint64_t args[2] = {static_cast<uint64_t>(nameHash), reinterpret_cast<uint64_t>(&localOut)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatAddRelGroup, args, 2, ret);
    outGroupHash = localOut != 0 ? localOut : nameHash;
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline uint32_t GetPedRelationshipGroupHash(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return 0;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedRelGroupHash, args, 2, ret);
    return static_cast<uint32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void SetPedRelationshipGroupHash(uintptr_t base, NativeHandle h, uint32_t groupHash) {
    if (!base || !h.IsValid() || groupHash == 0) return;
    uint64_t args[3] = {h.lo, h.hi, static_cast<uint64_t>(groupHash)};
    InvokeNative(base, kNatSetPedRelGroupHash, args, 3, nullptr);
}

inline void SetRelationshipBetweenGroups(uintptr_t base, int32_t relType, uint32_t groupA, uint32_t groupB) {
    if (!base || groupA == 0 || groupB == 0) return;
    uint64_t args[3] = {
        static_cast<uint64_t>(static_cast<uint32_t>(relType)),
        static_cast<uint64_t>(groupA),
        static_cast<uint64_t>(groupB),
    };
    InvokeNative(base, kNatSetRelBetweenGroups, args, 3, nullptr);
}

inline void AskGameForModel(uintptr_t base, uint64_t modelHash64) {
    uint64_t args[2] = {modelHash64, 0ULL};
    InvokeNative(base, kNatRequestModel, args, 1, nullptr);
}

inline bool GameHasModel(uintptr_t base, uint64_t modelHash64) {
    uint64_t args[2] = {modelHash64, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatHasModelLoaded, args, 1, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

/// The models of the resources are not asked to the game until they have their own shape: ModelGate.h.
inline void RequestModel64(uintptr_t base, uint64_t modelHash64) {
    if (!ownmodel::Gate::Ask(modelHash64)) AskGameForModel(base, modelHash64);
}
inline bool HasModelLoaded64(uintptr_t base, uint64_t modelHash64) { return !ownmodel::Gate::Waits(modelHash64) && GameHasModel(base, modelHash64); }

inline void SetModelAsNoLongerNeeded(uintptr_t base, uint64_t modelHash64) {
    uint64_t args[2] = {modelHash64, 0ULL};
    InvokeNative(base, kNatModelNoLonger, args, 1, nullptr);
}

// 13-cell ABI: +0x30 unread slot MUST be 0, +0x60 scriptTypeId is a verified Task<Ped> scrType index, heading in RADIANS.
inline uint64_t CreatePedOutfitAsync(
    uintptr_t base,
    uint64_t modelHash64,
    float x,
    float y,
    float z,
    float headingRad,
    int32_t pedTaskTypeId) {
    if (pedTaskTypeId < 0) return 0;
    uint64_t args[13] = {
        modelHash64,
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        static_cast<uint64_t>(FloatToU32(headingRad)),
        0ULL,
        0ULL,
        0ULL,  // +0x30 unused padding slot
        0ULL,
        0ULL,
        1ULL,  // +0x48 bApplyGroundHeightOffset
        0ULL,
        0ULL,
        static_cast<uint64_t>(static_cast<uint32_t>(pedTaskTypeId)),  // +0x60 scriptResourceId
    };
    uint64_t ret[4]{};
    InvokeNativeWithScriptHeapLock(base, kNatCreatePedOutfit, args, 13, ret);
    return TaskSlots::Global().Taken(ret[0]);
}

// POD-only SEH reader for RAGE 9 Task<Ped> slab allocation (state @ +0x12, result @ +0x28).
inline bool ReadCompletedPedTask(
    uintptr_t base,
    uint64_t asyncTaskPtr,
    NativeHandle& outPed,
    uint8_t& outState) {
    outPed = NativeHandle{};
    outState = 0;
    if (!base || asyncTaskPtr < 0x10000ULL) return false;

    bool completed = false;
    LockScriptHeap(base);
    __try {
        outState = *reinterpret_cast<const volatile uint8_t*>(asyncTaskPtr + 0x12ULL);
        if (outState == 5) {
            outPed.lo = *reinterpret_cast<const volatile uint64_t*>(asyncTaskPtr + 0x28ULL);
            outPed.hi = *reinterpret_cast<const volatile uint64_t*>(asyncTaskPtr + 0x30ULL);
            completed = true;
        }
    } __finally {
        UnlockScriptHeap(base);
    }
    return completed;
}

inline bool GetClosestPed(uintptr_t base, float x, float y, float z, float radius, NativeHandle& outPed) {
    alignas(16) NativeHandle found{};
    uint64_t args[10] = {
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        static_cast<uint64_t>(FloatToU32(radius)),
        1ULL,
        0ULL,
        reinterpret_cast<uint64_t>(&found),
        1ULL,
        1ULL,
        1ULL,
        1ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetClosestPed, args, 10, ret);
    outPed = found;
    return (ret[0] & 0xFFFFFFFFULL) != 0 && outPed.IsValid();
}

// Binary-verified VEHICLE::GET_CLOSEST_VEHICLE (0x04A824C0): 5 cells -> 16-byte NativeHandle.
inline NativeHandle GetClosestVehicle(
    uintptr_t base,
    float x,
    float y,
    float z,
    float radius,
    uint64_t modelHash64 = 0,
    int32_t flags = 71) {
    uint64_t args[5] = {
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        static_cast<uint64_t>(FloatToU32(radius)),
        modelHash64,
        static_cast<uint64_t>(static_cast<uint32_t>(flags)),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetClosestVehicle, args, 5, ret);
    return NativeHandle{ret[0], ret[1]};
}

// DELETE_PED zeroes all 16 bytes at the passed pointer via vmovups [rsi], xmm0.
inline void SafeDeletePed(uintptr_t base, NativeHandle& ped) {
    if (!ped.IsValid()) return;
    SetEntityAsMissionEntity(base, ped, true, true);
    alignas(16) NativeHandle localCopy = ped;
    uint64_t args[2] = {reinterpret_cast<uint64_t>(&localCopy), 0ULL};
    InvokeNative(base, kNatDeletePed, args, 1, nullptr);
    ped = NativeHandle{};
}

#pragma pack(push, 1)
struct GoStraightParams {
    float    x = 0.0f;
    float    y = 0.0f;
    float    z = 0.0f;
    float    pad0 = 0.0f;
    float    moveBlendRatio = 1.0f;
    int32_t  timeoutMs = 1500;
    uint8_t  bStopAtEnd = 1;
    uint8_t  pad1[3]{};
    float    distanceToSlide = 0.5f;
    float    targetHeadingRad = 0.0f;
    uint64_t lookAtEntLo = 0;
    uint64_t lookAtEntHi = 0;
    uint8_t  pad2[12]{};
    float    lookAtX = 0.0f;
    float    lookAtY = 0.0f;
    float    lookAtZ = 0.0f;
    float    pad3 = 0.0f;
};
#pragma pack(pop)
static_assert(sizeof(GoStraightParams) == 0x50, "GoStraightParams must match Build 1.0.2.1 80B struct");

inline void TaskGoStraightToCoord(
    uintptr_t base,
    NativeHandle ped,
    float x,
    float y,
    float z,
    float moveBlendRatio,
    int32_t timeoutMs,
    float targetHeadingRad,
    bool stopAtEnd = true) {
    if (!ped.IsValid()) return;
    GoStraightParams p{};
    p.x = x;
    p.y = y;
    p.z = z;
    p.moveBlendRatio = moveBlendRatio;
    p.timeoutMs = (timeoutMs == 0) ? -1 : timeoutMs;
    p.bStopAtEnd = stopAtEnd ? 1 : 0;
    p.distanceToSlide = 0.5f;
    p.targetHeadingRad = targetHeadingRad;

    uint64_t args[12]{};
    args[0] = ped.lo;
    args[1] = ped.hi;
    std::memcpy(&args[2], &p, sizeof(p));
    InvokeNative(base, kNatTaskGoStraightToCoord, args, 12, nullptr);
}

inline void SetPedMoveRateOverride(uintptr_t base, NativeHandle ped, float rate) {
    if (!base || !ped.IsValid()) return;
    float r = (rate == rate) ? rate : 1.0f;
    if (r < 0.0f) r = 0.0f;
    if (r > 2.0f) r = 2.0f;
    uint64_t args[3] = {
        ped.lo,
        ped.hi,
        static_cast<uint64_t>(FloatToU32(r)),
    };
    InvokeNative(base, kNatSetPedMoveRateOverride, args, 3, nullptr);
}

inline bool IsPedFleeing(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedFleeing, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPedRagdoll(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedRagdoll, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPedHuman(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedHuman, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPedActiveInScenario(uintptr_t base, NativeHandle ped, bool inScenario) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[3] = {ped.lo, ped.hi, inScenario ? 1ULL : 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedActiveInScenario, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline uint32_t GetPedScenarioType(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return 0;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedScenarioType, args, 2, ret);
    return static_cast<uint32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void TaskStartScenarioInPlace(uintptr_t base, NativeHandle ped, uint32_t scenario) {
    if (!base || !ped.IsValid() || scenario == 0) return;
    uint64_t args[8] = {
        ped.lo, ped.hi,
        static_cast<uint64_t>(scenario),
        static_cast<uint64_t>(static_cast<uint32_t>(-1)),
        1ULL,
        0ULL,
        static_cast<uint64_t>(FloatToU32(-1.0f)),
        0ULL,
    };
    InvokeNative(base, kNatTaskStartScenario, args, 8, nullptr);
}

inline void TaskFleePed(uintptr_t base, NativeHandle ped, NativeHandle from, int32_t duration = 0, uint64_t flags = 0) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[6] = {
        ped.lo, ped.hi,
        from.lo, from.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(duration)),
        flags,
    };
    InvokeNative(base, kNatTaskFleePed, args, 6, nullptr);
}

inline void SetPedDesiredMoveBlendRatio(uintptr_t base, NativeHandle ped, float ratio) {
    if (!base || !ped.IsValid()) return;
    float r = (ratio == ratio) ? ratio : 1.0f;
    if (r < 0.0f) r = 0.0f;
    if (r > 3.0f) r = 3.0f;
    uint64_t args[3] = {
        ped.lo,
        ped.hi,
        static_cast<uint64_t>(FloatToU32(r)),
    };
    InvokeNative(base, kNatSetPedDesiredMoveBlendRatio, args, 3, nullptr);
}

inline void SetClockTime(uintptr_t base, int hour, int minute, int second) {
    uint64_t args[4] = {
        static_cast<uint64_t>(static_cast<uint32_t>(hour)),
        static_cast<uint64_t>(static_cast<uint32_t>(minute)),
        static_cast<uint64_t>(static_cast<uint32_t>(second)),
        0ULL,
    };
    InvokeNative(base, kNatSetClockTime, args, 4, nullptr);
}

inline void PauseClock(uintptr_t base, bool paused) {
    if (!GetCurrentScriptHandler(base)) return;
    uint64_t args[2] = {paused ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatPauseClock, args, 1, nullptr);
}

inline bool IsModelInCdImage64(uintptr_t base, uint64_t modelHash64) {
    if (!base || modelHash64 == 0) return false;
    uint64_t args[2] = {modelHash64, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsModelInCdImage, args, 1, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsModelValid64(uintptr_t base, uint64_t modelHash64) {
    if (!base || modelHash64 == 0) return false;
    uint64_t args[2] = {modelHash64, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsModelValid, args, 1, ret);
    return (ret[0] & 0xFFULL) != 0;
}

inline bool IsModelAPed64(uintptr_t base, uint64_t modelHash64) {
    if (!base || modelHash64 == 0) return false;
    uint64_t args[2] = {modelHash64, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsModelAPed, args, 1, ret);
    return (ret[0] & 0xFFULL) != 0;
}

inline bool IsModelAVehicle64(uintptr_t base, uint64_t modelHash64) {
    if (!base || modelHash64 == 0) return false;
    uint64_t args[2] = {modelHash64, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsModelAVehicle, args, 1, ret);
    return (ret[0] & 0xFFULL) != 0;
}

inline int32_t BlipAddForEntity(uintptr_t base, uint32_t styleHash, NativeHandle entity) {
    if (!base || !entity.IsValid()) return 0;
    uint64_t args[8] = {
        static_cast<uint64_t>(styleHash),
        entity.lo,
        entity.hi,
        0ULL,
        0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatBlipAddForEntity, args, 8, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void RemoveBlip(uintptr_t base, int32_t& blipHandle) {
    if (!base || blipHandle == 0) return;
    int32_t localBlip = blipHandle;
    uint64_t args[2] = {reinterpret_cast<uint64_t>(&localBlip), 0ULL};
    InvokeNative(base, kNatRemoveBlip, args, 1, nullptr);
    blipHandle = 0;
}

inline uint32_t GetPedMoney(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return 0;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPedMoney, args, 2, ret);
    return static_cast<uint32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void SetPedMoney(uintptr_t base, NativeHandle ped, int32_t amount) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(static_cast<uint32_t>(amount))};
    InvokeNative(base, kNatSetPedMoney, args, 3, nullptr);
}

inline int32_t GetPlayerWantedLevel(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return 0;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPlayerWantedLevel, args, 2, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline void SetPlayerWantedLevel(uintptr_t base, NativeHandle ped, int32_t level) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(static_cast<uint32_t>(level))};
    InvokeNative(base, kNatSetPlayerWantedLevel, args, 3, nullptr);
}

inline void ClearPlayerWantedLevel(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[2] = {ped.lo, ped.hi};
    InvokeNative(base, kNatClearPlayerWantedLevel, args, 2, nullptr);
}

inline void SetPoliceIgnorePlayer(uintptr_t base, NativeHandle ped, bool ignore) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, ignore ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetPoliceIgnorePlayer, args, 3, nullptr);
}

inline void SetMaxWantedLevel(uintptr_t base, int32_t maxLevel) {
    if (!base) return;
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(maxLevel)), 0ULL};
    InvokeNative(base, kNatSetMaxWantedLevel, args, 1, nullptr);
}

inline void SetPlayerControl(uintptr_t base, bool hasControl, int32_t flags = 0) {
    if (!base) return;
    uint64_t args[3] = {0ULL, hasControl ? 1ULL : 0ULL, static_cast<uint64_t>(static_cast<uint32_t>(flags))};
    InvokeNative(base, kNatSetPlayerControl, args, 3, nullptr);
}

// NOTE: kNatSetPlayerModel (0x044FCDC0) is a dead write-only ring buffer in Build 1.0.2.1; kept only for ref.
inline void SetPlayerModel(uintptr_t base, uint64_t modelHash64, bool applyDefaultOutfit = true) {
    if (!base || modelHash64 == 0) return;
    uint64_t args[3] = {0ULL, modelHash64, applyDefaultOutfit ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetPlayerModel, args, 3, nullptr);
}

inline bool ChangePlayerToPed(
    uintptr_t base,
    NativeHandle newPed,
    bool keepTasks = true,
    bool p3 = false,
    bool p4 = false) {
    if (!base || !newPed.IsValid()) return false;
    uint64_t args[6] = {
        0ULL,
        newPed.lo,
        newPed.hi,
        keepTasks ? 1ULL : 0ULL,
        p3 ? 1ULL : 0ULL,
        p4 ? 1ULL : 0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatChangePlayerToPed, args, 6, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

// MUST pass scriptResourceId = 0 (passing -1 triggers an OOB read in 0x0192D3C0 on Build 1.0.2.1).
inline uint64_t ChangePlayerPersCharAsync(uintptr_t base, uint32_t persCharHash) {
    if (!base || persCharHash == 0) return 0;
    uint64_t args[6] = {
        static_cast<uint64_t>(persCharHash),
        1ULL,
        0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatChangePlayerPersChar, args, 6, ret);
    return ret[0];
}

inline uint32_t GetPlayerCharacterHash(uintptr_t base) {
    if (!base) return 0;
    uint64_t args[2] = {0ULL, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPlayerCharacterHash, args, 1, ret);
    return static_cast<uint32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline NativeHandle GetPartnerPed(uintptr_t base) {
    if (!base) return NativeHandle{};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetPartnerPed, nullptr, 0, ret);
    return NativeHandle{ret[0], ret[1]};
}

inline void SetThisScriptCanBePaused(uintptr_t base, bool canPause) {
    if (!base) return;
    uint64_t args[2] = {canPause ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetThisScriptCanPause, args, 1, nullptr);
}

inline uint32_t RequestOutfitCollection(uintptr_t base) {
    if (!base) return 0xFFFFFFFFU;
    uint64_t ret[4]{};
    InvokeNative(base, kNatRequestOutfitColl, nullptr, 0, ret);
    return static_cast<uint32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline bool IsValidOutfitCollection(uint32_t coll) {
    return (coll & 0xFFFFU) != 0xFFFFU;
}

inline bool CopyPedOutfitToCollection(uintptr_t base, NativeHandle ped, uint32_t coll) {
    if (!base || !ped.IsValid() || !IsValidOutfitCollection(coll)) return false;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(coll)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatCopyPedOutfitToColl, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool CopyAppearanceOfPedToCollection(uintptr_t base, NativeHandle ped, uint32_t coll) {
    if (!base || !ped.IsValid() || !IsValidOutfitCollection(coll)) return false;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(coll)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatCopyAppearToColl, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool InsertOutfitCollectionItem(uintptr_t base, uint32_t coll, uint32_t itemHash) {
    if (!base || !IsValidOutfitCollection(coll) || itemHash == 0) return false;
    uint64_t args[2] = {static_cast<uint64_t>(coll), static_cast<uint64_t>(itemHash)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatInsertOutfitCollItem, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool InsertOutfitCollectionItemKey(uintptr_t base, uint32_t coll, uint64_t key) {
    if (!base || !IsValidOutfitCollection(coll) || key == 0ULL) return false;
    uint64_t args[2] = {static_cast<uint64_t>(coll), key};
    uint64_t ret[4]{};
    InvokeNative(base, kNatInsertOutfitCollItem, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool ForceApplyOutfitFromCollection(uintptr_t base, uint32_t coll, NativeHandle ped) {
    if (!base || !ped.IsValid() || !IsValidOutfitCollection(coll)) return false;
    uint64_t args[5] = {static_cast<uint64_t>(coll), 0ULL, ped.lo, ped.hi, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatForceApplyOutfitColl, args, 5, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool ForceApplyOutfitAndOverridesFromCollection(uintptr_t base, uint32_t coll, NativeHandle ped) {
    if (!base || !ped.IsValid() || !IsValidOutfitCollection(coll)) return false;
    uint64_t args[7] = {static_cast<uint64_t>(coll), 0ULL, ped.lo, ped.hi, 0ULL, 0ULL, 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatForceApplyOutfitOvColl, args, 7, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void ReleaseOutfitCollection(uintptr_t base, uint32_t coll) {
    if (!base || !IsValidOutfitCollection(coll)) return;
    uint64_t args[2] = {static_cast<uint64_t>(coll), 0ULL};
    InvokeNative(base, kNatReleaseOutfitColl, args, 1, nullptr);
}

/// The name that the game gives to an outfit of its files.
struct OutfitAsset {
    uint32_t w[3]{};
    bool Plausible() const { return w[0] != 0 && (w[2] >> 24) == 0xFFu && (w[2] & 0xFu) == 4u; }
    bool operator==(const OutfitAsset& o) const { return w[0] == o.w[0] && w[1] == o.w[1] && w[2] == o.w[2]; }
};

inline size_t CaptureOutfitItemsPod(
    uintptr_t base,
    NativeHandle ped,
    uint64_t* outKeys,
    size_t maxKeys,
    bool* outCaptured = nullptr,
    OutfitAsset* outAssets = nullptr,
    size_t maxAssets = 0,
    size_t* outAssetCount = nullptr) noexcept {
    if (outCaptured) *outCaptured = false;
    if (outAssetCount) *outAssetCount = 0;
    if (!base || !ped.IsValid() || !outKeys || maxKeys == 0) return 0;
    uint32_t coll = RequestOutfitCollection(base);
    if (!IsValidOutfitCollection(coll)) return 0;
    size_t count = 0;
    bool captured = false;
    __try {
        captured = CopyPedOutfitToCollection(base, ped, coll);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        captured = false;
    }
    if (captured) {
        bool locked = false;
        __try {
            auto enter = reinterpret_cast<void(*)(uintptr_t)>(base + kRvaOutfitLockEnter);
            auto leave = reinterpret_cast<void(*)(uintptr_t)>(base + kRvaOutfitLockLeave);
            auto lookup = reinterpret_cast<uintptr_t(*)(uint32_t)>(base + kRvaOutfitLookup);
            enter(base + kOutfitPoolLockAddress);
            locked = true;
            uintptr_t entry = lookup(coll);
            if (entry >= 0x10000ULL) {
                uint32_t n = *reinterpret_cast<const uint32_t*>(entry + 0x4CULL);
                uintptr_t ptr = *reinterpret_cast<const uintptr_t*>(entry + 0x50ULL);
                if (n > 0U && ptr >= 0x10000ULL) {
                    if (n > 64U) n = 64U;
                    if (static_cast<size_t>(n) > maxKeys) n = static_cast<uint32_t>(maxKeys);
                    for (uint32_t i = 0; i < n; ++i) {
                        uint32_t hash = *reinterpret_cast<const uint32_t*>(ptr + static_cast<uintptr_t>(i) * 8ULL);
                        uint32_t variant = *reinterpret_cast<const uint32_t*>(ptr + static_cast<uintptr_t>(i) * 8ULL + 4ULL);
                        if (hash != 0U) outKeys[count++] = static_cast<uint64_t>(hash) | (static_cast<uint64_t>(variant) << 32);
                    }
                }
                // Behind them, the outfits that they came from.
                const uint32_t outfits = *reinterpret_cast<const uint32_t*>(entry + 0x6CULL);
                const uintptr_t first = *reinterpret_cast<const uintptr_t*>(entry + 0x70ULL);
                if (outAssets != nullptr && outAssetCount != nullptr && outfits > 0U && outfits <= 64U && first >= 0x10000ULL) {
                    for (uint32_t i = 0; i < outfits && *outAssetCount < maxAssets; ++i) {
                        OutfitAsset a;
                        for (uint32_t k = 0; k < 3U; ++k) a.w[k] = *reinterpret_cast<const uint32_t*>(first + static_cast<uintptr_t>(i) * 12ULL + k * 4ULL);
                        if (a.Plausible()) outAssets[(*outAssetCount)++] = a;
                    }
                }
            }
            leave(base + kOutfitPoolLockAddress);
            locked = false;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (locked) {
                auto leave = reinterpret_cast<void(*)(uintptr_t)>(base + kRvaOutfitLockLeave);
                __try { leave(base + kOutfitPoolLockAddress); } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
            count = 0;
            if (outAssetCount) *outAssetCount = 0;
        }
    }
    if (outCaptured) *outCaptured = captured;
    ReleaseOutfitCollection(base, coll);
    return count;
}

inline bool CapturePedOutfitItems(
    uintptr_t base,
    NativeHandle ped,
    std::vector<uint64_t>& outKeys,
    std::vector<OutfitAsset>* outAssets = nullptr) noexcept {
    outKeys.clear();
    uint64_t keys[64]{};
    OutfitAsset assets[8]{};
    size_t assetCount = 0;
    bool captured = false;
    size_t n = CaptureOutfitItemsPod(base, ped, keys, 64, &captured, assets, 8, &assetCount);
    if (outAssets != nullptr) outAssets->assign(assets, assets + assetCount);
    if (n > 0) {
        outKeys.reserve(n);
        for (size_t i = 0; i < n; ++i) outKeys.push_back(keys[i]);
    }
    return captured;
}

inline bool ApplyPedOutfitItems(
    uintptr_t base,
    NativeHandle ped,
    const std::vector<uint64_t>& keys) noexcept {
    if (!base || !ped.IsValid() || keys.empty()) return false;
    uint32_t coll = RequestOutfitCollection(base);
    if (!IsValidOutfitCollection(coll)) return false;
    for (uint64_t key : keys) {
        if (key != 0ULL) InsertOutfitCollectionItemKey(base, coll, key);
    }
    bool ok = ForceApplyOutfitAndOverridesFromCollection(base, coll, ped);
    if (!ok) ok = ForceApplyOutfitFromCollection(base, coll, ped);
    ReleaseOutfitCollection(base, coll);
    return ok;
}

/// Asks the game to load an outfit, as its own scripts do. False if it did not take it, or if that function is not the one of this build.
inline bool StreamOutfitAsset(uintptr_t base, const OutfitAsset& asset) noexcept {
    if (!base || !asset.Plausible()) return false;
    alignas(16) uint8_t taken[16]{}, asked[16]{}, none[16]{};
    alignas(16) uint64_t done[4]{}, failed[4]{};
    std::memcpy(asked, asset.w, 12);
    __try {
        if (std::memcmp(reinterpret_cast<const void*>(base + kRvaStreamOutfit), kStreamOutfitHead, sizeof(kStreamOutfitHead)) != 0) return false;
        using Fn = uint8_t* (*)(uint8_t*, const uint8_t*, uint8_t, const uint8_t*, const uint64_t*, const uint64_t*);
        constexpr uint8_t kForScripts = 6;
        reinterpret_cast<Fn>(base + kRvaStreamOutfit)(taken, asked, kForScripts, none, done, failed);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return std::memcmp(taken, asked, 12) == 0;
}

inline void SetOutfitDirtLevel(uintptr_t base, NativeHandle ped, float level) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(FloatToU32(level))};
    InvokeNative(base, kNatSetOutfitDirtLevel, args, 3, nullptr);
}

inline void SetOutfitWetnessLevel(uintptr_t base, NativeHandle ped, float level) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, static_cast<uint64_t>(FloatToU32(level))};
    InvokeNative(base, kNatSetOutfitWetnessLevel, args, 3, nullptr);
}

// +0x10 (args[2]) MUST be 0 (mandatory unread padding slot in Build 1.0.2.1).
inline void KnockOffPedProp(uintptr_t base, NativeHandle ped, bool hat, bool glasses, bool helmet) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[6] = {
        ped.lo,
        ped.hi,
        0ULL,
        hat ? 1ULL : 0ULL,
        glasses ? 1ULL : 0ULL,
        helmet ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatKnockOffPedProp, args, 6, nullptr);
}

inline void ResetAllPedPropsVisibility(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[2] = {ped.lo, ped.hi};
    InvokeNative(base, kNatResetAllPedPropsVis, args, 2, nullptr);
}

inline void SetEntityCollision(uintptr_t base, NativeHandle h, bool enabled, bool keepPhysics = true, bool p3 = false) {
    if (!base || !h.IsValid()) return;
    uint64_t args[5] = {
        h.lo,
        h.hi,
        enabled ? 1ULL : 0ULL,
        keepPhysics ? 1ULL : 0ULL,
        p3 ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetEntityCollision, args, 5, nullptr);
}

inline void SetEntityVisible(uintptr_t base, NativeHandle h, bool visible) {
    if (!base || !h.IsValid()) return;
    uint64_t args[3] = {h.lo, h.hi, visible ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetEntityVisible, args, 3, nullptr);
}

inline void ClearPedTasksImmediately(uintptr_t base, NativeHandle ped, bool p1 = false, bool p2 = false) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[4] = {
        ped.lo,
        ped.hi,
        p1 ? 1ULL : 0ULL,
        p2 ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatClearPedTasksImmed, args, 4, nullptr);
}

inline void ClearPedTasks(uintptr_t base, NativeHandle ped, bool p1 = false) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {
        ped.lo,
        ped.hi,
        p1 ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatClearPedTasks, args, 3, nullptr);
}

inline void ResurrectPed(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[2] = {ped.lo, ped.hi};
    InvokeNative(base, kNatResurrectPed, args, 2, nullptr);
}

struct LookDelegate {
    const void* ctx;
    uint64_t invoke;
    uint64_t copy;
    uint64_t destroy;
};
static_assert(sizeof(LookDelegate) == 32, "LookDelegate must match 32-byte ABI");

#pragma pack(push, 4)
struct LookBuiltCtx {
    uint32_t pedHandle;
    uint32_t invId;
    uint8_t flag;
    uint8_t pad[3];
    uint32_t ref[2];
};
#pragma pack(pop)
static_assert(sizeof(LookBuiltCtx) == 0x14, "LookBuiltCtx must match 0x14-byte ABI");

/// Whether every page of that is of one of those kinds. VirtualQuery also says where the piece of memory ends, and to know it goes through
/// all of it: ten milliseconds for each gigabyte, and the game has pieces of several. What Windows knows of one page costs nothing.
inline bool PagesAre(uintptr_t at, size_t len, DWORD kinds) noexcept {
    constexpr uintptr_t kMaxUserAddr = 0x00007FFFFFFEFFFFULL, kPage = 4096;
    if (at < 0x10000ULL || at > kMaxUserAddr || len == 0 || at > (kMaxUserAddr + 1ULL) - len) return false;
    for (uintptr_t page = at & ~(kPage - 1); page < at + len; page += kPage) {
        DWORD kind = 0;
        PSAPI_WORKING_SET_EX_INFORMATION one{};
        one.VirtualAddress = reinterpret_cast<void*>(page);
        if (K32QueryWorkingSetEx(GetCurrentProcess(), &one, sizeof(one)) && one.VirtualAttributes.Valid) {
            kind = static_cast<DWORD>(one.VirtualAttributes.Win32Protection);
        } else {
            // It is not in memory now: nobody has touched it yet, Windows put it away, or there is nothing.
            MEMORY_BASIC_INFORMATION m{};
            if (VirtualQuery(reinterpret_cast<const void*>(page), &m, sizeof(m)) != sizeof(m) || m.State != MEM_COMMIT) return false;
            kind = m.Protect;
        }
        if ((kind & (PAGE_GUARD | PAGE_NOACCESS)) != 0 || (kind & kinds) == 0) return false;
    }
    return true;
}

inline bool SafeReadCodeBytes(uintptr_t addr, void* dst, size_t len) noexcept {
    constexpr DWORD kReadMask =
        PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!dst || !PagesAre(addr, len, kReadMask)) return false;

    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), len);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool MatchesPrologue(uintptr_t base, uintptr_t rva, const uint8_t* sig, size_t len) noexcept {
    if (!base || !sig || len == 0 || len > 32) return false;
    uint8_t actual[32]{};
    return SafeReadCodeBytes(base + rva, actual, len) && std::memcmp(actual, sig, len) == 0;
}

/// Whether that can be run.
inline bool CanRun(uintptr_t at) noexcept {
    return PagesAre(at, 1, PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY);
}
/// Where the jump that begins there goes, or 0. They are the two that are used to put something in front of a function.
inline uintptr_t JumpOf(uintptr_t at, const uint8_t* code, size_t len, size_t* taken) noexcept {
    if (len >= 5 && code[0] == 0xE9) {
        int32_t away = 0;
        std::memcpy(&away, code + 1, 4);
        *taken = 5;
        return at + 5 + static_cast<intptr_t>(away);
    }
    static constexpr uint8_t kLong[] = {0xFF, 0x25, 0, 0, 0, 0};
    if (len < 14 || std::memcmp(code, kLong, sizeof(kLong)) != 0) return 0;
    uint64_t to = 0;
    std::memcpy(&to, code + 6, 8);
    *taken = 14;
    return static_cast<uintptr_t>(to);
}

/// Whether the function that begins there is the one that is known, to call it. A port may have put its own in front, as Suspect does with the
/// lock: then the first bytes are a jump, what is left of the instructions that it took may be filled, and everything after that is as it was.
/// Who calls it arrives where the game itself does. To change a function, or to read something from its code, MatchesPrologue.
/// @param sig enough of it: with a jump, four bytes at least have to be the same after it
inline bool IsFunction(uintptr_t base, uintptr_t rva, const uint8_t* sig, size_t len) noexcept {
    if (!base || !sig || len == 0 || len > 32) return false;
    uint8_t now[32]{};
    if (!SafeReadCodeBytes(base + rva, now, len)) return false;
    if (std::memcmp(now, sig, len) == 0) return true;
    size_t at = 0;
    const uintptr_t to = JumpOf(base + rva, now, len, &at);
    if (to == 0 || !CanRun(to)) return false;
    while (at < len && now[at] != sig[at] && (now[at] == 0xCC || now[at] == 0x90)) ++at;
    return at + 4 <= len && std::memcmp(now + at, sig + at, len - at) == 0;
}
/// For the log, when it is not: what is there.
inline std::string Begins(uintptr_t base, uintptr_t rva) {
    uint8_t now[12]{};
    char text[80];
    int n = std::snprintf(text, sizeof(text), "0x%08llX begins with", static_cast<unsigned long long>(rva));
    if (!base || !SafeReadCodeBytes(base + rva, now, sizeof(now))) return std::string(text) + " nothing that can be read";
    for (const uint8_t b : now) n += std::snprintf(text + n, sizeof(text) - n, " %02X", b);
    return text;
}

/// Where a weather is in the list of the game, read as its own function does (0x01CD5210). -1: it does not know that name, and asking for
/// it would do nothing. -2: the list cannot be read.
inline int WeatherPlace(uintptr_t base, uint32_t hash) {
    static constexpr uint8_t kSig[] = {0x8B, 0x05, 0xBE, 0x0C, 0xE7, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x1D, 0x48, 0x8B, 0x15, 0xB6, 0x0C, 0xE7, 0x08};
    if (!IsFunction(base, kWeatherPlaceFn, kSig, sizeof(kSig))) return -2;
    uint32_t shortCount = 0, typeCount = 0;
    uintptr_t shorts = 0, types = 0;
    if (!SafeReadCodeBytes(base + kWeatherShorts, &shortCount, 4) || !SafeReadCodeBytes(base + kWeatherShorts + 4, &shorts, 8) ||
        !SafeReadCodeBytes(base + kWeatherTypes, &typeCount, 4) || !SafeReadCodeBytes(base + kWeatherTypes + 0x38, &types, 8)) return -2;
    weather::Short some[weather::kMostTypes];
    if (typeCount == 0 || typeCount > weather::kMostTypes || shortCount > weather::kMostTypes) return -2;
    if (shortCount != 0 && !SafeReadCodeBytes(shorts, some, shortCount * sizeof(weather::Short))) return -2;
    bool read = true;
    const int place = weather::PlaceOf(hash, some, shortCount, typeCount, [&](uint32_t i) {
        uint32_t h = 0;
        read = read && SafeReadCodeBytes(types + uintptr_t(i) * weather::kTypeBytes, &h, sizeof(h));
        return h;
    });
    return read ? place : -2;
}

/// For the log, when they cannot be read: what is there.
inline std::string WeatherLists(uintptr_t base) {
    uint32_t shortCount = 0, typeCount = 0;
    uintptr_t shorts = 0, types = 0;
    const bool read = SafeReadCodeBytes(base + kWeatherShorts, &shortCount, 4) && SafeReadCodeBytes(base + kWeatherShorts + 4, &shorts, 8) &&
        SafeReadCodeBytes(base + kWeatherTypes, &typeCount, 4) && SafeReadCodeBytes(base + kWeatherTypes + 0x38, &types, 8);
    char text[160];
    std::snprintf(text, sizeof(text), "%u of its own at 0x%llX, %u short at 0x%llX%s; ", typeCount, static_cast<unsigned long long>(types), shortCount, static_cast<unsigned long long>(shorts), read ? "" : ", not all of it");
    return text + Begins(base, kWeatherPlaceFn);
}

/// Whether what is in the sky is that pair.
inline bool WeatherIs(uintptr_t base, int from, int to) {
    int32_t pair[2]{};
    return SafeReadCodeBytes(base + kWeatherPair, pair, sizeof(pair)) && pair[0] == from && pair[1] == to;
}

/// @return the name that the game was asked for.
inline const char* SetWeatherType(uintptr_t base, const char* serverWeather) {
    const char* name = weather::Of(serverWeather ? serverWeather : "");
    if (!name || WeatherPlace(base, JoaatLower(name)) == -1) name = "clear";
    uint64_t args[7] = {
        static_cast<uint64_t>(JoaatLower(name)),
        1ULL,
        1ULL,
        0ULL,
        static_cast<uint64_t>(FloatToU32(0.0f)),
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatSetWeatherType, args, 7, nullptr);
    return name;
}

inline bool VerifyLiveLookPrologues(uintptr_t base) noexcept {
    static constexpr uint8_t kPedResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
    static constexpr uint8_t kNewInvSig[]     = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE};
    static constexpr uint8_t kAttachSig[]     = {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00};
    static constexpr uint8_t kFillSig[]       = {
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41,
        0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA8
    };
    static constexpr uint8_t kBuildSig[]      = {
        0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC,
        0x98, 0x00, 0x00, 0x00, 0x89, 0xCE
    };
    static constexpr uint8_t kBuiltSig[]      = {
        0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B,
        0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01, 0x00
    };
    static constexpr uint8_t kCopy20Sig[]     = {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01};
    static constexpr uint8_t kFailedSig[]     = {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF};
    static constexpr uint8_t kCopy4Sig[]      = {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3};
    static constexpr uint8_t kNopSig[]        = {0xC3};

    return MatchesPrologue(base, kRvaPedResolve, kPedResolveSig, sizeof(kPedResolveSig)) &&
           MatchesPrologue(base, kRvaLookNewInv, kNewInvSig, sizeof(kNewInvSig)) &&
           MatchesPrologue(base, kRvaLookAttachPed, kAttachSig, sizeof(kAttachSig)) &&
           MatchesPrologue(base, kRvaLookFillItem, kFillSig, sizeof(kFillSig)) &&
           MatchesPrologue(base, kRvaOutfitCollectionRequest, kBuildSig, sizeof(kBuildSig)) &&
           MatchesPrologue(base, kRvaLookOnBuilt, kBuiltSig, sizeof(kBuiltSig)) &&
           MatchesPrologue(base, kRvaLookCopy20, kCopy20Sig, sizeof(kCopy20Sig)) &&
           MatchesPrologue(base, kRvaLookOnFailedFree, kFailedSig, sizeof(kFailedSig)) &&
           MatchesPrologue(base, kRvaLookCopy4, kCopy4Sig, sizeof(kCopy4Sig)) &&
           MatchesPrologue(base, kRvaLookDestroyNop, kNopSig, sizeof(kNopSig));
}

inline uintptr_t ResolvePedPointerSeh(uintptr_t base, NativeHandle ped) noexcept {
    if (!base || !ped.IsValid()) return 0;
    alignas(16) NativeHandle copy = ped;
    __try {
        auto fn = reinterpret_cast<uintptr_t(*)(const NativeHandle*)>(base + kRvaPedResolve);
        return fn(&copy);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

/// @param pieces pairs of a piece and its variant (0x02772770 reads both from its third argument). All of them go in one request:
///        a second one would begin from what the character was wearing before the first one ended.
inline int DressPedLiveItemSeh(
    uintptr_t base,
    uintptr_t cped,
    const uint32_t (*pieces)[2],
    size_t count,
    int* outStep,
    uint32_t* outFillRc) noexcept {
    if (outStep) *outStep = 0;
    if (outFillRc) *outFillRc = 0;
    __try {
        uintptr_t pool = *reinterpret_cast<const uintptr_t*>(base + kRvaPedPoolPtr);
        if (pool < 0x10000ULL) return 0;
        uintptr_t poolBase = *reinterpret_cast<const uintptr_t*>(pool);
        uint32_t stride = *reinterpret_cast<const uint32_t*>(pool + 0x08ULL);
        uintptr_t flags = *reinterpret_cast<const uintptr_t*>(pool + 0x28ULL);
        if (poolBase < 0x10000ULL || stride == 0 || flags < 0x10000ULL || cped < poolBase) return 0;

        uint32_t idx = static_cast<uint32_t>((cped - poolBase) / stride) & 0x1FFFFU;
        uint32_t pedHandle =
            (*reinterpret_cast<const uint32_t*>(flags + static_cast<uintptr_t>(idx) * 4ULL) & 0x07FE0000U) | idx;

        if (outStep) *outStep = 1;
        uint32_t invId = 0xFFFFFFFFU;
        uint8_t created = 0;
        auto newInv = reinterpret_cast<uint64_t(*)(uint32_t*, uint8_t*, uint8_t)>(base + kRvaLookNewInv);
        (void)newInv(&invId, &created, static_cast<uint8_t>(2U));
        if ((invId & 0xFFFFU) == 0xFFFFU) return 0;

        auto freeInv = reinterpret_cast<void(*)(const uint32_t*)>(base + kRvaLookOnFailedFree);

        if (outStep) *outStep = 2;
        auto attachPed = reinterpret_cast<uint8_t(*)(uintptr_t, uint32_t)>(base + kRvaLookAttachPed);
        if (!attachPed(cped, invId)) {
            freeInv(&invId);
            return 0;
        }

        if (outStep) *outStep = 3;
        auto fillItem = reinterpret_cast<uint64_t(*)(
            uint32_t, uintptr_t, const uint32_t*, uint64_t, uint64_t, uint32_t)>(base + kRvaLookFillItem);
        uint32_t filled = 0;
        for (size_t i = 0; i < count; ++i) {
            const uint32_t fillRc = static_cast<uint32_t>(
                fillItem(invId, cped, pieces[i][0] != 0 ? pieces[i] : nullptr, 0ULL, 0ULL, 0U));
            if (fillRc != 0) ++filled;
            if (outFillRc) *outFillRc = count == 1 ? fillRc : filled;
        }

        if (outStep) *outStep = 4;
        LookBuiltCtx builtCtx{pedHandle, invId, 0, {0, 0, 0}, {0, 0}};
        uint32_t failedCtx = invId;
        LookDelegate onBuilt{
            &builtCtx,
            static_cast<uint64_t>(base + kRvaLookOnBuilt),
            static_cast<uint64_t>(base + kRvaLookCopy20),
            static_cast<uint64_t>(base + kRvaLookDestroyNop),
        };
        LookDelegate onFailed{
            &failedCtx,
            static_cast<uint64_t>(base + kRvaLookOnFailedFree),
            static_cast<uint64_t>(base + kRvaLookCopy4),
            static_cast<uint64_t>(base + kRvaLookDestroyNop),
        };
        auto buildFn = reinterpret_cast<uint8_t(*)(
            uint32_t, uint8_t, const LookDelegate*, const LookDelegate*)>(base + kRvaOutfitCollectionRequest);
        if (!buildFn(invId, static_cast<uint8_t>(1U), &onBuilt, &onFailed)) {
            freeInv(&invId);
            return 0;
        }

        if (outStep) *outStep = 5;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

inline bool DressPedLivePieces(
    uintptr_t base,
    NativeHandle ped,
    const uint32_t (*pieces)[2],
    size_t count,
    int& outStep,
    uint32_t& outFillRc) noexcept {
    outStep = 0;
    outFillRc = 0;
    if (!base || !ped.IsValid()) return false;

    static std::atomic<int> sReady{0};
    int ready = sReady.load(std::memory_order_acquire);
    if (ready == 0) {
        ready = VerifyLiveLookPrologues(base) ? 1 : -1;
        sReady.store(ready, std::memory_order_release);
    }
    if (ready < 0) {
        outStep = -2;
        return false;
    }
    if (!DoesEntityExist(base, ped)) {
        outStep = -3;
        return false;
    }
    uintptr_t cped = ResolvePedPointerSeh(base, ped);
    if (cped < 0x10000ULL) {
        outStep = -4;
        return false;
    }
    int rc = DressPedLiveItemSeh(base, cped, pieces, count, &outStep, &outFillRc);
    if (rc < 0) {
        sReady.store(-1, std::memory_order_release);
        return false;
    }
    return rc == 1;
}

inline bool DressPedLiveItem(uintptr_t base, NativeHandle ped, uint32_t itemHash, int& outStep, uint32_t& outFillRc) noexcept {
    const uint32_t piece[1][2] = {{itemHash, 0U}};
    return DressPedLivePieces(base, ped, piece, 1, outStep, outFillRc);
}

/// The same list that CapturePedOutfitItems() gives.
inline bool DressPedLiveKeys(uintptr_t base, NativeHandle ped, const std::vector<uint64_t>& keys, int& outStep, uint32_t& outFilled) noexcept {
    uint32_t pieces[64][2]{};
    size_t n = 0;
    for (uint64_t k : keys) {
        if (static_cast<uint32_t>(k) == 0U || n >= 64) continue;
        pieces[n][0] = static_cast<uint32_t>(k);
        pieces[n++][1] = static_cast<uint32_t>(k >> 32);
    }
    return n > 0 && DressPedLivePieces(base, ped, pieces, n, outStep, outFilled);
}

inline bool IsWeaponValid(uintptr_t base, uint32_t weaponHash) {
    if (!base || weaponHash == 0) return false;
    uint64_t args[2] = {static_cast<uint64_t>(weaponHash), 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsWeaponValid, args, 1, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool RefillAmmoCurrentWeapon(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatRefillAmmoCurrentWeapon, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetPedInfiniteAmmoAll(uintptr_t base, NativeHandle ped, bool toggle) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[3] = {ped.lo, ped.hi, toggle ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetPedInfiniteAmmoAll, args, 3, nullptr);
}

inline uint64_t CreateVehicleAsync(
    uintptr_t base,
    uint64_t modelHash64,
    float x,
    float y,
    float z,
    float headingRad,
    int32_t taskTypeId) {
    if (!base || modelHash64 == 0 || taskTypeId < 0) return 0;
    uint64_t args[14]{};
    args[0] = modelHash64;
    args[4] = static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32);
    args[5] = static_cast<uint64_t>(FloatToU32(z));
    args[6] = static_cast<uint64_t>(FloatToU32(headingRad));
    args[12] = 0ULL;
    args[13] = static_cast<uint64_t>(static_cast<uint32_t>(taskTypeId));
    uint64_t ret[4]{};
    InvokeNativeWithScriptHeapLock(base, kNatCreateVehicle, args, 14, ret);
    return TaskSlots::Global().Taken(ret[0]);
}

inline uint64_t CreateObjectAsync(
    uintptr_t base,
    uint64_t modelHash64,
    float x,
    float y,
    float z,
    int32_t taskTypeId) {
    if (!base || modelHash64 == 0 || taskTypeId < 0) return 0;
    uint64_t args[11] = {
        modelHash64,
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        0ULL,  // isNetwork
        1ULL,  // bScriptHostObj
        0ULL,
        1ULL,  // dynamic
        0ULL,
        0ULL,
        0ULL,
        static_cast<uint64_t>(static_cast<uint32_t>(taskTypeId)),
    };
    uint64_t ret[4]{};
    InvokeNativeWithScriptHeapLock(base, kNatCreateObject, args, 11, ret);
    return ret[0];
}

inline uint64_t GiveWeaponToPedAsync(
    uintptr_t base,
    NativeHandle ped,
    uint32_t weaponHash,
    int32_t ammoCount,
    int32_t taskTypeId,
    bool toHand = true) {
    if (!base || !ped.IsValid() || weaponHash == 0 || taskTypeId < 0) return 0;
    uint64_t args[10]{};
    args[0] = ped.lo;
    args[1] = ped.hi;
    // 48B GiveWeaponParams at args[2..7]:
    // +0x10 (args[4] lo32): weaponHash, +0x18/+0x1C (args[5]): mode=0 | ammoCount, +0x20 (args[6] lo32): equip=1
    args[4] = static_cast<uint64_t>(weaponHash);
    args[5] = (static_cast<uint64_t>(static_cast<uint32_t>(ammoCount)) << 32);
    args[6] = toHand ? 1ULL : 0ULL;
    args[8] = 0ULL;
    args[9] = static_cast<uint64_t>(static_cast<uint32_t>(taskTypeId));
    uint64_t ret[4]{};
    InvokeNativeWithScriptHeapLock(base, kNatGiveWeaponToPed, args, 10, ret);
    return ret[0];
}

inline int32_t BlipAddForCoords(uintptr_t base, uint32_t styleHash, float x, float y, float z) {
    if (!base) return 0;
    uint64_t args[3] = {
        static_cast<uint64_t>(styleHash),
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatBlipAddForCoords, args, 3, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline bool SetBlipCoords(uintptr_t base, int32_t blipHandle, float x, float y, float z) {
    if (!base || blipHandle == 0) return false;
    uint64_t args[3] = {
        static_cast<uint64_t>(static_cast<uint32_t>(blipHandle)),
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatSetBlipCoords, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetEntityHealth(uintptr_t base, NativeHandle h, int32_t health) {
    if (!base || !h.IsValid()) return;
    uint64_t args[7] = {
        h.lo,
        h.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(health)),
        0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatSetEntityHealth, args, 7, nullptr);
}

inline void SetPedArmour(uintptr_t base, NativeHandle ped, float armour) {
    if (!base || !ped.IsValid()) return;
    uint64_t args[4] = {ped.lo, ped.hi, static_cast<uint64_t>(FloatToU32(armour)), 0ULL};
    InvokeNative(base, kNatSetPedArmourAttr, args, 4, nullptr);
}

inline void SetVehicleFixed(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[2] = {veh.lo, veh.hi};
    InvokeNative(base, kNatSetVehicleFixed, args, 2, nullptr);
}

inline void SafeDeleteVehicle(uintptr_t base, NativeHandle& veh) {
    if (!base || !veh.IsValid()) return;
    SetEntityAsMissionEntity(base, veh, true, true);
    alignas(16) NativeHandle localCopy = veh;
    uint64_t args[2] = {reinterpret_cast<uint64_t>(&localCopy), 0ULL};
    InvokeNative(base, kNatDeleteVehicle, args, 1, nullptr);
    veh = NativeHandle{};
}

inline void SetPedIntoVehicle(uintptr_t base, NativeHandle ped, NativeHandle veh, int32_t seatIdx) {
    if (!base || !ped.IsValid() || !veh.IsValid()) return;
    uint64_t args[5] = {
        ped.lo,
        ped.hi,
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(seatIdx)),
    };
    InvokeNative(base, kNatSetPedIntoVehicle, args, 5, nullptr);
}

// 1 is whole and 0 is ruined. The rest of the program uses CarHealth.h, which counts to 1000.
inline float GetVehicleBodyHealth(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 1.0f;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehicleBodyHealth, args, 2, ret);
    float v = U32ToFloat(ret[0]);
    return (v == v) ? v : 1.0f;
}

inline float GetVehicleEngineHealth(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 1.0f;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehicleEngineHealth, args, 2, ret);
    float v = U32ToFloat(ret[0]);
    return (v == v) ? v : 1.0f;
}

inline void SetVehicleBodyHealth(uintptr_t base, NativeHandle veh, float value) {
    if (!base || !veh.IsValid()) return;
    float v = (value == value) ? value : 1.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(FloatToU32(v))};
    InvokeNative(base, kNatSetVehicleBodyHealth, args, 3, nullptr);
}

inline void SetVehicleEngineHealth(uintptr_t base, NativeHandle veh, float value) {
    if (!base || !veh.IsValid()) return;
    float v = (value == value) ? value : 1.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(FloatToU32(v))};
    InvokeNative(base, kNatSetVehicleEngineHealth, args, 3, nullptr);
}

inline bool IsVehicleTyreBurst(uintptr_t base, NativeHandle veh, int32_t wheelIdx, bool completely = false) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[4] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(wheelIdx)),
        completely ? 1ULL : 0ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleTyreBurst, args, 4, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetVehicleTyreBurst(
    uintptr_t base,
    NativeHandle veh,
    int32_t wheelIdx,
    bool onRim = true,
    float damage = 1000.0f) {
    if (!base || !veh.IsValid()) return;
    float d = (damage == damage) ? damage : 1000.0f;
    uint64_t args[5] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(wheelIdx)),
        onRim ? 1ULL : 0ULL,
        static_cast<uint64_t>(FloatToU32(d)),
    };
    InvokeNative(base, kNatSetVehicleTyreBurst, args, 5, nullptr);
}

inline void SetVehicleTyreFixed(uintptr_t base, NativeHandle veh, int32_t wheelIdx) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(wheelIdx)),
    };
    InvokeNative(base, kNatSetVehicleTyreFixed, args, 3, nullptr);
}

inline void SetVehicleDoorBroken(uintptr_t base, NativeHandle veh, int32_t doorIdx, bool deleteDoor = false) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[4] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(doorIdx)),
        deleteDoor ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetVehicleDoorBroken, args, 4, nullptr);
}

inline void SetVehicleDoorOpen(
    uintptr_t base,
    NativeHandle veh,
    int32_t doorIdx,
    bool loose = false,
    bool instant = false) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[5] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(doorIdx)),
        loose ? 1ULL : 0ULL,
        instant ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatSetVehicleDoorOpen, args, 5, nullptr);
}

inline void SetVehicleDoorsShut(uintptr_t base, NativeHandle veh, bool instant = false) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {veh.lo, veh.hi, instant ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetVehicleDoorsShut, args, 3, nullptr);
}

inline void SmashVehicleWindow(uintptr_t base, NativeHandle veh, int32_t windowIdx) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[3] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(static_cast<uint32_t>(windowIdx)),
    };
    InvokeNative(base, kNatSmashVehicleWindow, args, 3, nullptr);
}

inline bool IsVehicleDoorDamaged(uintptr_t base, NativeHandle veh, int32_t doorIdx) {
    if (!HasVehicleControls(base, veh)) return false;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(doorIdx))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleDoorDamaged, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

/// It came off, or there never was one. IsVehicleDoorDamaged also says yes while it is open.
inline bool IsVehicleDoorBroken(uintptr_t base, NativeHandle veh, int32_t doorIdx) {
    if (!HasVehicleControls(base, veh)) return false;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(doorIdx))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleDoorBroken, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsVehicleWindowIntact(uintptr_t base, NativeHandle veh, int32_t windowIdx) {
    if (!base || !veh.IsValid()) return true;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(static_cast<uint32_t>(windowIdx))};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsVehicleWindowIntact, args, 3, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline float GetVehiclePermanentDeformation(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 0.0f;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehiclePermanentDeform, args, 2, ret);
    float v = U32ToFloat(ret[0]);
    return std::isfinite(v) ? v : 0.0f;
}

inline float GetVehicleBodyDamageLevel(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 0.0f;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehicleBodyDamageLevel, args, 2, ret);
    float v = U32ToFloat(ret[0]);
    return std::isfinite(v) ? v : 0.0f;
}

inline float GetVehicleEngineDamageLevel(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return 0.0f;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehicleEngineDamageLevel, args, 2, ret);
    float v = U32ToFloat(ret[0]);
    return std::isfinite(v) ? v : 0.0f;
}

inline float GetVehiclePartGroupDamage(uintptr_t base, NativeHandle veh, uint32_t groupHash) {
    if (!base || !veh.IsValid() || groupHash == 0) return 0.0f;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(groupHash)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehiclePartGroupDamage, args, 3, ret);
    float v = U32ToFloat(ret[0]);
    return std::isfinite(v) ? v : 0.0f;
}

inline void SetVehiclePartGroupDamage(
    uintptr_t base,
    NativeHandle veh,
    uint32_t groupHash,
    float damage,
    bool b1 = true,
    bool b2 = false) {
    if (!base || !veh.IsValid() || groupHash == 0) return;
    float d = std::isfinite(damage) ? damage : 0.0f;
    if (d < 0.0f) d = 0.0f;
    if (d > 2000.0f) d = 2000.0f;
    uint64_t args[9] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(groupHash),
        static_cast<uint64_t>(FloatToU32(d)),
        b1 ? 1ULL : 0ULL,
        b2 ? 1ULL : 0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatSetVehiclePartGroupDamage, args, 9, nullptr);
}

inline float GetVehiclePartRelativeDamage(uintptr_t base, NativeHandle veh, uint32_t partHash) {
    if (!base || !veh.IsValid() || partHash == 0) return 0.0f;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(partHash)};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetVehiclePartRelDamage, args, 3, ret);
    float v = U32ToFloat(ret[0]);
    return std::isfinite(v) ? v : 0.0f;
}

inline void SetVehiclePartDamage(
    uintptr_t base,
    NativeHandle veh,
    uint32_t partHash,
    float damage,
    bool b1 = true,
    bool b2 = false) {
    if (!base || !veh.IsValid() || partHash == 0) return;
    float d = std::isfinite(damage) ? damage : 0.0f;
    if (d < 0.0f) d = 0.0f;
    if (d > 2000.0f) d = 2000.0f;
    uint64_t args[9] = {
        veh.lo,
        veh.hi,
        static_cast<uint64_t>(partHash),
        static_cast<uint64_t>(FloatToU32(d)),
        b1 ? 1ULL : 0ULL,
        b2 ? 1ULL : 0ULL,
        0ULL,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatSetVehiclePartDamage, args, 9, nullptr);
}

inline void ClearVehicleDamage(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return;
    uint64_t args[2] = {veh.lo, veh.hi};
    InvokeNative(base, kNatSetClearVehicleDamage, args, 2, nullptr);
}

inline bool IsLeftHeadlightDamaged(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetIsLeftHeadlightDamaged, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsRightHeadlightDamaged(uintptr_t base, NativeHandle veh) {
    if (!base || !veh.IsValid()) return false;
    uint64_t args[2] = {veh.lo, veh.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetIsRightHeadlightDamaged, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPlayerSwitchInProgress(uintptr_t base) {
    if (!base) return false;
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPlayerSwitchInProgress, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void StopPlayerSwitch(uintptr_t base) {
    if (!base) return;
    InvokeNative(base, kNatStopPlayerSwitch, nullptr, 0, nullptr);
}

inline bool IsSwitchPartnerActive(uintptr_t base) {
    if (!base) return false;
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsSwitchPartnerActive, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetIsSwitchPartnerActive(uintptr_t base, bool active) {
    if (!base) return;
    uint64_t args[2] = {active ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetIsSwitchPartnerActive, args, 1, nullptr);
}

inline void DisableControlAction(uintptr_t base, int32_t padGroup, uint32_t controlHash, bool disableRelated = true) {
    if (!base || controlHash == 0) return;
    uint64_t args[3] = {
        static_cast<uint64_t>(static_cast<uint32_t>(padGroup)),
        static_cast<uint64_t>(controlHash),
        disableRelated ? 1ULL : 0ULL,
    };
    InvokeNative(base, kNatDisableControlAction, args, 3, nullptr);
}

/// Ends the special ability in that slot (0 or 1) if it is on. Returns whether it was.
inline bool EndSpecialAbility(uintptr_t base, NativeHandle ped, int32_t slot) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[4] = {ped.lo, ped.hi, static_cast<uint64_t>(static_cast<uint32_t>(slot)), 1ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsSpecialAbilityActive, args, 3, ret);
    if ((ret[0] & 0xFFULL) == 0) return false;
    InvokeNative(base, kNatEndSpecialAbility, args, 4, nullptr);
    return true;
}

inline void SetMissionHudTrackerEnabled(uintptr_t base, bool enabled) {
    if (!base) return;
    uint64_t args[2] = {enabled ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetMissionHudTrackerEnabled, args, 1, nullptr);
}

inline void SetMissionHudObjectiveVisible(uintptr_t base, bool visible) {
    if (!base) return;
    uint64_t args[2] = {visible ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetMissionHudObjectiveVis, args, 1, nullptr);
}

inline void SetMissionHudNotifVisible(uintptr_t base, bool visible) {
    if (!base) return;
    uint64_t args[2] = {visible ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetMissionHudNotifVisible, args, 1, nullptr);
}

inline void SetMissionHudListVisible(uintptr_t base, bool visible) {
    if (!base) return;
    uint64_t args[2] = {visible ? 1ULL : 0ULL, 0ULL};
    InvokeNative(base, kNatSetMissionHudListVisible, args, 1, nullptr);
}

inline void DisablePendingItemsThisFrame(uintptr_t base) {
    if (!base) return;
    InvokeNative(base, kNatDisablePendingItemsFrame, nullptr, 0, nullptr);
}

inline void PauseAllPerscharSpawning(uintptr_t base) {
    if (!base) return;
    InvokeNative(base, kNatPauseAllPerscharSpawning, nullptr, 0, nullptr);
}

inline bool IsCutscenePlaying(uintptr_t base) {
    if (!base) return false;
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsCutscenePlaying, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool CloseAllUiApps(uintptr_t base) {
    if (!base) return false;
    uint64_t ret[4]{};
    InvokeNative(base, kNatCloseAllUiApps, nullptr, 0, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsEntityAMissionEntity(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return false;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsEntityAMissionEntity, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsEntityDead(uintptr_t base, NativeHandle h) {
    if (!base || !h.IsValid()) return false;
    uint64_t args[2] = {h.lo, h.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsEntityDead, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline bool IsPedAPlayer(uintptr_t base, NativeHandle ped) {
    if (!base || !ped.IsValid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    uint64_t ret[4]{};
    InvokeNative(base, kNatIsPedAPlayer, args, 2, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

struct SpatialHit {
    uintptr_t nodePtr;
    float distSq;
    uint32_t pad;
};
static_assert(sizeof(SpatialHit) == 16, "SpatialHit must match 16-byte spatial search output");

/// The lock of the game, both ways. The first one stops before what the ports change of the memory of each thread.
inline bool KnowsGameLock(uintptr_t base) noexcept {
    static constexpr uint8_t kEnter[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48, 0x8B, 0x19};
    static constexpr uint8_t kLeave[] = {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF};
    return IsFunction(base, kRvaScriptMutexLock, kEnter, sizeof(kEnter)) && IsFunction(base, kRvaScriptMutexUnlock, kLeave, sizeof(kLeave));
}

inline bool VerifySpatialEnumPrologues(uintptr_t base) noexcept {
    static constexpr uint8_t kFindSig[]     = {0x48, 0x83, 0xEC, 0x58, 0xC4, 0xE2, 0x79, 0x18, 0xC2, 0x4C, 0x8D, 0x44, 0x24, 0x40, 0x8B, 0x84, 0x24, 0x80};
    static constexpr uint8_t kVehHandleSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xC5, 0xF8, 0x57, 0xC0, 0x44, 0x89, 0xC3, 0x48, 0x89, 0xD6, 0x48};
    static constexpr uint8_t kPedHandleSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x57, 0xC0, 0x48, 0x89, 0xD6, 0x48, 0x89};

    return KnowsGameLock(base) && IsFunction(base, kRvaSpatialFindInSphere, kFindSig, sizeof(kFindSig)) &&
           IsFunction(base, kRvaCreateVehHandle, kVehHandleSig, sizeof(kVehHandleSig)) && IsFunction(base, kRvaCreatePedHandle, kPedHandleSig, sizeof(kPedHandleSig));
}

/// From now on, a function of the game that fails gives this lock back. See CallGuard.h.
inline bool UseGameLock(uintptr_t base) noexcept {
    const bool known = KnowsGameLock(base);
    using Fn = void(__fastcall*)(void*);
    calls::UseLock(base, known ? reinterpret_cast<Fn>(base + kRvaScriptMutexLock) : nullptr, known ? reinterpret_cast<Fn>(base + kRvaScriptMutexUnlock) : nullptr,
        known ? reinterpret_cast<void*>(base + kRvaScriptEntityMutex) : nullptr);
    return known;
}

inline std::atomic<int>& SpatialEnumReadyFlag() noexcept {
    static std::atomic<int> sReady{0};
    return sReady;
}

inline int EnumNearbyEntitiesPodSeh(
    uintptr_t base,
    uintptr_t gridPtrRva,
    bool isVehicle,
    const Vec3& center,
    float radius,
    NativeHandle* outHandles,
    int maxOut) noexcept {
    if (!base || !outHandles || maxOut <= 0 || radius <= 0.0f) return 0;

    SpatialHit hits[256]{};
    alignas(16) Vec3 alignedCenter{center.x, center.y, center.z, 0.0f};
    int written = 0;

    __try {
        void* grid = *reinterpret_cast<void* const*>(base + gridPtrRva);
        if (reinterpret_cast<uintptr_t>(grid) < 0x10000ULL) return 0;

        auto lockFn = reinterpret_cast<void(__fastcall*)(void*)>(base + kRvaScriptMutexLock);
        auto unlockFn = reinterpret_cast<void(__fastcall*)(void*)>(base + kRvaScriptMutexUnlock);
        auto findFn = reinterpret_cast<int32_t(__fastcall*)(
            void*, const Vec3*, float, SpatialHit*, int32_t, uint8_t)>(base + kRvaSpatialFindInSphere);
        auto makeVeh = reinterpret_cast<void(__fastcall*)(uintptr_t, NativeHandle*, int32_t)>(base + kRvaCreateVehHandle);
        auto makePed = reinterpret_cast<void(__fastcall*)(uintptr_t, NativeHandle*, int32_t)>(base + kRvaCreatePedHandle);
        void* mtx = reinterpret_cast<void*>(base + kRvaScriptEntityMutex);

        lockFn(mtx);
        __try {
            int32_t count = findFn(grid, &alignedCenter, radius, hits, 256, 0);
            if (count > 256) count = 256;
            if (count <= 0) return 0;

            for (int32_t i = 0; i < count; ++i) {
                for (int32_t j = i + 1; j < count; ++j) {
                    if (hits[j].distSq < hits[i].distSq) {
                        SpatialHit tmp = hits[i];
                        hits[i] = hits[j];
                        hits[j] = tmp;
                    }
                }
            }

            for (int32_t i = 0; i < count && written < maxOut; ++i) {
                uintptr_t node = hits[i].nodePtr;
                if (node < 0x10000ULL) continue;
                uintptr_t rawEnt = *reinterpret_cast<const uintptr_t*>(node - (isVehicle ? 0x6F4ULL : 0x20ULL));
                uintptr_t ent = rawEnt & ~0xFULL;
                if (ent < 0x10000ULL) continue;
                if (!isVehicle && *reinterpret_cast<const uint8_t*>(ent + 0x30ULL) != 3U) continue;

                alignas(16) NativeHandle h{};
                if (isVehicle) makeVeh(ent, &h, 2);
                else makePed(ent, &h, 2);
                if (!h.IsValid()) continue;

                bool dup = false;
                for (int k = 0; k < written; ++k) {
                    if (outHandles[k] == h) { dup = true; break; }
                }
                if (!dup) outHandles[written++] = h;
            }
        } __finally {
            unlockFn(mtx);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        SpatialEnumReadyFlag().store(-1, std::memory_order_release);
        return 0;
    }
    return written;
}

inline int EnumNearbyVehicles(
    uintptr_t base,
    const Vec3& center,
    float radius,
    NativeHandle* outHandles,
    int maxOut) noexcept {
    if (!base) return 0;
    std::atomic<int>& flag = SpatialEnumReadyFlag();
    int ready = flag.load(std::memory_order_acquire);
    if (ready == 0) {
        ready = VerifySpatialEnumPrologues(base) ? 1 : -1;
        flag.store(ready, std::memory_order_release);
    }
    if (ready < 0) return 0;
    return EnumNearbyEntitiesPodSeh(base, kRvaVehicleSpatialGrid, true, center, radius, outHandles, maxOut);
}

inline int EnumNearbyPeds(
    uintptr_t base,
    const Vec3& center,
    float radius,
    NativeHandle* outHandles,
    int maxOut) noexcept {
    if (!base) return 0;
    std::atomic<int>& flag = SpatialEnumReadyFlag();
    int ready = flag.load(std::memory_order_acquire);
    if (ready == 0) {
        ready = VerifySpatialEnumPrologues(base) ? 1 : -1;
        flag.store(ready, std::memory_order_release);
    }
    if (ready < 0) return 0;
    return EnumNearbyEntitiesPodSeh(base, kRvaPedSpatialGrid, false, center, radius, outHandles, maxOut);
}

inline int32_t CreateScriptedCamera(
    uintptr_t base,
    float x,
    float y,
    float z,
    float fov = 42.0f,
    bool active = true) {
    if (!base) return -1;
    uint32_t camHash = JoaatLower("DEFAULT_SCRIPTED_CAMERA");
    uint64_t args[8] = {
        static_cast<uint64_t>(camHash),
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        0ULL,
        0ULL,
        static_cast<uint64_t>(FloatToU32(fov)),
        active ? 1ULL : 0ULL,
        2ULL,
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatCreateCameraWithParams, args, 8, ret);
    return static_cast<int32_t>(ret[0] & 0xFFFFFFFFULL);
}

inline bool DoesCamExist(uintptr_t base, int32_t cam) {
    if (!base || cam < 0) return false;
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(cam)), 0ULL};
    uint64_t ret[4]{};
    InvokeNative(base, kNatDoesCamExist, args, 1, ret);
    return (ret[0] & 0xFFFFFFFFULL) != 0;
}

inline void SetCamActive(uintptr_t base, int32_t cam, bool active) {
    if (!base || cam < 0) return;
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(cam)), active ? 1ULL : 0ULL};
    InvokeNative(base, kNatSetCamActive, args, 2, nullptr);
}

inline void SetCamCoord(uintptr_t base, int32_t cam, float x, float y, float z) {
    if (!base || cam < 0) return;
    uint64_t args[4] = {
        static_cast<uint64_t>(static_cast<uint32_t>(cam)),
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
        1ULL,
    };
    InvokeNative(base, kNatSetCamCoord, args, 4, nullptr);
}

inline void PointCamAtCoord(uintptr_t base, int32_t cam, float x, float y, float z) {
    if (!base || cam < 0) return;
    uint64_t args[3] = {
        static_cast<uint64_t>(static_cast<uint32_t>(cam)),
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(z)),
    };
    InvokeNative(base, kNatPointCamAtCoord, args, 3, nullptr);
}

inline void SetCamFov(uintptr_t base, int32_t cam, float fov) {
    if (!base || cam < 0) return;
    uint64_t args[2] = {
        static_cast<uint64_t>(static_cast<uint32_t>(cam)),
        static_cast<uint64_t>(FloatToU32(fov)),
    };
    InvokeNative(base, kNatSetCamFov, args, 2, nullptr);
}

inline void RenderScriptCams(uintptr_t base, bool render, bool ease, int32_t easeTimeMs) {
    if (!base) return;
    uint64_t args[6] = {
        render ? 1ULL : 0ULL,
        ease ? 1ULL : 0ULL,
        static_cast<uint64_t>(static_cast<uint32_t>(easeTimeMs)),
        1ULL,
        0ULL,
        0ULL,
    };
    InvokeNative(base, kNatRenderScriptCams, args, 6, nullptr);
}

inline void DestroyCam(uintptr_t base, int32_t cam) {
    if (!base || cam < 0) return;
    uint64_t args[2] = {static_cast<uint64_t>(static_cast<uint32_t>(cam)), 0ULL};
    InvokeNative(base, kNatDestroyCam, args, 2, nullptr);
}

inline bool GetGroundZAndNormal(uintptr_t base, float x, float y, float startZ, float& outZ) {
    outZ = startZ;
    if (!base) return false;
    float zBuf = startZ;
    alignas(16) Vec3 normal{};
    uint64_t args[4] = {
        static_cast<uint64_t>(FloatToU32(x)) | (static_cast<uint64_t>(FloatToU32(y)) << 32),
        static_cast<uint64_t>(FloatToU32(startZ)),
        reinterpret_cast<uint64_t>(&zBuf),
        reinterpret_cast<uint64_t>(&normal),
    };
    uint64_t ret[4]{};
    InvokeNative(base, kNatGetGroundZAndNormal, args, 4, ret);
    if ((ret[0] & 0xFFFFFFFFULL) != 0 && std::isfinite(zBuf)) {
        outZ = zBuf;
        return true;
    }
    return false;
}

inline bool VerifyVehCustomPrologues(uintptr_t base) noexcept {
    static std::atomic<int> s_ready{0};
    int cur = s_ready.load(std::memory_order_acquire);
    if (cur != 0) return cur > 0;
    if (!base) return false;

    static constexpr uint8_t kVehResolveSig[] = {
        0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85
    };
    static constexpr uint8_t kVehCustomCompSig[] = {
        0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00
    };
    static constexpr uint8_t kVehStubSig[] = {
        0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89
    };

    const bool ok =
        MatchesPrologue(base, kRvaVehicleResolve, kVehResolveSig, sizeof(kVehResolveSig)) &&
        MatchesPrologue(base, kRvaGetVehCustomComp, kVehCustomCompSig, sizeof(kVehCustomCompSig)) &&
        MatchesPrologue(base, kNatApplyVehModItem, kVehStubSig, sizeof(kVehStubSig)) &&
        MatchesPrologue(base, kNatRemoveVehModItem, kVehStubSig, sizeof(kVehStubSig)) &&
        MatchesPrologue(base, kNatGetVehPresetHash, kVehStubSig, sizeof(kVehStubSig));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

inline bool VerifyVehPresetPrologue(uintptr_t base) noexcept {
    static std::atomic<int> s_ready{0};
    int cur = s_ready.load(std::memory_order_acquire);
    if (cur != 0) return cur > 0;
    if (!base) return false;
    static constexpr uint8_t kVehStubSig[] = {
        0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89
    };
    const bool ok = MatchesPrologue(base, kNatApplyVehPreset, kVehStubSig, sizeof(kVehStubSig));
    s_ready.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

inline bool ReadVehicleCustomItemsPodSeh(
    uintptr_t base,
    NativeHandle veh,
    uint32_t* outItems,
    size_t maxItems,
    size_t& outCount) noexcept {
    outCount = 0;
    alignas(16) NativeHandle copy = veh;
    __try {
        auto fnResolve = reinterpret_cast<uintptr_t(*)(const NativeHandle*)>(base + kRvaVehicleResolve);
        uintptr_t cveh = fnResolve(&copy);
        if (cveh < 0x10000ULL) return false;

        uint32_t entityId = *reinterpret_cast<const uint32_t*>(cveh + 0x9CULL);
        if (entityId == 0U) return false;

        auto fnGetComp = reinterpret_cast<uintptr_t(*)(uint32_t)>(base + kRvaGetVehCustomComp);
        uintptr_t comp = fnGetComp(entityId);
        if (comp < 0x10000ULL) return false;

        uint32_t count = *reinterpret_cast<const uint32_t*>(comp + 0x304ULL);
        uintptr_t arrPtr = *reinterpret_cast<const uintptr_t*>(comp + 0x308ULL);
        if (count == 0U || arrPtr < 0x10000ULL) return true;
        if (count > 200U) count = 200U;

        const size_t limit = (count < maxItems) ? static_cast<size_t>(count) : maxItems;
        for (size_t i = 0; i < limit; ++i) {
            uintptr_t entry = *reinterpret_cast<const uintptr_t*>(arrPtr + i * 8ULL);
            if (entry < 0x10000ULL) continue;
            uint32_t itemHash = *reinterpret_cast<const uint32_t*>(entry + 0x20ULL);
            if (itemHash == 0U) continue;
            bool dup = false;
            for (size_t j = 0; j < outCount; ++j) {
                if (outItems[j] == itemHash) { dup = true; break; }
            }
            if (!dup) outItems[outCount++] = itemHash;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outCount = 0;
        return false;
    }
}

inline bool ReadVehicleCustomItemsSeh(
    uintptr_t base,
    NativeHandle veh,
    uint32_t* outItems,
    size_t maxItems,
    size_t& outCount) noexcept {
    outCount = 0;
    if (!base || !veh.IsValid() || !outItems || maxItems == 0) return false;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return false;
    return ReadVehicleCustomItemsPodSeh(base, veh, outItems, maxItems, outCount);
}

inline bool ApplyVehicleCustomItem(uintptr_t base, NativeHandle veh, uint32_t itemHash) noexcept {
    if (!base || !veh.IsValid() || itemHash == 0U) return false;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return false;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(itemHash)};
    InvokeNative(base, kNatApplyVehModItem, args, 3, nullptr);
    return true;
}

inline bool ReadVehiclePresetSeh(uintptr_t base, NativeHandle veh, uint32_t& outPreset) noexcept {
    outPreset = 0;
    if (!base || !veh.IsValid()) return false;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return false;
    alignas(16) NativeHandle copy = veh;
    __try {
        auto fnResolve = reinterpret_cast<uintptr_t(*)(const NativeHandle*)>(base + kRvaVehicleResolve);
        uintptr_t cveh = fnResolve(&copy);
        if (cveh < 0x10000ULL) return false;
        uint32_t entityId = *reinterpret_cast<const uint32_t*>(cveh + 0x9CULL);
        if (entityId == 0U) return false;
        auto fnGetComp = reinterpret_cast<uintptr_t(*)(uint32_t)>(base + kRvaGetVehCustomComp);
        uintptr_t comp = fnGetComp(entityId);
        if (comp < 0x10000ULL) return false;
        outPreset = *reinterpret_cast<const uint32_t*>(comp + 0x2E4ULL);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outPreset = 0;
        return false;
    }
}

inline bool ApplyVehiclePreset(
    uintptr_t base,
    NativeHandle veh,
    uint32_t preset) noexcept {
    if (!base || !veh.IsValid() || preset == 0U) return false;
    if (!VerifyVehCustomPrologues(base) || !VerifyVehPresetPrologue(base)) return false;
    if (!DoesEntityExist(base, veh)) return false;
    uint64_t args[3] = {
        veh.lo, veh.hi, static_cast<uint64_t>(preset)
    };
    __try {
        InvokeNative(base, kNatApplyVehPreset, args, 3, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline void ApplyVehicleSirenParts(uintptr_t base, NativeHandle veh) noexcept {
    static constexpr uint32_t kParts[] = {
        0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u,
    };
    if (!base || !veh.IsValid()) return;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return;
    for (uint32_t item : kParts) {
        uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(item)};
        InvokeNative(base, kNatApplyVehModItem, args, 3, nullptr);
    }
}

inline bool GetVehicleTrailerVehicle(uintptr_t base, NativeHandle veh, NativeHandle& out) noexcept {
    out = NativeHandle{};
    if (!base || !veh.IsValid()) return false;
    alignas(16) NativeHandle result{};
    uint64_t args[3] = {
        veh.lo,
        veh.hi,
        reinterpret_cast<uint64_t>(&result),
    };
    uint64_t ret[4]{};
    __try {
        InvokeNative(base, kNatGetVehTrailerVehicle, args, 3, ret);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if ((ret[0] & 0xFFFFFFFFULL) == 0ULL) return false;
    out = result;
    return out.IsValid();
}

inline void AttachVehicleToTrailer(uintptr_t base, NativeHandle veh, NativeHandle trailer, float offset = 0.0f) noexcept {
    if (!base || !veh.IsValid() || !trailer.IsValid()) return;
    uint64_t args[5] = {
        veh.lo, veh.hi,
        trailer.lo, trailer.hi,
        static_cast<uint64_t>(FloatToU32(offset)),
    };
    InvokeNative(base, kNatAttachVehToTrailer, args, 5, nullptr);
}

inline bool RemoveVehicleCustomItem(uintptr_t base, NativeHandle veh, uint32_t itemHash) noexcept {
    if (!base || !veh.IsValid() || itemHash == 0U) return false;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return false;
    uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(itemHash)};
    InvokeNative(base, kNatRemoveVehModItem, args, 3, nullptr);
    return true;
}

inline void SyncVehicleCustomItems(
    uintptr_t base,
    NativeHandle veh,
    const uint32_t* desiredItems,
    size_t desiredCount) noexcept {
    if (!base || !veh.IsValid() || (!desiredItems && desiredCount > 0)) return;
    if (!VerifyVehCustomPrologues(base) || !DoesEntityExist(base, veh)) return;

    uint32_t curItems[200]{};  // as many as are read and told: with fewer, the last ones were never taken off
    size_t curCount = 0;
    ReadVehicleCustomItemsPodSeh(base, veh, curItems, 200, curCount);

    for (size_t i = 0; i < curCount; ++i) {
        uint32_t cur = curItems[i];
        bool keep = false;
        for (size_t j = 0; j < desiredCount; ++j) {
            if (desiredItems[j] == cur) { keep = true; break; }
        }
        if (!keep) {
            uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(cur)};
            InvokeNative(base, kNatRemoveVehModItem, args, 3, nullptr);
        }
    }

    for (size_t j = 0; j < desiredCount; ++j) {
        uint32_t want = desiredItems[j];
        if (want == 0U) continue;
        bool present = false;
        for (size_t i = 0; i < curCount; ++i) {
            if (curItems[i] == want) { present = true; break; }
        }
        if (!present) {
            uint64_t args[3] = {veh.lo, veh.hi, static_cast<uint64_t>(want)};
            InvokeNative(base, kNatApplyVehModItem, args, 3, nullptr);
        }
    }
}

}  // namespace scarlett::abi
