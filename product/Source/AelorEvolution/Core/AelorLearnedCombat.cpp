#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "InputMappingContext.h"
#include "Core/AelorSkillEffects.h"
#include "Core/AelorSwordFeedback.h"
#include "Core/ChapterArrivalAssets.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

namespace
{
constexpr float FireSpeed = 2250.f;
constexpr float FireLifetime = 1.2f;
constexpr double LightningRange = 1350.;
constexpr double BurnDuration = 4.2;
constexpr double BurnInterval = .6;

bool IsElement(EAelorSkill Skill)
{
    return Skill == EAelorSkill::Fire || Skill == EAelorSkill::Lightning;
}

bool IsLegalTarget(const AAelorOpeningController& PC, AActor* Target)
{
    if (const auto* Guard = Cast<AAelorMeadowGuard>(Target))
        return !Guard->IsDefeated() && PC.IsRouteGuardActive(*Guard);
    const auto* Boss = Cast<AAelorRiversideRampage>(Target);
    return Boss && Boss->CanAct() && PC.CanFightRiverside(*Boss);
}

FVector TargetPoint(const AActor& Target)
{
    return Target.GetActorLocation() + FVector(0, 0, 22);
}
}

FText AAelorOpeningPawn::SkillGlyph(EAelorSkill Skill) const
{
    for (const auto& Entry : Mapping->GetMappings())
        if (Entry.Action == (Skill == EAelorSkill::Pierce ? PierceAction : LearnedSkillActions.FindRef(Skill)))
            return Entry.Key.GetDisplayName(false);
    return FText::GetEmpty();
}

float AAelorOpeningPawn::SkillCooldown(EAelorSkill Skill) const
{
    if (Skill == EAelorSkill::Pierce) return PierceCooldown();
    return GetWorld() ? FMath::Max(0.f, static_cast<float>(
        SkillReadyAt[static_cast<uint8>(Skill)] - GetWorld()->GetTimeSeconds())) : 0.f;
}

bool AAelorOpeningPawn::CanUseSkill(EAelorSkill Skill) const
{
    if (Skill == EAelorSkill::Pierce) return CanDrawPierce();
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0 ||
        !PC->GetOpeningState().Knows(Skill) || bStriking || GuardMontage || bBowAiming ||
        IsBusyForInventory() || FPlatformTime::Seconds() < GameplayInputResumedAt) return false;
    return IsElement(Skill) ? PC->GetOpeningState().Inventory.Count(FAelorInventory::OldLamp) > 0 : CanUseSword();
}

UNiagaraComponent* AAelorOpeningPawn::PlaySkillEffect(const TCHAR* Path, const FVector& Position,
    const FRotator& Rotation, float Scale, float Duration)
{
    auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(Path);
    if (!System || SkillEffects.Num() >= 12) return nullptr;
    auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, Position, Rotation,
        FVector(Scale), false, false);
    if (!Effect) return nullptr;
    Effect->SetSystemFixedBounds(FBox(FVector(-650.f), FVector(650.f)));
    if (FCString::Strcmp(Path, AelorSkillEffects::Cleave) == 0)
    {
        // Keep the authored ground trace, wave and sparks. The launched stone
        // meshes and smoke can fill the shoulder camera at melee distance.
        Effect->SetEmitterEnable(TEXT("Mesh2"), false);
        Effect->SetEmitterEnable(TEXT("Smoke"), false);
    }
    const bool bFire = FCString::Strcmp(Path, AelorSkillEffects::FireFlight) == 0 ||
        FCString::Strcmp(Path, AelorSkillEffects::FireHit) == 0;
    if (bFire)
    {
        const FLinearColor Ember(1.f, .23f, .035f);
        Effect->SetVariableLinearColor(TEXT("User.Color_Flash"), FLinearColor(1.f, .52f, .17f));
        Effect->SetVariableLinearColor(TEXT("User.Color_Trail"), Ember);
        Effect->SetVariableLinearColor(TEXT("User.Color_Sparks1"), Ember);
        Effect->SetVariableLinearColor(TEXT("User.Color_Spiral1"), Ember);
    }
    Effect->Activate();
    SkillEffects.Add({Effect, GetWorld()->GetTimeSeconds() + Duration});
    return Effect;
}

