#include "Chapters/Ch02_Meadow.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorMeadow"
namespace
{
const FString MeadowSlot(TEXT("Aelor_Meadow_Diagnostic_v1"));
const FName BeaconId(TEXT("Meadow_Beacon01"));
const FName GuardId(TEXT("Meadow_Sentry01"));
const FName CheckpointId(TEXT("Meadow_Beacon01_Checkpoint"));
const FName NavId(TEXT("Meadow_CampNav01"));
constexpr int32 DefeatXP = 80;
constexpr int32 LampXP = 30;

FOpeningState MeadowSeed()
{
    FOpeningState Seed;
    Seed.Step = EOpeningStep::Checkpoint;
    Seed.bPatrolSword = Seed.bSwordEquipped = Seed.bOldLamp = true;
    return Seed;
}

template<typename T>
T* OneTagged(ULevel& Level, const FName Tag)
{
    T* Found = nullptr;
    for (AActor* Actor : Level.Actors)
        if (auto* Match = Cast<T>(Actor); IsValid(Match) && Match->ActorHasTag(Tag))
        {
            if (Found) return nullptr;
            Found = Match;
        }
    return Found;
}

static FAutoConsoleCommandWithWorld MeadowReload(
    TEXT("HoH.ReloadMeadowCheckpoint"), TEXT("Reload the isolated Meadow diagnostic checkpoint"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (World && World->IsGameWorld())
            if (auto* PC = Cast<AAelorOpeningController>(World->GetFirstPlayerController())) PC->ReloadMeadowCheckpoint();
    }));
}

AAelorMeadowNavBounds::AAelorMeadowNavBounds()
{
    Extent = CreateDefaultSubobject<UBoxComponent>(TEXT("SentryNavigationBounds"));
    Extent->SetupAttachment(GetRootComponent());
    Extent->InitBoxExtent(FVector(1550, 1150, 460));
    Extent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Extent->SetCanEverAffectNavigation(false);
}

AAelorMeadowBeacon::AAelorMeadowBeacon()
{
    Kind = EOpeningLandmark::MeadowBeacon;
    Solid->SetCapsuleSize(46.f, 76.f);
    Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GlowingCore = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LanternFlame"));
    GlowingCore->SetupAttachment(Solid);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 12));
    GlowingCore->SetRelativeScale3D(FVector(.15f, .15f, .22f));
    GlowingCore->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GlowingCore->SetVisibility(false);
    BeaconLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("RekindledLight"));
    BeaconLight->SetupAttachment(GlowingCore);
    BeaconLight->SetAbsolute(false, false, true);
    BeaconLight->SetLightColor(FLinearColor(1.f, .54f, .17f));
    BeaconLight->SetIntensity(4400.f);
    BeaconLight->SetAttenuationRadius(880.f);
    BeaconLight->SetCastShadows(false);
    BeaconLight->SetVisibility(false);
}

void AAelorMeadowBeacon::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/CustomAssets/Lantern_00/SM_Lantern_00_N1.SM_Lantern_00_N1")))
    {
        Prop->SetStaticMesh(Mesh);
        const auto Bounds = Mesh->GetBoundingBox();
        const double Scale = 146. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -76. - Bounds.Min.Z * Scale));
    }
    GlowingCore->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
    GlowingCore->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Aelor/Chapters/CH02/Portal/M_LampNetwork46.M_LampNetwork46")));
    RekindleSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Benchmark/Presentation/Audio/handleCoins.handleCoins"));
}

void AAelorMeadowBeacon::SetLit(bool bLit, bool bPresent)
{
    GlowingCore->SetVisibility(bLit);
    BeaconLight->SetVisibility(bLit);
    if (bPresent && bLit && RekindleSound) UGameplayStatics::PlaySoundAtLocation(this, RekindleSound, GetActorLocation());
}

