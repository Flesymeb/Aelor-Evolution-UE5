#include "Chapters/Ch02_Meadow.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Core/ChapterArrivalAssets.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UI/AelorOpeningUI.h"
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
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorMeadow"
namespace
{
const FString MeadowSlot(TEXT("Aelor_Meadow_Diagnostic_v1"));
struct FMeadowSite
{
    FName Beacon, Enemy, Checkpoint, Nav, Reward;
    FText Title, Clear;
    int32 DefeatXP;
};

const FMeadowSite Sites[] = {
    {TEXT("Meadow_Beacon01"), TEXT("Meadow_Sentry01"), TEXT("Meadow_Beacon01_Checkpoint"), TEXT("Meadow_CampNav01"),
        NAME_None, LOCTEXT("Slope", "Slope Beacon"), LOCTEXT("ClearSlope", "Clear the slope camp"), 80},
    {TEXT("Meadow_StoneBridgeBeacon"), TEXT("Meadow_StoneBridgeCaptain"), TEXT("Meadow_StoneBridgeCheckpoint"),
        TEXT("Meadow_StoneBridgeNav"), TEXT("Meadow_CaptainReward"), LOCTEXT("Bridge", "Stone Bridge Beacon"),
        LOCTEXT("ClearBridge", "Defeat the Stone Bridge Captain"), 160},
    {TEXT("Meadow_RuinsBeacon"), TEXT("Meadow_CorruptedGuardian"), TEXT("Meadow_RuinsCheckpoint"),
        TEXT("Meadow_RuinsNav"), TEXT("Meadow_GuardianReward"), LOCTEXT("Ruins", "Ruins Beacon"),
        LOCTEXT("ClearRuins", "Defeat the Corrupted Guardian"), 220}
};
const FName SlopeIds[] = {Sites[0].Enemy, TEXT("Meadow_SlopeHound"),
    TEXT("Meadow_SlopeShield"), TEXT("Meadow_SlopeArcher")};
constexpr float CampAlertRadius = 1500.f;
constexpr int32 LampXP = 30;
constexpr int32 BeaconTotal = UE_ARRAY_COUNT(Sites);
const FName PillarId(TEXT("Meadow_RiversidePillar"));

FOpeningState MeadowSeed()
{
    FOpeningState Seed;
    Seed.Step = EOpeningStep::Checkpoint;
    Seed.Inventory = FAelorInventory::DiagnosticKit();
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

#if WITH_EDITOR
static FAutoConsoleCommandWithWorld MeadowDraughtFixture(
    TEXT("HoH.SeedMeadowDraught"), TEXT("PIE only: add and bind two draughts in the isolated Meadow run; no save write"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (World && World->WorldType == EWorldType::PIE)
            if (auto* PC = Cast<AAelorOpeningController>(World->GetFirstPlayerController())) PC->SeedMeadowDraughtForPIE();
    }));

void AAelorOpeningController::SeedMeadowDraughtForPIE()
{
    if (!IsMeadow() || !IsPlaying() || bMeadowDraughtSeeded || MeadowDefeated.Contains(Sites[0].Enemy) ||
        State.Inventory.Count(FAelorInventory::HealingDraught) != 0) return;
    FAelorInventory Trial = State.Inventory;
    if (!Trial.TryAdd(Trial.HealingDraught, 2) || !Trial.TryBindQuickItem(Trial.HealingDraught)) return;
    bMeadowDraughtSeeded = true;
    State.Inventory = MoveTemp(Trial);
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeDraughtAssets();
    SetFeedback(LOCTEXT("DraughtDiagnostic", "Diagnostic kit: two healing draughts assigned."), 2.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: PIE isolated Meadow draught seed stock=2 bound=1 saved=0"));
}
#endif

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
    if (auto* Mesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern))
    {
        Prop->SetStaticMesh(Mesh);
        const auto Bounds = Mesh->GetBoundingBox();
        const double Scale = 146. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -76. - Bounds.Min.Z * Scale));
    }
    GlowingCore->SetStaticMesh(AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconCore));
    GlowingCore->SetMaterial(0, AelorArrivalAssets::FindLoaded<UMaterialInterface>(AelorArrivalAssets::BeaconGlow));
    RekindleSound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime);
}

void AAelorMeadowBeacon::SetLit(bool bLit, bool bPresent)
{
    GlowingCore->SetVisibility(bLit);
    BeaconLight->SetVisibility(bLit);
    if (bPresent && bLit && RekindleSound) UGameplayStatics::PlaySoundAtLocation(this, RekindleSound, GetActorLocation());
}

void AAelorMeadowBeacon::ConfigurePillar()
{
    Kind = EOpeningLandmark::MeadowPillar;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Prop->SetVisibility(false);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 540));
    GlowingCore->SetRelativeScale3D(FVector(1.6, 1.6, 12.));
    BeaconLight->SetRelativeLocation(FVector(0, 0, -390));
    BeaconLight->SetIntensity(10600.f);
}

