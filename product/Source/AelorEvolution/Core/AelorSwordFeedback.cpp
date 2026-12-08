#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Core/AelorSwordFeedback.h"
#include "Core/AelorSkillEffects.h"
#include "Core/ChapterArrivalAssets.h"

#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
constexpr float HitStopSeconds = .050f;
constexpr float CameraImpulseSeconds = .15f;
constexpr float ImpactDilation = .05f;
}

void AAelorOpeningPawn::PlaySwordSound(USoundBase* Sound, const FVector& Point, float Volume, float Pitch)
{
    if (!Sound) return;
    if (!SwordAttenuation)
    {
        SwordAttenuation = NewObject<USoundAttenuation>(this);
        SwordAttenuation->Attenuation.AttenuationShapeExtents = FVector(120.f, 0.f, 0.f);
        SwordAttenuation->Attenuation.FalloffDistance = 850.f;
    }
    SwordSounds.RemoveAll([](const auto& Cue) { return !Cue.IsValid(); });
    if (auto* Audio = UGameplayStatics::SpawnSoundAtLocation(this, Sound, Point, FRotator::ZeroRotator,
        Volume, Pitch, 0.f, SwordAttenuation))
        SwordSounds.Add(Audio);
}

void AAelorOpeningPawn::PlaySwordContact(EAelorSwordContact Outcome, AActor* Target, const FVector& Point,
    const FVector& Normal)
{
    const bool bFlesh = Outcome == EAelorSwordContact::Flesh;
    const bool bTimber = Outcome == EAelorSwordContact::Timber;
    const bool bWall = bTimber || Outcome == EAelorSwordContact::Wall;
    const bool bParry = Outcome == EAelorSwordContact::Parry;
    const bool bGuardBreak = Outcome == EAelorSwordContact::GuardBreak;
    const TCHAR* EffectPath = bGuardBreak ? AelorSkillEffects::FireHit : bFlesh ? AelorSwordAssets::Flesh : bTimber ? AelorSwordAssets::Timber : bWall ? AelorSwordAssets::Stone : AelorSwordAssets::Metal;
    const TCHAR* SoundPath = bFlesh ? AelorSwordAssets::FleshSound : bTimber ? AelorSwordAssets::TimberSound : bWall ? AelorSwordAssets::StoneSound : AelorSwordAssets::MetalSound;
    auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(EffectPath);
    auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(SoundPath);
    PlaySwordSound(Sound, Point, bParry ? .95f : .72f, bGuardBreak ? .73f : bParry ? 1.22f : 1.f);
    if (bGuardBreak)
        PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSwordAssets::FleshSound), Point, .64f, .85f);
    if (System)
    {
        SwordParticles.RemoveAll([](const auto& Effect) { return !Effect.IsValid(); });
        if (auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, Point, Normal.Rotation(),
            FVector(bGuardBreak ? .38f : bParry ? .85f : .60f), true, false, ENCPoolMethod::None))
        {
            Effect->SetSystemFixedBounds(FBox(FVector(-350.f), FVector(350.f)));
            Effect->Activate();
            SwordParticles.Add(Effect);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword resolved segment=%d outcome=%s target=%s effect=%s sound=%s point=%s normal=%s"),
        bStriking ? SwordSegment + 1 : 0, bFlesh ? TEXT("flesh") : bTimber ? TEXT("timber") : bWall ? TEXT("wall") :
        bGuardBreak ? TEXT("guard_break") : bParry ? TEXT("parry") : Outcome == EAelorSwordContact::Block ? TEXT("block") : TEXT("shield"),
        *GetNameSafe(Target), *GetNameSafe(System), *GetNameSafe(Sound), *Point.ToCompactString(), *Normal.ToCompactString());

    auto* Guard = Cast<AAelorMeadowGuard>(Target);
    if (bFlesh && Guard) Guard->ApplySwordDisplacement(GetActorLocation(), 24.f + SwordSegment * 7.f);
    if (bWall || GetWorldTimerManager().IsTimerActive(SwordHitStopTimer)) return;

    // Keep the world clock, input, AI timers and music running. Slow only the
    // participants' poses for one bounded interval. Mesh ticks have a
    // separate rate from AActor::Tick, including character root-motion ticks.
    HeroDilationBeforeHit = GetMesh()->GlobalAnimRateScale;
    GetMesh()->GlobalAnimRateScale *= ImpactDilation;
    if (auto* Character = Cast<ACharacter>(Target); IsValid(Character) && (!Guard || !Guard->IsDefeated()))
    {
        HitStopVictim = Character;
        VictimDilationBeforeHit = Character->GetMesh()->GlobalAnimRateScale;
        Character->GetMesh()->GlobalAnimRateScale *= ImpactDilation;
    }
    GetWorldTimerManager().SetTimer(SwordHitStopTimer, this, &AAelorOpeningPawn::RestoreHitStop, HitStopSeconds, false);
    CameraImpulseStartedAt = GetWorld()->GetTimeSeconds();
    CameraImpulseStrength = bGuardBreak ? .72f : bParry ? .85f : SwordSegment == 2 ? .62f : .40f;
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword impact pause requested_s=%.3f camera_deg=%.2f finishing=%d"),
        HitStopSeconds, CameraImpulseStrength, Guard && Guard->IsDefeated());
}

