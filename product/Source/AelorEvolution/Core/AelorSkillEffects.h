#pragma once

#include "CoreMinimal.h"

namespace AelorSkillEffects
{
inline constexpr TCHAR Whirlwind[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Slash.NS_Free_Magic_Slash");
inline constexpr TCHAR Cleave[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Area1.NS_Free_Magic_Area1");
inline constexpr TCHAR FireFlight[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Projectile1.NS_Free_Magic_Projectile1");
inline constexpr TCHAR FireHit[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Hit1.NS_Free_Magic_Hit1");
inline constexpr TCHAR LightningArc[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Slash2.NS_Free_Magic_Slash2");
inline constexpr TCHAR CleaveWindup[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Attack_Line.NS_Free_Magic_Attack_Line");
inline constexpr TCHAR FireReleaseAudio[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/FlameAudio208/SW_FlameRelease208.SW_FlameRelease208");
inline constexpr TCHAR FireImpactAudio[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/FlameAudio208/SW_FlameImpact208.SW_FlameImpact208");
inline constexpr TCHAR FireBurnAudio[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/FlameAudio208/SW_FlameBurn208.SW_FlameBurn208");
inline constexpr TCHAR LightningHit[] = TEXT("/Game/Free_Magic/VFX_Niagara/NS_Free_Magic_Hit2.NS_Free_Magic_Hit2");
inline constexpr const TCHAR* Systems[] = {Whirlwind, CleaveWindup, Cleave, FireFlight, FireHit, LightningArc, LightningHit};
}
