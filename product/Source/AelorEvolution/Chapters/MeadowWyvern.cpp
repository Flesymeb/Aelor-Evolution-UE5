#include "Chapters/MeadowWyvern.h"

#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "UI/AelorOpeningUI.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
constexpr TCHAR WyvernMesh[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Meshes/SK_MOUNTAIN_DRAGON.SK_MOUNTAIN_DRAGON");
constexpr TCHAR Flight[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations/ANIM_MOUNTAIN_DRAGON_flyNormal.ANIM_MOUNTAIN_DRAGON_flyNormal");
constexpr TCHAR Dive[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations/ANIM_MOUNTAIN_DRAGON_FlyStationaryToFall.ANIM_MOUNTAIN_DRAGON_FlyStationaryToFall");
constexpr TCHAR IdleClip[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations/ANIM_MOUNTAIN_DRAGON_idleBreathe.ANIM_MOUNTAIN_DRAGON_idleBreathe");
constexpr TCHAR Takeoff[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations/ANIM_MOUNTAIN_DRAGON_takeOffToFlyStationary.ANIM_MOUNTAIN_DRAGON_takeOffToFlyStationary");
constexpr TCHAR DeathClip[] = TEXT("/Game/QuadrapedCreatures/MountainDragon/Animations/ANIM_MOUNTAIN_DRAGON_death.ANIM_MOUNTAIN_DRAGON_death");
constexpr TCHAR Warning[] = TEXT("/Game/Aelor/Chapters/CH02/Air/SA_WingWarning.SA_WingWarning");
constexpr TCHAR WingCall[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/ParagonRampage/Characters/Heroes/Rampage/Sounds/SoundWaves/Rampage_Effort_Ability_E_01.Rampage_Effort_Ability_E_01");
constexpr TCHAR Impact[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/CombatFeedback/NS_ContactImpact.NS_ContactImpact");
constexpr float CapsuleRadius = 74.f;
constexpr float CapsuleHeight = 88.f;
constexpr float TellTime = 1.55f;
constexpr float DiveTime = .68f;
constexpr float GroundTime = 4.4f;
}

AAelorMeadowWyvern::AAelorMeadowWyvern()
{
    SetStartingHealth(102);
    AIControllerClass = AAelorWyvernBrain::StaticClass();
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    GetCapsuleComponent()->InitCapsuleSize(CapsuleRadius, CapsuleHeight);
    GetCharacterMovement()->SetMovementMode(MOVE_None);
    HealthWidgetHeight = 175.;
    GroundCue = CreateDefaultSubobject<UDecalComponent>(TEXT("DiveFootprint"));
    GroundCue->SetupAttachment(GetCapsuleComponent());
    GroundCue->SetAbsolute(true, true, true);
    GroundCue->SetVisibility(false);
}

TSharedPtr<FStreamableHandle> AAelorMeadowWyvern::RequestAssets()
{
    TArray<FSoftObjectPath> Paths;
    for (const TCHAR* Path : {WyvernMesh, Flight, Dive, IdleClip, Takeoff, DeathClip,
        Warning, WingCall, Impact, AelorArrivalAssets::ShockWarning})
        Paths.Emplace(Path);
    return UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
}

void AAelorMeadowWyvern::BeginPlay()
{
    // The flying rig has its own controller and does not use the ground guard's setup.
    ACharacter::BeginPlay();
    using AelorArrivalAssets::FindLoaded;
    auto* CreatureMesh = FindLoaded<USkeletalMesh>(WyvernMesh);
    Jog = FindLoaded<UAnimSequence>(Flight);
    Idle = FindLoaded<UAnimSequence>(IdleClip);
    DescentClip = FindLoaded<UAnimSequence>(Dive);
    ClimbClip = FindLoaded<UAnimSequence>(Takeoff);
    Death = FindLoaded<UAnimSequence>(DeathClip);
    TellSfx = FindLoaded<USoundBase>(WingCall);
    WingAttenuation = FindLoaded<USoundAttenuation>(Warning);
    LandingEffect = FindLoaded<UNiagaraSystem>(Impact);
    GroundCue->SetDecalMaterial(FindLoaded<UMaterialInterface>(AelorArrivalAssets::ShockWarning));
    bConfigured = CreatureMesh && Jog && Idle && DescentClip && ClimbClip && Death && TellSfx &&
        WingAttenuation && GroundCue->GetDecalMaterial() && LandingEffect;
    if (!bConfigured) return;
    for (const UAnimSequence* Clip : {Jog.Get(), Idle.Get(), DescentClip.Get(), ClimbClip.Get(), Death.Get()})
        if (Clip->GetSkeleton() != CreatureMesh->GetSkeleton()) { bConfigured = false; return; }

    GetCharacterMovement()->DisableMovement();
    GetMesh()->SetSkeletalMesh(CreatureMesh);
    const FBox Bounds = CreatureMesh->GetBounds().GetBox();
    const double Scale = 405. / FMath::Max(1., Bounds.GetSize().GetMax());
    GetMesh()->SetRelativeScale3D(FVector(Scale));
    GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -CapsuleHeight), FRotator::ZeroRotator);
    GetMesh()->SetCastShadow(true);
    GetMesh()->SetReceivesDecals(false);
    Roost = GetActorLocation();
    PhaseStarted = GetWorld()->GetTimeSeconds();
    PlayClip(Jog, true);
    Call();
}

FText AAelorMeadowWyvern::EncounterLabel() const
{
    return NSLOCTEXT("AelorMeadowAir", "WyvernName", "Windgap Wyvern");
}

void AAelorMeadowWyvern::ArmAfterReveal()
{
    if (Phase != EFlightPhase::Reveal) return;
    Phase = EFlightPhase::Circle;
    PhaseStarted = GetWorld()->GetTimeSeconds();
    PhaseEnds = PhaseStarted + 1.5;
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG03 handed back, first dive has 1.50s grace plus 1.55s warning"));
}

void AAelorMeadowWyvern::Call() const
{
    if (TellSfx && WingAttenuation)
        UGameplayStatics::PlaySoundAtLocation(this, TellSfx, GetActorLocation(),
            GetActorRotation(), .86f, 1.f, 0.f, WingAttenuation);
}

bool AAelorMeadowWyvern::ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    if (Phase == EFlightPhase::Reveal || !ApplyStrikeDamage(Attacker, Damage, false)) return false;
    if (IsDefeated())
    {
        ClearDive();
        EnemyHealthWidget->SetVisibility(false);
        if (auto* Brain = Cast<AAelorWyvernBrain>(GetController())) Brain->StopFlight();
    }
    return true;
}

void AAelorMeadowWyvern::FlyTo(const FVector& Destination, float DeltaSeconds)
{
    const FVector Offset = Destination - GetActorLocation();
    if (Offset.IsNearlyZero()) return;
    const FVector HorizontalDirection = Offset.GetSafeNormal2D();
    if (!HorizontalDirection.IsNearlyZero())
        SetActorRotation(FMath::RInterpTo(GetActorRotation(), HorizontalDirection.Rotation(), DeltaSeconds, 4.f));
    FHitResult Contact;
    const FVector Step = Offset.GetClampedToMaxSize(680.f * DeltaSeconds);
    AddActorWorldOffset(Step, true, &Contact);
}

bool AAelorMeadowWyvern::PickLanding(const APawn& Target)
{
    const FVector TargetAt = Target.GetActorLocation();
    if (FVector::DistSquared2D(TargetAt, Roost) > FMath::Square(1500.)) return false;
    const auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation Ground;
    if (!Nav || !Nav->ProjectPointToNavigation(TargetAt, Ground, FVector(160, 160, 190)) ||
        FVector::DistSquared2D(TargetAt, Ground.Location) > FMath::Square(115.)) return false;
    Landing = Ground.Location + FVector(0, 0, CapsuleHeight + 7.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WyvernLanding), false, this);
    Query.AddIgnoredActor(&Target);
    const FVector DescentStart = Landing + FVector(0, 0, 175);
    if (GetWorld()->OverlapBlockingTestByProfile(Landing, FQuat::Identity, TEXT("Pawn"),
        FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHeight), Query)) return false;
    // Choose a connected slope of the dive rather than clipping through terrain into the cue.
    return !GetWorld()->SweepTestByChannel(GetActorLocation(), DescentStart, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(38), Query);
}

bool AAelorMeadowWyvern::StartTell(AAelorOpeningController& PC, APawn& Target, double Now)
{
    if (!PickLanding(Target) || !PC.ReserveMeadowAttack(*this)) return false;
    LockedTarget = &Target;
    Phase = EFlightPhase::Telegraph;
    PhaseStarted = Now;
    PhaseEnds = Now + TellTime;
    DiveStart = GetActorLocation();
    SetActorRotation((Landing - DiveStart).GetSafeNormal2D().Rotation());
    GroundCue->DecalSize = FVector(72, 145, 145);
    GroundCue->SetWorldLocationAndRotation(Landing - FVector(0, 0, CapsuleHeight), FRotator(-90, 0, 0));
    GroundCue->SetVisibility(true);
    Call();
    UE_LOG(LogTemp, Display, TEXT("Aelor: wyvern warning landing=%s"), *Landing.ToCompactString());
    return true;
}

void AAelorMeadowWyvern::StartDive(double Now)
{
    Phase = EFlightPhase::Dive;
    PhaseStarted = Now;
    PhaseEnds = Now + DiveTime;
    bMotionFinished = false;
    DiveContact = FHitResult();
    PlayClip(DescentClip, false);
    GetMesh()->SetPlayRate(DescentClip->GetPlayLength() / DiveTime);
}

void AAelorMeadowWyvern::ClearDive()
{
    ReleaseAttackToken();
    GroundCue->SetVisibility(false);
    LockedTarget.Reset();
    DiveContact = FHitResult();
}

void AAelorMeadowWyvern::StartClimb(double Now)
{
    ClearDive();
    Phase = EFlightPhase::Climb;
    PhaseStarted = Now;
    PhaseEnds = Now + 1.12;
    ClimbStart = GetActorLocation();
    ClimbEnd = ClimbStart + FVector(0, 0, 460);
    bMotionFinished = false;
    PlayClip(ClimbClip, false);
}

void AAelorMeadowWyvern::ReturnToOrbit(double Now)
{
    Phase = EFlightPhase::Circle;
    PhaseStarted = Now;
    PhaseEnds = Now + .7;
    PlayClip(Jog, true);
}

void AAelorMeadowWyvern::FinishDive(AAelorOpeningController& PC, double Now)
{
    APawn* Target = LockedTarget.Get();
    const bool bBlocked = DiveContact.bBlockingHit;
    const bool bHitTarget = Target && DiveContact.GetActor() == Target && !DiveContact.bStartPenetrating &&
        FVector::DistSquared2D(Target->GetActorLocation(), Landing) <= FMath::Square(145.);
    if (bHitTarget)
    {
        ApplyAttackContact(*Target, 19);
        UE_LOG(LogTemp, Display, TEXT("Aelor: wyvern dive made one swept contact"));
    }
    if (IsActorBeingDestroyed() || bRetired) return;
    if (bBlocked)
    {
        if (!bHitTarget) UE_LOG(LogTemp, Display, TEXT("Aelor: wyvern dive stopped by obstruction"));
        StartClimb(Now);
        return;
    }

    ClearDive();
    Phase = EFlightPhase::Grounded;
    PhaseStarted = Now;
    PhaseEnds = Now + GroundTime;
    PlayClip(Idle, true);
    if (LandingEffect)
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, LandingEffect, Landing - FVector(0, 0, CapsuleHeight));
    UE_LOG(LogTemp, Display, TEXT("Aelor: wyvern grounded response=%.2fs player_health=%d"), GroundTime,
        PC.GetOpeningState().CurrentHealth);
}