void AAelorMeadowBeacon::ConfigureReward()
{
    Kind = EOpeningLandmark::MeadowReward;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (auto* Bottle = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::DraughtPickup))
    {
        Prop->SetStaticMesh(Bottle);
        const FBox Bounds = Bottle->GetBoundingBox();
        const double Scale = 43. / FMath::Max(1., Bounds.Max.Z - Bounds.Min.Z);
        Prop->SetRelativeScale3D(FVector(Scale));
        Prop->SetRelativeLocation(FVector(-Bounds.GetCenter().X * Scale,
            -Bounds.GetCenter().Y * Scale, -20. - Bounds.Min.Z * Scale));
    }
    else Prop->SetVisibility(false);
    GlowingCore->SetRelativeLocation(FVector(0, 0, 24));
    SetLit(true, false);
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

bool AAelorOpeningController::TakeMeadowHit(int32 Amount)
{
    if (!IsPlaying() || !IsMeadow() || Amount <= 0) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    if (State.CurrentHealth <= 0 || Now < MeadowPlayerRecoveryUntil) return false;
    MeadowPlayerRecoveryUntil = Now + .48;
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn()))
    {
        Hero->CancelDraught();
        Hero->CancelStrike();
        Hero->CancelBow();
    }
    State.CurrentHealth = FMath::Max(0, State.CurrentHealth - Amount);
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: sentry landed a legal hit health=%d"), State.CurrentHealth);
    if (State.CurrentHealth == 0)
    {
        // Schedule reset outside the guard hit stack. This is diagnostic retry, not campaign death UI.
        GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
        {
            if (!IsMeadow() || !IsPlaying()) return;
            ReloadMeadowCheckpoint();
        }));
    }
    return true;
}

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareMeadow(ULevel* Level, const APlayerStart& Start)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorPrepareMeadow);
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) return EArrivalResult::Rejected;

    TArray<FMeadowEncounter> Route;
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Level;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (const auto& Site : Sites)
    {
        auto* LampSite = OneTagged<ATargetPoint>(*Level, Site.Beacon);
        auto* GuardSite = OneTagged<ATargetPoint>(*Level, Site.Enemy);
        auto* NavSite = OneTagged<ATargetPoint>(*Level, Site.Nav);
        auto* Checkpoint = OneTagged<APlayerStart>(*Level, Site.Checkpoint);
        if (!LampSite || !GuardSite || !NavSite || !Checkpoint ||
            FVector::Dist2D(GuardSite->GetActorLocation(), LampSite->GetActorLocation()) < 200. ||
            FVector::Dist2D(Checkpoint->GetActorLocation(), LampSite->GetActorLocation()) < 200.)
        {
            // The earlier map format only contained the slope camp.
            if (Route.Num() == 1 && !LampSite && !GuardSite && !NavSite && !Checkpoint) break;
            return EArrivalResult::Rejected;
        }
        if (!OneTagged<AAelorMeadowNavBounds>(*Level, Site.Nav))
        {
            auto* Bounds = GetWorld()->SpawnActor<AAelorMeadowNavBounds>(
                NavSite->GetActorLocation(), FRotator::ZeroRotator, Spawn);
            if (!Bounds) return EArrivalResult::Rejected;
            Bounds->Tags.Add(Site.Nav);
            Nav->OnNavigationBoundsUpdated(Bounds);
        }
        FMeadowEncounter& Node = Route.AddDefaulted_GetRef();
        Node.GuardSite = GuardSite;
    }
    auto* PillarSite = OneTagged<ATargetPoint>(*Level, PillarId);
    if (Route.Num() != 1 && (Route.Num() != BeaconTotal || !PillarSite)) return EArrivalResult::Rejected;

    for (const auto& Node : Route)
    {
        FNavLocation OnNav;
        if (!Nav->ProjectPointToNavigation(Node.GuardSite->GetActorLocation(), OnNav, FVector(100, 100, 200)))
            return EArrivalResult::Waiting;
    }
    FNavLocation OnNav;
    if (!Nav->ProjectPointToNavigation(Start.GetActorLocation(), OnNav, FVector(85, 85, 180)))
        return EArrivalResult::Waiting;

    auto RetireNew = [&]
    {
        for (auto& Node : Route)
        {
            if (auto* Enemy = Node.Enemy.Get()) Enemy->Retire();
            for (const auto& Member : Node.Squad) if (auto* Guard = Member.Get()) Guard->Retire();
            if (auto* Lamp = Node.Lamp.Get()) Lamp->Destroy();
        }
    };
    for (int32 Index = 0; Index < Route.Num(); ++Index)
    {
        auto& Node = Route[Index];
        const auto& Site = Sites[Index];
        const auto* LampSite = OneTagged<ATargetPoint>(*Level, Site.Beacon);
        Node.Lamp = GetWorld()->SpawnActor<AAelorMeadowBeacon>(
            LampSite->GetActorLocation(), LampSite->GetActorRotation(), Spawn);
        if (auto* Lamp = Node.Lamp.Get()) Lamp->Tags.Add(Site.Beacon);
        if (Index > 0) Node.Enemy = SpawnMeadowEnemy(*Node.GuardSite.Get(), Index);
        if (!Node.Lamp.IsValid() || (Index == 0 ? !SpawnSlopeSquad(*Node.GuardSite.Get(), {}, Node.Squad) : !Node.Enemy.IsValid()))
        {
            RetireNew();
            return EArrivalResult::Rejected;
        }
    }
    AAelorMeadowBeacon* NewPillar = nullptr;
    if (PillarSite && Route.Num() == BeaconTotal)
    {
        NewPillar = GetWorld()->SpawnActor<AAelorMeadowBeacon>(
            PillarSite->GetActorLocation(), PillarSite->GetActorRotation(), Spawn);
        if (!NewPillar) { RetireNew(); return EArrivalResult::Rejected; }
        NewPillar->Tags.Add(PillarId);
        NewPillar->ConfigurePillar();
    }
    const bool bDiagnostic = State.Inventory.Count(FAelorInventory::OldLamp) == 0 || !State.Inventory.HasSwordEquipped();
    const FOpeningState Entry = bDiagnostic ? MeadowSeed() : State;
    if (!SpawnAt(Start, Entry, Route[0].Lamp.Get(), Route[0].Squad[0].Get()))
    {
        RetireNew();
        if (NewPillar) NewPillar->Destroy();
        return EArrivalResult::Rejected;
    }

    LockOldMeadow();
    LockOldRiverside();
    MeadowEncounters = MoveTemp(Route);
    MeadowLevel = Level;
    MeadowArrival = const_cast<APlayerStart*>(&Start);
    MeadowPillar = NewPillar;
    UpdateMeadowPillar();
    MeadowEntryProgress = Entry;
    bMeadowEntrySeeded = bDiagnostic;
    Isha.Reset();
    Chest.Reset();
    ArrivalProgress = Entry;
    bContinueRequested = false;
    return EArrivalResult::Ready;
}

