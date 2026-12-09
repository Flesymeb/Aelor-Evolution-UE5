#pragma once

#include "UObject/SoftObjectPath.h"

// Exact paths shared between scoped streaming preparation and presentation binding.
namespace AelorArrivalAssets
{
inline constexpr TCHAR Greystone[] = TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Meshes/Greystone.Greystone");
inline constexpr TCHAR TravelAnim[] = TEXT("/Game/Aelor/Animation/Unarmed/ABP_AelorUnarmedTravel.ABP_AelorUnarmedTravel_C");
inline constexpr TCHAR FirstSwordDraw[] = TEXT("/Game/Evolution/Animation/A_AelorFirstSwordDraw.A_AelorFirstSwordDraw");
inline constexpr TCHAR RidgeSword[] = TEXT("/Game/Weapons/Blade_Talon/SM_RidgewardenSword.SM_RidgewardenSword");
inline constexpr TCHAR PatrolSword[] = TEXT("/Game/MS/3D/Sword_uitlbiaga/SM_Sword_uitlbiaga_00_N1.SM_Sword_uitlbiaga_00_N1");
inline constexpr TCHAR BeaconLantern[] = TEXT("/Game/CustomAssets/Lantern_00/SM_Lantern_00_N1.SM_Lantern_00_N1");
inline constexpr TCHAR LampRekindle[] = TEXT("/Game/Evolution/Animation/A_AelorLampRekindle.A_AelorLampRekindle");
inline constexpr TCHAR BeaconChime[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/handleCoins.handleCoins");
inline constexpr TCHAR GuardTell[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/metalClick.metalClick");
inline constexpr TCHAR GuardMesh[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Meshes/Grux.Grux");
inline constexpr TCHAR GuardIdle[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Idle.Idle");
inline constexpr TCHAR GuardPatrolWalk[] = TEXT("/Game/Evolution/Animation/A_GruxPatrolWalk.A_GruxPatrolWalk");
inline constexpr TCHAR GuardRun[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Run_Fwd.Run_Fwd");
inline constexpr TCHAR GuardJog[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Jog_Fwd.Jog_Fwd");
inline constexpr TCHAR GuardAttack[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/PrimaryAttack_RA.PrimaryAttack_RA");
inline constexpr TCHAR GuardFlinch[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Hit_Grux_Skeleton_Absolute20261105.Hit_Grux_Skeleton_Absolute20261105");
inline constexpr TCHAR GuardDeath[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Death_A.Death_A");


inline constexpr TCHAR RuinsWardPlate[] = TEXT("/Game/CustomAssets/Characters/FallenSoldier/Armour/SM_ArmourBody_N1.SM_ArmourBody_N1");
inline constexpr TCHAR WatchMesh[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Skins/Tier_2/RoyalGuard/Meshes/RoyalGuard.RoyalGuard");
inline constexpr TCHAR WatchIdle[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/Shield_Loop.Shield_Loop");
inline constexpr TCHAR WatchJog[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/Shield_Jog_Fwd.Shield_Jog_Fwd");
inline constexpr TCHAR WatchAttack[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/Fast_Attack_Var_A.Fast_Attack_Var_A");
inline constexpr TCHAR WatchChargeWindup[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/Shield.Shield");
inline constexpr TCHAR WatchFlinch[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/HitReact_Bwd.HitReact_Bwd");
inline constexpr TCHAR WatchDeath[] = TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Animations/Death_Fwd.Death_Fwd");

inline constexpr TCHAR GuardianMesh[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Mesh/SKM_StoneGolem.SKM_StoneGolem");
inline constexpr TCHAR GuardianIdle[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_idle1.AS_StoneGolem_idle1");
inline constexpr TCHAR GuardianJog[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_jogF.AS_StoneGolem_jogF");
inline constexpr TCHAR GuardianWalk[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_walkF.AS_StoneGolem_walkF");
inline constexpr TCHAR GuardianAttack[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_attack1.AS_StoneGolem_attack1");
inline constexpr TCHAR GuardianChargeTell[] = TEXT("/Game/StoneGolem/Animations/AS_StoneGolem_attack2.AS_StoneGolem_attack2");
inline constexpr TCHAR GuardianDeath[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_death1.AS_StoneGolem_death1");
inline constexpr TCHAR GuardianFlinch[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/StoneGolem/Animations/AS_StoneGolem_gethit1.AS_StoneGolem_gethit1");
inline constexpr TCHAR ShockWarning[] = TEXT("/Game/Aelor/Chapters/CH03/M_RiverGroundWarning.M_RiverGroundWarning");
inline constexpr TCHAR HeroHurt[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/A_RoadHitReaction.A_RoadHitReaction");

inline constexpr TCHAR DraughtPickup[] = TEXT("/Game/Items/Pickups/PotionPickups/Assets/SM_PotionBottle.SM_PotionBottle");
inline constexpr TCHAR CaptainSweep[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/PrimaryAttack_LA.PrimaryAttack_LA");
inline constexpr TCHAR CaptainFlinch[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Hit_Grux_Skeleton_Absolute20261105.Hit_Grux_Skeleton_Absolute20261105");

inline constexpr TCHAR MeadowShield[] = TEXT("/Game/Environment/Meshes/WarSpoils/SM_Cave_WarSpoils_Shield.SM_Cave_WarSpoils_Shield");
inline constexpr TCHAR FlankQuery[] = TEXT("/Game/Variant_Combat/Blueprints/AI/EQS/EnvQuery_Flank.EnvQuery_Flank");
inline constexpr TCHAR WolfMesh[] = TEXT("/Game/AnimalVarietyPack/Wolf/Meshes/SK_Wolf.SK_Wolf");
inline constexpr TCHAR WolfIdle[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_IdleAggressive.ANIM_Wolf_IdleAggressive");
inline constexpr TCHAR WolfWalk[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_Walk.ANIM_Wolf_Walk");
inline constexpr TCHAR WolfRun[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_Run.ANIM_Wolf_Run");
inline constexpr TCHAR WolfBite[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_JumpBite.ANIM_Wolf_JumpBite");
inline constexpr TCHAR WolfHit[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_GetHitFront.ANIM_Wolf_GetHitFront");
inline constexpr TCHAR WolfDeath[] = TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_Death.ANIM_Wolf_Death");
inline constexpr TCHAR SparrowMesh[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Meshes/Sparrow.Sparrow");
inline constexpr TCHAR SparrowIdle[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations/Travel_Mode_Idle_BowDown.Travel_Mode_Idle_BowDown");
inline constexpr TCHAR SparrowJog[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations/Jog_Fwd.Jog_Fwd");
inline constexpr TCHAR SparrowFire[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations/Primary_Fire_Med.Primary_Fire_Med");
inline constexpr TCHAR SparrowHit[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations/HitReact_Bwd.HitReact_Bwd");
inline constexpr TCHAR SparrowDeath[] = TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations/Death_Bwd.Death_Bwd");
inline constexpr TCHAR FieldArrow[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Weapons/Bow/Acquired/Weapon/MedievalBows/StaticMeshes/Arrow_32_inch_Arrows_0.Arrow_32_inch_Arrows_0");

inline constexpr TCHAR OrenMesh[] = TEXT("/Game/Evolution/Characters/Village/Oren/SK_Oren/SkeletalMeshes/SK_Oren.SK_Oren");
inline constexpr TCHAR VillageRaidAmbience[] = TEXT("/Game/Evolution/Audio/Village/S_CG01_VillageRaid.S_CG01_VillageRaid");
inline constexpr TCHAR OrenBound[] = TEXT("/Game/Evolution/Characters/Village/Oren/Animations/A_Oren_Stunned_Loop.A_Oren_Stunned_Loop");
inline constexpr TCHAR OrenRelease[] = TEXT("/Game/Evolution/Characters/Village/Oren/Animations/A_Oren_Stunned_End.A_Oren_Stunned_End");
inline constexpr TCHAR OrenIdle[] = TEXT("/Game/Evolution/Characters/Village/Oren/Animations/A_Oren_Idle.A_Oren_Idle");
inline constexpr TCHAR OrenReunion[] = TEXT("/Game/Evolution/Characters/Village/Oren/Animations/A_Oren_Reunion_Nod.A_Oren_Reunion_Nod");
inline constexpr TCHAR IshaReach[] = TEXT("/Game/EchoContent/Characters/Echo/Animations/ReachOut_Start.ReachOut_Start");
inline constexpr TCHAR IshaLowerHand[] = TEXT("/Game/EchoContent/Characters/Echo/Animations/ReachOut_End.ReachOut_End");
inline constexpr TCHAR IshaIdle[] = TEXT("/Game/Aelor/Chapters/CH01/SwordTraining/Resources/NPC/EchoContent/Characters/Echo/Animations/Idle.Idle");
inline constexpr TCHAR OrenChains[] = TEXT("/Game/CustomAssets/Spike/SM_SpikeChains_01_N1.SM_SpikeChains_01_N1");
inline constexpr TCHAR MeadowLanternFlame[] = TEXT("/Game/CustomAssets/FX/Candles_FX/SM_FlameCard_01_N1.SM_FlameCard_01_N1");
// The decorated stone is already used in the Riverside map and shares its ruin materials.
inline constexpr TCHAR RiversideCoreSeal[] = TEXT("/Game/MS/3D/Medieval_ChurchRuin_Stone_02_xjuofeg/SM_Medieval__Decoration_Stone_02_xjuofeg_N1.SM_Medieval__Decoration_Stone_02_xjuofeg_N1");
inline constexpr TCHAR RiversideSealBacking[] = TEXT("/Game/MS/3D/Medieval_Churchruin_Slab_Stone_Fine_16_xjvtdhu/SM_Medieval_Slab_Stone_Fine_16_xjvtdhu_01_N1.SM_Medieval_Slab_Stone_Fine_16_xjvtdhu_01_N1");
inline constexpr TCHAR RiversideCorruption[] = TEXT("/Game/FreeParticle_SoftTofu/Niagara/NS_Sparkling.NS_Sparkling");
inline constexpr TCHAR ChapterGateSparks[] = TEXT("/Game/Effects/Particles/Environmental/NS_WallPortal.NS_WallPortal");

inline constexpr TCHAR ChapterGateShaft[] = TEXT("/Game/ParagonMinions/FX/Meshes/Beams/SM_Recall_PlasmaBeam.SM_Recall_PlasmaBeam");
inline constexpr TCHAR ChapterGateMaterial[] = TEXT("/Game/Evolution/FX/M_MeadowPillarLight.M_MeadowPillarLight");

inline constexpr const TCHAR* RiversideExplorationScore =
    TEXT("/Game/Aelor/Shared/Audio/Chapters/SW_RiverStones.SW_RiverStones");
inline constexpr const TCHAR* RiversideBossScore =
    TEXT("/Game/Assets/Sounds/Music/Ice_BossBattle01.Ice_BossBattle01");
inline constexpr const TCHAR* RiversideArrivalCast[] = {OrenMesh, OrenBound, OrenIdle, OrenChains};
inline constexpr const TCHAR* RiversideRescue[] = {OrenRelease, BeaconChime, ChapterGateSparks, ChapterGateShaft, ChapterGateMaterial, BeaconLantern, LampRekindle};
inline constexpr TCHAR OrenWalk[] = TEXT("/Game/Evolution/Characters/Village/Oren/Animations/A_Oren_Walk_Fwd.A_Oren_Walk_Fwd");
inline constexpr TCHAR ChandlerMesh[] = TEXT("/Game/Evolution/Characters/Village/Chandler/SK_Chandler/SkeletalMeshes/SK_Chandler.SK_Chandler");
inline constexpr TCHAR ChandlerIdle[] = TEXT("/Game/Evolution/Characters/Village/Chandler/Animations/A_Chandler_Idle.A_Chandler_Idle");
inline constexpr TCHAR ChandlerGreeting[] = TEXT("/Game/Evolution/Characters/Village/Chandler/Animations/A_Chandler_Emote_Laugh.A_Chandler_Emote_Laugh");
inline constexpr TCHAR ChandlerAlarm[] = TEXT("/Game/Evolution/Characters/Village/Chandler/Animations/A_Chandler_Stunned_Start.A_Chandler_Stunned_Start");
inline constexpr TCHAR HerbalistMesh[] = TEXT("/Game/ParagonMorigesh/Characters/Heroes/Morigesh/Skins/NorthernMystic/Meshes/Morigesh_NorthernMystic.Morigesh_NorthernMystic");
inline constexpr TCHAR HerbalistIdle[] = TEXT("/Game/Evolution/Characters/Village/Herbalist/Animations/A_Herbalist_Idle.A_Herbalist_Idle");
inline constexpr TCHAR HerbalistAlarm[] = TEXT("/Game/ParagonMorigesh/Characters/Heroes/Morigesh/Animations/Stun_Start.Stun_Start");
inline constexpr TCHAR HerbalistWelcome[] = TEXT("/Game/Evolution/Characters/Village/Herbalist/Animations/A_Herbalist_Emote_Laugh.A_Herbalist_Emote_Laugh");
inline constexpr const TCHAR* VillageCivilians[] = {ChandlerMesh, ChandlerIdle, ChandlerAlarm, ChandlerGreeting,
    HerbalistMesh, HerbalistIdle, HerbalistAlarm, HerbalistWelcome};
inline constexpr TCHAR QuartermasterMesh[] = TEXT("/Game/ParagonGideon/Characters/Heroes/Gideon/Meshes/Gideon.Gideon");
inline constexpr TCHAR QuartermasterIdle[] = TEXT("/Game/ParagonGideon/Characters/Heroes/Gideon/Animations/Idle_Relaxed.Idle_Relaxed");
inline constexpr TCHAR QuartermasterGreeting[] = TEXT("/Game/ParagonGideon/Characters/Heroes/Gideon/Animations/Emote_Bravo_Intro.Emote_Bravo_Intro");
inline constexpr const TCHAR* VillageReunion[] = {OrenMesh, OrenIdle, OrenReunion, IshaIdle,
    IshaReach, IshaLowerHand, BeaconLantern, QuartermasterMesh, QuartermasterIdle,
    QuartermasterGreeting, SparrowMesh, SparrowIdle};

inline constexpr TCHAR HeroRoll[] = TEXT("/Game/Aelor/Animation/Unarmed/Clips/A_Als_Roll.A_Als_Roll");
inline constexpr const TCHAR* Hero[] = {Greystone, TravelAnim, HeroRoll};

inline constexpr const TCHAR* Meadow[] = {
    Greystone, TravelAnim, HeroRoll, PatrolSword, BeaconLantern, LampRekindle, BeaconChime,
    GuardMesh, GuardIdle, GuardJog, GuardRun, GuardAttack, GuardFlinch, GuardDeath, GuardTell,
    MeadowShield, FlankQuery, WolfMesh, WolfIdle, WolfWalk, WolfRun, WolfBite, WolfHit, WolfDeath,
    SparrowMesh, SparrowIdle, SparrowJog, SparrowFire, SparrowHit, SparrowDeath, FieldArrow,
    WatchMesh, WatchIdle, WatchJog, WatchAttack, WatchChargeWindup, WatchDeath, WatchFlinch,
    GuardianMesh, GuardianIdle, GuardianJog, GuardianWalk, GuardianAttack, GuardianChargeTell, GuardianDeath, GuardianFlinch, MeadowLanternFlame, ShockWarning, HeroHurt, DraughtPickup, CaptainSweep, CaptainFlinch
};

template<class T>
T* FindLoaded(const TCHAR* Path)
{
    return Cast<T>(FSoftObjectPath(Path).ResolveObject());
}
}
