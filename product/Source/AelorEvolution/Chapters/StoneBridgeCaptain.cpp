#include "Chapters/StoneBridgeCaptain.h"

#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInterface.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"

namespace
{
constexpr float ChargeSpeed = 640.f;
constexpr float ChargeLimit = 510.f;
constexpr float CaptainGuardPoseSeconds = .22666667f;

bool ClearContact(const AActor& Attacker, const AActor& Target)
{
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowBossContact), false, &Attacker);
    return !Attacker.GetWorld()->LineTraceSingleByChannel(Hit, Attacker.GetActorLocation(),
        Target.GetActorLocation(), ECC_Visibility, Query) || Hit.GetActor() == &Target;
}
}

AAelorStoneBridgeCaptain::AAelorStoneBridgeCaptain()
{
    SetStartingHealth(MaxHealth);
    ShockDecal = CreateDefaultSubobject<UDecalComponent>(TEXT("GroundShockWarning"));
    ShockDecal->SetupAttachment(GetCapsuleComponent());
    ShockDecal->SetRelativeLocationAndRotation(FVector(0, 0, -108), FRotator(-90, 0, 0));
    ShockDecal->DecalSize = FVector(60, 275, 275);
    ShockDecal->SetVisibility(false);
}

void AAelorStoneBridgeCaptain::BeginPlay()
{
    Super::BeginPlay();
    using namespace AelorArrivalAssets;
    ChargeClip = Jog;
    if (IsGuardian())
    {
        SetStartingHealth(306);
        if (auto* Golem = FindLoaded<USkeletalMesh>(GuardianMesh))
        {
            GetMesh()->SetSkeletalMesh(Golem);
            Idle = FindLoaded<UAnimSequence>(GuardianIdle);
            Jog = FindLoaded<UAnimSequence>(GuardianJog);
            Walk = FindLoaded<UAnimSequence>(GuardianWalk);
            Attack = FindLoaded<UAnimSequence>(GuardianAttack);
            Death = FindLoaded<UAnimSequence>(GuardianDeath);
            Flinch = FindLoaded<UAnimSequence>(GuardianFlinch);
            ChargeClip = Jog;
            ChargeTellClip = FindLoaded<UAnimSequence>(GuardianChargeTell);
            const FBoxSphereBounds Bounds = Golem->GetBounds();
            const double Scale = 222. / FMath::Max(1., Bounds.BoxExtent.Z * 2.);
            GetMesh()->SetRelativeScale3D(FVector(Scale));
            GuardianMeshFloor = -110. - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * Scale;
        }
        ShockDecal->SetDecalMaterial(FindLoaded<UMaterialInterface>(ShockWarning));
        GetCapsuleComponent()->SetCapsuleSize(52.f, 110.f);
        GetMesh()->SetRelativeLocation(FVector(0, 0, GuardianMeshFloor));
    }
    else
    {
        if (auto* Sweep = FindLoaded<UAnimSequence>(CaptainSweep)) Attack = Sweep;
        // In the raised Grux pose the index and middle knuckles sit 30–34 cm
        // ahead of the wrist, 14–15 cm up in shield axes. Place the disc over
        // the curled hand and leave room for skin beyond the sampled bones.
        EquipMeasuredShield(FQuat(-.625367, -.540489, .364921, .428510), 1.f, FVector(3., 36., 14.));
        // The Grux rig skins its offhand mace separately from the palm holding the shield.
        if (HeldShield) GetMesh()->HideBoneByName(TEXT("weapon_l"), PBO_None);
        if (auto* Reaction = FindLoaded<UAnimSequence>(CaptainFlinch)) Flinch = Reaction;
    }
    PlayingClip = nullptr;
    PlayClip(Idle, true);
}

bool AAelorStoneBridgeCaptain::IsReady() const
{
    return Phase != EPhase::Intro;
}

void AAelorStoneBridgeCaptain::PlayEncounterReveal()
{
    if (IsReady()) return;
    PlayingClip = nullptr;
    if (IsGuardian())
    {
        PlayClip(Attack, false);
        GetMesh()->SetPlayRate(.72f);
        UpdateEncounterReveal(0.f);
    }
    else if (Attack)
    {
        PlayClip(Attack, false);
        GetMesh()->SetPosition(CaptainGuardPoseSeconds, false);
        GetMesh()->SetPlayRate(0.f);
    }
    AttackTell->SetLightColor(IsGuardian() ? FLinearColor(.66f, .25f, 1.f) : FLinearColor(1.f, .56f, .12f));
    SetTelegraph(true);
    if (TellSfx) UGameplayStatics::PlaySoundAtLocation(this, TellSfx, GetActorLocation(), .8f);
}

void AAelorStoneBridgeCaptain::UpdateEncounterReveal(float Elapsed)
{
    if (IsGuardian() && !IsReady())
        GetMesh()->SetRelativeLocation(FVector(0, 0, FMath::Lerp(GuardianMeshFloor - 95., GuardianMeshFloor,
            static_cast<double>(FMath::SmoothStep(.12f, 1.35f, Elapsed)))));
}