bool AAelorOpeningController::SpawnSlopeSquad(const AActor& Site, const TSet<FName>& Defeated,
    TArray<TWeakObjectPtr<AAelorMeadowGuard>>& Squad)
{
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) return false;

    const FVector Offsets[] = {FVector::ZeroVector, FVector(-270, -260, 0),
        FVector(165, 315, 0), FVector(-470, 480, 0)};
    const EMeadowTacticalRole Roles[] = {EMeadowTacticalRole::Sentry, EMeadowTacticalRole::Hound,
        EMeadowTacticalRole::Shield, EMeadowTacticalRole::Archer};
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Site.GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Spawn.bDeferConstruction = true;
    for (int32 Member = 0; Member < UE_ARRAY_COUNT(SlopeIds); ++Member)
    {
        if (Defeated.Contains(SlopeIds[Member])) continue;
        FNavLocation Floor;
        const FVector Desired = Site.GetActorLocation() + Site.GetActorRotation().RotateVector(Offsets[Member]);
        if (!Nav->ProjectPointToNavigation(Desired, Floor, FVector(180, 180, 420)))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Meadow squad nav rejected id=%s at %s"),
                *SlopeIds[Member].ToString(), *Desired.ToCompactString());
            return false;
        }
        const float HalfHeight = Roles[Member] == EMeadowTacticalRole::Hound ? 52.f : 100.f;
        const FVector Location = Floor.Location + FVector(0, 0, HalfHeight + 3.f);
        const float Radius = Roles[Member] == EMeadowTacticalRole::Hound ? 49.f : 43.f;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowSquadSpawn), false, &Site);
        if (MeadowEncounters.IsValidIndex(0))
            for (const auto& Previous : MeadowEncounters[0].Squad)
                if (const auto* PriorGuard = Previous.Get()) Query.AddIgnoredActor(PriorGuard);
        if (GetWorld()->OverlapBlockingTestByProfile(Location, FQuat::Identity, TEXT("Pawn"),
            FCollisionShape::MakeCapsule(Radius, HalfHeight), Query))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Meadow squad capsule rejected id=%s at %s"),
                *SlopeIds[Member].ToString(), *Location.ToCompactString());
            return false;
        }
        const FTransform Pose(Site.GetActorRotation(), Location);
        auto* Guard = GetWorld()->SpawnActor<AAelorMeadowGuard>(AAelorMeadowGuard::StaticClass(), Pose, Spawn);
        if (!Guard) return false;
        Guard->Role = Roles[Member];
        Guard->MeadowId = SlopeIds[Member];
        Guard->Tags.Add(SlopeIds[Member]);
        Squad.Add(Guard);
        Guard->FinishSpawning(Pose);
        if (!Guard->GetController()) return false;
    }
    return true;
}

AAelorMeadowGuard* AAelorOpeningController::SpawnMeadowEnemy(const AActor& Site, int32 Index)
{
    UClass* EnemyClass = AAelorMeadowGuard::StaticClass();
    if (Index == 1) EnemyClass = AAelorStoneBridgeCaptain::StaticClass();
    if (Index == 2) EnemyClass = AAelorCorruptedGuardian::StaticClass();

    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Site.GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    auto* Enemy = GetWorld()->SpawnActor<AAelorMeadowGuard>(EnemyClass, Site.GetActorLocation(),
        Site.GetActorRotation(), Spawn);
    if (!Enemy) return nullptr;
    if (!Enemy->GetController()) { Enemy->Retire(); return nullptr; }
    Enemy->MeadowId = Sites[Index].Enemy;
    Enemy->Tags.Add(Enemy->MeadowId);
    return Enemy;
}