bool AAelorOpeningController::IsMeadow() const { return ActiveChapter == UChapterDirectorSubsystem::MeadowId; }

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareChapter(
    FName ChapterId, ULevel* Level, const APlayerStart& Start)
{
    if (!Level) return EArrivalResult::Rejected;
    ArrivalChapter = ChapterId;
    if (ChapterId == UChapterDirectorSubsystem::MeadowId) return PrepareMeadow(Level, Start);
    if (ChapterId == UChapterDirectorSubsystem::RiversideId) return PrepareRiverside(Level, Start);
    if (ChapterId != UChapterDirectorSubsystem::VillageId) return EArrivalResult::Rejected;
    if (!bContinueRequested) ArrivalProgress = FOpeningState{};
    return PrepareVillage(Level, Start) ? EArrivalResult::Ready : EArrivalResult::Rejected;
}

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareMeadow(ULevel* Level, const APlayerStart& Start)
{
    const auto* LampSite = OneTagged<ATargetPoint>(*Level, BeaconId);
    const auto* GuardSite = OneTagged<ATargetPoint>(*Level, GuardId);
    const auto* NavSite = OneTagged<ATargetPoint>(*Level, NavId);
    const auto* Checkpoint = OneTagged<APlayerStart>(*Level, CheckpointId);
    if (!LampSite || !GuardSite || !Checkpoint || !NavSite ||
        FVector::Dist2D(GuardSite->GetActorLocation(), LampSite->GetActorLocation()) < 200. ||
        FVector::Dist2D(Checkpoint->GetActorLocation(), LampSite->GetActorLocation()) < 200.)
        return EArrivalResult::Rejected;

    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) return EArrivalResult::Rejected;
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Level;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    // Existing Recast data was removed from the source map. The bounded volume is owned
    // by this loaded level and is removed with it, unlike world-global legacy nav actors.
    if (!OneTagged<AAelorMeadowNavBounds>(*Level, NavId))
    {
        auto* Bounds = GetWorld()->SpawnActor<AAelorMeadowNavBounds>(NavSite->GetActorLocation(), FRotator::ZeroRotator, Spawn);
        if (!Bounds) return EArrivalResult::Rejected;
        Bounds->Tags.Add(NavId);
        Nav->OnNavigationBoundsUpdated(Bounds);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow navigation bounds requested for camp"));
    }
    FNavLocation NavArrival, NavGuard;
    if (!Nav->ProjectPointToNavigation(Start.GetActorLocation(), NavArrival, FVector(85, 85, 180)) ||
        !Nav->ProjectPointToNavigation(GuardSite->GetActorLocation(), NavGuard, FVector(100, 100, 200)))
        return EArrivalResult::Waiting;

    const FOpeningState Seed = MeadowSeed();
    auto* NewBeacon = GetWorld()->SpawnActor<AAelorMeadowBeacon>(
        LampSite->GetActorLocation(), LampSite->GetActorRotation(), Spawn);
    if (!NewBeacon) return EArrivalResult::Rejected;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    auto* NewGuard = GetWorld()->SpawnActor<AAelorMeadowGuard>(
        GuardSite->GetActorLocation(), GuardSite->GetActorRotation(), Spawn);
    if (!NewGuard || !NewGuard->GetController() || !SpawnAt(Start, Seed, NewBeacon, NewGuard))
    {
        if (NewGuard) NewGuard->Retire();
        NewBeacon->Destroy();
        return EArrivalResult::Rejected;
    }
    LockOldMeadow();
    LockOldRiverside();
    NewBeacon->Tags.Add(BeaconId);
    NewGuard->Tags.Add(GuardId);
    MeadowLevel = Level;
    MeadowArrival = const_cast<APlayerStart*>(&Start);
    Beacon = NewBeacon;
    Guard = NewGuard;
    Isha.Reset();
    Chest.Reset();
    ArrivalProgress = Seed;
    bContinueRequested = false;
    UE_LOG(LogTemp, Display, TEXT("Aelor: meadow navigation projected at arrival=%s guard=%s"),
        *NavArrival.Location.ToCompactString(), *NavGuard.Location.ToCompactString());
    return EArrivalResult::Ready;
}

void AAelorOpeningController::LockOldMeadow()
{
    if (auto* Sentry = Guard.Get()) Sentry->Retire();
    if (auto* OldBeacon = Beacon.Get()) OldBeacon->Destroy();
    Guard.Reset();
    Beacon.Reset();
    MeadowLevel.Reset();
    MeadowArrival.Reset();
    bMeadowGuardDefeated = bMeadowBeaconLit = bMeadowCheckpointWritten = false;
}

bool AAelorOpeningController::IsMeadowGuardActive(const AAelorMeadowGuard& Candidate) const
{
    return IsMeadow() && IsPlaying() && Guard.Get() == &Candidate && !bMeadowGuardDefeated;
}