void AAelorStoneBridgeCaptain::ArmAfterIntro()
{
    if (IsReady()) return;
    UpdateEncounterReveal(2.f);
    Recover(GetWorld()->GetTimeSeconds(), 1.25, TEXT("revealed"));
    PlayClip(Idle, true);
}

bool AAelorStoneBridgeCaptain::IsRecovering() const
{
    return Phase != EPhase::Guard || Super::IsRecovering();
}

void AAelorStoneBridgeCaptain::UpdateLocomotionPose(float Speed)
{
    if (!IsGuardian() && HeldShield && Attack && Phase == EPhase::Guard && Speed < 22.f)
    {
        if (PlayingClip != Attack)
        {
            PlayClip(Attack, false);
            GetMesh()->SetPosition(CaptainGuardPoseSeconds, false);
            GetMesh()->SetPlayRate(0.f);
        }
        return;
    }
    Super::UpdateLocomotionPose(Speed);
}

bool AAelorStoneBridgeCaptain::BlocksStrikeFrom(const FVector& Origin) const
{
    const FVector Toward = Origin - GetActorLocation();
    return !IsGuardian() && HeldShield && Phase == EPhase::Guard && !Super::IsRecovering() &&
        FVector::DotProduct(GetActorForwardVector(), Toward.GetSafeNormal2D()) >= .64;
}

bool AAelorStoneBridgeCaptain::ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    return !BlocksStrikeFrom(Attacker.GetActorLocation()) && ReceiveTechniqueDamage(Attacker, Damage, true);
}

bool AAelorStoneBridgeCaptain::ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    return ReceiveTechniqueDamage(Attacker, Damage, true);
}

bool AAelorStoneBridgeCaptain::ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger)
{
    return ReceiveTechniqueDamage(Attacker, Damage, bStagger && Phase == EPhase::Recovery);
}

bool AAelorStoneBridgeCaptain::ReceiveTechniqueDamage(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger)
{
    if (!IsReady()) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    if (bStagger && Now >= StaggerImmuneUntil)
    {
        if (!ApplyStrikeDamage(Attacker, Damage, true)) return false;
        if (!IsDefeated()) Recover(Now, .48, TEXT("stagger"));
        else SetShockWarning(false);
        StaggerImmuneUntil = Now + 1.8;
        return true;
    }
    const bool bDamaged = ApplyStrikeDamage(Attacker, Damage, false);
    if (IsDefeated()) SetShockWarning(false);
    return bDamaged;
}

bool AAelorStoneBridgeCaptain::TryWindup(APawn& Target)
{
    const double Now = GetWorld()->GetTimeSeconds();
    const FVector Offset = Target.GetActorLocation() - GetActorLocation();
    if (IsRecovering() || Now < AttackAfter || FMath::Abs(Offset.Z) > 115 || Offset.SizeSquared2D() > FMath::Square(620.))
        return false;
    auto* PC = Cast<AAelorOpeningController>(Target.GetController());
    if (!PC || !PC->ReserveMeadowAttack(*this)) return false;
    ChargeFacing = Offset.GetSafeNormal2D();
    SetActorRotation(ChargeFacing.Rotation());
    GetCharacterMovement()->StopMovementImmediately();
    AttackVictim = &Target;
    const bool bCharge = Offset.SizeSquared2D() > FMath::Square(IsGuardian() ? 285. : 215.);
    Phase = bCharge ? EPhase::ReadyCharge : EPhase::Sweep;
    const float Windup = bCharge ? .78f : IsGuardian() ? .92f : .61f;
    PhaseEnd = Now + Windup;
    SetShockWarning(IsGuardian() && !bCharge);
    PlayingClip = nullptr;
    UAnimSequence* WindupClip = bCharge ? ChargeTellClip.Get() : Attack.Get();
    PlayClip(WindupClip ? WindupClip : Idle.Get(), bCharge && !WindupClip);
    if (WindupClip) GetMesh()->SetPlayRate(WindupClip->GetPlayLength() / (Windup + (bCharge ? .20f : .45f)));
    AttackTell->SetLightColor(IsGuardian() ? FLinearColor(.66f, .25f, 1.f) :
        bCharge ? FLinearColor(1.f, .2f, .06f) : FLinearColor(1.f, .56f, .12f));
    SetTelegraph(true);
    if (TellSfx)
    {
        if (IsGuardian() && !GuardianWarningAttenuation)
        {
            GuardianWarningAttenuation = NewObject<USoundAttenuation>(this);
            auto& Settings = GuardianWarningAttenuation->Attenuation;
            Settings.bAttenuate = true;
            Settings.bSpatialize = true;
            Settings.AttenuationShapeExtents = FVector(260.);
            Settings.FalloffDistance = 1500.f;
        }
        UGameplayStatics::PlaySoundAtLocation(this, TellSfx, GetActorLocation(), FRotator::ZeroRotator,
            .8f, 1.f, 0.f, GuardianWarningAttenuation);
    }
    return true;
}