void AAelorOpeningController::LockOldMeadow()
{
    FinishSlopeRekindle(true);
    for (auto& Node : MeadowEncounters)
    {
        if (auto* Enemy = Node.Enemy.Get()) Enemy->Retire();
        for (const auto& Member : Node.Squad) if (auto* Guard = Member.Get()) Guard->Retire();
        if (auto* Lamp = Node.Lamp.Get()) Lamp->Destroy();
        if (auto* Reward = Node.Reward.Get()) Reward->Destroy();
    }
    if (auto* Pillar = MeadowPillar.Get()) Pillar->Destroy();
    MeadowPillar.Reset();
    bMeadowPillarUnlocked = false;
    MeadowEncounters.Reset();
    MeadowDefeated.Reset();
    MeadowAttackOwners.Reset();
    MeadowPlayerRecoveryUntil = 0.;
    MeadowLit.Reset();
    MeadowClaimed.Reset();
    MeadowLevel.Reset();
    MeadowArrival.Reset();
    bMeadowRunHasCheckpoint = bMeadowCheckpointWritten = bMeadowRiversideTravel = bMeadowDraughtSeeded = false;
}

int32 AAelorOpeningController::MeadowRouteIndex() const
{
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
        if (!MeadowLit.Contains(Sites[Index].Beacon)) return Index;
    return INDEX_NONE;
}

bool AAelorOpeningController::MeadowObjectiveIsCombat() const
{
    return Cast<AAelorMeadowGuard>(MeadowObjective()) != nullptr;
}

int32 AAelorOpeningController::SlopeRemaining() const
{
    if (MeadowLit.Contains(Sites[0].Beacon)) return 0;
    int32 Count = 0;
    for (const FName Id : SlopeIds) Count += !MeadowDefeated.Contains(Id);
    return Count;
}

bool AAelorOpeningController::IsMeadowEncounterCleared(int32 Index) const
{
    return Index == 0 ? SlopeRemaining() == 0 : MeadowDefeated.Contains(Sites[Index].Enemy);
}

bool AAelorOpeningController::IsMeadowGuardActive(const AAelorMeadowGuard& Candidate) const
{
    if (!IsMeadow() || !IsPlaying() || State.CurrentHealth <= 0 || MeadowDefeated.Contains(Candidate.MeadowId)) return false;
    const int32 Index = MeadowRouteIndex();
    if (!MeadowEncounters.IsValidIndex(Index)) return false;
    const auto& Node = MeadowEncounters[Index];
    return Index == 0 ? Node.Squad.ContainsByPredicate([&](const auto& Member) { return Member.Get() == &Candidate; })
        : Node.Enemy.Get() == &Candidate;
}

bool AAelorOpeningController::MeadowAttackBudgetAvailable() const
{
    return MeadowAttackOwners.Num() < 2;
}

bool AAelorOpeningController::HoldsMeadowAttack(const AAelorMeadowGuard& Guard) const
{
    return MeadowAttackOwners.Contains(TWeakObjectPtr<AAelorMeadowGuard>(const_cast<AAelorMeadowGuard*>(&Guard)));
}

bool AAelorOpeningController::ReserveMeadowAttack(AAelorMeadowGuard& Guard)
{
    if (!IsMeadowGuardActive(Guard) || (!HoldsMeadowAttack(Guard) && !MeadowAttackBudgetAvailable())) return false;
    MeadowAttackOwners.Add(&Guard);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow attack token granted id=%s count=%d"),
        *Guard.MeadowId.ToString(), MeadowAttackOwners.Num());
    return true;
}

void AAelorOpeningController::ReleaseMeadowAttack(AAelorMeadowGuard& Guard)
{
    if (MeadowAttackOwners.Remove(&Guard) != 0)
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow attack token released id=%s count=%d"),
            *Guard.MeadowId.ToString(), MeadowAttackOwners.Num());
}

void AAelorOpeningController::AlertSlopeCamp(const AAelorMeadowGuard& Source, const FVector& KnownPosition)
{
    if (MeadowRouteIndex() != 0 || !IsMeadowGuardActive(Source)) return;
    for (const auto& Member : MeadowEncounters[0].Squad)
    {
        const auto* Ally = Member.Get();
        if (!Ally || Ally == &Source || Ally->IsDefeated() ||
            FVector::DistSquared(Ally->GetActorLocation(), Source.GetActorLocation()) > FMath::Square(CampAlertRadius))
            continue;
        if (auto* Brain = Cast<AAelorMeadowGuardBrain>(Ally->GetController())) Brain->ReceiveCampAlert(KnownPosition);
    }
}

void AAelorOpeningController::OnMeadowGuardDefeated(AAelorMeadowGuard& Defeated)
{
    if (!IsMeadowGuardActive(Defeated) || !Defeated.IsDefeated()) return;
    const int32 Index = MeadowRouteIndex();
    MeadowDefeated.Add(Defeated.MeadowId);
    const int32 XP = Index == 0 ? Sites[0].DefeatXP / UE_ARRAY_COUNT(SlopeIds) : Sites[Index].DefeatXP;
    State.XP += XP;
    const bool bCleared = IsMeadowEncounterCleared(Index);
    if (bCleared)
    {
        SpawnMeadowReward(Index);
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
    }
    SetFeedback(FText::Format(bCleared ? LOCTEXT("MeadowVictory", "+{0} XP. The beacon is open.")
        : LOCTEXT("MeadowMemberDown", "+{0} XP"), FText::AsNumber(XP)), 4.f);
}