void AAelorOpeningController::OnMeadowGuardDefeated(AAelorMeadowGuard& Defeated)
{
    if (!IsMeadowGuardActive(Defeated)) return;
    bMeadowGuardDefeated = true;
    State.XP += DefeatXP;
    SetFeedback(LOCTEXT("GuardDown", "Slope sentry defeated. +80 XP. The beacon is open."), 4.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: encounter %s defeated guards=1/1 xp=%d"), *GuardId.ToString(), State.XP);
}

bool AAelorOpeningController::TakeMeadowHit(int32 Amount)
{
    if (!IsPlaying() || !IsMeadow() || Amount <= 0) return false;
    State.CurrentHealth = FMath::Max(0, State.CurrentHealth - Amount);
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: sentry landed a legal hit health=%d"), State.CurrentHealth);
    if (State.CurrentHealth == 0)
    {
        // Schedule reset outside the guard hit stack. This is diagnostic retry, not campaign death UI.
        GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
        {
            if (!IsMeadow() || !IsPlaying()) return;
            if (ReadMeadowCheckpoint()) { ReloadMeadowCheckpoint(); return; }
            auto* Level = MeadowLevel.Get();
            auto* Start = MeadowArrival.Get();
            if (Level && Start && PrepareMeadow(Level, *Start) == EArrivalResult::Ready)
                CompleteArrival(false);
        }));
    }
    return true;
}

void AAelorOpeningController::UseMeadowBeacon()
{
    if (!bMeadowGuardDefeated || !State.bOldLamp)
    {
        SetFeedback(LOCTEXT("Locked", "The sentry still guards this beacon."), 3.f);
        return;
    }
    if (!bMeadowBeaconLit)
    {
        bMeadowBeaconLit = true;
        State.XP += LampXP;
        if (auto* Lamp = Beacon.Get()) Lamp->SetLit(true, true);
        UE_LOG(LogTemp, Display, TEXT("Aelor: beacon_id=%s progress=1/6 xp=%d"), *BeaconId.ToString(), State.XP);
    }
    if (!bMeadowCheckpointWritten)
    {
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
        SetFeedback(bMeadowCheckpointWritten ?
            LOCTEXT("MeadowSaved", "Slope beacon rekindled. Checkpoint saved.") :
            LOCTEXT("MeadowSaveError", "The beacon is lit. Try saving again here."), 4.f);
    }
    UpdateFocus();
}

bool AAelorOpeningController::WriteMeadowCheckpoint()
{
    if (!IsMeadow() || !bMeadowGuardDefeated || !bMeadowBeaconLit) return false;
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Version = 2;
    Save->ChapterId = UChapterDirectorSubsystem::MeadowId;
    Save->CheckpointId = CheckpointId;
    Save->Progress = State;
    Save->DefeatedIds.Add(GuardId);
    Save->LitBeaconIds.Add(BeaconId);
    return UGameplayStatics::SaveGameToSlot(Save, MeadowSlot, 0);
}

const UAelorOpeningSave* AAelorOpeningController::ReadMeadowCheckpoint() const
{
    const auto* Save = Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromSlot(MeadowSlot, 0));
    if (!Save || Save->Version != 2 || Save->ChapterId != UChapterDirectorSubsystem::MeadowId ||
        Save->CheckpointId != CheckpointId || !Save->DefeatedIds.Contains(GuardId) || !Save->LitBeaconIds.Contains(BeaconId) ||
        !Save->Progress.bOldLamp || !Save->Progress.bPatrolSword || !Save->Progress.bSwordEquipped ||
        Save->Progress.XP != DefeatXP + LampXP || Save->Progress.MaxHealth != 100) return nullptr;
    return Save;
}

void AAelorOpeningController::ReloadMeadowCheckpoint()
{
    if (!IsMeadow() || !IsPlaying() || Director()->IsPending() || !MeadowLevel.IsValid()) return;
    const auto* Save = ReadMeadowCheckpoint();
    const auto* Point = OneTagged<APlayerStart>(*MeadowLevel.Get(), CheckpointId);
    if (!Save || !Point)
    {
        SetFeedback(LOCTEXT("NoMeadowSave", "No readable slope beacon checkpoint."), 3.f);
        return;
    }
    FOpeningState Progress = Save->Progress;
    Progress.CurrentHealth = Progress.MaxHealth;
    if (!SpawnAt(*Point, Progress, Beacon.Get(), Guard.Get())) return;
    if (auto* Sentry = Guard.Get()) Sentry->Retire();
    Guard.Reset();
    if (auto* Lamp = Beacon.Get()) Lamp->SetLit(true, false);
    bMeadowGuardDefeated = bMeadowBeaconLit = bMeadowCheckpointWritten = true;
    ArrivalChapter = UChapterDirectorSubsystem::MeadowId;
    ArrivalProgress = Progress;
    CompleteArrival(false);
    SetFeedback(LOCTEXT("MeadowRestored", "Slope beacon checkpoint restored."), 4.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: isolated checkpoint restored guard=defeated beacons=1/6 xp=%d"), State.XP);
}
#undef LOCTEXT_NAMESPACE