void AAelorStoneBridgeCaptain::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bRetired || IsDefeated()) return;
    auto* PC = Cast<AAelorOpeningController>(GetWorld()->GetFirstPlayerController());
    const double Now = GetWorld()->GetTimeSeconds();
    if (!PC || !PC->IsRouteGuardActive(*this))
    {
        if (Phase == EPhase::Sweep || Phase == EPhase::ReadyCharge || Phase == EPhase::Charge)
            Recover(Now, .8, TEXT("inactive"));
        return;
    }
    if (Phase == EPhase::Charge)
    {
        StepCharge(DeltaSeconds, Now);
        return;
    }
    if (Now < PhaseEnd) return;
    if (Phase == EPhase::Recovery) Phase = EPhase::Guard;
    else if (Phase == EPhase::ReadyCharge)
    {
        Phase = EPhase::Charge;
        PhaseEnd = Now + .82;
        ChargeOrigin = GetActorLocation();
        PlayClip(ChargeClip, true);
    }
    else if (Phase == EPhase::Sweep)
    {
        auto* Target = AttackVictim.Get();
        const bool bHit = Target && SweepReaches(*Target) && HitPlayer(*Target, IsGuardian() ? 24 : 19);
        Recover(Now, bHit ? .88 : 1.12, bHit ? TEXT("contact") : TEXT("miss"));
    }
}

void AAelorStoneBridgeCaptain::LoseAttackTarget()
{
    Super::LoseAttackTarget();
    if (Phase == EPhase::Sweep || Phase == EPhase::ReadyCharge || Phase == EPhase::Charge)
        Recover(GetWorld()->GetTimeSeconds(), .8, TEXT("target lost"));
}

void AAelorStoneBridgeCaptain::Recover(double Now, double Seconds, const TCHAR* Outcome)
{
    ReleaseAttackToken();
    Phase = EPhase::Recovery;
    PhaseEnd = Now + Seconds;
    AttackAfter = PhaseEnd + (IsGuardian() ? .18 : .62);
    AttackVictim.Reset();
    SetTelegraph(false);
    SetShockWarning(false);
    PlayingClip = nullptr;
    GetCharacterMovement()->StopMovementImmediately();
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s recovery=%s"), *EncounterName().ToString(), Outcome);
}

void AAelorStoneBridgeCaptain::SetShockWarning(bool bVisible)
{
    ShockDecal->SetVisibility(bVisible && ShockDecal->GetDecalMaterial() != nullptr);
}

bool AAelorStoneBridgeCaptain::SweepReaches(const APawn& Target) const
{
    const FVector Offset = Target.GetActorLocation() - GetActorLocation();
    return Offset.SizeSquared2D() <= FMath::Square(IsGuardian() ? 275. : 207.) &&
        FMath::Abs(Offset.Z) < 100. && (IsGuardian() ||
        FVector::DotProduct(GetActorForwardVector(), Offset.GetSafeNormal2D()) > .28) && ClearContact(*this, Target);
}

void AAelorStoneBridgeCaptain::StepCharge(float Delta, double Now)
{
    const double Remaining = ChargeLimit - FVector::Dist2D(ChargeOrigin, GetActorLocation());
    if (Now >= PhaseEnd || Remaining <= 1.)
    {
        Recover(Now, 1.32, TEXT("charge missed"));
        return;
    }
    const FVector Step = ChargeFacing * FMath::Min(Remaining, double(ChargeSpeed * Delta));
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowChargeFloor), false, this);
    if (APawn* Target = AttackVictim.Get()) Query.AddIgnoredActor(Target);
    const FVector Ahead = GetActorLocation() + Step + ChargeFacing * 48.;
    const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Ahead - FVector(0, 0, HalfHeight - 48.f),
        Ahead - FVector(0, 0, HalfHeight + 70.f), ECC_Visibility, Query) || Floor.ImpactNormal.Z < .68)
    {
        Recover(Now, 1.32, TEXT("charge braked"));
        return;
    }
    FHitResult Hit;
    AddActorWorldOffset(Step, true, &Hit);
    if (!Hit.bBlockingHit) return;
    auto* Target = AttackVictim.Get();
    const bool bHit = Target && Hit.GetActor() == Target && HitPlayer(*Target, IsGuardian() ? 30 : 23);
    Recover(Now, 1.23, bHit ? TEXT("charge contact") : TEXT("charge blocked"));
}

bool AAelorStoneBridgeCaptain::HitPlayer(APawn& Target, int32 Damage)
{
    auto* Hero = Cast<AAelorOpeningPawn>(&Target);
    auto* PC = Hero ? Cast<AAelorOpeningController>(Hero->GetController()) : nullptr;
    if (!PC || !PC->IsRouteGuardActive(*this) || !PC->TakeRouteGuardHit(*this, Damage)) return false;
    if (PC->GetOpeningState().CurrentHealth > 0) Hero->ReactToMeadowHit(GetActorLocation());
    Hero->PlayContact(Target.GetActorLocation(), false);
    return true;
}