void AAelorOpeningController::SpawnMeadowReward(int32 Index)
{
    auto& Node = MeadowEncounters[Index];
    const FName RewardId = Sites[Index].Reward;
    if (RewardId.IsNone() || !MeadowLevel.IsValid()) return;
    const auto* Site = OneTagged<ATargetPoint>(*MeadowLevel.Get(), RewardId);
    if (!Site || MeadowClaimed.Contains(RewardId) || Node.Reward.IsValid()) return;
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = MeadowLevel.Get();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Reward = GetWorld()->SpawnActor<AAelorMeadowBeacon>(Site->GetActorLocation(), Site->GetActorRotation(), Spawn);
    if (!Reward) return;
    Reward->Tags.Add(RewardId);
    Reward->ConfigureReward();
    Node.Reward = Reward;
}

void AAelorOpeningController::TickMeadow()
{
    const int32 Index = MeadowRouteIndex();
    if (Index <= 0 || !GetPawn()) return;
    auto& Node = MeadowEncounters[Index];
    auto* Boss = Cast<AAelorStoneBridgeCaptain>(Node.Enemy.Get());
    if (!Boss || Boss->IsDefeated() || Boss->IsReady()) return;
    const FVector Offset = Boss->GetActorLocation() - GetPawn()->GetActorLocation();
    if (Offset.SizeSquared2D() > FMath::Square(870.) || FMath::Abs(Offset.Z) > 250.)
    {
        Node.IntroEnds = 0.;
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    if (Node.IntroEnds == 0.)
    {
        if (!LineOfSightTo(Boss)) return;
        Node.IntroEnds = Now + 2.2;
        Boss->PlayEncounterReveal();
        SetFeedback(FText::Format(LOCTEXT("BossIntro", "{0}  ·  E Skip"), Boss->EncounterName()), 2.2f);
    }
    if (Now >= Node.IntroEnds) Boss->ArmAfterIntro();
}

bool AAelorOpeningController::SkipMeadowIntro()
{
    const int32 Index = MeadowRouteIndex();
    if (Index <= 0 || MeadowEncounters[Index].IntroEnds == 0.) return false;
    auto* Boss = Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[Index].Enemy.Get());
    if (!Boss || Boss->IsReady()) return false;
    Boss->ArmAfterIntro();
    SetFeedback(FText::GetEmpty(), 0.f);
    return true;
}

AAelorMeadowGuard* AAelorOpeningController::ActiveMeadowBoss() const
{
    if (!IsMeadow() || !IsPlaying() || !GetPawn() || State.CurrentHealth <= 0) return nullptr;
    const int32 Index = MeadowRouteIndex();
    if (Index <= 0) return nullptr;
    auto* Boss = Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[Index].Enemy.Get());
    if (!Boss || Boss->IsDefeated() || !Boss->IsReady() ||
        FVector::DistSquared2D(GetPawn()->GetActorLocation(), Boss->GetActorLocation()) > FMath::Square(1180.))
        return nullptr;
    return Boss;
}

AActor* AAelorOpeningController::MeadowObjective() const
{
    const int32 Index = MeadowRouteIndex();
    if (Index == INDEX_NONE)
    {
        if (bMeadowPillarUnlocked) return MeadowPillar.Get();
        return MeadowLit.Num() == BeaconTotal ? MeadowEncounters.Last().Lamp.Get() : nullptr;
    }
    const auto& Node = MeadowEncounters[Index];
    if (!IsMeadowEncounterCleared(Index))
    {
        if (Index > 0) return Node.Enemy.Get();
        AAelorMeadowGuard* Best = nullptr;
        double BestDistance = TNumericLimits<double>::Max();
        const APawn* HeroPawn = GetPawn<APawn>();
        for (const auto& Member : Node.Squad)
        {
            auto* Guard = Member.Get();
            if (!Guard || Guard->IsDefeated()) continue;
            const double Distance = HeroPawn ? FVector::DistSquared(HeroPawn->GetActorLocation(), Guard->GetActorLocation()) : 0.;
            if (Distance < BestDistance) { Best = Guard; BestDistance = Distance; }
        }
        return Best;
    }
    return Node.Lamp.Get();
}

FText AAelorOpeningController::MeadowObjectiveName() const
{
    const int32 Index = MeadowRouteIndex();
    if (Index == INDEX_NONE)
        return bMeadowPillarUnlocked ? LOCTEXT("PillarName", "Riverside Pillar") : Sites[BeaconTotal - 1].Title;
    if (!IsMeadowEncounterCleared(Index))
    {
        if (const auto* Boss = Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[Index].Enemy.Get()))
            return Boss->EncounterName();
        return LOCTEXT("SlopeGuard", "Slope Camp");
    }
    return Sites[Index].Title;
}

FText AAelorOpeningController::MeadowObjectiveText() const
{
    const int32 Index = MeadowRouteIndex();
    const FText Action = Index == INDEX_NONE
        ? bMeadowPillarUnlocked ? LOCTEXT("ReachPillar", "Enter the Riverside pillar")
            : MeadowLit.Num() == BeaconTotal ? LOCTEXT("SealLampRoad", "Save at the ruins beacon")
                : LOCTEXT("Rekindling", "Rekindle the lamp road")
        : IsMeadowEncounterCleared(Index) ? LOCTEXT("Rekindle", "Rekindle the beacon")
            : Index == 0 ? FText::Format(LOCTEXT("CampCount", "Clear the slope camp ({0} left)"),
                FText::AsNumber(SlopeRemaining())) : Sites[Index].Clear;
    return FText::Format(LOCTEXT("MeadowProgress", "{0}  ·  Lamps {1}/3"), Action, FText::AsNumber(MeadowLit.Num()));
}