void AAelorOpeningPawn::ClearSkillEffects()
{
    for (const FSkillEffect& Entry : SkillEffects)
        if (auto* Effect = Entry.Component.Get()) Effect->DestroyComponent();
    SkillEffects.Reset();
    FireFlightEffect.Reset();
    FireFlightLeft = 0.f;
    Burns.Reset();
}

AActor* AAelorOpeningPawn::FindLightningTarget() const
{
    const auto* PC = CastChecked<AAelorOpeningController>(Controller);
    FVector Eye;
    FRotator Sight;
    PC->GetPlayerViewPoint(Eye, Sight);
    const FVector CastOrigin = GetMesh()->GetSocketLocation(TEXT("hand_l"));
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorLightningSight), false, this);
    TArray<FOverlapResult> Nearby;
    GetWorld()->OverlapMultiByObjectType(Nearby, CastOrigin, FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(LightningRange), Query);
    AActor* Best = nullptr;
    double BestScore = .935;
    for (const auto& Contact : Nearby)
    {
        AActor* Target = Contact.GetActor();
        if (!IsLegalTarget(*PC, Target)) continue;
        const FVector Point = TargetPoint(*Target);
        const double Distance = FVector::Distance(CastOrigin, Point);
        if (Distance > LightningRange) continue;
        const double Alignment = FVector::DotProduct(Sight.Vector(), (Point - Eye).GetSafeNormal());
        const double Score = Alignment - .012 * Distance / LightningRange;
        if (Score <= BestScore) continue;
        FHitResult Hit;
        if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Point, ECC_Visibility, Query) && Hit.GetActor() != Target) continue;
        if (GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation(), Point, ECC_Visibility, Query) && Hit.GetActor() != Target) continue;
        if (GetWorld()->LineTraceSingleByChannel(Hit, CastOrigin, Point, ECC_Visibility, Query) && Hit.GetActor() != Target) continue;
        Best = Target;
        BestScore = Score;
    }
    return Best;
}

bool AAelorOpeningPawn::ResolveElementContact(AActor* Target, int32 Damage, bool bStagger)
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !IsLegalTarget(*PC, Target)) return false;
    if (auto* Guard = Cast<AAelorMeadowGuard>(Target))
        return Guard->ReceiveElement(*this, Damage, bStagger);
    return CastChecked<AAelorRiversideRampage>(Target)->ReceiveStrike(*this, Damage);
}

