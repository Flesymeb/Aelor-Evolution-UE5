#pragma once

#include "CoreMinimal.h"

enum class EAelorSwordContact : uint8 { Flesh, Shield, GuardBreak, Wall, Timber, Block, Parry };

namespace AelorSwordAssets
{
inline constexpr TCHAR Trail[] = TEXT("/Game/ParagonGrux/FX/Particles/Abilities/Primary/FX/P_MeleeTrails_Regular.P_MeleeTrails_Regular");
inline constexpr TCHAR TrailMaterial[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/M_BladeTrail205.M_BladeTrail205");
inline constexpr TCHAR Whoosh[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/knifeSlice.knifeSlice");
inline constexpr TCHAR FleshSound[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/chop.chop");
inline constexpr TCHAR MetalSound[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/metalClick.metalClick");
inline constexpr TCHAR TimberSound[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/SW_TimberSwordImpact.SW_TimberSwordImpact");
inline constexpr TCHAR StoneSound[] = TEXT("/Game/Audio/Sounds/Impacts/Lyra_ImpactPlasterDebris_04.Lyra_ImpactPlasterDebris_04");
inline constexpr TCHAR Flesh[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/CombatFeedback/NS_ContactImpact.NS_ContactImpact");
inline constexpr TCHAR Metal[] = TEXT("/Game/NiagaraExamples/FX_Weapons/Impacts/NS_Impact_Metal.NS_Impact_Metal");
inline constexpr TCHAR Timber[] = TEXT("/Game/NiagaraExamples/FX_Weapons/Impacts/NS_Impact_Wood.NS_Impact_Wood");
inline constexpr TCHAR Stone[] = TEXT("/Game/NiagaraExamples/FX_Weapons/Impacts/NS_Impact_Concrete.NS_Impact_Concrete");
inline constexpr TCHAR LegacyImpact[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/P_SwordContact217.P_SwordContact217");
}