AAelorOpeningLandmark* AAelorOpeningController::FindMeadowFocus() const
{
    auto* Pillar = MeadowPillar.Get();
    if (bMeadowPillarUnlocked && Pillar && CanUse(*Pillar)) return Pillar;
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        const auto& Node = MeadowEncounters[Index];
        if (auto* Reward = Node.Reward.Get(); Reward && CanUse(*Reward)) return Reward;
        if (auto* Lamp = Node.Lamp.Get(); Lamp && (!MeadowLit.Contains(Sites[Index].Beacon) || !bMeadowCheckpointWritten)
            && CanUse(*Lamp)) return Lamp;
    }
    return nullptr;
}

FText AAelorOpeningController::MeadowPrompt() const
{
    auto* Target = Focus.Get();
    if (!Target) return FText::GetEmpty();
    if (Target == MeadowPillar.Get()) return LOCTEXT("UsePillar", "E   Cross to Riverside");
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        const auto& Node = MeadowEncounters[Index];
        if (Node.Reward.Get() == Target) return LOCTEXT("UseReward", "E   Take healing draught");
        if (Node.Lamp.Get() != Target) continue;
        if (MeadowLit.Contains(Sites[Index].Beacon)) return LOCTEXT("RetryMeadowSave", "E   Retry checkpoint");
        return IsMeadowEncounterCleared(Index) ? LOCTEXT("UseLamp", "E   Rekindle with the Old Lamp")
            : LOCTEXT("BeaconLocked", "The encounter bars this beacon");
    }
    return FText::GetEmpty();
}

void AAelorOpeningController::UseMeadowTarget(AAelorOpeningLandmark& Target)
{
    if (MeadowPillar.Get() == &Target)
    {
        if (!bMeadowPillarUnlocked || Director()->IsPending()) return;
        if (!WriteMeadowCheckpoint())
        {
            SetFeedback(LOCTEXT("PillarSaveError", "Checkpoint unavailable. Try crossing again."), 4.f);
            return;
        }
        bMeadowRiversideTravel = true;
        if (!Director()->StreamToChapter(GetWorld(), UChapterDirectorSubsystem::RiversideId)) ShowArrivalFailure();
        return;
    }

    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        auto& Node = MeadowEncounters[Index];
        const auto& Site = Sites[Index];
        if (Node.Reward.Get() == &Target)
        {
            if (MeadowClaimed.Contains(Site.Reward)) return;
            if (!State.Inventory.TryAdd(FAelorInventory::HealingDraught, 1))
            {
                SetFeedback(LOCTEXT("MeadowPackFull", "Pack full. The draught stays here."), 3.f);
                return;
            }
            MeadowClaimed.Add(Site.Reward);
            Target.Destroy();
            Node.Reward.Reset();
            bMeadowCheckpointWritten = WriteMeadowCheckpoint();
            SetFeedback(LOCTEXT("MeadowLoot", "Healing draught acquired."), 3.f);
            return;
        }
        if (Node.Lamp.Get() != &Target) continue;
        if (!IsMeadowEncounterCleared(Index) || State.Inventory.Count(FAelorInventory::OldLamp) == 0)
        {
            SetFeedback(LOCTEXT("Locked", "The beacon needs the Old Lamp and a clear road."), 3.f);
            return;
        }
        const bool bFirstLighting = !MeadowLit.Contains(Site.Beacon);
        if (bFirstLighting)
        {
            MeadowLit.Add(Site.Beacon);
            State.XP += LampXP;
            Node.Lamp->SetLit(true, true);
            UE_LOG(LogTemp, Display, TEXT("Aelor: beacon_id=%s progress=%d/3 xp=%d"),
                *Site.Beacon.ToString(), MeadowLit.Num(), State.XP);
        }
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
        SetFeedback(!bMeadowCheckpointWritten ? LOCTEXT("MeadowSaveError", "The beacon is lit. Try saving again here.")
            : MeadowLit.Num() == BeaconTotal ? LOCTEXT("PillarOpen", "The three lights have opened the Riverside pillar.")
            : LOCTEXT("MeadowSaved", "Beacon rekindled. Checkpoint saved."), 4.f);
        UpdateFocus();
        if (Index == 0 && bFirstLighting && bMeadowCheckpointWritten) StartSlopeRekindle(*Node.Lamp.Get());
        return;
    }
}

