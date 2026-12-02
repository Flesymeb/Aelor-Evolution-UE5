#pragma once

#include "UObject/SoftObjectPath.h"

// Exact paths shared between scoped streaming preparation and presentation binding.
namespace AelorArrivalAssets
{
inline constexpr TCHAR Greystone[] = TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Meshes/Greystone.Greystone");
inline constexpr TCHAR TravelAnim[] = TEXT("/Game/Aelor/Animation/Unarmed/ABP_AelorUnarmedTravel.ABP_AelorUnarmedTravel_C");
inline constexpr TCHAR PatrolSword[] = TEXT("/Game/MS/3D/Sword_uitlbiaga/SM_Sword_uitlbiaga_00_N1.SM_Sword_uitlbiaga_00_N1");
inline constexpr TCHAR BeaconLantern[] = TEXT("/Game/CustomAssets/Lantern_00/SM_Lantern_00_N1.SM_Lantern_00_N1");
inline constexpr TCHAR BeaconCore[] = TEXT("/Engine/BasicShapes/Sphere.Sphere");
inline constexpr TCHAR BeaconGlow[] = TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46");
inline constexpr TCHAR BeaconChime[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/handleCoins.handleCoins");
inline constexpr TCHAR GuardTell[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/metalClick.metalClick");
inline constexpr TCHAR GuardMesh[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Meshes/Grux.Grux");
inline constexpr TCHAR GuardIdle[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Idle.Idle");
inline constexpr TCHAR GuardJog[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Jog_Fwd.Jog_Fwd");
inline constexpr TCHAR GuardAttack[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/PrimaryAttack_RA.PrimaryAttack_RA");
inline constexpr TCHAR GuardFlinch[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/HitReact_Front.HitReact_Front");
inline constexpr TCHAR GuardDeath[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/Death_A.Death_A");

inline constexpr TCHAR BorisMesh[] = TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Meshes/Boris.Boris");
inline constexpr TCHAR BorisIdle[] = TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Idle.Idle");
inline constexpr TCHAR BorisJog[] = TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Jog_Fwd.Jog_Fwd");
inline constexpr TCHAR BorisAttack[] = TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Primary_A.Primary_A");
inline constexpr TCHAR BorisDeath[] = TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Death.Death");

inline constexpr TCHAR BorisFlinch[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Hit_Boris_Skeleton_Absolute20261105.Hit_Boris_Skeleton_Absolute20261105");
inline constexpr TCHAR ShockWarning[] = TEXT("/Game/Aelor/Chapters/CH03/M_RiverGroundWarning.M_RiverGroundWarning");
inline constexpr TCHAR HeroHurt[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/A_RoadHitReaction.A_RoadHitReaction");

inline constexpr TCHAR DraughtPickup[] = TEXT("/Game/Items/Pickups/PotionPickups/Assets/SM_PotionBottle.SM_PotionBottle");
inline constexpr TCHAR CaptainSweep[] = TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations/PrimaryAttack_LA.PrimaryAttack_LA");
inline constexpr TCHAR CaptainFlinch[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Hit_Grux_Skeleton_Absolute20261105.Hit_Grux_Skeleton_Absolute20261105");

inline constexpr const TCHAR* Hero[] = {Greystone, TravelAnim};

inline constexpr const TCHAR* Meadow[] = {
    Greystone, TravelAnim, PatrolSword, BeaconLantern, BeaconCore, BeaconGlow, BeaconChime,
    GuardMesh, GuardIdle, GuardJog, GuardAttack, GuardFlinch, GuardDeath, GuardTell,
    BorisMesh, BorisIdle, BorisJog, BorisAttack, BorisDeath, BorisFlinch, ShockWarning, HeroHurt, DraughtPickup, CaptainSweep, CaptainFlinch
};

template<class T>
T* FindLoaded(const TCHAR* Path)
{
    return Cast<T>(FSoftObjectPath(Path).ResolveObject());
}
}