void AAelorMeadowWyvern::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* Brain = Cast<AAelorWyvernBrain>(GetController()))
    {
        Brain->StopFlight();
        if (Reason == EEndPlayReason::Destroyed) Brain->Destroy();
    }
    Super::EndPlay(Reason);
}

void AAelorMeadowWyvern::Tick(float Delta)
{
    ACharacter::Tick(Delta);
    if (bRetired || IsDefeated() || !bConfigured) return;
    const double Now = GetWorld()->GetTimeSeconds();

    if (Phase == EFlightPhase::Reveal || Phase == EFlightPhase::Circle)
    {
        const double Angle = (Now - PhaseStarted) * .72;
        const FVector Center = bInvestigating ? Investigation : Roost;
        FlyTo(Center + FVector(FMath::Cos(Angle) * 360, FMath::Sin(Angle) * 360, 0), Delta);
    }
    else if (Phase == EFlightPhase::Dive && !bMotionFinished)
    {
        const double Alpha = FMath::Clamp((Now - PhaseStarted) / DiveTime, 0., 1.);
        SetActorLocation(FMath::Lerp(DiveStart, Landing, Alpha), true, &DiveContact);
        bMotionFinished = DiveContact.bBlockingHit || Alpha >= 1.;
    }
    else if (Phase == EFlightPhase::Climb && !bMotionFinished)
    {
        FHitResult Contact;
        const double Alpha = FMath::Clamp((Now - PhaseStarted) / (PhaseEnds - PhaseStarted), 0., 1.);
        SetActorLocation(FMath::Lerp(ClimbStart, ClimbEnd, Alpha), true, &Contact);
        bMotionFinished = Contact.bBlockingHit || Alpha >= 1.;
    }
    UpdateHealthWidget();
}