bool AAelorOpeningController::StartSlopeRekindle(AAelorMeadowBeacon& Beacon)
{
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero || bSlopeRekindling) return false;
    const FVector Flame = Beacon.GetActorLocation() + FVector(0, 0, 65);
    const FVector HeroUpper = Hero->GetActorLocation() + FVector(0, 0, 45);
    const FVector Axis = (Flame - HeroUpper).GetSafeNormal2D();
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Axis);
    SlopeCameraAim = FMath::Lerp(HeroUpper, Flame, .54);
    SlopeCameraEndAim = FMath::Lerp(HeroUpper, Flame, .74);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlopeRekindleCamera), false, Hero);
    Params.AddIgnoredActor(&Beacon);
    const auto CameraBlocked = [&](const FVector& Start, const FVector& End)
    {
        return GetWorld()->SweepTestByChannel(Start, End, FQuat::Identity,
            ECC_Camera, FCollisionShape::MakeSphere(14.f), Params);
    };
    bool bFrameClear = false;
    for (const double Direction : {1., -1.})
    {
        SlopeCameraStart = SlopeCameraAim + Side * (Direction * 310.) - Axis * 65. + FVector(0, 0, 52);
        SlopeCameraEnd = SlopeCameraEndAim + Side * (Direction * 225.) - Axis * 28. + FVector(0, 0, 35);
        bFrameClear = !CameraBlocked(SlopeCameraAim, SlopeCameraStart) &&
            !CameraBlocked(SlopeCameraEndAim, SlopeCameraEnd) && !CameraBlocked(SlopeCameraStart, SlopeCameraEnd);
        if (bFrameClear) break;
    }
    if (!bFrameClear) return false;

    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Beacon.GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Camera = GetWorld()->SpawnActor<ACameraActor>(SlopeCameraStart,
        (SlopeCameraAim - SlopeCameraStart).Rotation(), Spawn);
    if (!Camera) return false;
    Camera->GetCameraComponent()->SetFieldOfView(49.f);
    Camera->GetCameraComponent()->bConstrainAspectRatio = false;
    SlopeCamera = Camera;
    SlopeShotElapsed = 0.f;
    bSlopeRekindling = true;
    Hero->CancelStrike();
    Hero->CancelDraught();
    Hero->CancelBow();
    Hero->StopJumping();
    Hero->ConsumeMovementInputVector();
    Hero->GetCharacterMovement()->StopMovementImmediately();
    FlushPressedKeys();
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    SlopeOverlay = CreateWidget<UAelorSlopeRekindleOverlay>(this, UAelorSlopeRekindleOverlay::StaticClass());
    if (SlopeOverlay) SlopeOverlay->AddToViewport(5);
    SetViewTarget(Camera);
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle started"));
    return true;
}

void AAelorOpeningController::TickSlopeRekindle(float DeltaTime)
{
    constexpr float ShotDuration = 4.f;
    auto* Camera = SlopeCamera.Get();
    SlopeShotElapsed += DeltaTime;
    if (!Camera || SlopeShotElapsed >= ShotDuration)
    {
        FinishSlopeRekindle(true);
        return;
    }
    const float T = FMath::SmoothStep(0.f, ShotDuration, SlopeShotElapsed);
    const FVector Position = FMath::Lerp(SlopeCameraStart, SlopeCameraEnd, T);
    const FVector Aim = FMath::Lerp(SlopeCameraAim, SlopeCameraEndAim, T);
    Camera->SetActorLocationAndRotation(Position, (Aim - Position).Rotation());
}

void AAelorOpeningController::FinishSlopeRekindle(bool bRestoreControl)
{
    if (!bSlopeRekindling) return;
    bSlopeRekindling = false;
    if (SlopeOverlay) SlopeOverlay->RemoveFromParent();
    SlopeOverlay = nullptr;
    if (bRestoreControl)
    {
        if (GetPawn()) SetViewTarget(GetPawn());
        if (HUD && Mode == EMode::Playing) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
        if (Mode == EMode::Playing) BindGameInput();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle handback elapsed=%.2f"), SlopeShotElapsed);
    }
    if (auto* Camera = SlopeCamera.Get()) Camera->Destroy();
    SlopeCamera.Reset();
}

void AAelorOpeningController::UpdateMeadowPillar()
{
    if (auto* Pillar = Cast<AAelorMeadowBeacon>(MeadowPillar.Get()))
    {
        const bool bOpen = bMeadowPillarUnlocked;
        Pillar->SetActorHiddenInGame(!bOpen);
        Pillar->SetLit(bOpen, false);
    }
}

bool AAelorOpeningController::WriteMeadowCheckpoint()
{
    if (!IsMeadow() || MeadowDefeated.IsEmpty()) return false;
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::MeadowId;
    Save->CheckpointId = UChapterDirectorSubsystem::MeadowId;
    for (const auto& Site : Sites)
        if (MeadowLit.Contains(Site.Beacon)) Save->CheckpointId = Site.Checkpoint;
    Save->Progress = State;
    Save->DefeatedIds = MeadowDefeated;
    Save->LitBeaconIds = MeadowLit;
    Save->MeadowRewardClaims = MeadowClaimed;
    const bool bSaved = UGameplayStatics::SaveGameToSlot(Save, MeadowSlot, 0);
    bMeadowRunHasCheckpoint |= bSaved;
    if (bSaved && MeadowLit.Num() == BeaconTotal && !bMeadowPillarUnlocked)
    {
        bMeadowPillarUnlocked = true;
        UpdateMeadowPillar();
    }
    return bSaved;
}

