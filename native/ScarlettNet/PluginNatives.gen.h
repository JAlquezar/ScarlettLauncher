// SPDX-License-Identifier: Apache-2.0
// Written by tools/natives/natives.py. Do not edit: change plugin.txt and run it again.
// Table ac3489f50f0c1fd4a6449657fdd79e0de5eaba584a3ed4ed8c55031abec73fcb
#pragma once

namespace scarlett::game {

enum class Fn : uint16_t {
    IsPedJumping,
    IsPedClimbing,
    IsPedVaulting,
    IsPedClimbingLadder,
    IsPedFalling,
    IsPedSwimming,
    IsPedSwimmingUnderWater,
    IsEntityInAir,
    IsPedInParachuteFreeFall,
    GetPedParachuteState,
    IsPedReloading,
    IsPedDoingDriveby,
    IsPedUsingAnyScenario,
    IsPedPressingHorn,
    IsPedInCombat,
    IsPedPerformingMelee,
    GetMeleeTargetForPed,
    IsPedBeingGrappled,
    GetIsTaskActive,
    IsWeaponAGun,
    IsWeaponThrowable,
    GetProjectileOfPed,
    TaskJump,
    TaskJumpTo,
    TaskClimb,
    TaskClimbLadder,
    TaskStandStill,
    TaskKnockedOut,
    TaskKnockedOutSetDuration,
    TaskCrouch,
    TaskIntoCover,
    TaskSkyDive,
    TaskParachute,
    ForcePedToOpenParachute,
    ForcePedMotionState,
    TaskReloadWeapon,
    GetPedWeaponGuid,
    SetAmmoInClip,
    SetPedMeleeAction,
    TaskCombatPed,
    TaskShootWithWeapon,
    TaskDriveBy,
    SetIkTarget,
    PlayHorn,
    StopHorn,
    IsSirenAudioOn,
    SetSirenMuted,
    GetVehicleDoorAngle,
    SetVehicleDoorShut,
    RemoveVehicleWindow,
    GetVehicleDirt,
    SetVehicleDirt,
    GetRoofState,
    LowerRoof,
    RaiseRoof,
    ExplodeVehicle,
    IsEntityOnFire,
    StartEntityFire,
    StopEntityFire,
    GetPetrolTankHealth,
    SetPetrolTankHealth,
    AddExplosion,
    IsExplosionInSphere,
    IsExplosionInArea,
    GetEntityProofs,
    SetEntityProofs,
    HasObjectBeenBroken,
    DamageObjectPart,
    BreakWholeObject,
    IsEntityAnObject,
    DeleteObject,
};

/// 71 functions. Build 1.0.2.1.
inline constexpr Row kRows[] = {
    {"IsPedJumping", 0xFF5F4068312543A6ull, 0x04BD0EA0u, 105},  // e -> b
    {"IsPedClimbing", 0xB74019DCAC1734B0ull, 0x04BCFF40u, 105},  // e -> b
    {"IsPedVaulting", 0x0A8CF4A1EE838F2Eull, 0x04BD1CD0u, 105},  // e -> b
    {"IsPedClimbingLadder", 0x4972AD4AA69BCBDBull, 0x04BCFEC0u, 105},  // e -> b
    {"IsPedFalling", 0x0E3B205C046D5EFDull, 0x04BD0500u, 105},  // e -> b
    {"IsPedSwimming", 0xED6A4B3D621CD89Cull, 0x04BD1AB0u, 105},  // e -> b
    {"IsPedSwimmingUnderWater", 0xAC66D0CB3FDB7965ull, 0x04BD1A30u, 105},  // e -> b
    {"IsEntityInAir", 0xB68DFF497791C813ull, 0x03C0DED0u, 80},  // e -> b
    {"IsPedInParachuteFreeFall", 0xF0E3EDFF82317425ull, 0x04BD0BF0u, 105},  // e -> b
    {"GetPedParachuteState", 0x833686498630267Dull, 0x04BCD4C0u, 104},  // e -> i
    {"IsPedReloading", 0x739BA6AEDB4EFF39ull, 0x04BD1550u, 80},  // e -> b
    {"IsPedDoingDriveby", 0xE4070D404D3F7933ull, 0x04BD0110u, 105},  // e -> b
    {"IsPedUsingAnyScenario", 0x7F07AEBCA854B5CFull, 0x0445FC30u, 115},  // e b -> b
    {"IsPedPressingHorn", 0x379EC409C764E2E7ull, 0x04BD1390u, 105},  // e -> b
    {"IsPedInCombat", 0x9959D871B7A60E03ull, 0x03CD46A0u, 121},  // e e -> b
    {"IsPedPerformingMelee", 0x0667F0282335E6E2ull, 0x04BD1300u, 120},  // e i h -> b
    {"GetMeleeTargetForPed", 0xED6802C6E75C1611ull, 0x04BCB5B0u, 117},  // e -> e
    {"IsPedBeingGrappled", 0x4A74FBEAC42030DAull, 0x04BCCDB0u, 105},  // e -> b
    {"GetIsTaskActive", 0x3855BEAA4F89FCCEull, 0x044BEC30u, 112},  // e i -> b
    {"IsWeaponAGun", 0x114246A28FA41D68ull, 0x04A8AE30u, 69},  // h -> b
    {"IsWeaponThrowable", 0xED257DEECF183E94ull, 0x04A8B9D0u, 69},  // h -> b
    {"GetProjectileOfPed", 0x45C31B9F8782A497ull, 0x04A857D0u, 117},  // e -> e
    {"TaskJump", 0xFB1F984EF51BF79Eull, 0x044C6EF0u, 70},  // e -> 0
    {"TaskJumpTo", 0xEC828DAB6EF7CEFCull, 0x044C6E60u, 127},  // e v e -> 0
    {"TaskClimb", 0xBCAEED0E7626033Dull, 0x044C4720u, 70},  // e -> 0
    {"TaskClimbLadder", 0xD7A5C7EB49367806ull, 0x044C4690u, 130},  // e f b b f b v -> 0
    {"TaskStandStill", 0x126CE6A66E641EC1ull, 0x044C84E0u, 73},  // e i -> 0
    {"TaskKnockedOut", 0xF5B6A5D706FBD80Full, 0x044C7010u, 81},  // e i b -> 0
    {"TaskKnockedOutSetDuration", 0x1E908484004ADF5Cull, 0x044C6FB0u, 73},  // e i -> 0
    {"TaskCrouch", 0x19790927DA74AB5Dull, 0x044C8120u, 81},  // e i b -> 0
    {"TaskIntoCover", 0x941E0131BE8DC6C1ull, 0x044C7CF0u, 117},  // e v i b#1 x x x i#0 x i#0 -> 0
    {"TaskSkyDive", 0x1AC94F5F9FE8C930ull, 0x044C8480u, 70},  // e -> 0
    {"TaskParachute", 0x68117E542D0E3AC3ull, 0x044C7670u, 70},  // e -> 0
    {"ForcePedToOpenParachute", 0xF4B8DDDEE91BD17Full, 0x04BCA190u, 95},  // e -> 0
    {"ForcePedMotionState", 0xB0A8F2350D769A2Full, 0x04BCA100u, 131},  // e h x i b -> b
    {"TaskReloadWeapon", 0xA94632D29D2D6E90ull, 0x044C7F90u, 70},  // e -> 0
    {"GetPedWeaponGuid", 0xA71ADD9A96D61DDEull, 0x04A853E0u, 133},  // e P i b -> b
    {"SetAmmoInClip", 0x29A34B68232D56CBull, 0x04A8E1C0u, 122},  // e P i -> b
    {"SetPedMeleeAction", 0xC8E38BF83B750BDFull, 0x04BD9C20u, 112},  // e h -> b
    {"TaskCombatPed", 0xF8453B7B0E991B7Bull, 0x044C4990u, 110},  // e e i i i i -> 0
    {"TaskShootWithWeapon", 0xD675188DF7556A17ull, 0x044C8CF0u, 74},  // e P -> 0
    {"TaskDriveBy", 0xD88C5E8ED0750F17ull, 0x04BF9E30u, 163},  // e e e v f i b h -> 0
    {"SetIkTarget", 0x903113263CD8863Eull, 0x04BD7220u, 138},  // e i e i v i i i -> 0
    {"PlayHorn", 0x73018455AC002583ull, 0x04A8C540u, 73},  // e i -> 0
    {"StopHorn", 0xF11E7CCD193A47CCull, 0x04A95A40u, 70},  // e -> 0
    {"IsSirenAudioOn", 0xC32047AEEAF9E21Bull, 0x04A8A780u, 80},  // e -> b
    {"SetSirenMuted", 0xA8F21F3C1960BF50ull, 0x04A93600u, 77},  // e b -> 0
    {"GetVehicleDoorAngle", 0x098A5D55219FEBD4ull, 0x04A86410u, 92},  // e i -> f
    {"SetVehicleDoorShut", 0xE02F15F695C3DB46ull, 0x04A92E90u, 81},  // e i b -> 0
    {"RemoveVehicleWindow", 0xEA0D220E8BA0EA5Dull, 0x04A8D2D0u, 73},  // e i -> 0
    {"GetVehicleDirt", 0x08DEC77710F86AAAull, 0x04A863A0u, 89},  // e -> f
    {"SetVehicleDirt", 0x116EA2F58A73CB9Full, 0x04A92AA0u, 75},  // e f -> 0
    {"GetRoofState", 0xB0FD0B996326BA85ull, 0x04A82590u, 79},  // e -> i
    {"LowerRoof", 0x2B04D92D74EB602Dull, 0x04A8BAF0u, 77},  // e b -> 0
    {"RaiseRoof", 0x7B979FB614C5499Eull, 0x04A8C8C0u, 77},  // e b -> 0
    {"ExplodeVehicle", 0x13A896288A231261ull, 0x04A81600u, 92},  // e x b e -> 0
    {"IsEntityOnFire", 0x31DA83C1E4283C8Eull, 0x03C0E2C0u, 80},  // e -> b
    {"StartEntityFire", 0x5BB297DD3B238BE7ull, 0x03C16D70u, 130},  // e f i i -> 0
    {"StopEntityFire", 0x3BF3E1677C6F8AE2ull, 0x03C17470u, 85},  // e b b -> 0
    {"GetPetrolTankHealth", 0x92AF6741E1A564CAull, 0x04A87020u, 89},  // e -> f
    {"SetPetrolTankHealth", 0x1C4136B3954D6E71ull, 0x04A94170u, 75},  // e f -> 0
    {"AddExplosion", 0x6256DACF8290A709ull, 0x03C04930u, 109},  // v i f b b f -> 0
    {"IsExplosionInSphere", 0x27D3446F29D227B9ull, 0x03C0E9D0u, 88},  // i v f -> b
    {"IsExplosionInArea", 0xEC5DA52C7C6E45BCull, 0x03C0E900u, 98},  // i v v -> b
    {"GetEntityProofs", 0x05EF7715930F2528ull, 0x03C0A600u, 79},  // e -> i
    {"SetEntityProofs", 0x9076F4470511F663ull, 0x03C14AC0u, 81},  // e i b -> 0
    {"HasObjectBeenBroken", 0xB633BC1D754048F3ull, 0x04C13EE0u, 87},  // e b -> b
    {"DamageObjectPart", 0x406466F555530CC3ull, 0x04C12D80u, 73},  // e i -> 0
    {"BreakWholeObject", 0xBE5AA4907B9D41DCull, 0x04C15F00u, 70},  // e -> 0
    {"IsEntityAnObject", 0x5C8A0210F5D85AB9ull, 0x03C0D940u, 80},  // e -> b
    {"DeleteObject", 0x78DD3D9C6CE6EBD9ull, 0x04C12DE0u, 60},  // P -> 0
};

inline bool IsPedJumping(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedJumping, a).B(); }
inline bool IsPedClimbing(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedClimbing, a).B(); }
inline bool IsPedVaulting(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedVaulting, a).B(); }
inline bool IsPedClimbingLadder(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedClimbingLadder, a).B(); }
inline bool IsPedFalling(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedFalling, a).B(); }
inline bool IsPedSwimming(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedSwimming, a).B(); }
inline bool IsPedSwimmingUnderWater(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedSwimmingUnderWater, a).B(); }
inline bool IsEntityInAir(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityInAir, a).B(); }
inline bool IsPedInParachuteFreeFall(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedInParachuteFreeFall, a).B(); }
inline int32_t GetPedParachuteState(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetPedParachuteState, a).I(); }
inline bool IsPedReloading(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedReloading, a).B(); }
inline bool IsPedDoingDriveby(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedDoingDriveby, a).B(); }
inline bool IsPedUsingAnyScenario(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); return Ask(base, Fn::IsPedUsingAnyScenario, a).B(); }
inline bool IsPedPressingHorn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedPressingHorn, a).B(); }
inline bool IsPedInCombat(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2) { Args a; a.E(p1); a.E(p2); return Ask(base, Fn::IsPedInCombat, a).B(); }
inline bool IsPedPerformingMelee(uintptr_t base, abi::NativeHandle p1, int32_t p2, uint32_t p3) { Args a; a.E(p1); a.I(p2); a.H(p3); return Ask(base, Fn::IsPedPerformingMelee, a).B(); }
inline abi::NativeHandle GetMeleeTargetForPed(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetMeleeTargetForPed, a).E(); }
inline bool IsPedBeingGrappled(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedBeingGrappled, a).B(); }
inline bool GetIsTaskActive(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); return Ask(base, Fn::GetIsTaskActive, a).B(); }
inline bool IsWeaponAGun(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::IsWeaponAGun, a).B(); }
inline bool IsWeaponThrowable(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::IsWeaponThrowable, a).B(); }
inline abi::NativeHandle GetProjectileOfPed(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetProjectileOfPed, a).E(); }
inline void TaskJump(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskJump, a); }
inline void TaskJumpTo(uintptr_t base, abi::NativeHandle p1, const abi::Vec3& p2, abi::NativeHandle p3) { Args a; a.E(p1); a.V(p2); a.E(p3); Ask(base, Fn::TaskJumpTo, a); }
inline void TaskClimb(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskClimb, a); }
inline void TaskClimbLadder(uintptr_t base, abi::NativeHandle p1, float p2, bool p3, bool p4, float p5, bool p6, const abi::Vec3& p7) { Args a; a.E(p1); a.F(p2); a.B(p3); a.B(p4); a.F(p5); a.B(p6); a.V(p7); Ask(base, Fn::TaskClimbLadder, a); }
inline void TaskStandStill(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::TaskStandStill, a); }
inline void TaskKnockedOut(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); Ask(base, Fn::TaskKnockedOut, a); }
inline void TaskKnockedOutSetDuration(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::TaskKnockedOutSetDuration, a); }
inline void TaskCrouch(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); Ask(base, Fn::TaskCrouch, a); }
inline void TaskIntoCover(uintptr_t base, abi::NativeHandle p1, const abi::Vec3& p2, int32_t p3) { Args a; a.E(p1); a.V(p2); a.I(p3); a.B(1); a.Skip(); a.Skip(); a.Skip(); a.I(0); a.Skip(); a.I(0); Ask(base, Fn::TaskIntoCover, a); }
inline void TaskSkyDive(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskSkyDive, a); }
inline void TaskParachute(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskParachute, a); }
inline void ForcePedToOpenParachute(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::ForcePedToOpenParachute, a); }
inline bool ForcePedMotionState(uintptr_t base, abi::NativeHandle p1, uint32_t p2, int32_t p3, bool p4) { Args a; a.E(p1); a.H(p2); a.Skip(); a.I(p3); a.B(p4); return Ask(base, Fn::ForcePedMotionState, a).B(); }
inline void TaskReloadWeapon(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskReloadWeapon, a); }
inline bool GetPedWeaponGuid(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3, bool p4) { Args a; a.E(p1); a.P(p2); a.I(p3); a.B(p4); return Ask(base, Fn::GetPedWeaponGuid, a).B(); }
inline bool SetAmmoInClip(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3) { Args a; a.E(p1); a.P(p2); a.I(p3); return Ask(base, Fn::SetAmmoInClip, a).B(); }
inline bool SetPedMeleeAction(uintptr_t base, abi::NativeHandle p1, uint32_t p2) { Args a; a.E(p1); a.H(p2); return Ask(base, Fn::SetPedMeleeAction, a).B(); }
inline void TaskCombatPed(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, int32_t p3, int32_t p4, int32_t p5, int32_t p6) { Args a; a.E(p1); a.E(p2); a.I(p3); a.I(p4); a.I(p5); a.I(p6); Ask(base, Fn::TaskCombatPed, a); }
inline void TaskShootWithWeapon(uintptr_t base, abi::NativeHandle p1, const void* p2) { Args a; a.E(p1); a.P(p2); Ask(base, Fn::TaskShootWithWeapon, a); }
inline void TaskDriveBy(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, abi::NativeHandle p3, const abi::Vec3& p4, float p5, int32_t p6, bool p7, uint32_t p8) { Args a; a.E(p1); a.E(p2); a.E(p3); a.V(p4); a.F(p5); a.I(p6); a.B(p7); a.H(p8); Ask(base, Fn::TaskDriveBy, a); }
inline void SetIkTarget(uintptr_t base, abi::NativeHandle p1, int32_t p2, abi::NativeHandle p3, int32_t p4, const abi::Vec3& p5, int32_t p6, int32_t p7, int32_t p8) { Args a; a.E(p1); a.I(p2); a.E(p3); a.I(p4); a.V(p5); a.I(p6); a.I(p7); a.I(p8); Ask(base, Fn::SetIkTarget, a); }
inline void PlayHorn(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::PlayHorn, a); }
inline void StopHorn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::StopHorn, a); }
inline bool IsSirenAudioOn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsSirenAudioOn, a).B(); }
inline void SetSirenMuted(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetSirenMuted, a); }
inline float GetVehicleDoorAngle(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); return Ask(base, Fn::GetVehicleDoorAngle, a).F(); }
inline void SetVehicleDoorShut(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); Ask(base, Fn::SetVehicleDoorShut, a); }
inline void RemoveVehicleWindow(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::RemoveVehicleWindow, a); }
inline float GetVehicleDirt(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetVehicleDirt, a).F(); }
inline void SetVehicleDirt(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetVehicleDirt, a); }
inline int32_t GetRoofState(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetRoofState, a).I(); }
inline void LowerRoof(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::LowerRoof, a); }
inline void RaiseRoof(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::RaiseRoof, a); }
inline void ExplodeVehicle(uintptr_t base, abi::NativeHandle p1, bool p2, abi::NativeHandle p3) { Args a; a.E(p1); a.Skip(); a.B(p2); a.E(p3); Ask(base, Fn::ExplodeVehicle, a); }
inline bool IsEntityOnFire(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityOnFire, a).B(); }
inline void StartEntityFire(uintptr_t base, abi::NativeHandle p1, float p2, int32_t p3, int32_t p4) { Args a; a.E(p1); a.F(p2); a.I(p3); a.I(p4); Ask(base, Fn::StartEntityFire, a); }
inline void StopEntityFire(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); Ask(base, Fn::StopEntityFire, a); }
inline float GetPetrolTankHealth(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetPetrolTankHealth, a).F(); }
inline void SetPetrolTankHealth(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetPetrolTankHealth, a); }
inline void AddExplosion(uintptr_t base, const abi::Vec3& p1, int32_t p2, float p3, bool p4, bool p5, float p6) { Args a; a.V(p1); a.I(p2); a.F(p3); a.B(p4); a.B(p5); a.F(p6); Ask(base, Fn::AddExplosion, a); }
inline bool IsExplosionInSphere(uintptr_t base, int32_t p1, const abi::Vec3& p2, float p3) { Args a; a.I(p1); a.V(p2); a.F(p3); return Ask(base, Fn::IsExplosionInSphere, a).B(); }
inline bool IsExplosionInArea(uintptr_t base, int32_t p1, const abi::Vec3& p2, const abi::Vec3& p3) { Args a; a.I(p1); a.V(p2); a.V(p3); return Ask(base, Fn::IsExplosionInArea, a).B(); }
inline int32_t GetEntityProofs(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetEntityProofs, a).I(); }
inline void SetEntityProofs(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); Ask(base, Fn::SetEntityProofs, a); }
inline bool HasObjectBeenBroken(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); return Ask(base, Fn::HasObjectBeenBroken, a).B(); }
inline void DamageObjectPart(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::DamageObjectPart, a); }
inline void BreakWholeObject(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::BreakWholeObject, a); }
inline bool IsEntityAnObject(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityAnObject, a).B(); }
inline void DeleteObject(uintptr_t base, const void* p1) { Args a; a.P(p1); Ask(base, Fn::DeleteObject, a); }

}  // namespace scarlett::game