void AAelorOpeningPawn::RestoreHitStop()
{
    GetMesh()->GlobalAnimRateScale = HeroDilationBeforeHit;
    if (auto* Victim = Cast<ACharacter>(HitStopVictim.Get()))
        Victim->GetMesh()->GlobalAnimRateScale = VictimDilationBeforeHit;
    if (CameraImpulseStartedAt >= 0.)
        UE_LOG(LogTemp, Display, TEXT("Aelor: sword impact pause restored_s=%.3f mesh_rate=%.2f"),
            GetWorld()->GetTimeSeconds() - CameraImpulseStartedAt, GetMesh()->GlobalAnimRateScale);
    HitStopVictim.Reset();
    GetWorldTimerManager().ClearTimer(SwordHitStopTimer);
}

void AAelorOpeningPawn::TickSwordFeedback()
{
    if (CameraImpulseStartedAt < 0.) return;
    const float Phase = (GetWorld()->GetTimeSeconds() - CameraImpulseStartedAt) / CameraImpulseSeconds;
    View->ClearAdditiveOffset();
    if (Phase >= 1.f)
    {
        CameraImpulseStartedAt = -1.;
        return;
    }
    const float Pitch = CameraImpulseStrength * FMath::Sin(2.f * UE_PI * Phase) * (1.f - Phase);
    View->AddAdditiveOffset(FTransform(FRotator(Pitch, 0, Pitch * .3f)), 0.f);
}

void AAelorOpeningPawn::ClearSwordFeedback()
{
    if (SwordHitStopTimer.IsValid()) RestoreHitStop();
    if (CameraImpulseStartedAt >= 0.)
    {
        View->ClearAdditiveOffset();
        CameraImpulseStartedAt = -1.;
    }
    for (const auto& Entry : SwordParticles)
        if (auto* Effect = Entry.Get()) Effect->DestroyComponent();
    SwordParticles.Reset();
    for (const auto& Entry : SwordSounds)
        if (auto* Audio = Entry.Get()) Audio->Stop();
    SwordSounds.Reset();
}

void AAelorOpeningPawn::PlayContact(const FVector& At, bool bSolid)
{
    // Enemy and bow contacts use the authored impact cues without sword-specific hit-stop or displacement.
    const TCHAR* SoundPath = bSolid ? AelorSwordAssets::MetalSound : AelorSwordAssets::FleshSound;
    const TCHAR* EffectPath = bSolid ? AelorSwordAssets::Metal : AelorSwordAssets::Flesh;
    PlaySwordSound(LoadObject<USoundBase>(nullptr, SoundPath), At, bSolid ? .5f : .75f, 1.f);
    if (auto* System = LoadObject<UNiagaraSystem>(nullptr, EffectPath))
    {
        if (auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, At,
            FRotator::ZeroRotator, FVector(bSolid ? .5f : .8f), true, false, ENCPoolMethod::None))
        {
            Effect->SetSystemFixedBounds(FBox(FVector(-350.f), FVector(350.f)));
            Effect->Activate();
            SwordParticles.RemoveAll([](const auto& Entry) { return !Entry.IsValid(); });
            SwordParticles.Add(Effect);
            UE_LOG(LogTemp, Display, TEXT("Aelor: contact feedback effect=%s solid=%d"), *System->GetName(), bSolid);
        }
    }
}