void AAelorOpeningPawn::ReleaseElement(EAelorSkill Skill)
{
    auto* PC = CastChecked<AAelorOpeningController>(Controller);
    const FVector Origin = GetMesh()->GetSocketLocation(TEXT("hand_l"));
    const double Ready = GetWorld()->GetTimeSeconds() + AelorSkill(Skill).Cooldown;
    if (Skill == EAelorSkill::Lightning)
    {
        AActor* Target = FindLightningTarget();
        if (!Target || !ResolveElementContact(Target, 45, true))
        {
            PC->NotifyBow(NSLOCTEXT("AelorSkills", "LightningLost", "No visible foe in range."));
            return;
        }
        SkillReadyAt[static_cast<uint8>(Skill)] = Ready;
        if (PC->IsPlaying())
        {
            const FVector Point = TargetPoint(*Target);
            const FVector Direction = Point - Origin;
            PlaySkillEffect(AelorSkillEffects::LightningArc, Origin + Direction * .58, Direction.Rotation(), .75f, .38f);
            PlaySkillEffect(AelorSkillEffects::LightningHit, Point, (-Direction).Rotation(), .72f, .48f);
            PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSwordAssets::MetalSound), Point, .75f, 1.28f);
        }
        UE_LOG(LogTemp, Display, TEXT("Aelor: Lightning I contact=%s cooldown=%.1f"), *GetNameSafe(Target), AelorSkill(Skill).Cooldown);
        return;
    }

    FVector Eye;
    FRotator AimRotation;
    PC->GetPlayerViewPoint(Eye, AimRotation);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorFireLaunch), false, this);
    FHitResult Hit;
    const FVector AimEnd = Eye + AimRotation.Vector() * (FireSpeed * FireLifetime);
    const FVector Aim = GetWorld()->LineTraceSingleByChannel(Hit, Eye, AimEnd, ECC_Visibility, Query) ?
        FVector(Hit.ImpactPoint) : AimEnd;
    // Sweep from the torso before sending the projectile on its aimed path.
    const FVector Body = GetActorLocation();
    const bool bHandBlocked = GetWorld()->SweepSingleByChannel(Hit, Body, Origin, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(12.f), Query);
    FirePosition = bHandBlocked ? Body : Origin;
    const FVector Sight = AimRotation.Vector();
    const FVector AimDirection = (Aim - Origin).GetSafeNormal();
    const FVector Direction = FVector::DotProduct(AimDirection, Sight) > .25 ? AimDirection : Sight;
    FireVelocity = (bHandBlocked ? (Origin - Body).GetSafeNormal() : Direction) * FireSpeed;
    FireFlightLeft = FireLifetime;
    SkillReadyAt[static_cast<uint8>(Skill)] = Ready;
    FireFlightEffect = PlaySkillEffect(AelorSkillEffects::FireFlight, FirePosition, FireVelocity.Rotation(), .55f, FireLifetime);
    PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSkillEffects::FireReleaseAudio), Origin, .72f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Fire I released cooldown=%.1f"), AelorSkill(Skill).Cooldown);
}

void AAelorOpeningPawn::ResolveWhirlwind()
{
    const double Now = GetWorld()->GetTimeSeconds();
    const float Phase = SwordActionOwner->Montage_GetPosition(SwordMontage) / SwordMontage->GetPlayLength();
    // These normalized blade windows follow the donor's three authored rotations.
    constexpr float Open[] = {.222f, .444f, .667f};
    constexpr float Close[] = {.370f, .593f, .815f};
    if (bStrikeWindow && Phase >= Close[TechniqueBeat - 1])
    {
        bStrikeWindow = false;
        EndSwordTrail(false);
    }
    if (TechniqueBeat < UE_ARRAY_COUNT(Open) && Phase >= Open[TechniqueBeat] && Phase < Close[TechniqueBeat])
    {
        if (SkillCooldown(ActiveTechnique) <= 0.f)
            SkillReadyAt[static_cast<uint8>(ActiveTechnique)] = Now + AelorSkill(ActiveTechnique).Cooldown;
        ++TechniqueBeat;
        StrikeHitActors.Reset();
        PreviousBladeHeel = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel);
        PreviousBladeTip = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip);
        bStrikeWindow = bStrikeSamplePending = true;
        StartSwordTrail();
        PlaySkillEffect(AelorSkillEffects::Whirlwind, GetActorLocation() - FVector(0, 0, 48),
            FRotator(0, GetActorRotation().Yaw + (TechniqueBeat - 1) * 120., 0), .68f, .34f);
        PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSwordAssets::Whoosh),
            GetActorLocation(), .72f, 1.14f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Whirlwind blade window=%d"), TechniqueBeat);
    }
    else if (TechniqueBeat < UE_ARRAY_COUNT(Open) && Phase >= Close[TechniqueBeat])
    {
        // Skip expired windows if a frame overran the contact interval.
        while (TechniqueBeat < UE_ARRAY_COUNT(Open) && Phase >= Close[TechniqueBeat]) ++TechniqueBeat;
    }
}

