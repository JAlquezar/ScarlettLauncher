// SPDX-License-Identifier: Apache-2.0
// Written by tools/natives/natives.py. Do not edit: change plugin.txt and run it again.
// Table 740184c72b8412abe62747a0f360ad5b5fa5714cabc18cfa23fa486c3ef7674f
#pragma once

namespace scarlett::game {

enum class Fn : uint16_t {
    IsPedHuman,
    IsPedJumping,
    IsPedBeingJacked,
    IsPedClimbing,
    IsPedGettingIntoAVehicle,
    IsPedSittingInAnyVehicle,
    TaskLeaveVehicle,
    TaskPlayClip,
    PedFalls,
    PlayFacialAnim,
    RequestAnimDict,
    HasAnimDictLoaded,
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
    GetPedBoneIndex,
    GetPedWetness,
    IsPedBloody,
    IsPedOnVehicle,
    IsPedOnSpecificVehicle,
    GetCurrentPedWeaponEntity,
    IsWeaponFlashlightOn,
    IsEntityAttached,
    IsAttachedToEntity,
    GetEntityCarriedIn,
    GetOffsetFromEntity,
    GetInteriorFromEntity,
    TaskJump,
    TaskJumpTo,
    TaskLeaveAnyVehicle,
    TaskJumpOwn,
    SetPedDesiredMoveBlendRatio,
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
    TaskVehicleDriveWander,
    TaskWanderStandard,
    TaskReloadWeapon,
    GetPedWeaponGuid,
    SetAmmoInClip,
    SetPedMeleeAction,
    TaskCombatPed,
    TaskShootWithWeapon,
    TaskDriveBy,
    SetIkTarget,
    TaskPutPedIntoMelee,
    SetPedWetness,
    ClearPedWetness,
    ApplyPedDamagePack,
    ClearPedBloodDamage,
    SetWeaponFlashlight,
    AttachEntityToEntity,
    DetachEntity,
    ForceRoomForEntity,
    ClearRoomForEntity,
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
    IsThisModelATrain,
    IsEntityTouchingEntity,
    IsPositionOccupied,
    IsEntityOnFire,
    StartEntityFire,
    StopEntityFire,
    GetPetrolTankHealth,
    SetPetrolTankHealth,
    RollDownWindow,
    RollUpWindow,
    SetVehicleInteriorlight,
    IsVehicleSearchlightOn,
    SetVehicleSearchlight,
    SetVehicleSirenPattern,
    GetVehicleTank,
    SetVehicleTank,
    GetVehicleDoorLockStatus,
    SetVehicleDoorsLocked,
    IsVehicleKeyLocked,
    SetVehicleNeedsKeys,
    SetVehicleNeverUnlocks,
    SetVehicleHasBeenOwnedByPlayer,
    IsVehicleStolen,
    SetVehicleIsStolen,
    IsEntityInWater,
    IsBoatAnchored,
    SetBoatAnchor,
    SetHeliBladesFullSpeed,
    GetLandingGearState,
    ControlLandingGear,
    IsVehicleAlarmActivated,
    SetVehicleAlarm,
    StartVehicleAlarm,
    TakeVehicleCondition,
    PutVehicleCondition,
    DropVehicleCondition,
    IsOutfitAssetLoaded,
    WearOutfitAsset,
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
    GetInteriorAtCoords,
    IsValidInterior,
    IsInteriorReady,
    IsPlayerBeingArrested,
    ResetPlayerArrestState,
    UncuffPed,
    ScriptThreadIteratorReset,
    ScriptThreadIteratorGetNextThreadId,
    GetHashOfThread,
    RequestThreadExit,
    SetWorldSystemEnabled,
    IsWorldSystemEnabled,
    RequestDoorFlags,
    SetCurrWeatherState,
    SetDoorOpenRatio,
    SetBlipLabel,
    AddBlipModifier,
    SetBlipColour,
    CreateMarker,
    RemoveMarker,
    StartScriptFire,
    GetPedWeaponAt,
    RemovePedWeaponByGuid,
    SetVehicleRadioStation,
    IsVehicleRadioOn,
    GetVehicleRadioStation,
    GetRadioSong,
    GetRadioSongTime,
    GetRadioSongLength,
    SkipRadioToTime,
    CreateModelHideExcludingScriptObjects,
    RemoveModelHide,
    RequestIplHash,
    RemoveIplHash,
    SetEntityRenderTargets,
    RenderTargetHashOf,
    RenderTargetHashOfModel,
    SetPedMaxMoveBlendRatio,
    ForcePedUpdate,
    HidePedWeapons,
    SetPedCrouch,
    GiveParachute,
    TakeParachute,
    SetPedEndlessAmmo,
    SetVehicleLightSwitch,
    TaskGoWhileAimingAt,
    PromptBegin,
    PromptSetType,
    PromptSetControl,
    PromptSetStandardMode,
    PromptEnd,
    PromptIsJustPressed,
    PromptDelete,
    AddInteraction,
    GrantInteraction,
    InteractionIsDone,
    InteractionIsThere,
    RemoveInteraction,
    ListClear,
    ListAdd,
    ListMove,
    ListOpen,
    ListClose,
};

/// 204 functions. Build 1.0.2.1.
inline constexpr Row kRows[] = {
    {"IsPedHuman", 0x566D8862467FF9E2ull, 0x04BD0A10u, 80},  // e -> b
    {"IsPedJumping", 0xFF5F4068312543A6ull, 0x04BD0EA0u, 105},  // e -> b
    {"IsPedBeingJacked", 0x20E676EC65B6801Dull, 0x04BCFCC0u, 105},  // e -> b
    {"IsPedClimbing", 0xB74019DCAC1734B0ull, 0x04BCFF40u, 105},  // e -> b
    {"IsPedGettingIntoAVehicle", 0xA8DDB87144F9D4D4ull, 0x04BF5B70u, 105},  // e -> b
    {"IsPedSittingInAnyVehicle", 0x124601077D955A79ull, 0x04BF6260u, 80},  // e -> b
    {"TaskLeaveVehicle", 0x5B6F41FD2C24319Eull, 0x044C74A0u, 121},  // e e i e#0 m#0 i#0 -> 0
    {"TaskPlayClip", 0xB818030E885E113Aull, 0x044C15B0u, 175},  // e P -> 0
    {"PedFalls", 0x54B629567F80CD9Aull, 0x04BD49E0u, 114},  // e P -> b
    {"PlayFacialAnim", 0x5363FF121E19A357ull, 0x04BD34E0u, 108},  // e h h -> 0
    {"RequestAnimDict", 0xCDE06B4B579D5D52ull, 0x04469DE0u, 59},  // h -> 0
    {"HasAnimDictLoaded", 0xFF64BF35D8009017ull, 0x04469400u, 69},  // h -> b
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
    {"GetPedBoneIndex", 0x41A551CEC0BD72F7ull, 0x04BCBFF0u, 111},  // e i -> i
    {"GetPedWetness", 0x4C68AA237855126Aull, 0x04BCDBA0u, 114},  // e -> f
    {"IsPedBloody", 0xE63EAC6E775AA9B4ull, 0x04BCF4C0u, 105},  // e -> b
    {"IsPedOnVehicle", 0x8671A054988DD514ull, 0x04BF5C80u, 115},  // e b -> b
    {"IsPedOnSpecificVehicle", 0xA650C44D13A0991Bull, 0x04BF5BF0u, 121},  // e e -> b
    {"GetCurrentPedWeaponEntity", 0x650F4A03C4C6F56Cull, 0x04A82850u, 125},  // e i -> e
    {"IsWeaponFlashlightOn", 0x0EDAF24C4F42011Dull, 0x04A88E90u, 80},  // e -> b
    {"IsEntityAttached", 0x40A63F48119529C5ull, 0x03C0DC90u, 80},  // e -> b
    {"IsAttachedToEntity", 0x6B68FAC1EAB5C3ADull, 0x03C0DC20u, 94},  // e e -> b
    {"GetEntityCarriedIn", 0x198C46E39DEC3567ull, 0x03C098B0u, 96},  // e h -> e
    {"GetOffsetFromEntity", 0xD3651963B68394E5ull, 0x03C0BC90u, 107},  // e v -> v
    {"GetInteriorFromEntity", 0xA89B909E4BE89767ull, 0x03E85E00u, 79},  // e -> i
    {"TaskJump", 0xFB1F984EF51BF79Eull, 0x044C6EF0u, 70},  // e -> 0
    {"TaskJumpTo", 0xEC828DAB6EF7CEFCull, 0x044C6E60u, 127},  // e v e -> 0
    {"TaskLeaveAnyVehicle", 0xC090DDB8AFB2AB20ull, 0x044C7440u, 77},  // e i i -> 0
    {"TaskJumpOwn", 0xD55E176AFBCE32A7ull, 0x044C7BB0u, 70},  // e -> 0
    {"SetPedDesiredMoveBlendRatio", 0x8E96ED3AE167D537ull, 0x044C3900u, 116},  // e f -> 0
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
    {"TaskVehicleDriveWander", 0x62CC82FFB7FEBD6Aull, 0x044C9430u, 105},  // e e f h b -> 0
    {"TaskWanderStandard", 0xD8B095E444631F88ull, 0x044CA780u, 79},  // e f i -> 0
    {"TaskReloadWeapon", 0xA94632D29D2D6E90ull, 0x044C7F90u, 70},  // e -> 0
    {"GetPedWeaponGuid", 0xA71ADD9A96D61DDEull, 0x04A853E0u, 133},  // e P i b -> b
    {"SetAmmoInClip", 0x29A34B68232D56CBull, 0x04A8E1C0u, 122},  // e P i -> b
    {"SetPedMeleeAction", 0xC8E38BF83B750BDFull, 0x04BD9C20u, 112},  // e h -> b
    {"TaskCombatPed", 0xF8453B7B0E991B7Bull, 0x044C4990u, 110},  // e e i i i i -> 0
    {"TaskShootWithWeapon", 0xD675188DF7556A17ull, 0x044C8CF0u, 74},  // e P -> 0
    {"TaskDriveBy", 0xD88C5E8ED0750F17ull, 0x04BF9E30u, 163},  // e e e v f i b h -> 0
    {"SetIkTarget", 0x903113263CD8863Eull, 0x04BD7220u, 138},  // e i e i v i i i -> 0
    {"TaskPutPedIntoMelee", 0x789001C6E3932EB5ull, 0x044C7DD0u, 60},  // P -> 0
    {"SetPedWetness", 0x8F175D3406300A44ull, 0x04BDAAC0u, 116},  // e f -> 0
    {"ClearPedWetness", 0x255BC181638DF889ull, 0x04BC8650u, 95},  // e -> 0
    {"ApplyPedDamagePack", 0x7734F6C0B9206E78ull, 0x04BC69E0u, 142},  // e h f f -> 0
    {"ClearPedBloodDamage", 0x5A5BA7E8701DD98Aull, 0x04BC7CA0u, 95},  // e -> 0
    {"SetWeaponFlashlight", 0xF293FF178DF6CD4Bull, 0x04A8F6D0u, 77},  // e b -> 0
    {"AttachEntityToEntity", 0x54F86920946442C7ull, 0x03C05B90u, 195},  // e e i v r b b b b i -> 0
    {"DetachEntity", 0x4071352C9B321629ull, 0x03C071E0u, 85},  // e b b -> 0
    {"ForceRoomForEntity", 0xB36896BA43D65676ull, 0x03E84810u, 73},  // e i -> 0
    {"ClearRoomForEntity", 0x4035EC575E89D2A4ull, 0x03E83270u, 70},  // e -> 0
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
    {"IsThisModelATrain", 0x3E120E8B03F73707ull, 0x04A89A20u, 70},  // m -> b
    {"IsEntityTouchingEntity", 0xB3C37BDC65DCFB59ull, 0x03C0E5A0u, 94},  // e e -> b
    {"IsPositionOccupied", 0xBC7CEFEA7DA35C12ull, 0x03E8C290u, 168},  // v f b#0 b b b b#0 e b#0 -> b
    {"IsEntityOnFire", 0x31DA83C1E4283C8Eull, 0x03C0E2C0u, 80},  // e -> b
    {"StartEntityFire", 0x5BB297DD3B238BE7ull, 0x03C16D70u, 130},  // e f i i -> 0
    {"StopEntityFire", 0x3BF3E1677C6F8AE2ull, 0x03C17470u, 85},  // e b b -> 0
    {"GetPetrolTankHealth", 0x92AF6741E1A564CAull, 0x04A87020u, 89},  // e -> f
    {"SetPetrolTankHealth", 0x1C4136B3954D6E71ull, 0x04A94170u, 75},  // e f -> 0
    {"RollDownWindow", 0x295C2A6C00FD3840ull, 0x04A8DA70u, 73},  // e i -> 0
    {"RollUpWindow", 0xDA11EA31D6B94BA3ull, 0x04A8DB30u, 73},  // e i -> 0
    {"SetVehicleInteriorlight", 0x0A0EB658A09199B2ull, 0x04A939D0u, 77},  // e b -> 0
    {"IsVehicleSearchlightOn", 0x75184D8663916D1Full, 0x04A8A6C0u, 80},  // e -> b
    {"SetVehicleSearchlight", 0x656F4E4D7BF52DB0ull, 0x04A944E0u, 93},  // e b b b#0 -> 0
    {"SetVehicleSirenPattern", 0x23E82748BCEE97B8ull, 0x04A8F360u, 81},  // e i i#0 i#0 -> 0
    {"GetVehicleTank", 0x9D3825FF88C2ACF0ull, 0x04A86FC0u, 78},  // e P P -> 0
    {"SetVehicleTank", 0x27AF2B2CB362AC7Bull, 0x04A90D90u, 75},  // e f -> 0
    {"GetVehicleDoorLockStatus", 0xB0DB962C379802EBull, 0x04A86480u, 79},  // e -> i
    {"SetVehicleDoorsLocked", 0xF8A2AA2669087595ull, 0x04A92FE0u, 73},  // e i -> 0
    {"IsVehicleKeyLocked", 0x4ED3FB8C7EAA94AFull, 0x04A96D60u, 80},  // e -> b
    {"SetVehicleNeedsKeys", 0xE0EF4FFB6A7C23C7ull, 0x04A93EA0u, 77},  // e b -> 0
    {"SetVehicleNeverUnlocks", 0xEF7185CF3B34C7C6ull, 0x04A93F00u, 77},  // e b -> 0
    {"SetVehicleHasBeenOwnedByPlayer", 0x12C6863A44A5C057ull, 0x04A935A0u, 77},  // e b -> 0
    {"IsVehicleStolen", 0x14E9193CDDCCA2CFull, 0x04A8A8A0u, 80},  // e -> b
    {"SetVehicleIsStolen", 0x200DA36593CD037Eull, 0x04A93AF0u, 77},  // e b -> 0
    {"IsEntityInWater", 0x53BB98DC221A3EDAull, 0x03C0E0A0u, 80},  // e -> b
    {"IsBoatAnchored", 0x9189233313C710ACull, 0x04A889A0u, 80},  // e -> b
    {"SetBoatAnchor", 0xFA46D9A65154FBB0ull, 0x04A8E620u, 77},  // e b -> 0
    {"SetHeliBladesFullSpeed", 0xEF04CB3267A60B06ull, 0x04A8FC00u, 70},  // e -> 0
    {"GetLandingGearState", 0xE0A329F24C24000Full, 0x04A83D70u, 79},  // e -> i
    {"ControlLandingGear", 0xEA900015AEBAFFA7ull, 0x04A80000u, 73},  // e i -> 0
    {"IsVehicleAlarmActivated", 0xBADBA0A62170658Bull, 0x04A89C70u, 80},  // e -> b
    {"SetVehicleAlarm", 0xAF1B44ADE11A2AB3ull, 0x04A91BA0u, 77},  // e b -> 0
    {"StartVehicleAlarm", 0x8CE5AE8F25EDCFF7ull, 0x04A95860u, 70},  // e -> 0
    {"TakeVehicleCondition", 0x22F74E670A7452D6ull, 0x04A95AA0u, 79},  // e -> h
    {"PutVehicleCondition", 0x14E5F2782BB15189ull, 0x04A8DA00u, 87},  // e i b -> b
    {"DropVehicleCondition", 0x18E5C2204FFA7A1Full, 0x04A8CC00u, 59},  // i -> 0
    {"IsOutfitAssetLoaded", 0xFCB8DFE9665755DBull, 0x03E89020u, 84},  // m h -> b
    {"WearOutfitAsset", 0x33E80177B03DA5B6ull, 0x03E82A30u, 106},  // e m h b -> b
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
    {"GetInteriorAtCoords", 0xA3B96F8F322C9361ull, 0x03E85D40u, 79},  // v -> i
    {"IsValidInterior", 0xA6086093FE83E4CEull, 0x03E8C660u, 69},  // i -> b
    {"IsInteriorReady", 0x2BA240376BEA9F2Dull, 0x03E8BDF0u, 69},  // i -> b
    {"IsPlayerBeingArrested", 0x9C3A7C8B37E7C516ull, 0x03E8BB00u, 115},  // e b#0 -> b
    {"ResetPlayerArrestState", 0x3CE0E8AFED6E86CEull, 0x03E8F900u, 95},  // e -> 0
    {"UncuffPed", 0x707803B098BF90D3ull, 0x044CB630u, 95},  // e -> 0
    {"ScriptThreadIteratorReset", 0x232797B2C6C7D147ull, 0x04461FA0u, 49},  //  -> 0
    {"ScriptThreadIteratorGetNextThreadId", 0x817C8283C31C04E9ull, 0x04461F50u, 63},  //  -> i
    {"GetHashOfThread", 0xCA4D7C2F8DB34762ull, 0x0445E410u, 68},  // i -> h
    {"RequestThreadExit", 0xA8529B93821B9BCEull, 0x04461290u, 59},  // i -> 0
    {"SetWorldSystemEnabled", 0x6DA2FD9E44C7B556ull, 0x03CD75A0u, 66},  // h b -> 0
    {"IsWorldSystemEnabled", 0x47B44F3D493AC37Eull, 0x03CD20F0u, 69},  // h -> b
    {"RequestDoorFlags", 0x395269F19E3F424Eull, 0x03CD5FF0u, 84},  // m b h h h -> 0
    {"SetCurrWeatherState", 0x5E2192A205C1C357ull, 0x03E92010u, 75},  // h h f b -> 0
    {"SetDoorOpenRatio", 0x63A4C87D28A78ABDull, 0x03CD6F80u, 77},  // m f b b -> 0
    {"SetBlipLabel", 0x6D506409F43F5177ull, 0x044BC6E0u, 164},  // i P -> 0
    {"AddBlipModifier", 0x40E921D099D2C9B5ull, 0x044BC2F0u, 72},  // i h -> b
    {"SetBlipColour", 0xB8122E322D15FD34ull, 0x044BC410u, 80},  // i b h -> b
    {"CreateMarker", 0x3EE3A8EDB00C611Aull, 0x03C06A90u, 162},  // P -> i
    {"RemoveMarker", 0xAD5DE3C4D6CD6A2Cull, 0x03C110E0u, 70},  // i -> i
    {"StartScriptFire", 0xFBAFC777947C9E81ull, 0x03C170A0u, 122},  // v f P f i -> i
    {"GetPedWeaponAt", 0x465FE2ABC5781BB4ull, 0x04A82950u, 96},  // e P i b -> b
    {"RemovePedWeaponByGuid", 0x6E7EEB7AAE3C48EAull, 0x04A8D3D0u, 87},  // e P i -> i
    {"SetVehicleRadioStation", 0x334FA1E99A0A0520ull, 0x04BF73E0u, 181},  // e P -> i
    {"IsVehicleRadioOn", 0x2D6C7D8A73506B74ull, 0x04BF3FF0u, 87},  // e b#1 -> b
    {"GetVehicleRadioStation", 0x383462BD52AD0E50ull, 0x04BF40D0u, 99},  // e -> h
    {"GetRadioSong", 0x82C12348BE8EF532ull, 0x04BF3D20u, 88},  // h -> h
    {"GetRadioSongTime", 0x9F04FC8DDB7DC4CAull, 0x04BF3DF0u, 78},  // h -> f
    {"GetRadioSongLength", 0xBD161DCEA2827A85ull, 0x04BF3CC0u, 78},  // h -> f
    {"SkipRadioToTime", 0xB5F36A8274590B89ull, 0x04BF97B0u, 74},  // h f -> b
    {"CreateModelHideExcludingScriptObjects", 0x65554E822EC9F6F5ull, 0x03C06B50u, 87},  // v f m b#0 -> 0
    {"RemoveModelHide", 0x8909DEC5C0C7567Aull, 0x03C11140u, 87},  // v f m b#0 -> 0
    {"RequestIplHash", 0x85651925A68983A5ull, 0x04469F30u, 60},  // m -> 0
    {"RemoveIplHash", 0x4BFEB469A5C1A308ull, 0x04469D40u, 60},  // m -> 0
    {"SetEntityRenderTargets", 0x1490BD4CB4A1F498ull, 0x03C14BC0u, 165},  // e P x P P i b#0 b#0 -> 0
    {"RenderTargetHashOf", 0x0966BC4A9F574FC6ull, 0x03C0C270u, 132},  // e i -> h
    {"RenderTargetHashOfModel", 0x667EB624B4425D48ull, 0x03C0C380u, 93},  // m i -> h
    {"SetPedMaxMoveBlendRatio", 0xBD882D146BFE0D2Dull, 0x04BD9930u, 116},  // e f -> 0
    {"ForcePedUpdate", 0xEDB7D5E5DDF7BC7Full, 0x04BC9FF0u, 114},  // e b b -> 0
    {"HidePedWeapons", 0x21C39C1303337791ull, 0x04A885A0u, 77},  // e x b -> 0
    {"SetPedCrouch", 0xD1E1C64DF6DEA04Full, 0x04BDA0C0u, 111},  // e i b -> 0
    {"GiveParachute", 0xECDECAA4EBA97F19ull, 0x04BCEB40u, 111},  // e b i -> 0
    {"TakeParachute", 0x85733301156C236Full, 0x04BD4190u, 114},  // e b b -> 0
    {"SetPedEndlessAmmo", 0xB97496400434A90Cull, 0x04A90BD0u, 77},  // e b -> 0
    {"SetVehicleLightSwitch", 0x4F5D183C846CFE99ull, 0x04A8FB40u, 81},  // e i i i -> 0
    {"TaskGoWhileAimingAt", 0xC7A4753FEECEA54Cull, 0x044C5F80u, 174},  // e v v f f i i h e -> 0
    {"PromptBegin", 0xA5AE6BE6FB06821Bull, 0x044FBAD0u, 63},  //  -> i
    {"PromptSetType", 0x6406DC4E0B5A3BAFull, 0x0450C050u, 62},  // i i -> 0
    {"PromptSetControl", 0x6B5F7DA74ACAD48Bull, 0x0450B7C0u, 71},  // i h -> i
    {"PromptSetStandardMode", 0x66888BE43399A986ull, 0x0450BEC0u, 62},  // i i -> 0
    {"PromptEnd", 0x5DD527460855D969ull, 0x0450AED0u, 59},  // i -> 0
    {"PromptIsJustPressed", 0xE2C0533AD878339Eull, 0x0450AFE0u, 69},  // i -> b
    {"PromptDelete", 0xB2EC30A6FF121772ull, 0x0450AE80u, 59},  // i -> 0
    {"AddInteraction", 0x80354D9FD1E3C19Full, 0x045050E0u, 161},  // i v e v b b i b -> i
    {"GrantInteraction", 0x1E2183CFA8476A5Bull, 0x04502530u, 59},  // i -> 0
    {"InteractionIsDone", 0xBBCAC00C33D6CC3Cull, 0x044FF740u, 69},  // i -> b
    {"InteractionIsThere", 0xBF3072E0CFFAE89Eull, 0x04503000u, 69},  // i -> b
    {"RemoveInteraction", 0x00F6E2618E1D85F7ull, 0x0450A950u, 59},  // i -> 0
    {"ListClear", 0x868B9264EC2C9BAAull, 0x044BD260u, 49},  //  -> 0
    {"ListAdd", 0x3D12B03B73A11760ull, 0x044BFD00u, 198},  // P b b b i -> 0
    {"ListMove", 0x2C6E0E183E98C78Full, 0x044C2FB0u, 59},  // i -> 0
    {"ListOpen", 0x99E3B31A96BBCDB7ull, 0x044C1310u, 93},  // v c i -> 0
    {"ListClose", 0x147BAA06E0592E15ull, 0x044BD8F0u, 49},  //  -> 0
};

inline bool IsPedHuman(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedHuman, a).B(); }
inline bool IsPedJumping(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedJumping, a).B(); }
inline bool IsPedBeingJacked(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedBeingJacked, a).B(); }
inline bool IsPedClimbing(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedClimbing, a).B(); }
inline bool IsPedGettingIntoAVehicle(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedGettingIntoAVehicle, a).B(); }
inline bool IsPedSittingInAnyVehicle(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedSittingInAnyVehicle, a).B(); }
inline void TaskLeaveVehicle(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, int32_t p3) { Args a; a.E(p1); a.E(p2); a.I(p3); a.E(abi::NativeHandle{}); a.M(0); a.I(0); Ask(base, Fn::TaskLeaveVehicle, a); }
inline void TaskPlayClip(uintptr_t base, abi::NativeHandle p1, const void* p2) { Args a; a.E(p1); a.P(p2); Ask(base, Fn::TaskPlayClip, a); }
inline bool PedFalls(uintptr_t base, abi::NativeHandle p1, const void* p2) { Args a; a.E(p1); a.P(p2); return Ask(base, Fn::PedFalls, a).B(); }
inline void PlayFacialAnim(uintptr_t base, abi::NativeHandle p1, uint32_t p2, uint32_t p3) { Args a; a.E(p1); a.H(p2); a.H(p3); Ask(base, Fn::PlayFacialAnim, a); }
inline void RequestAnimDict(uintptr_t base, uint32_t p1) { Args a; a.H(p1); Ask(base, Fn::RequestAnimDict, a); }
inline bool HasAnimDictLoaded(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::HasAnimDictLoaded, a).B(); }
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
inline int32_t GetPedBoneIndex(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); return Ask(base, Fn::GetPedBoneIndex, a).I(); }
inline float GetPedWetness(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetPedWetness, a).F(); }
inline bool IsPedBloody(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsPedBloody, a).B(); }
inline bool IsPedOnVehicle(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); return Ask(base, Fn::IsPedOnVehicle, a).B(); }
inline bool IsPedOnSpecificVehicle(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2) { Args a; a.E(p1); a.E(p2); return Ask(base, Fn::IsPedOnSpecificVehicle, a).B(); }
inline abi::NativeHandle GetCurrentPedWeaponEntity(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); return Ask(base, Fn::GetCurrentPedWeaponEntity, a).E(); }
inline bool IsWeaponFlashlightOn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsWeaponFlashlightOn, a).B(); }
inline bool IsEntityAttached(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityAttached, a).B(); }
inline bool IsAttachedToEntity(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2) { Args a; a.E(p1); a.E(p2); return Ask(base, Fn::IsAttachedToEntity, a).B(); }
inline abi::NativeHandle GetEntityCarriedIn(uintptr_t base, abi::NativeHandle p1, uint32_t p2) { Args a; a.E(p1); a.H(p2); return Ask(base, Fn::GetEntityCarriedIn, a).E(); }
inline abi::Vec3 GetOffsetFromEntity(uintptr_t base, abi::NativeHandle p1, const abi::Vec3& p2) { Args a; a.E(p1); a.V(p2); return Ask(base, Fn::GetOffsetFromEntity, a).V(); }
inline int32_t GetInteriorFromEntity(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetInteriorFromEntity, a).I(); }
inline void TaskJump(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskJump, a); }
inline void TaskJumpTo(uintptr_t base, abi::NativeHandle p1, const abi::Vec3& p2, abi::NativeHandle p3) { Args a; a.E(p1); a.V(p2); a.E(p3); Ask(base, Fn::TaskJumpTo, a); }
inline void TaskLeaveAnyVehicle(uintptr_t base, abi::NativeHandle p1, int32_t p2, int32_t p3) { Args a; a.E(p1); a.I(p2); a.I(p3); Ask(base, Fn::TaskLeaveAnyVehicle, a); }
inline void TaskJumpOwn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskJumpOwn, a); }
inline void SetPedDesiredMoveBlendRatio(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetPedDesiredMoveBlendRatio, a); }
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
inline void TaskVehicleDriveWander(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, float p3, uint32_t p4, bool p5) { Args a; a.E(p1); a.E(p2); a.F(p3); a.H(p4); a.B(p5); Ask(base, Fn::TaskVehicleDriveWander, a); }
inline void TaskWanderStandard(uintptr_t base, abi::NativeHandle p1, float p2, int32_t p3) { Args a; a.E(p1); a.F(p2); a.I(p3); Ask(base, Fn::TaskWanderStandard, a); }
inline void TaskReloadWeapon(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::TaskReloadWeapon, a); }
inline bool GetPedWeaponGuid(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3, bool p4) { Args a; a.E(p1); a.P(p2); a.I(p3); a.B(p4); return Ask(base, Fn::GetPedWeaponGuid, a).B(); }
inline bool SetAmmoInClip(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3) { Args a; a.E(p1); a.P(p2); a.I(p3); return Ask(base, Fn::SetAmmoInClip, a).B(); }
inline bool SetPedMeleeAction(uintptr_t base, abi::NativeHandle p1, uint32_t p2) { Args a; a.E(p1); a.H(p2); return Ask(base, Fn::SetPedMeleeAction, a).B(); }
inline void TaskCombatPed(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, int32_t p3, int32_t p4, int32_t p5, int32_t p6) { Args a; a.E(p1); a.E(p2); a.I(p3); a.I(p4); a.I(p5); a.I(p6); Ask(base, Fn::TaskCombatPed, a); }
inline void TaskShootWithWeapon(uintptr_t base, abi::NativeHandle p1, const void* p2) { Args a; a.E(p1); a.P(p2); Ask(base, Fn::TaskShootWithWeapon, a); }
inline void TaskDriveBy(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, abi::NativeHandle p3, const abi::Vec3& p4, float p5, int32_t p6, bool p7, uint32_t p8) { Args a; a.E(p1); a.E(p2); a.E(p3); a.V(p4); a.F(p5); a.I(p6); a.B(p7); a.H(p8); Ask(base, Fn::TaskDriveBy, a); }
inline void SetIkTarget(uintptr_t base, abi::NativeHandle p1, int32_t p2, abi::NativeHandle p3, int32_t p4, const abi::Vec3& p5, int32_t p6, int32_t p7, int32_t p8) { Args a; a.E(p1); a.I(p2); a.E(p3); a.I(p4); a.V(p5); a.I(p6); a.I(p7); a.I(p8); Ask(base, Fn::SetIkTarget, a); }
inline void TaskPutPedIntoMelee(uintptr_t base, const void* p1) { Args a; a.P(p1); Ask(base, Fn::TaskPutPedIntoMelee, a); }
inline void SetPedWetness(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetPedWetness, a); }
inline void ClearPedWetness(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::ClearPedWetness, a); }
inline void ApplyPedDamagePack(uintptr_t base, abi::NativeHandle p1, uint32_t p2, float p3, float p4) { Args a; a.E(p1); a.H(p2); a.F(p3); a.F(p4); Ask(base, Fn::ApplyPedDamagePack, a); }
inline void ClearPedBloodDamage(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::ClearPedBloodDamage, a); }
inline void SetWeaponFlashlight(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetWeaponFlashlight, a); }
inline void AttachEntityToEntity(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2, int32_t p3, const abi::Vec3& p4, const abi::Vec3& p5, bool p6, bool p7, bool p8, bool p9, int32_t p10) { Args a; a.E(p1); a.E(p2); a.I(p3); a.V(p4); a.V(p5); a.B(p6); a.B(p7); a.B(p8); a.B(p9); a.I(p10); Ask(base, Fn::AttachEntityToEntity, a); }
inline void DetachEntity(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); Ask(base, Fn::DetachEntity, a); }
inline void ForceRoomForEntity(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::ForceRoomForEntity, a); }
inline void ClearRoomForEntity(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::ClearRoomForEntity, a); }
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
inline bool IsThisModelATrain(uintptr_t base, uint64_t p1) { Args a; a.M(p1); return Ask(base, Fn::IsThisModelATrain, a).B(); }
inline bool IsEntityTouchingEntity(uintptr_t base, abi::NativeHandle p1, abi::NativeHandle p2) { Args a; a.E(p1); a.E(p2); return Ask(base, Fn::IsEntityTouchingEntity, a).B(); }
inline bool IsPositionOccupied(uintptr_t base, const abi::Vec3& p1, float p2, bool p3, bool p4, bool p5, abi::NativeHandle p6) { Args a; a.V(p1); a.F(p2); a.B(0); a.B(p3); a.B(p4); a.B(p5); a.B(0); a.E(p6); a.B(0); return Ask(base, Fn::IsPositionOccupied, a).B(); }
inline bool IsEntityOnFire(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityOnFire, a).B(); }
inline void StartEntityFire(uintptr_t base, abi::NativeHandle p1, float p2, int32_t p3, int32_t p4) { Args a; a.E(p1); a.F(p2); a.I(p3); a.I(p4); Ask(base, Fn::StartEntityFire, a); }
inline void StopEntityFire(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); Ask(base, Fn::StopEntityFire, a); }
inline float GetPetrolTankHealth(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetPetrolTankHealth, a).F(); }
inline void SetPetrolTankHealth(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetPetrolTankHealth, a); }
inline void RollDownWindow(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::RollDownWindow, a); }
inline void RollUpWindow(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::RollUpWindow, a); }
inline void SetVehicleInteriorlight(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleInteriorlight, a); }
inline bool IsVehicleSearchlightOn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsVehicleSearchlightOn, a).B(); }
inline void SetVehicleSearchlight(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); a.B(0); Ask(base, Fn::SetVehicleSearchlight, a); }
inline void SetVehicleSirenPattern(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); a.I(0); a.I(0); Ask(base, Fn::SetVehicleSirenPattern, a); }
inline void GetVehicleTank(uintptr_t base, abi::NativeHandle p1, const void* p2, const void* p3) { Args a; a.E(p1); a.P(p2); a.P(p3); Ask(base, Fn::GetVehicleTank, a); }
inline void SetVehicleTank(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetVehicleTank, a); }
inline int32_t GetVehicleDoorLockStatus(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetVehicleDoorLockStatus, a).I(); }
inline void SetVehicleDoorsLocked(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::SetVehicleDoorsLocked, a); }
inline bool IsVehicleKeyLocked(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsVehicleKeyLocked, a).B(); }
inline void SetVehicleNeedsKeys(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleNeedsKeys, a); }
inline void SetVehicleNeverUnlocks(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleNeverUnlocks, a); }
inline void SetVehicleHasBeenOwnedByPlayer(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleHasBeenOwnedByPlayer, a); }
inline bool IsVehicleStolen(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsVehicleStolen, a).B(); }
inline void SetVehicleIsStolen(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleIsStolen, a); }
inline bool IsEntityInWater(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsEntityInWater, a).B(); }
inline bool IsBoatAnchored(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsBoatAnchored, a).B(); }
inline void SetBoatAnchor(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetBoatAnchor, a); }
inline void SetHeliBladesFullSpeed(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::SetHeliBladesFullSpeed, a); }
inline int32_t GetLandingGearState(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetLandingGearState, a).I(); }
inline void ControlLandingGear(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); Ask(base, Fn::ControlLandingGear, a); }
inline bool IsVehicleAlarmActivated(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::IsVehicleAlarmActivated, a).B(); }
inline void SetVehicleAlarm(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetVehicleAlarm, a); }
inline void StartVehicleAlarm(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::StartVehicleAlarm, a); }
inline uint32_t TakeVehicleCondition(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::TakeVehicleCondition, a).H(); }
inline bool PutVehicleCondition(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); return Ask(base, Fn::PutVehicleCondition, a).B(); }
inline void DropVehicleCondition(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::DropVehicleCondition, a); }
inline bool IsOutfitAssetLoaded(uintptr_t base, uint64_t p1, uint32_t p2) { Args a; a.M(p1); a.H(p2); return Ask(base, Fn::IsOutfitAssetLoaded, a).B(); }
inline bool WearOutfitAsset(uintptr_t base, abi::NativeHandle p1, uint64_t p2, uint32_t p3, bool p4) { Args a; a.E(p1); a.M(p2); a.H(p3); a.B(p4); return Ask(base, Fn::WearOutfitAsset, a).B(); }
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
inline int32_t GetInteriorAtCoords(uintptr_t base, const abi::Vec3& p1) { Args a; a.V(p1); return Ask(base, Fn::GetInteriorAtCoords, a).I(); }
inline bool IsValidInterior(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::IsValidInterior, a).B(); }
inline bool IsInteriorReady(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::IsInteriorReady, a).B(); }
inline bool IsPlayerBeingArrested(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); a.B(0); return Ask(base, Fn::IsPlayerBeingArrested, a).B(); }
inline void ResetPlayerArrestState(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::ResetPlayerArrestState, a); }
inline void UncuffPed(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); Ask(base, Fn::UncuffPed, a); }
inline void ScriptThreadIteratorReset(uintptr_t base) { Args a;  Ask(base, Fn::ScriptThreadIteratorReset, a); }
inline int32_t ScriptThreadIteratorGetNextThreadId(uintptr_t base) { Args a;  return Ask(base, Fn::ScriptThreadIteratorGetNextThreadId, a).I(); }
inline uint32_t GetHashOfThread(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::GetHashOfThread, a).H(); }
inline void RequestThreadExit(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::RequestThreadExit, a); }
inline void SetWorldSystemEnabled(uintptr_t base, uint32_t p1, bool p2) { Args a; a.H(p1); a.B(p2); Ask(base, Fn::SetWorldSystemEnabled, a); }
inline bool IsWorldSystemEnabled(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::IsWorldSystemEnabled, a).B(); }
inline void RequestDoorFlags(uintptr_t base, uint64_t p1, bool p2, uint32_t p3, uint32_t p4, uint32_t p5) { Args a; a.M(p1); a.B(p2); a.H(p3); a.H(p4); a.H(p5); Ask(base, Fn::RequestDoorFlags, a); }
inline void SetCurrWeatherState(uintptr_t base, uint32_t p1, uint32_t p2, float p3, bool p4) { Args a; a.H(p1); a.H(p2); a.F(p3); a.B(p4); Ask(base, Fn::SetCurrWeatherState, a); }
inline void SetDoorOpenRatio(uintptr_t base, uint64_t p1, float p2, bool p3, bool p4) { Args a; a.M(p1); a.F(p2); a.B(p3); a.B(p4); Ask(base, Fn::SetDoorOpenRatio, a); }
inline void SetBlipLabel(uintptr_t base, int32_t p1, const void* p2) { Args a; a.I(p1); a.P(p2); Ask(base, Fn::SetBlipLabel, a); }
inline bool AddBlipModifier(uintptr_t base, int32_t p1, uint32_t p2) { Args a; a.I(p1); a.H(p2); return Ask(base, Fn::AddBlipModifier, a).B(); }
inline bool SetBlipColour(uintptr_t base, int32_t p1, bool p2, uint32_t p3) { Args a; a.I(p1); a.B(p2); a.H(p3); return Ask(base, Fn::SetBlipColour, a).B(); }
inline int32_t CreateMarker(uintptr_t base, const void* p1) { Args a; a.P(p1); return Ask(base, Fn::CreateMarker, a).I(); }
inline int32_t RemoveMarker(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::RemoveMarker, a).I(); }
inline int32_t StartScriptFire(uintptr_t base, const abi::Vec3& p1, float p2, const void* p3, float p4, int32_t p5) { Args a; a.V(p1); a.F(p2); a.P(p3); a.F(p4); a.I(p5); return Ask(base, Fn::StartScriptFire, a).I(); }
inline bool GetPedWeaponAt(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3, bool p4) { Args a; a.E(p1); a.P(p2); a.I(p3); a.B(p4); return Ask(base, Fn::GetPedWeaponAt, a).B(); }
inline int32_t RemovePedWeaponByGuid(uintptr_t base, abi::NativeHandle p1, const void* p2, int32_t p3) { Args a; a.E(p1); a.P(p2); a.I(p3); return Ask(base, Fn::RemovePedWeaponByGuid, a).I(); }
inline int32_t SetVehicleRadioStation(uintptr_t base, abi::NativeHandle p1, const void* p2) { Args a; a.E(p1); a.P(p2); return Ask(base, Fn::SetVehicleRadioStation, a).I(); }
inline bool IsVehicleRadioOn(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); a.B(1); return Ask(base, Fn::IsVehicleRadioOn, a).B(); }
inline uint32_t GetVehicleRadioStation(uintptr_t base, abi::NativeHandle p1) { Args a; a.E(p1); return Ask(base, Fn::GetVehicleRadioStation, a).H(); }
inline uint32_t GetRadioSong(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::GetRadioSong, a).H(); }
inline float GetRadioSongTime(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::GetRadioSongTime, a).F(); }
inline float GetRadioSongLength(uintptr_t base, uint32_t p1) { Args a; a.H(p1); return Ask(base, Fn::GetRadioSongLength, a).F(); }
inline bool SkipRadioToTime(uintptr_t base, uint32_t p1, float p2) { Args a; a.H(p1); a.F(p2); return Ask(base, Fn::SkipRadioToTime, a).B(); }
inline void CreateModelHideExcludingScriptObjects(uintptr_t base, const abi::Vec3& p1, float p2, uint64_t p3) { Args a; a.V(p1); a.F(p2); a.M(p3); a.B(0); Ask(base, Fn::CreateModelHideExcludingScriptObjects, a); }
inline void RemoveModelHide(uintptr_t base, const abi::Vec3& p1, float p2, uint64_t p3) { Args a; a.V(p1); a.F(p2); a.M(p3); a.B(0); Ask(base, Fn::RemoveModelHide, a); }
inline void RequestIplHash(uintptr_t base, uint64_t p1) { Args a; a.M(p1); Ask(base, Fn::RequestIplHash, a); }
inline void RemoveIplHash(uintptr_t base, uint64_t p1) { Args a; a.M(p1); Ask(base, Fn::RemoveIplHash, a); }
inline void SetEntityRenderTargets(uintptr_t base, abi::NativeHandle p1, const void* p2, const void* p3, const void* p4, int32_t p5) { Args a; a.E(p1); a.P(p2); a.Skip(); a.P(p3); a.P(p4); a.I(p5); a.B(0); a.B(0); Ask(base, Fn::SetEntityRenderTargets, a); }
inline uint32_t RenderTargetHashOf(uintptr_t base, abi::NativeHandle p1, int32_t p2) { Args a; a.E(p1); a.I(p2); return Ask(base, Fn::RenderTargetHashOf, a).H(); }
inline uint32_t RenderTargetHashOfModel(uintptr_t base, uint64_t p1, int32_t p2) { Args a; a.M(p1); a.I(p2); return Ask(base, Fn::RenderTargetHashOfModel, a).H(); }
inline void SetPedMaxMoveBlendRatio(uintptr_t base, abi::NativeHandle p1, float p2) { Args a; a.E(p1); a.F(p2); Ask(base, Fn::SetPedMaxMoveBlendRatio, a); }
inline void ForcePedUpdate(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); Ask(base, Fn::ForcePedUpdate, a); }
inline void HidePedWeapons(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.Skip(); a.B(p2); Ask(base, Fn::HidePedWeapons, a); }
inline void SetPedCrouch(uintptr_t base, abi::NativeHandle p1, int32_t p2, bool p3) { Args a; a.E(p1); a.I(p2); a.B(p3); Ask(base, Fn::SetPedCrouch, a); }
inline void GiveParachute(uintptr_t base, abi::NativeHandle p1, bool p2, int32_t p3) { Args a; a.E(p1); a.B(p2); a.I(p3); Ask(base, Fn::GiveParachute, a); }
inline void TakeParachute(uintptr_t base, abi::NativeHandle p1, bool p2, bool p3) { Args a; a.E(p1); a.B(p2); a.B(p3); Ask(base, Fn::TakeParachute, a); }
inline void SetPedEndlessAmmo(uintptr_t base, abi::NativeHandle p1, bool p2) { Args a; a.E(p1); a.B(p2); Ask(base, Fn::SetPedEndlessAmmo, a); }
inline void SetVehicleLightSwitch(uintptr_t base, abi::NativeHandle p1, int32_t p2, int32_t p3, int32_t p4) { Args a; a.E(p1); a.I(p2); a.I(p3); a.I(p4); Ask(base, Fn::SetVehicleLightSwitch, a); }
inline void TaskGoWhileAimingAt(uintptr_t base, abi::NativeHandle p1, const abi::Vec3& p2, const abi::Vec3& p3, float p4, float p5, int32_t p6, int32_t p7, uint32_t p8, abi::NativeHandle p9) { Args a; a.E(p1); a.V(p2); a.V(p3); a.F(p4); a.F(p5); a.I(p6); a.I(p7); a.H(p8); a.E(p9); Ask(base, Fn::TaskGoWhileAimingAt, a); }
inline int32_t PromptBegin(uintptr_t base) { Args a;  return Ask(base, Fn::PromptBegin, a).I(); }
inline void PromptSetType(uintptr_t base, int32_t p1, int32_t p2) { Args a; a.I(p1); a.I(p2); Ask(base, Fn::PromptSetType, a); }
inline int32_t PromptSetControl(uintptr_t base, int32_t p1, uint32_t p2) { Args a; a.I(p1); a.H(p2); return Ask(base, Fn::PromptSetControl, a).I(); }
inline void PromptSetStandardMode(uintptr_t base, int32_t p1, int32_t p2) { Args a; a.I(p1); a.I(p2); Ask(base, Fn::PromptSetStandardMode, a); }
inline void PromptEnd(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::PromptEnd, a); }
inline bool PromptIsJustPressed(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::PromptIsJustPressed, a).B(); }
inline void PromptDelete(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::PromptDelete, a); }
inline int32_t AddInteraction(uintptr_t base, int32_t p1, const abi::Vec3& p2, abi::NativeHandle p3, const abi::Vec3& p4, bool p5, bool p6, int32_t p7, bool p8) { Args a; a.I(p1); a.V(p2); a.E(p3); a.V(p4); a.B(p5); a.B(p6); a.I(p7); a.B(p8); return Ask(base, Fn::AddInteraction, a).I(); }
inline void GrantInteraction(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::GrantInteraction, a); }
inline bool InteractionIsDone(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::InteractionIsDone, a).B(); }
inline bool InteractionIsThere(uintptr_t base, int32_t p1) { Args a; a.I(p1); return Ask(base, Fn::InteractionIsThere, a).B(); }
inline void RemoveInteraction(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::RemoveInteraction, a); }
inline void ListClear(uintptr_t base) { Args a;  Ask(base, Fn::ListClear, a); }
inline void ListAdd(uintptr_t base, const void* p1, bool p2, bool p3, bool p4, int32_t p5) { Args a; a.P(p1); a.B(p2); a.B(p3); a.B(p4); a.I(p5); Ask(base, Fn::ListAdd, a); }
inline void ListMove(uintptr_t base, int32_t p1) { Args a; a.I(p1); Ask(base, Fn::ListMove, a); }
inline void ListOpen(uintptr_t base, const abi::Vec3& p1, uint64_t p2, int32_t p3) { Args a; a.V(p1); a.M(p2); a.I(p3); Ask(base, Fn::ListOpen, a); }
inline void ListClose(uintptr_t base) { Args a;  Ask(base, Fn::ListClose, a); }

}  // namespace scarlett::game