bool AAelorOpeningController::ReadMeadowCheckpoint(FOpeningState& Out, TSet<FName>& Defeated, TSet<FName>& Lit,
    TSet<FName>& Claimed, FName& Anchor) const
{
    const auto* Save = Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromSlot(MeadowSlot, 0));
    FOpeningState Progress;
    if (!Save || Save->ChapterId != UChapterDirectorSubsystem::MeadowId || !Save->ResolveProgress(2, Progress) ||
        Progress.Inventory.Count(FAelorInventory::OldLamp) != 1 || !Progress.Inventory.HasSwordEquipped())
        return false;

    Anchor = UChapterDirectorSubsystem::MeadowId;
    for (const FName Member : SlopeIds)
        if (Save->DefeatedIds.Contains(Member)) Defeated.Add(Member);
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        const auto& Site = Sites[Index];
        if (!Save->DefeatedIds.Contains(Site.Enemy)) continue;
        Defeated.Add(Site.Enemy);
        if (!Site.Reward.IsNone() && Save->MeadowRewardClaims.Contains(Site.Reward)) Claimed.Add(Site.Reward);
        if (Save->LitBeaconIds.Contains(Site.Beacon))
        {
            Lit.Add(Site.Beacon);
            Anchor = Site.Checkpoint;
        }
    }
    if (Save->CheckpointId != Anchor || Defeated.Num() != Save->DefeatedIds.Num() ||
        Lit.Num() != Save->LitBeaconIds.Num() || Claimed.Num() != Save->MeadowRewardClaims.Num())
        return false;
    Out = MoveTemp(Progress);
    return true;
}

void AAelorOpeningController::ReloadMeadowCheckpoint()
{
    if (!IsMeadow() || Mode != EMode::Playing || Director()->IsPending() || !MeadowLevel.IsValid()) return;
    FOpeningState Progress;
    TSet<FName> Defeated, Lit, Claimed;
    FName Anchor;
    const bool bRead = (State.CurrentHealth > 0 || bMeadowRunHasCheckpoint) && ReadMeadowCheckpoint(Progress, Defeated, Lit, Claimed, Anchor);
    if (!bRead && State.CurrentHealth > 0)
    {
        SetFeedback(LOCTEXT("NoMeadowSave", "No readable Meadow checkpoint."), 3.f);
        return;
    }
    const auto* Point = bRead && Anchor != UChapterDirectorSubsystem::MeadowId
        ? OneTagged<APlayerStart>(*MeadowLevel.Get(), Anchor) : MeadowArrival.Get();
    if (!Point) return;
    if (!bRead)
    {
        Progress = MeadowEntryProgress;
        Defeated.Reset();
        Lit.Reset();
        Claimed.Reset();
    }
    Progress.CurrentHealth = Progress.MaxHealth;
    FinishSlopeRekindle(true);
    if (!RestoreMeadow(Progress, *Point, Defeated, Lit, Claimed)) return;
    bMeadowCheckpointWritten = bMeadowRunHasCheckpoint = bRead;
    SetFeedback(LOCTEXT("MeadowRestored", "Meadow checkpoint restored."), 4.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow restored beacons=%d/3 xp=%d"), MeadowLit.Num(), State.XP);
}

bool AAelorOpeningController::RestoreMeadow(const FOpeningState& Progress, const APlayerStart& Start,
    const TSet<FName>& Defeated, const TSet<FName>& Lit, const TSet<FName>& Claimed)
{
    TArray<TWeakObjectPtr<AAelorMeadowGuard>> RestoredSquad;
    const auto* SlopeSite = MeadowEncounters.IsValidIndex(0) ? MeadowEncounters[0].GuardSite.Get() : nullptr;
    const bool bSlopeReady = Lit.Contains(Sites[0].Beacon) ||
        (SlopeSite && SpawnSlopeSquad(*SlopeSite, Defeated, RestoredSquad));
    if (!bSlopeReady || !SpawnAt(Start, Progress, nullptr, nullptr))
    {
        for (const auto& Member : RestoredSquad) if (auto* Guard = Member.Get()) Guard->Retire();
        return false;
    }
    MeadowDefeated = Defeated;
    MeadowAttackOwners.Reset();
    MeadowPlayerRecoveryUntil = 0.;
    MeadowLit = Lit;
    MeadowClaimed = Claimed;
    bMeadowPillarUnlocked = Lit.Num() == BeaconTotal;
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        auto& Node = MeadowEncounters[Index];
        if (auto* Enemy = Node.Enemy.Get()) Enemy->Retire();
        if (auto* Reward = Node.Reward.Get()) Reward->Destroy();
        Node.Enemy.Reset();
        for (const auto& Member : Node.Squad) if (auto* Guard = Member.Get()) Guard->Retire();
        Node.Squad.Reset();
        Node.Reward.Reset();
        Node.IntroEnds = 0.;
        if (Index == 0) Node.Squad = MoveTemp(RestoredSquad);
        else if (Defeated.Contains(Sites[Index].Enemy)) SpawnMeadowReward(Index);
        else if (auto* Site = Node.GuardSite.Get()) Node.Enemy = SpawnMeadowEnemy(*Site, Index);
        if (auto* Lamp = Node.Lamp.Get()) Lamp->SetLit(Lit.Contains(Sites[Index].Beacon), false);
    }
    UpdateMeadowPillar();
    ArrivalChapter = UChapterDirectorSubsystem::MeadowId;
    ArrivalProgress = Progress;
    CompleteArrival(false);
    return true;
}

#undef LOCTEXT_NAMESPACE
