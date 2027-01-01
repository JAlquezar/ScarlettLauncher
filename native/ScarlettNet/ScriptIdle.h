// SPDX-License-Identifier: Apache-2.0
// Functions of FiveM that the resources call all the time and that do nothing here, with the answer that lets their script go on.
// They are not offered: docs/compat/functions-idle-client.txt lists them apart, each with its reason, and tools/compat of ScarlettServer puts the reasons in Spanish.
// Only for the resources of FiveM. The first time that a resource calls one, its log says it.
#pragma once

#include "MsgPack.h"

#include <cstring>

namespace scarlett::script {

/// What comes back, one letter for each value: 0 1 whole numbers, m -1, z 0.0, h 100.0, k 1000.0, t true, f false, s "", n nil,
/// v a place, l an empty list, c "CARNOTFOUND" (what FiveM says of a model that it does not know).
struct Idle { const char* back; const char* why; const char* names; };

inline constexpr Idle kIdle[] = {
    {"", "the animations of GTA V are not in this game", "TaskPlayAnim TaskPlayAnimAdvanced TaskMoveNetworkByName SetTaskMoveNetworkSignalBool SetTaskMoveNetworkSignalFloat RequestAnimSet SetPedMovementClipset "
        "ResetPedMovementClipset SetPedStrafeClipset ResetPedStrafeClipset ResetPedWeaponMovementClipset SetPedStealthMovement PlayPedAmbientSpeechNative"},
    {"f", "the animations of GTA V are not in this game", "RequestTaskMoveNetworkStateTransition"},
    {"z", "the animations of GTA V are not in this game", "GetAnimDuration"},
    {"", "the colour, the name and the group of a mark of the map have no function that is verified", "SetBlipColour SetBlipDisplay SetBlipAsShortRange SetBlipCategory SetBlipAlpha SetBlipRotation SetBlipRoute SetBlipRouteColour "
        "ShowHeadingIndicatorOnBlip PulseBlip ShowNumberOnBlip HideNumberOnBlip ClearAllBlipRoutes BeginTextCommandSetBlipName EndTextCommandSetBlipName SetNewWaypoint SetBlipFlashes SetBlipHighDetail SetBlipSecondaryColour"},
    {"f", "the colour, the name and the group of a mark of the map have no function that is verified", "DoesBlipHaveGpsRoute"},
    {"0", "the colour, the name and the group of a mark of the map have no function that is verified", "GetBlipSprite GetNorthRadarBlip"},
    {"", "the clothes and the face of GTA V are not in this game: SetPlayerOutfitPiece changes the ones of this", "SetPedComponentVariation SetPedPropIndex ClearPedProp ClearAllPedProps SetPedHeadBlendData SetPedFaceFeature "
        "SetPedHeadOverlay SetPedHeadOverlayColor SetPedHairColor SetPedEyeColor SetPedDefaultComponentVariation SetPedRandomComponentVariation SetPedHelmet SetPedAoBlobRendering SetPedDecoration SetPedPreloadPropData"},
    {"0", "the clothes and the face of GTA V are not in this game: SetPlayerOutfitPiece changes the ones of this", "GetPedDrawableVariation GetPedTextureVariation GetPedPaletteVariation GetNumberOfPedDrawableVariations "
        "GetNumberOfPedTextureVariations GetNumberOfPedPropDrawableVariations GetNumberOfPedPropTextureVariations GetNumHairColors GetNumHeadOverlayValues GetPedHeadOverlayNum GetPedHeadOverlayValue"},
    {"m", "the clothes and the face of GTA V are not in this game: SetPlayerOutfitPiece changes the ones of this", "GetPedPropIndex GetPedPropTextureIndex"},
    {"f", "the clothes and the face of GTA V are not in this game: SetPlayerOutfitPiece changes the ones of this", "IsPedComponentVariationValid"},
    {"", "the colours and the parts of the vehicles have no function that is verified", "SetVehicleMod ToggleVehicleMod SetVehicleColours SetVehicleExtraColours SetVehicleCustomPrimaryColour SetVehicleCustomSecondaryColour "
        "ClearVehicleCustomPrimaryColour ClearVehicleCustomSecondaryColour SetVehicleDashboardColour SetVehicleInteriorColour SetVehicleInteriorColor SetVehicleNeonLightEnabled SetVehicleNeonLightsColour "
        "SetVehicleNumberPlateTextIndex SetVehicleRoofLivery SetVehicleTyreSmokeColor SetVehicleWheelHealth SetVehicleWheelSize SetVehicleWheelWidth SetVehicleWheelType SetVehicleWindowTint SetVehicleXenonLightsColor "
        "SetVehicleXenonLightsCustomColor SetVehicleFuelLevel SetVehicleOilLevel SetVehicleAutoRepairDisabled SetDefaultVehicleNumberPlateTextPattern "
        "SetVehicleDashboardColor SetVehicleModColor_1 SetVehicleModColor_2 SetDriftTyresEnabled BreakOffVehicleWheel"},
    {"0", "the colours and the parts of the vehicles have no function that is verified", "GetNumVehicleMods GetVehicleModKit GetVehicleDashboardColour GetVehicleInteriorColour GetVehicleWheelType GetVehicleNumberPlateTextIndex GetVehicleXenonLightsColor GetVehicleInteriorColor GetVehicleDashboardColor"},
    {"m", "the colours and the parts of the vehicles have no function that is verified", "GetVehicleMod GetVehicleLivery GetVehicleRoofLivery GetVehicleWindowTint"},
    {"00", "the colours and the parts of the vehicles have no function that is verified", "GetVehicleColours GetVehicleExtraColours"},
    {"000", "the colours and the parts of the vehicles have no function that is verified", "GetVehicleCustomPrimaryColour GetVehicleCustomSecondaryColour GetVehicleNeonLightsColour GetVehicleTyreSmokeColor GetVehicleModColor_1 GetVehicleModColor_2"},
    {"f000", "the colours and the parts of the vehicles have no function that is verified", "GetVehicleXenonLightsCustomColor"},
    {"f", "the colours and the parts of the vehicles have no function that is verified", "GetIsVehiclePrimaryColourCustom GetIsVehicleSecondaryColourCustom GetVehicleModVariation IsToggleModOn IsVehicleNeonLightEnabled DoesExtraExist GetDriftTyresEnabled IsVehicleWheelBrokenOff"},
    {"h", "how much fuel or oil a vehicle has is not known: it always says that it is full", "GetVehicleFuelLevel GetVehicleOilLevel"},
    {"k", "the colours and the parts of the vehicles have no function that is verified", "GetVehicleWheelHealth"},
    {"z", "that measure of a vehicle has no function that is verified", "GetVehicleWheelSize GetVehicleWheelWidth GetVehicleSteeringAngle GetVehicleCurrentRpm"},
    {"0", "that measure of a vehicle has no function that is verified", "GetVehicleCurrentGear GetVehicleClassFromName"},
    {"f", "that measure of a vehicle has no function that is verified", "GetVehicleHandbrake IsPedInAnyHeli IsPedInAnyPlane IsThisModelABike IsThisModelABicycle"},
    {"c", "the game has not said which name each vehicle has", "GetDisplayNameFromVehicleModel"},
    {"l", "the game has not said which name each vehicle has", "GetAllVehicleModels"},
    {"s", "the names of the streets and of the districts are not read from this game yet", "GetStreetNameFromHashKey GetNameOfZone"},
    {"", "the drawings of GTA V (scaleform and textures) are not in this game", "BeginScaleformMovieMethod PushScaleformMovieFunction EndScaleformMovieMethod PopScaleformMovieFunctionVoid ScaleformMovieMethodAddParamInt "
        "PushScaleformMovieFunctionParameterInt ScaleformMovieMethodAddParamFloat PushScaleformMovieFunctionParameterFloat ScaleformMovieMethodAddParamBool PushScaleformMovieFunctionParameterBool "
        "ScaleformMovieMethodAddParamPlayerNameString ScaleformMovieMethodAddParamTextureNameString PushScaleformMovieFunctionParameterString BeginTextCommandScaleformString EndTextCommandScaleformString DrawScaleformMovie ReleaseNamedRendertarget LinkNamedRendertarget SetScaleformFitRendertarget SetScriptGfxDrawBehindPausemenu "
        "DrawScaleformMovieFullscreen SetScaleformMovieAsNoLongerNeeded DrawSprite AddReplaceTexture RemoveReplaceTexture RequestStreamedTextureDict SetStreamedTextureDictAsNoLongerNeeded CallScaleformMovieMethod"},
    {"t", "the drawings of GTA V (scaleform and textures) are not in this game", "HasScaleformMovieLoaded HasStreamedTextureDictLoaded IsScaleformMovieMethodReturnValueReady RegisterNamedRendertarget IsNamedRendertargetRegistered IsNamedRendertargetLinked"},
    {"1", "the drawings of GTA V (scaleform and textures) are not in this game", "RequestScaleformMovie RequestScaleformMovieInteractive"},
    {"0", "the drawings of GTA V (scaleform and textures) are not in this game", "EndScaleformMovieMethodReturnValue GetScaleformMovieMethodReturnValueInt GetNamedRendertargetRenderId CreateRuntimeTxd CreateRuntimeTextureFromDuiHandle"},
    {"f", "the drawings of GTA V (scaleform and textures) are not in this game", "GetScaleformMovieMethodReturnValueBool"},
    {"s", "the drawings of GTA V (scaleform and textures) are not in this game", "GetScaleformMovieMethodReturnValueString"},
    {"", "the panels of the screen of this game have no function that is verified", "DisplayRadar DisplayHud HideHudAndRadarThisFrame HideHudComponentThisFrame ShowHudComponentThisFrame DisplayAmmoThisFrame BlockWeaponWheelThisFrame "
        "HudWeaponWheelIgnoreSelection SetHudComponentPosition SetHudComponentSize SetBigmapActive SetMinimapClipType SetMinimapComponentPosition SetFrontendActive SetFloatingHelpTextStyle SetFloatingHelpTextWorldPosition "
        "ThefeedSetNextPostBackgroundColor ThefeedHideThisFrame ActivateRockstarEditor StartRecording StopRecordingAndSaveClip StopRecordingAndDiscardClip SetAbilityBarVisibility BeginTextCommandBusyspinnerOn "
        "EndTextCommandBusyspinnerOn"},
    {"v", "the panels of the screen of this game have no function that is verified", "GetHudComponentSize"},
    {"0", "the panels of the screen of this game have no function that is verified", "GetProfileSetting"},
    {"0", "the names over the heads are the ones of Scarlett", "CreateFakeMpGamerTag"},
    {"", "the names over the heads are the ones of Scarlett", "RemoveMpGamerTag SetMpGamerTagAlpha SetMpGamerTagHealthBarColour SetMpGamerTagVisibility SetMpGamerTagName SetMpGamerTagColour"},
    {"", "the game has no box to write in: a page (NUI) can have one", "DisplayOnscreenKeyboard"},
    {"0", "the game has no box to write in: a page (NUI) can have one", "GetOnscreenKeyboardStatus"},
    {"n", "the game has no box to write in: a page (NUI) can have one", "GetOnscreenKeyboardResult"},
    {"", "the sounds of GTA V are not in this game: a page (NUI) can sound", "PlaySoundFrontend PlaySoundFromEntity StartAudioScene StopAudioScene SetAudioFlag SetVehRadioStation SetUserRadioControlEnabled "
        "ReleaseSoundId ReleaseNamedScriptAudioBank"},
    {"m", "the sounds of GTA V are not in this game: a page (NUI) can sound", "GetSoundId"},
    {"t", "the sounds of GTA V are not in this game: a page (NUI) can sound", "RequestScriptAudioBank"},
    {"", "the particles and the effects of the screen of GTA V are not in this game", "UseParticleFxAssetNextCall SetPtfxAssetNextCall StartScreenEffect StopScreenEffect SetFlash SetSeethrough "
        "SetEntityDrawOutline SetEntityDrawOutlineColor SetEntityDrawOutlineShader"},
    {"0", "the particles and the effects of the screen of GTA V are not in this game", "StartNetworkedParticleFxNonLoopedAtCoord StartParticleFxLoopedAtCoord StartParticleFxLoopedOnEntity StartParticleFxLoopedOnEntityBone "
        "StartParticleFxNonLoopedAtCoord StartParticleFxNonLoopedOnEntity StartParticleFxNonLoopedOnPedBone"},
    {"", "the rain by itself, the wind and the lights of the city have no function that is verified", "SetRainLevel SetWind SetArtificialLightsState SetArtificialLightsStateAffectsVehicles SetForceVehicleTrails SetForcePedFootstepsTracks"},
    {"", "taking a weapon away, and its parts, have no function that is verified", "RemoveAllPedWeapons RemoveWeaponFromPed GiveWeaponComponentToPed RemoveWeaponComponentFromPed SetPedWeaponTintIndex GiveWeaponComponentToWeaponObject "
        "SetWeaponObjectTintIndex SetCanPedEquipWeapon SetWeaponsNoAutoswap SetWeaponsNoAutoreload ToggleUsePickupsForPlayer SetPlayerCanDoDriveBy DisablePlayerVehicleRewards "
        "N_0x762db2d380b48d04 N_0xf92099527db8e2a7 RefillAmmoInstantly SetAmmoInClip TaskSwapWeapon SetPedGadget SetPlayerParachuteTintIndex"},
    {"z", "taking a weapon away, and its parts, have no function that is verified", "GetWeaponTimeBetweenShots"},
    {"f0", "taking a weapon away, and its parts, have no function that is verified", "GetAmmoInClip GetCurrentPedVehicleWeapon"},
    {"0", "taking a weapon away, and its parts, have no function that is verified", "CreateWeaponObject GetPedWeaponTintIndex CreateParachuteBagObject"},
    {"f", "taking a weapon away, and its parts, have no function that is verified", "HasPedGotWeaponComponent HasPedBeenDamagedByWeapon GetMaxAmmo DoesWeaponTakeWeaponComponent IsPedPlantingBomb"},
    {"", "who can hurt whom is decided by the server: /pvp", "NetworkSetFriendlyFireOption SetCanAttackFriendly DisablePlayerFiring"},
    {"", "the police, the traffic and the scenes of GTA V are not the ones of this game", "EnableDispatchService SetCreateRandomCopsNotOnScenarios SetCreateRandomCopsOnScenarios SetGarbageTrucks SetScenarioTypeEnabled SetScenarioGroupEnabled "
        "RemoveVehiclesFromGeneratorsInArea"},
    {"f", "the police, the traffic and the scenes of GTA V are not the ones of this game", "DoesRelationshipGroupExist LoadInterior"},
    {"", "the doors of the buildings have no function that is verified", "AddDoorToSystem RemoveDoorFromSystem DoorSystemSetDoorState DoorSystemSetAutomaticDistance DoorSystemSetAutomaticRate DoorSystemSetHoldOpen DoorSystemSetOpenRatio"},
    {"0", "the doors of the buildings have no function that is verified", "DoorSystemGetDoorState"},
    {"f", "the doors of the buildings have no function that is verified", "IsDoorRegisteredWithSystem"},
    {"f0", "the doors of the buildings have no function that is verified", "DoorSystemFindExistingDoor"},
    {"", "the phone and the photos of GTA V are not in this game", "CreateMobilePhone DestroyMobilePhone CellCamActivate FreeMemoryForHighQualityPhoto"},
    {"f", "the phone and the photos of GTA V are not in this game", "BeginTakeHighQualityPhoto SaveHighQualityPhoto"},
    {"", "nobody has verified this function in this game", "SetPedToRagdoll SetPedToRagdollWithFall SetPedMinGroundTimeForStungun SetPlayerSprint SetRunSprintMultiplierForPlayer SetSwimMultiplierForPlayer SetPlayerHealthRechargeLimit "
        "SetGameplayCamRelativeHeading SetGameplayCamRelativePitch TaskGoStraightToCoord SetNetworkIdExistsOnAllMachines SetNetworkIdCanMigrate NetworkRegisterEntityAsNetworked NetworkSetEntityInvisibleToNetwork "
        "NetworkSetLocalPlayerSyncLookAt NetworkSessionLeaveSinglePlayer NetworkSetInSpectatorMode SetLocalPlayerVisibleLocally TriggerScreenblurFadeIn TriggerScreenblurFadeOut DisableScreenblurFade NetworkUseHighPrecisionBlending "
        "SetPlayerMaxArmour SetCinematicModeActive SetPauseMenuActive"},
    {"z", "nobody has verified this function in this game", "GetHeightmapBottomZForPosition"},
    {"0", "nobody has verified this function in this game", "NetworkGetEntityKillerOfPlayer GetFollowPedCamViewMode GetCamViewModeForContext GetCamActiveViewModeContext"},
    {"f", "nobody has verified this function in this game", "GetPlayerInvincible IsPedUsingScenario IsScreenblurFadeRunning"},
    {"f0", "nobody has verified this function in this game", "GetClosestPed"},
    {"", "the colour, the name and the group of a mark of the map have no function that is verified", "SetBlipAsFriendly SetBlipAsMissionCreatorBlip SetBlipShrink"},
    {"", "the panels of the screen of this game have no function that is verified", "SetScriptGfxAlign SetScriptGfxAlignParams ResetScriptGfxAlign SetRadarBigmapEnabled"},
    {"0", "the panels of the screen of this game have no function that is verified", "RegisterPedheadshot RegisterPedheadshotTransparent RegisterPedheadshot_3"},
    {"t", "the panels of the screen of this game have no function that is verified", "IsPedheadshotReady IsPedheadshotValid"},
    {"s", "the panels of the screen of this game have no function that is verified", "GetPedheadshotTxdString"},
    {"", "the panels of the screen of this game have no function that is verified", "UnregisterPedheadshot"},
    {"", "the sounds of GTA V are not in this game: a page (NUI) can sound", "PlaySoundFromCoord StopSound SetVariableOnSound"},
    {"t", "the sounds of GTA V are not in this game: a page (NUI) can sound", "HasSoundFinished RequestAudioBank"},
    {"", "the particles and the effects of the screen of GTA V are not in this game", "AnimpostfxPlay AnimpostfxStop StopAllScreenEffects RemovePtfxAsset RequestPtfxAsset"},
    {"f", "the particles and the effects of the screen of GTA V are not in this game", "AnimpostfxIsRunning GetScreenEffectIsActive"},
    {"t", "the particles and the effects of the screen of GTA V are not in this game", "HasPtfxAssetLoaded"},
    {"", "the colours and the parts of the vehicles have no function that is verified", "ClearVehicleXenonLightsCustomColor SetVehicleEnveffScale"},
    {"t", "the colours and the parts of the vehicles have no function that is verified", "IsVehicleModLoadDone"},
    {"", "the game loads the weapons by itself", "RequestWeaponAsset RemoveWeaponAsset"},
    {"t", "the game loads the weapons by itself", "HasWeaponAssetLoaded"},
    {"", "nobody has verified this function in this game", "SetPlayerWeaponDamageModifier SetPlayerMeleeWeaponDamageModifier SetPlayerVehicleDamageModifier SetPlayerWeaponDefenseModifier SetPlayerMeleeWeaponDefenseModifier SetVehicleHandlingFloat SetVehicleHandlingInt "
        "NetworkConcealPlayer NetworkSetNetworkIdDynamic SetNetworkIdSyncToPlayer SetSnowLevel SetBlackout"},
    {"z", "nobody has verified this function in this game", "GetVehicleHandlingFloat"},
    {"0", "nobody has verified this function in this game", "GetVehicleHandlingInt"},
    {"s", "nobody has verified this function in this game", "GetEntityArchetypeName"},
    {"f", "nobody has verified this function in this game", "IsPedInAnyPoliceVehicle"},
    {"", "the police, the traffic and the scenes of GTA V are not the ones of this game", "SetPedModelIsSuppressed SetVehicleModelIsSuppressed SetNumberOfParkedVehicles SetDistantCarsEnabled SetAllLowPriorityVehicleGeneratorsActive"},
    {"f", "this is not the Enhanced edition of GTA V", "IsGameEnhancedVersion"},
    {"h", "how long somebody can be under the water is not known", "GetPlayerUnderwaterTimeRemaining"},
};

inline void AnswerIdle(const Idle& i, mp::Writer& out) {
    out.Array(std::strlen(i.back));
    for (const char* c = i.back; *c; ++c)
        switch (*c) {
            case '0': out.Int(0); break;
            case '1': out.Int(1); break;
            case 'm': out.Int(-1); break;
            case 'z': out.Number(0); break;
            case 'h': out.Number(100); break;
            case 'k': out.Number(1000); break;
            case 't': out.Bool(true); break;
            case 'f': out.Bool(false); break;
            case 's': out.Text(""); break;
            case 'c': out.Text("CARNOTFOUND"); break;
            case 'v': out.Vector(mp::Vec{0, 0, 0}); break;
            case 'l': out.Array(0); break;
            default: out.Nil(); break;
        }
}

}  // namespace scarlett::script