void AAelorOpeningPawn::TickLearnedSkills(float Delta)
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0)
    {
        ClearSkillEffects();
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    SkillEffects.RemoveAll([Now](const FSkillEffect& Entry)
    {
        auto* Effect = Entry.Component.Get();
        if (!Effect) return true;
        if (Now < Entry.ExpiresAt) return false;
        Effect->DestroyComponent();
        return true;
    });

    if (SwordMontage && SwordActionOwner.IsValid() &&
        (ActiveTechnique == EAelorSkill::Whirlwind || IsElement(ActiveTechnique)))
    {
        const float Phase = SwordActionOwner->Montage_GetPosition(SwordMontage) / SwordMontage->GetPlayLength();
        if (ActiveTechnique == EAelorSkill::Whirlwind)
            ResolveWhirlwind();
        else if (TechniqueBeat == 0 && Phase >= .46f)
        {
            ++TechniqueBeat;
            ReleaseElement(ActiveTechnique);
        }
    }
    if (!PC->IsPlaying()) return;

    if (FireFlightLeft > 0.f)
    {
        const float Step = FMath::Min(Delta, FireFlightLeft);
        FireFlightLeft -= Step;
        const FVector End = FirePosition + FireVelocity * Step;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorFireFlight), false, this);
        FHitResult Hit;
        const bool bHit = GetWorld()->SweepSingleByChannel(Hit, FirePosition, End, FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(12.f), Query);
        if (bHit || FireFlightLeft <= 0.f)
        {
            if (auto* Effect = FireFlightEffect.Get()) Effect->DestroyComponent();
            FireFlightEffect.Reset();
            FireFlightLeft = 0.f;
            if (bHit)
            {
                AActor* Target = Hit.GetActor();
                const auto* Guard = Cast<AAelorMeadowGuard>(Target);
                const bool bBlocked = Guard && Guard->BlocksStrikeFrom(FirePosition);
                const bool bDamaged = !bBlocked && ResolveElementContact(Target, 36, false);
                if (!PC->IsPlaying()) return;
                const FVector Point = Hit.bStartPenetrating ? FirePosition : FVector(Hit.ImpactPoint);
                PlaySkillEffect(AelorSkillEffects::FireHit, Point, Hit.ImpactNormal.Rotation(), .7f, .52f);
                PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(
                    bBlocked ? AelorSwordAssets::MetalSound : AelorSkillEffects::FireImpactAudio), Point, .78f);
                if (bDamaged && IsLegalTarget(*PC, Target))
                {
                    if (auto* Burn = Burns.FindByPredicate([Target](const FBurn& Entry) { return Entry.Target.Get() == Target; }))
                        Burn->ExpiresAt = Now + BurnDuration;
                    else Burns.Add({Target, Now + BurnDuration, Now + BurnInterval});
                    PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSkillEffects::FireBurnAudio),
                        Point, .48f);
                }
                UE_LOG(LogTemp, Display, TEXT("Aelor: Fire I impact=%s damage=%d"), *GetNameSafe(Target), bDamaged ? 36 : 0);
            }
        }
        else
        {
            FirePosition = End;
            if (auto* Effect = FireFlightEffect.Get()) Effect->SetWorldLocation(End);
        }
    }

    for (int32 Index = Burns.Num() - 1; Index >= 0; --Index)
    {
        FBurn& Burn = Burns[Index];
        AActor* Target = Burn.Target.Get();
        if (!IsLegalTarget(*PC, Target) || Now > Burn.ExpiresAt)
        {
            Burns.RemoveAtSwap(Index);
            continue;
        }
        if (Now < Burn.NextTick) continue;
        Burn.NextTick = Now + BurnInterval;
        if (ResolveElementContact(Target, 5, false) && PC->IsPlaying())
            PlaySkillEffect(AelorSkillEffects::FireHit, TargetPoint(*Target), FRotator::ZeroRotator, .28f, .27f);
        if (!PC->IsPlaying()) return;
    }
}
