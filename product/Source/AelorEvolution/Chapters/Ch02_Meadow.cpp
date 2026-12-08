#include "Chapters/Ch02_Meadow.h"
#include "Core/AelorControls.h"
#include "Camera/PlayerCameraManager.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Chapters/MeadowWyvern.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Core/ChapterArrivalAssets.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StreamableManager.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UI/AelorOpeningUI.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorMeadow"
namespace
{
const FName ArrivalRestClaim(TEXT("Meadow_ArrivalRest"));
const FString MeadowSlot(TEXT("Aelor_Meadow_Diagnostic_v1"));
struct FMeadowSite
{
    FName Beacon, Enemy, Checkpoint, Nav, Reward;
    FText Title, Clear;
    int32 DefeatXP;
    int32 BeaconXP;
    const TCHAR* RewardItem = nullptr;
};

const FMeadowSite Sites[] = {
    {TEXT("Meadow_Beacon01"), TEXT("Meadow_Sentry01"), TEXT("Meadow_Beacon01_Checkpoint"), TEXT("Meadow_CampNav01"),
        TEXT("Meadow_SlopeReward"), LOCTEXT("Slope", "Slope Beacon"), LOCTEXT("ClearSlope", "Clear the slope camp"),
        3600, 2050, TEXT("HealingDraught")},
    {TEXT("Meadow_StoneBridgeBeacon"), TEXT("Meadow_StoneBridgeCaptain"), TEXT("Meadow_StoneBridgeCheckpoint"),
        TEXT("Meadow_StoneBridgeNav"), TEXT("Meadow_CaptainReward"), LOCTEXT("Bridge", "Stone Bridge Beacon"),
        LOCTEXT("ClearBridge", "Defeat the Stone Bridge Captain"), 4700, 3100, TEXT("CaptainBow")},
    {TEXT("Meadow_RuinsBeacon"), TEXT("Meadow_CorruptedGuardian"), TEXT("Meadow_RuinsCheckpoint"),
        TEXT("Meadow_RuinsNav"), TEXT("Meadow_GuardianReward"), LOCTEXT("Ruins", "Ruins Beacon"),
        LOCTEXT("ClearRuins", "Defeat the Corrupted Guardian"), 6700, 4500, TEXT("RuinsWard")}
};
const FName SlopeIds[] = {Sites[0].Enemy, TEXT("Meadow_SlopeHound"),
    TEXT("Meadow_SlopeShield"), TEXT("Meadow_SlopeArcher")};
const FName RuinsIds[] = {TEXT("Meadow_RuinsHound"), TEXT("Meadow_RuinsShield"), TEXT("Meadow_RuinsArcher")};
const FName RuinsHomes[] = {TEXT("Meadow_RuinsHoundHome"), TEXT("Meadow_RuinsShieldHome"),
    TEXT("Meadow_RuinsArcherHome")};
const FName RuinsApproachTag(TEXT("Meadow_RuinsApproach"));
bool HasForestRecovery(const TSet<FName>& Defeated, const TSet<FName>& Lit)
{
    if (!Lit.Contains(Sites[1].Beacon) || Lit.Contains(Sites[2].Beacon)) return false;
    for (const FName Id : RuinsIds)
        if (!Defeated.Contains(Id)) return false;
    return true;
}

constexpr float CampAlertRadius = 1500.f;
constexpr int32 WyvernXP = 2100;
constexpr int32 RuinsPatrolMemberXP = 1400;
constexpr int32 BeaconTotal = UE_ARRAY_COUNT(Sites);
const FName PillarId(TEXT("Meadow_RiversidePillar"));
const FName WyvernId(TEXT("Meadow_StoneBridgeWyvern"));
const FName WindGapTag(TEXT("Meadow_StoneBridgeWindGap"));
constexpr TCHAR GuardianDebrisPath[] = TEXT("/Game/Effects/FallingPebbles/Niagara/NS_Pebbles.NS_Pebbles");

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

const AActor* FindMeadowRecoveryPoint(ULevel& Level, FName Anchor, const APlayerStart* Arrival)
{
    if (Anchor == UChapterDirectorSubsystem::MeadowId) return Arrival;
    if (Anchor == RuinsApproachTag) return OneTagged<ATargetPoint>(Level, Anchor);
    return OneTagged<APlayerStart>(Level, Anchor);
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
    bMeadowEntrySeeded = true;
    bMeadowRunHasCheckpoint = false;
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

bool AAelorOpeningController::IsMeadow() const { return ActiveChapter == UChapterDirectorSubsystem::MeadowId; }

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareChapter(
    FName ChapterId, ULevel* Level, const APlayerStart& Start)
{
    if (!Level) return EArrivalResult::Rejected;
    ArrivalChapter = ChapterId;
    if (ChapterId == UChapterDirectorSubsystem::MeadowId) return PrepareMeadow(Level, Start);
    if (ChapterId == UChapterDirectorSubsystem::RiversideId) return PrepareRiverside(Level, Start);
    if (ChapterId != UChapterDirectorSubsystem::VillageId) return EArrivalResult::Rejected;
    if (!bContinueRequested && !bReturnToVillage) ArrivalProgress = FOpeningState{};
    return PrepareVillage(Level, Start) ? EArrivalResult::Ready : EArrivalResult::Rejected;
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

    const bool bResume = bContinueRequested && !bArrivalDiagnostic;
    const bool bEarnedEntry = !bArrivalDiagnostic && !bResume &&
        ActiveChapter == UChapterDirectorSubsystem::VillageId && State.bVillagePortalRestored && CanUseVillagePortal(State);
    FOpeningState Entry = bEarnedEntry ? State : MeadowSeed();
    TSet<FName> Defeated, Lit, Claimed;
    const AActor* Anchor = &Start;
    if (bResume)
    {
        const auto* Save = PendingCampaignArrival(Entry);
        FName RecoveryAnchor;
        if (!Save || Save->ChapterId != UChapterDirectorSubsystem::MeadowId ||
            !DecodeMeadowHistory(*Save, Route.Num(), &RecoveryAnchor)) return EArrivalResult::Rejected;
        Defeated = Save->DefeatedIds;
        Lit = Save->LitBeaconIds;
        Claimed = Save->MeadowRewardClaims;
        Anchor = FindMeadowRecoveryPoint(*Level, RecoveryAnchor, &Start);
        if (!Anchor) return EArrivalResult::Rejected;
    }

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
        if (auto* Lamp = Node.Lamp.Get())
        {
            Lamp->Tags.Add(Site.Beacon);
            Lamp->SetLit(Lit.Contains(Site.Beacon), false);
        }
        const bool bNeedCaptain = Index == 1 && !Defeated.Contains(Site.Enemy);
        if (bNeedCaptain) Node.Enemy = SpawnMeadowEnemy(*Node.GuardSite.Get(), Index);
        if (!Node.Lamp.IsValid() ||
            (Index == 0 && !Lit.Contains(Site.Beacon) && !SpawnMeadowSquad(*Node.GuardSite.Get(), false, Defeated, Node.Squad)) ||
            (bNeedCaptain && !Node.Enemy.IsValid()))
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
    auto CommitEntry = [&]
    {
        if (!bEarnedEntry) return true;
        auto* Save = NewObject<UAelorOpeningSave>();
        Save->Version = UAelorOpeningSave::CurrentVersion;
        Save->ChapterId = Save->CheckpointId = UChapterDirectorSubsystem::MeadowId;
        Save->Progress = Entry;
        Save->bMeadowCampaignEligible = true;
        return WriteCampaignJournal(*Save);
    };
    if (!SpawnAt(*Anchor, Entry, Route[0].Lamp.Get(), nullptr, CommitEntry))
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
    BridgeWindGap = OneTagged<ATargetPoint>(*Level, WindGapTag);
    MeadowPillar = NewPillar;
    MeadowDefeated = MoveTemp(Defeated);
    MeadowLit = MoveTemp(Lit);
    MeadowClaimed = MoveTemp(Claimed);
    bMeadowPillarUnlocked = MeadowLit.Num() == BeaconTotal;
    UpdateMeadowPillar();
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
        if (MeadowDefeated.Contains(Sites[Index].Enemy)) SpawnMeadowReward(Index);
    MeadowEntryProgress = Entry;
    bMeadowEntrySeeded = !bEarnedEntry && !bResume;
    bMeadowRunHasCheckpoint = bMeadowCheckpointWritten = !bMeadowEntrySeeded;
    Isha.Reset();
    Chest.Reset();
    ArrivalProgress = Entry;
    bContinueRequested = false;
    return EArrivalResult::Ready;
}

bool AAelorOpeningController::SpawnMeadowSquad(const AActor& Site, bool bRuins, const TSet<FName>& Defeated,
    TArray<TWeakObjectPtr<AAelorMeadowGuard>>& Squad)
{
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) return false;

    const FVector Offsets[] = {FVector::ZeroVector, FVector(-270, -260, 0),
        FVector(165, 315, 0), FVector(-470, 480, 0)};
    const EMeadowTacticalRole Roles[] = {EMeadowTacticalRole::Sentry, EMeadowTacticalRole::Hound,
        EMeadowTacticalRole::Shield, EMeadowTacticalRole::Archer};
    const FVector RuinsOffsets[] = {FVector(640, -295, 0), FVector(400, 175, 0), FVector(550, 500, 0)};
    const TArrayView<const FName> Ids = bRuins ? MakeArrayView(RuinsIds) : MakeArrayView(SlopeIds);
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Site.GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Spawn.bDeferConstruction = true;
    for (int32 Member = 0; Member < Ids.Num(); ++Member)
    {
        const FName Id = Ids[Member];
        if (Defeated.Contains(Id)) continue;
        const EMeadowTacticalRole MemberRole = Roles[Member + (bRuins ? 1 : 0)];
        FNavLocation Floor;
        const auto* SavedHome = bRuins ? OneTagged<ATargetPoint>(*Site.GetLevel(), RuinsHomes[Member]) : nullptr;
        const FVector Desired = SavedHome ? SavedHome->GetActorLocation() :
            Site.GetActorLocation() + Site.GetActorRotation().RotateVector(bRuins ? RuinsOffsets[Member] : Offsets[Member]);
        if (!Nav->ProjectPointToNavigation(Desired, Floor, bRuins ? FVector(260, 260, 420) : FVector(180, 180, 420)))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Meadow squad nav rejected id=%s at %s"),
                *Id.ToString(), *Desired.ToCompactString());
            return false;
        }
        const float HalfHeight = MemberRole == EMeadowTacticalRole::Hound ? 52.f : 100.f;
        const FVector Location = Floor.Location + FVector(0, 0, HalfHeight + 3.f);
        const float Radius = MemberRole == EMeadowTacticalRole::Hound ? 49.f : 43.f;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowSquadSpawn), false, &Site);
        if (!bRuins && MeadowEncounters.IsValidIndex(0))
        {
            // Restore stages the replacement squad before swapping out the old pawn.
            Query.AddIgnoredActor(GetPawn());
            for (const auto& Previous : MeadowEncounters[0].Squad)
                if (const auto* PriorGuard = Previous.Get()) Query.AddIgnoredActor(PriorGuard);
        }
        if (GetWorld()->OverlapBlockingTestByProfile(Location, FQuat::Identity, TEXT("Pawn"),
            FCollisionShape::MakeCapsule(Radius, HalfHeight), Query))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Meadow squad capsule rejected id=%s at %s"),
                *Id.ToString(), *Location.ToCompactString());
            return false;
        }
        const FTransform Pose(SavedHome ? SavedHome->GetActorRotation() : Site.GetActorRotation(), Location);
        auto* Guard = GetWorld()->SpawnActor<AAelorMeadowGuard>(AAelorMeadowGuard::StaticClass(), Pose, Spawn);
        if (!Guard) return false;
        Guard->Role = MemberRole;
        Guard->MeadowId = Id;
        if (!bRuins)
        {
            // Preserve both token slots while giving the player a punish window between attacks.
            constexpr float ExtraInterval[] = {1.40f, 1.55f, 1.55f, 2.35f};
            constexpr float ExtraRecovery[] = {.47f, .55f, .55f, 0.f};
            Guard->AdditionalAttackInterval = ExtraInterval[Member];
            Guard->AdditionalAttackRecovery = ExtraRecovery[Member];
        }
        Guard->Tags.Add(Id);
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
    FinishMeadowCinematic(true);
    bSlopeRekindlePending = bFinalRekindlePending = false;
    ResetBridgeEncounter(true);
    ResetRuinsEncounter();
    bRuinsAmbushSeen = false;
    MeadowBossRevealsSeen.Reset();
    BridgeWindGap.Reset();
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
    if (auto* Rest = MeadowArrivalRest.Get()) Rest->Destroy();
    MeadowArrivalRest.Reset();
    bMeadowRunHasCheckpoint = bMeadowCheckpointWritten = bMeadowRiversideTravel = false;
    bMeadowEntrySeeded = true;
#if WITH_EDITOR
    bMeadowDraughtSeeded = false;
#endif
}

int32 AAelorOpeningController::MeadowRouteIndex() const
{
    if (bSlopeRekindlePending && !bMeadowCheckpointWritten) return 0;
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
        if (!MeadowLit.Contains(Sites[Index].Beacon)) return Index;
    return INDEX_NONE;
}

bool AAelorOpeningController::MeadowCombatNearby(const APawn& Hero) const
{
    if (!IsMeadow()) return false;
    const auto* Target = Cast<AAelorMeadowGuard>(MeadowObjective());
    return !MeadowAttackOwners.IsEmpty() ||
        (BridgeWyvern.IsValid() && !BridgeWyvern->IsDefeated() && FVector::DistSquared2D(
            Hero.GetActorLocation(), BridgeWyvern->GetActorLocation()) < FMath::Square(1800.)) ||
        (Target && FVector::DistSquared2D(Hero.GetActorLocation(), Target->GetActorLocation()) < FMath::Square(1800.));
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
    if (Index == 1 && NeedsBridgeWyvern()) return BridgeWyvern.Get() == &Candidate;
    if (Index == 0 || (Index == 2 && NeedsRuinsAmbush()))
        return (Index == 0 || bRuinsSquadActive) &&
            Node.Squad.ContainsByPredicate([&](const auto& Member) { return Member.Get() == &Candidate; });
    return Node.Enemy.Get() == &Candidate;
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
    if (!IsRouteGuardActive(Guard) || (!HoldsMeadowAttack(Guard) && !MeadowAttackBudgetAvailable())) return false;
    MeadowAttackOwners.Add(&Guard);
    if (Guard.IsOutpostGuard())
    {
        if (RidgeGuard.Get() == &Guard) bRidgeEngaged = true;
        else bOutpostEngaged = true;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow attack token granted id=%s count=%d"),
        *(Guard.IsOutpostGuard() ? Guard.OutpostId : Guard.MeadowId).ToString(), MeadowAttackOwners.Num());
    return true;
}

void AAelorOpeningController::ReleaseMeadowAttack(AAelorMeadowGuard& Guard)
{
    if (MeadowAttackOwners.Remove(&Guard) != 0)
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow attack token released id=%s count=%d"),
            *(Guard.IsOutpostGuard() ? Guard.OutpostId : Guard.MeadowId).ToString(), MeadowAttackOwners.Num());
}

void AAelorOpeningController::AlertMeadowCamp(const AAelorMeadowGuard& Source, const FVector& KnownPosition)
{
    const int32 Index = MeadowRouteIndex();
    if (!IsRouteGuardActive(Source)) return;
    const auto Alert = [&](const AAelorMeadowGuard* Ally)
    {
        if (!Ally || Ally == &Source || Ally->IsDefeated() ||
            FVector::DistSquared(Ally->GetActorLocation(), Source.GetActorLocation()) > FMath::Square(CampAlertRadius))
            return;
        if (auto* Brain = Cast<AAelorMeadowGuardBrain>(Ally->GetController())) Brain->ReceiveCampAlert(KnownPosition);
    };
    if (Source.IsOutpostGuard())
    {
        if (OutpostGuards.FindRef(Source.OutpostId).Get() != &Source) return;
        for (const auto& Member : OutpostGuards) Alert(Member.Value.Get());
    }
    else if (Index == 0 || Index == 2)
        for (const auto& Member : MeadowEncounters[Index].Squad) Alert(Member.Get());
}

void AAelorOpeningController::OnMeadowGuardDefeated(AAelorMeadowGuard& Defeated)
{
    if (!IsMeadowGuardActive(Defeated) || !Defeated.IsDefeated()) return;
    const int32 Index = MeadowRouteIndex();
    MeadowDefeated.Add(Defeated.MeadowId);
    const bool bWyvern = Defeated.MeadowId == WyvernId;
    const bool bRuinsPatrol = Index == 2 && Defeated.MeadowId != Sites[2].Enemy;
    const int32 XP = bWyvern ? WyvernXP : bRuinsPatrol ? RuinsPatrolMemberXP :
        Index == 0 ? Sites[0].DefeatXP / UE_ARRAY_COUNT(SlopeIds) : Sites[Index].DefeatXP;
    AwardExperience(XP);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow defeat id=%s award=%d xp=%d level=%d"),
        *Defeated.MeadowId.ToString(), XP, State.XP, State.Level);
    if (bWyvern)
    {
        bBridgeVictoryPending = true;
        NextBridgeAttempt = 0.;
        TickBridgeApproach();
        return;
    }
    if (bRuinsPatrol)
    {
        const bool bCleared = !NeedsRuinsAmbush();
        if (bCleared)
        {
            bRuinsVictoryPending = true;
            NextRuinsCheckpointAttempt = 0.;
            RetryRuinsPatrolCheckpoint();
        }
        else SetFeedback(LOCTEXT("ForestMemberDown", "An ambusher fell."), 3.f);
        return;
    }
    const bool bCleared = IsMeadowEncounterCleared(Index);
    if (bCleared)
    {
        SpawnMeadowReward(Index);
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
    }
    if (bCleared) SetFeedback(LOCTEXT("MeadowVictory", "The beacon is open."), 4.f);
}

void AAelorOpeningController::SpawnMeadowReward(int32 Index)
{
    auto& Node = MeadowEncounters[Index];
    const FName RewardId = Sites[Index].Reward;
    if (RewardId.IsNone() || !MeadowLevel.IsValid() || !IsMeadowEncounterCleared(Index)) return;
    const AActor* Site = OneTagged<ATargetPoint>(*MeadowLevel.Get(), RewardId);
    if (MeadowClaimed.Contains(RewardId) || Node.Reward.IsValid()) return;
    // Older Meadow maps already place a safe recovery point apart from the Slope lamp.
    const bool bUseSlopeCheckpoint = !Site && Index == 0;
    if (bUseSlopeCheckpoint) Site = OneTagged<APlayerStart>(*MeadowLevel.Get(), Sites[0].Checkpoint);
    if (!Site) return;
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = MeadowLevel.Get();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    FVector Position = Site->GetActorLocation();
    if (bUseSlopeCheckpoint)
    {
        // Keep the pickup out of the recovery capsule and confirm the ground underneath it.
        const FVector Side = Site->GetActorRightVector() * 225.;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SlopeRewardGround), false, Site);
        for (const FVector& Candidate : {Position + Side, Position - Side, Position})
        {
            FHitResult Ground;
            if (!GetWorld()->LineTraceSingleByChannel(Ground, Candidate + FVector(0, 0, 75),
                Candidate - FVector(0, 0, 225), ECC_WorldStatic, Query) || Ground.ImpactNormal.Z < .7)
                continue;
            if (Node.Lamp.IsValid() && FVector::Dist2D(Ground.ImpactPoint, Node.Lamp->GetActorLocation()) < 200.)
                continue;
            Position = Ground.ImpactPoint;
            break;
        }
    }
    auto* Reward = GetWorld()->SpawnActor<AAelorMeadowBeacon>(Position, Site->GetActorRotation(), Spawn);
    if (!Reward) return;
    Reward->Tags.Add(RewardId);
    Reward->ConfigureReward(FName(Sites[Index].RewardItem));
    Node.Reward = Reward;
}

void AAelorOpeningController::TickMeadow()
{
    const int32 Index = MeadowRouteIndex();
    if (Index <= 0 || !GetPawn()) return;
    if (Index == 1 && NeedsBridgeWyvern())
    {
        TickBridgeApproach();
        return;
    }
    if (Index == 2 && NeedsRuinsAmbush())
    {
        TickRuinsApproach();
        return;
    }
    if (Index == 2 && bRuinsVictoryPending)
    {
        RetryRuinsPatrolCheckpoint();
        return;
    }
    auto& Node = MeadowEncounters[Index];
    if (Index == 2 && !Node.Enemy.IsValid() && !IsMeadowEncounterCleared(Index) && Node.GuardSite.IsValid())
    {
        const double Now = GetWorld()->GetTimeSeconds();
        if (Now < NextRuinsSpawnAttempt ||
            FVector::DistSquared2D(Node.GuardSite->GetActorLocation(), GetPawn()->GetActorLocation()) > FMath::Square(1320.))
            return;
        NextRuinsSpawnAttempt = Now + 1.;
        Node.Enemy = SpawnMeadowEnemy(*Node.GuardSite.Get(), Index);
    }
    auto* Boss = Cast<AAelorStoneBridgeCaptain>(Node.Enemy.Get());
    if (!Boss || Boss->IsDefeated() || Boss->IsReady()) return;
    const FVector Offset = Boss->GetActorLocation() - GetPawn()->GetActorLocation();
    if (Offset.SizeSquared2D() > FMath::Square(870.) || FMath::Abs(Offset.Z) > 250. || !LineOfSightTo(Boss))
        return;
    if (MeadowBossRevealsSeen.Contains(Boss->MeadowId)) Boss->ArmAfterIntro();
    else if (!StartMeadowBossReveal(*Boss))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: CG04 framing unavailable id=%s"), *Boss->MeadowId.ToString());
        Boss->ArmAfterIntro();
    }
}

int32 AAelorOpeningController::RuinsPatrolRemaining() const
{
    int32 Count = 0;
    for (const FName Id : RuinsIds) Count += !MeadowDefeated.Contains(Id);
    return Count;
}
bool AAelorOpeningController::NeedsRuinsAmbush() const
{
    return !MeadowDefeated.Contains(Sites[2].Enemy) && RuinsPatrolRemaining() > 0;
}
void AAelorOpeningController::RetryRuinsPatrolCheckpoint()
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < NextRuinsCheckpointAttempt) return;
    const bool bFirstAttempt = NextRuinsCheckpointAttempt == 0.;
    bMeadowCheckpointWritten = WriteMeadowCheckpoint();
    bRuinsVictoryPending = !bMeadowCheckpointWritten;
    NextRuinsCheckpointAttempt = bRuinsVictoryPending ? Now + 3. : 0.;
    if (bFirstAttempt || bMeadowCheckpointWritten)
        UE_LOG(LogTemp, Display, TEXT("Aelor: Forest Edge patrol checkpoint saved=%d xp=%d"),
            bMeadowCheckpointWritten, State.XP);
    SetFeedback(bRuinsVictoryPending
        ? LOCTEXT("ForestSaveRetry", "Checkpoint could not be written. Earlier save kept. Retrying here…")
        : LOCTEXT("ForestCleared", "Forest patrol defeated. Checkpoint saved."), 4.f);
}
AActor* AAelorOpeningController::RuinsApproach() const
{
    if (!MeadowLevel.IsValid()) return nullptr;
    auto& Level = *MeadowLevel.Get();
    if (auto* Clue = OneTagged<ATargetPoint>(Level, RuinsApproachTag)) return Clue;
    return OneTagged<APlayerStart>(Level, Sites[2].Checkpoint);
}

void AAelorOpeningController::ResetRuinsEncounter()
{
    RuinsAmbushStarts = RuinsAttackAfter = NextRuinsSpawnAttempt = 0.;
    NextRuinsCheckpointAttempt = 0.;
    bRuinsVictoryPending = bRuinsAmbushShot = bRuinsClueSeen = bRuinsLampScouted = bRuinsSquadActive = false;
    RuinsDebrisAssets.Reset();
}

bool AAelorOpeningController::CanBeginMeadowGuardAttack(const AAelorMeadowGuard& Guard) const
{
    return MeadowRouteIndex() != 2 || !bRuinsSquadActive ||
        Guard.MeadowId == Sites[2].Enemy || GetWorld()->GetTimeSeconds() >= RuinsAttackAfter;
}

void AAelorOpeningController::TryRevealRuins()
{
    if (!IsPlaying() || !IsMeadow() || State.CurrentHealth <= 0 ||
        State.Inventory.Count(FAelorInventory::OldLamp) == 0) return;
    const auto* Clue = RuinsApproach();
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (MeadowRouteIndex() != 2 || !NeedsRuinsAmbush() || bRuinsSquadActive || bRuinsLampScouted || !Clue || !Hero ||
        FVector::DistSquared2D(Hero->GetActorLocation(), Clue->GetActorLocation()) > FMath::Square(1000.) ||
        FMath::Abs(Hero->GetActorLocation().Z - Clue->GetActorLocation().Z) > 350.)
    {
        SetFeedback(LOCTEXT("LampNoTraces", "The Old Lamp finds no hidden traces here."), 2.f);
        return;
    }
    RuinsAmbushStarts = GetWorld()->GetTimeSeconds();
    bRuinsClueSeen = bRuinsLampScouted = true;
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime))
        UGameplayStatics::PlaySoundAtLocation(this, Sound, Hero->GetActorLocation(), .8f);
    TickRuinsApproach();
    auto* Light = NewObject<UPointLightComponent>(Hero);
    Light->SetupAttachment(Hero->GetRootComponent());
    Light->SetRelativeLocation(FVector(0, 0, 55));
    Light->SetLightColor(FLinearColor(1.f, .59f, .24f));
    Light->SetAttenuationRadius(430.f);
    Light->SetIntensity(7200.f);
    Light->SetCastShadows(false);
    Light->RegisterComponent();
    FTimerHandle Fade;
    GetWorldTimerManager().SetTimer(Fade, FTimerDelegate::CreateWeakLambda(Light, [Light]
    {
        Light->DestroyComponent();
    }), .52f, false);
}

void AAelorOpeningController::TickRuinsApproach()
{
    const auto* Clue = RuinsApproach();
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Clue || !Hero || bRuinsSquadActive) return;
    if (auto* Pillar = Cast<AAelorMeadowBeacon>(MeadowPillar.Get())) Pillar->PrimePillar();
    if (!RuinsDebrisAssets)
    {
        RuinsDebrisAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(FSoftObjectPath(GuardianDebrisPath),
            FStreamableDelegate::CreateWeakLambda(this, []
            {
#if WITH_EDITOR
                if (auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(GuardianDebrisPath);
                    System && System->NeedsRequestCompile()) System->RequestCompile(false);
#endif
            }));
    }
    const FVector Offset = Hero->GetActorLocation() - Clue->GetActorLocation();
    if (FMath::Abs(Offset.Z) > 350. || Offset.SizeSquared2D() > FMath::Square(1200.)) return;
    const double Now = GetWorld()->GetTimeSeconds();
    if (!bRuinsClueSeen)
    {
        bRuinsClueSeen = true;
        SetFeedback(FText::Format(LOCTEXT("ForestClue", "Dark tracks cross the road. {0}  ·  Reveal with the Old Lamp"),
            AelorControls::GetKey(EKeys::F).GetDisplayName()), 5.f, EFeedbackLane::ForestClue);
    }
    if (RuinsAmbushStarts == 0. && Offset.SizeSquared2D() <= FMath::Square(430.))
    {
        auto* Level = MeadowLevel.Get();
        const auto* Brush = Level ? OneTagged<ATargetPoint>(*Level, RuinsHomes[0]) : nullptr;
        const FVector SoundSource = Brush ? Brush->GetActorLocation() : Clue->GetActorLocation();
        PlayForestWarning(SoundSource);

        const FVector Aim = FMath::Lerp(Clue->GetActorLocation(), SoundSource, .35) + FVector(0, 0, 55);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(ForestEdgeCamera), false, Hero);
        if (!bRuinsAmbushSeen && FrameChapterSubject(Aim, Hero->GetActorLocation() - Aim, 335., 75., Query)
            && BeginMeadowCinematic(*Clue->GetLevel(), 64.f))
        {
            bRuinsAmbushShot = true;
            if (FeedbackLane == EFeedbackLane::ForestClue) SetFeedback(FText::GetEmpty(), 0.f);
            if (MeadowCinematicOverlay)
                MeadowCinematicOverlay->SetCaption(LOCTEXT("ForestBrush", "Movement in the brush."));
            UE_LOG(LogTemp, Display, TEXT("Aelor: Forest Edge ambush camera started"));
            return;
        }
        SetFeedback(LOCTEXT("ForestWarning", "Movement in the brush. Ready your weapon."), 3.f, EFeedbackLane::ForestClue);
        RuinsAmbushStarts = Now + 1.;
    }
    if (RuinsAmbushStarts == 0. || Now < RuinsAmbushStarts || Now < NextRuinsSpawnAttempt) return;
    auto& Node = MeadowEncounters[2];
    if (!Node.GuardSite.IsValid()) return;
    if (!SpawnMeadowSquad(*Node.GuardSite.Get(), true, MeadowDefeated, Node.Squad))
    {
        for (const auto& Member : Node.Squad) if (auto* Guard = Member.Get()) Guard->Retire();
        Node.Squad.Reset();
        NextRuinsSpawnAttempt = Now + 1.;
        return;
    }
    RuinsAttackAfter = Now + (bRuinsLampScouted ? 3.2 : 1.);
    bRuinsSquadActive = true;
    if (bRuinsLampScouted)
        SetFeedback(LOCTEXT("LampRevealed", "The Old Lamp reveals a forest patrol. Strike first."), 3.f);
    else if (FeedbackLane == EFeedbackLane::ForestClue) SetFeedback(FText::GetEmpty(), 0.f);
    else OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: Final Ruins ambush activated members=%d"), Node.Squad.Num());
}

AAelorMeadowGuard* AAelorOpeningController::ActiveMeadowBoss() const
{
    if (!IsMeadow() || !IsPlaying() || !GetPawn() || State.CurrentHealth <= 0) return nullptr;
    const int32 Index = MeadowRouteIndex();
    if (Index <= 0 || (Index == 1 && NeedsBridgeWyvern()) || (Index == 2 && NeedsRuinsAmbush())) return nullptr;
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
    if (Index == 1 && NeedsBridgeWyvern())
    {
        if (auto* Wyvern = BridgeWyvern.Get(); Wyvern && !Wyvern->IsDefeated()) return Wyvern;
        return BridgeApproach();
    }
    const auto& Node = MeadowEncounters[Index];
    if (Index == 2 && bRuinsVictoryPending) return Node.GuardSite.Get();
    const bool bForestPatrol = Index == 2 && NeedsRuinsAmbush();
    if (bForestPatrol && !bRuinsSquadActive) return RuinsApproach();
    if (!IsMeadowEncounterCleared(Index))
    {
        if (Index > 0 && !bForestPatrol)
            return Node.Enemy.IsValid() ? Node.Enemy.Get() : Node.GuardSite.Get();
        AAelorMeadowGuard* Best = nullptr;
        double BestDistance = TNumericLimits<double>::Max();
        const APawn* HeroPawn = GetPawn<APawn>();
        for (const auto& Member : Node.Squad)
        {
            auto* Guard = Member.Get();
            if (!Guard || Guard->IsDefeated() || (bForestPatrol && !LineOfSightTo(Guard))) continue;
            const double Distance = HeroPawn ? FVector::DistSquared(HeroPawn->GetActorLocation(), Guard->GetActorLocation()) : 0.;
            if (Distance < BestDistance) { Best = Guard; BestDistance = Distance; }
        }
        return Best ? static_cast<AActor*>(Best) : bForestPatrol ? Node.GuardSite.Get() : nullptr;
    }
    return Node.Lamp.Get();
}

FText AAelorOpeningController::MeadowObjectiveName() const
{
    const int32 Index = MeadowRouteIndex();
    if (Index == INDEX_NONE)
        return bMeadowPillarUnlocked ? LOCTEXT("PillarName", "Riverside Pillar") : Sites[BeaconTotal - 1].Title;
    if (Index == 1 && NeedsBridgeWyvern())
        return BridgeWyvern.IsValid() && !bBridgeVictoryPending
            ? LOCTEXT("Wyvern", "Windgap Wyvern") : LOCTEXT("WindGap", "Bridge Approach");
    if (Index == 2 && NeedsRuinsAmbush())
        return bRuinsSquadActive ? LOCTEXT("ForestPatrol", "Forest Patrol") : LOCTEXT("ForestEdge", "Forest Edge");
    if (!IsMeadowEncounterCleared(Index))
    {
        if (const auto* Boss = Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[Index].Enemy.Get()))
            return Boss->EncounterName();
        return Index == 2 ? LOCTEXT("RuinsGate", "Final Ruins") : LOCTEXT("SlopeGuard", "Slope Camp");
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
        : bSlopeRekindlePending && !bMeadowCheckpointWritten ? LOCTEXT("SaveSlope", "Save at the Slope Beacon")
        : Index == 1 && NeedsBridgeWyvern()
            ? bBridgeVictoryPending ? LOCTEXT("BridgeSave", "Securing the bridge checkpoint")
                : BridgeWyvern.IsValid() ? LOCTEXT("DefeatWyvern", "Drive off the Windgap Wyvern")
                : LOCTEXT("ReachWindGap", "Follow the road to Stone Bridge")
        : Index == 2 && bRuinsVictoryPending ? LOCTEXT("ForestCheckpoint", "Securing the forest checkpoint")
        : Index == 2 && NeedsRuinsAmbush()
            ? bRuinsSquadActive ? FText::Format(LOCTEXT("ForestCount", "Defeat the forest patrol ({0} left)"),
                FText::AsNumber(RuinsPatrolRemaining()))
                : bRuinsClueSeen ? FText::Format(LOCTEXT("ScoutForest", "Follow the tracks · {0} Reveal with the Old Lamp"),
                    AelorControls::GetKey(EKeys::F).GetDisplayName())
                    : LOCTEXT("ReachForest", "Follow the road to the forest edge")
        : IsMeadowEncounterCleared(Index) ? LOCTEXT("Rekindle", "Rekindle the beacon")
            : Index == 0 ? FText::Format(LOCTEXT("CampCount", "Clear the slope camp ({0} left)"),
                FText::AsNumber(SlopeRemaining())) : Sites[Index].Clear;
    return FText::Format(LOCTEXT("MeadowProgress", "{0}  ·  Lamps {1}/3"), Action, FText::AsNumber(MeadowLit.Num()));
}

bool AAelorOpeningController::CanRestAtMeadowArrival() const
{
    return !bMeadowEntrySeeded && MeadowLit.IsEmpty() && !MeadowClaimed.Contains(ArrivalRestClaim) &&
        State.CurrentHealth > 0 && State.CurrentHealth < State.MaxHealth;
}

void AAelorOpeningController::PresentMeadowArrivalRest()
{
    if (auto* Existing = MeadowArrivalRest.Get())
    {
        if (CanRestAtMeadowArrival()) return;
        Existing->Destroy();
        MeadowArrivalRest.Reset();
    }
    const APlayerStart* Start = MeadowArrival.Get();
    if (!CanRestAtMeadowArrival() || !Start) return;

    const FVector Origin = Start->GetActorLocation();
    UWorld* World = GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowArrivalRest), false, GetPawn());
    Query.AddIgnoredActor(Start);
    for (const FVector& Offset : {FVector(94, 62, 0), FVector(94, -62, 0), FVector(-72, 0, 0)})
    {
        const FVector Site = Origin + Start->GetActorRotation().RotateVector(Offset);
        FHitResult Floor;
        if (!World->LineTraceSingleByChannel(Floor, Site, Site - FVector(0, 0, 160), ECC_Visibility, Query) ||
            !Floor.GetActor() || Floor.GetActor()->GetLevel() != Start->GetLevel() || Floor.ImpactNormal.Z < .75)
            continue;
        const FVector Standing = Floor.ImpactPoint + FVector(0, 0, 92);
        if (World->SweepTestByProfile(Origin + FVector(0, 0, 6), Standing, FQuat::Identity,
            TEXT("Pawn"), FCollisionShape::MakeCapsule(34.f, 80.f), Query)) continue;

        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = Start->GetLevel();
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (auto* Rest = World->SpawnActor<AAelorMeadowBeacon>(Floor.ImpactPoint + FVector(0, 0, 20),
            Start->GetActorRotation(), Spawn))
        {
            Rest->ConfigureReward();
            Rest->Tags.Add(ArrivalRestClaim);
            MeadowArrivalRest = Rest;
            return;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("Aelor: Meadow arrival rest has no supported placement"));
}

AAelorOpeningLandmark* AAelorOpeningController::FindMeadowFocus() const
{
    if (auto* Rest = MeadowArrivalRest.Get(); Rest && CanRestAtMeadowArrival() && CanUse(*Rest)) return Rest;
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
    if (Target == MeadowArrivalRest.Get())
        return WithInteractKey(LOCTEXT("ArrivalRestPrompt", "{0}   Recover at the trail cache"));
    if (Target == MeadowPillar.Get()) return WithInteractKey(LOCTEXT("UsePillar", "{0}   Cross to Riverside"));
    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        const auto& Node = MeadowEncounters[Index];
        if (Node.Reward.Get() == Target)
            if (const auto* Item = FAelorInventory::Find(FName(Sites[Index].RewardItem)))
                return FText::Format(LOCTEXT("UseReward", "{0}   Take {1}"), AelorControls::GetKey(EKeys::E).GetDisplayName(), Item->Name);
        if (Node.Lamp.Get() != Target) continue;
        if (MeadowLit.Contains(Sites[Index].Beacon)) return WithInteractKey(LOCTEXT("RetryMeadowSave", "{0}   Retry checkpoint"));
        return IsMeadowEncounterCleared(Index) ? WithInteractKey(LOCTEXT("UseLamp", "{0}   Rekindle with the Old Lamp"))
            : LOCTEXT("BeaconLocked", "The encounter bars this beacon");
    }
    return FText::GetEmpty();
}

void AAelorOpeningController::UseMeadowTarget(AAelorOpeningLandmark& Target)
{
    if (MeadowArrivalRest.Get() == &Target)
    {
        const auto* Hero = GetPawn<AAelorOpeningPawn>();
        if (!Hero || !CanRestAtMeadowArrival() || Hero->IsBusyForInventory() || MeadowCombatNearby(*Hero)) return;
        const int32 Before = State.CurrentHealth;
        State.CurrentHealth = State.MaxHealth;
        MeadowClaimed.Add(ArrivalRestClaim);
        if (!WriteMeadowCheckpoint())
        {
            State.CurrentHealth = Before;
            MeadowClaimed.Remove(ArrivalRestClaim);
            SetFeedback(LOCTEXT("ArrivalRestFailed", "Checkpoint unavailable. The trail cache can be used again."), 4.f);
            return;
        }
        PresentMeadowArrivalRest();
        UpdateFocus();
        SetFeedback(LOCTEXT("ArrivalRestUsed", "Health restored. Checkpoint saved."), 4.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow arrival rest saved hp=%d->%d"), Before, State.CurrentHealth);
        return;
    }
    if (MeadowPillar.Get() == &Target)
    {
        if (!bMeadowPillarUnlocked || Director()->IsPending()) return;
        StartPillarCrossing(Target);
        return;
    }

    for (int32 Index = 0; Index < MeadowEncounters.Num(); ++Index)
    {
        auto& Node = MeadowEncounters[Index];
        const auto& Site = Sites[Index];
        if (Node.Reward.Get() == &Target)
        {
            const auto* Item = FAelorInventory::Find(FName(Site.RewardItem));
            if (!Item || MeadowClaimed.Contains(Site.Reward)) return;
            FAelorInventory BeforeClaim = State.Inventory;
            if (!State.Inventory.TryAdd(Item->Id, 1))
            {
                SetFeedback(LOCTEXT("MeadowPackFull", "Pack full. The item stays here."), 3.f);
                return;
            }
            MeadowClaimed.Add(Site.Reward);
            if (!WriteMeadowCheckpoint())
            {
                State.Inventory = MoveTemp(BeforeClaim);
                MeadowClaimed.Remove(Site.Reward);
                SetFeedback(LOCTEXT("MeadowLootRetry", "Checkpoint unavailable. The item stays here."), 4.f);
                return;
            }
            bMeadowCheckpointWritten = true;
            Target.Destroy();
            Node.Reward.Reset();
            UpdateFocus();
            SetFeedback(FText::Format(LOCTEXT("MeadowLoot", "{0} added to your pack."), Item->Name), 3.f);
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
            AwardExperience(Site.BeaconXP);
            if (Index == 0) bSlopeRekindlePending = true;
            if (Index == 2 && MeadowLit.Num() == BeaconTotal) bFinalRekindlePending = true;
            Node.Lamp->SetLit(true, Index != 0);
            UE_LOG(LogTemp, Display, TEXT("Aelor: beacon_id=%s progress=%d/3 xp=%d level=%d"),
                *Site.Beacon.ToString(), MeadowLit.Num(), State.XP, State.Level);
        }
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
        if (bMeadowCheckpointWritten && MeadowLit.Num() >= 2) Director()->ScheduleRiversidePrefetch();
        if (Index == 2 && bMeadowCheckpointWritten && bFinalRekindlePending)
        {
            bFinalRekindlePending = false;
            if (StartFinalRekindle())
            {
                SetFeedback(FText::GetEmpty(), 0.f);
                return;
            }
            UpdateMeadowPillar();
        }
        if (Index == 0 && bMeadowCheckpointWritten && bSlopeRekindlePending)
        {
            PresentMeadowArrivalRest();
            bSlopeRekindlePending = false;
            Node.Lamp->SetLit(true, true);
            UpdateFocus();
            if (StartSlopeRekindle(*Node.Lamp.Get()))
            {
                SetFeedback(FText::GetEmpty(), 0.f);
                return;
            }
        }
        SetFeedback(!bMeadowCheckpointWritten ? LOCTEXT("MeadowSaveError", "The beacon is lit. Try saving again here.")
            : MeadowLit.Num() == BeaconTotal ? LOCTEXT("PillarOpen", "The three lights have opened the Riverside pillar.")
            : LOCTEXT("MeadowSaved", "Beacon rekindled. Checkpoint saved."), 4.f,
            Index == 0 && bMeadowCheckpointWritten ? EFeedbackLane::SlopeCheckpoint : EFeedbackLane::Status);
        UpdateFocus();
        return;
    }
}

bool AAelorOpeningController::NeedsBridgeWyvern() const
{
    // Bridge wins from before the aerial encounter already earned the road and need no migration.
    return !MeadowDefeated.Contains(Sites[1].Enemy) &&
        (!MeadowDefeated.Contains(WyvernId) || bBridgeVictoryPending);
}

AActor* AAelorOpeningController::BridgeApproach() const
{
    if (auto* Site = BridgeWindGap.Get()) return Site;
    if (MeadowLevel.IsValid()) return OneTagged<ATargetPoint>(*MeadowLevel.Get(), Sites[1].Nav);
    return nullptr;
}

void AAelorOpeningController::TickBridgeApproach()
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < NextBridgeAttempt) return;
    if (bBridgeVictoryPending)
    {
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
        bBridgeVictoryPending = !bMeadowCheckpointWritten;
        SetFeedback(bBridgeVictoryPending ? LOCTEXT("WyvernSaveRetry", "Checkpoint unavailable. Retrying…")
            : LOCTEXT("WyvernVictory", "The wyvern is defeated. Continue to Stone Bridge."), 4.f);
        NextBridgeAttempt = Now + 3.;
        return;
    }
    if (BridgeWyvern.IsValid()) return;
    const auto* Approach = BridgeApproach();
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Approach || !Hero || !MeadowLevel.IsValid()) return;
    const FVector Offset = Hero->GetActorLocation() - Approach->GetActorLocation();
    if (FMath::Abs(Offset.Z) > 400. || Offset.SizeSquared2D() > FMath::Square(2700.)) return;
    if (!BridgeAirAssets) BridgeAirAssets = AAelorMeadowWyvern::RequestAssets();
    if (!BridgeAirAssets || !BridgeAirAssets->HasLoadCompleted() || Offset.SizeSquared2D() > FMath::Square(920.) ||
        !Hero->GetCharacterMovement()->IsMovingOnGround()) return;

    const FVector Stand = Hero->GetActorLocation();
    const FVector Heading = (-Offset).GetSafeNormal2D();
    FVector Perch = Stand + Heading * 610. + FVector(0, 0, 570.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WindGapApproach), false, Hero);
    if (GetWorld()->SweepTestByChannel(Stand + FVector(0, 0, 60), Perch, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(42), Query))
    {
        Perch = Stand + FVector(0, 0, 620.);
        if (GetWorld()->SweepTestByChannel(Stand, Perch, FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(42), Query))
        {
            NextBridgeAttempt = Now + 1.;
            return;
        }
    }
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = MeadowLevel.Get();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    auto* Wyvern = GetWorld()->SpawnActor<AAelorMeadowWyvern>(Perch, (Stand - Perch).GetSafeNormal2D().Rotation(), Spawn);
    if (!Wyvern || !Wyvern->IsConfigured() || !Wyvern->GetController())
    {
        if (Wyvern) Wyvern->Retire();
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Windgap wyvern spawn or asset binding failed"));
        NextBridgeAttempt = Now + 2.;
        return;
    }
    Wyvern->MeadowId = WyvernId;
    Wyvern->Tags.Add(WyvernId);
    BridgeWyvern = Wyvern;
    if (bBridgeRevealSeen || !StartBridgeReveal(*Wyvern)) Wyvern->ArmAfterReveal();
    else bBridgeRevealSeen = true;
    OnStateChanged.Broadcast();
}

bool AAelorOpeningController::StartBridgeReveal(AAelorMeadowWyvern& Wyvern)
{
    FRotator ViewRotation;
    GetPlayerViewPoint(MeadowCameraStart, ViewRotation);
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero) return false;
    MeadowCameraAim = MeadowCameraStart + ViewRotation.Vector() * 390.;
    const FVector TowardWyvern = (Wyvern.GetActorLocation() - MeadowCameraStart).GetSafeNormal2D();
    MeadowCameraEnd = MeadowCameraStart + TowardWyvern * 62. + FVector(0, 0, 42);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WindGapRevealCamera), false, Hero);
    if (GetWorld()->SweepTestByChannel(MeadowCameraStart, MeadowCameraEnd, FQuat::Identity,
        ECC_Camera, FCollisionShape::MakeSphere(14), Query))
        MeadowCameraEnd = MeadowCameraStart;
    MeadowCameraEndAim = Wyvern.GetActorLocation();
    if (!BeginMeadowCinematic(*Wyvern.GetLevel(), 54.f)) return false;
    MeadowRevealSubject = &Wyvern;
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG03 Windgap reveal started"));
    return true;
}

void AAelorOpeningController::ResetBridgeEncounter(bool bResetSeen)
{
    if (auto* Wyvern = BridgeWyvern.Get()) Wyvern->Retire();
    BridgeWyvern.Reset();
    BridgeAirAssets.Reset();
    NextBridgeAttempt = 0.;
    bBridgeVictoryPending = false;
    if (bResetSeen) bBridgeRevealSeen = false;
}

bool AAelorOpeningController::StartMeadowBossReveal(AAelorStoneBridgeCaptain& Boss)
{
    const APawn* Hero = GetPawn();
    if (!Hero) return false;
    const FVector BossUpper = Boss.GetActorLocation() + FVector(0, 0, Boss.IsGuardian() ? 43. : 32.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowBossRevealCamera), false, Hero);
    Query.AddIgnoredActor(&Boss);
    const FVector TowardHero = Hero->GetActorLocation() - BossUpper;
    if (Boss.IsGuardian())
    {
        // Defeated guards lose collision, so traces alone miss their visible bodies and gear.
        TArray<FBox> PatrolObstructions;
        for (const auto& Member : MeadowEncounters[2].Squad)
        {
            const auto* Guard = Member.Get();
            if (!Guard || !Guard->IsDefeated() || Guard->IsHidden()) continue;
            TInlineComponentArray<UMeshComponent*> Meshes;
            Guard->GetComponents(Meshes);
            for (const UMeshComponent* Mesh : Meshes)
                if (Mesh->IsVisible())
                    PatrolObstructions.Add(Mesh->Bounds.GetBox().ExpandBy(24.));
        }
        const FVector Center = Boss.GetActorLocation();
        const double HalfHeight = Boss.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        const FVector RiseAim = Center + FVector(0, 0, 10.);
        const FVector GuardianCoverage[] = {
            Center - FVector(0, 0, HalfHeight - 22.),
            Center + FVector(0, 0, HalfHeight + 30.)
        };
        if (!FrameChapterSubject(RiseAim, TowardHero, 540., 95., Query, GuardianCoverage, PatrolObstructions) &&
            !FrameChapterSubject(RiseAim, TowardHero, 490., 175., Query, GuardianCoverage, PatrolObstructions)) return false;
    }
    else if (!FrameChapterSubject(BossUpper, TowardHero, 395., 28., Query)) return false;
    if (!BeginMeadowCinematic(*Boss.GetLevel(), Boss.IsGuardian() ? 61.f : 64.f)) return false;
    MeadowBossRevealSubject = &Boss;
    Boss.PlayEncounterReveal();
    if (Boss.IsGuardian())
    {
        if (auto* Debris = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(GuardianDebrisPath))
        {
            FTransform Ground(FRotator::ZeroRotator, Boss.GetActorLocation() -
                FVector(0, 0, Boss.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
            auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAttached(Debris, Boss.GetRootComponent(),
                NAME_None, Ground.GetLocation(), FRotator::ZeroRotator, EAttachLocation::KeepWorldPosition,
                false);
            MeadowRevealDebris = Effect;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG04 %s started"), *Boss.MeadowId.ToString());
    return true;
}

bool AAelorOpeningController::StartFinalRekindle()
{
    auto* Pillar = MeadowPillar.Get();
    if (!Pillar || !GetPawn()) return false;
    auto* LastLamp = MeadowEncounters.Last().Lamp.Get();
    if (!LastLamp) return false;
    FinalLampGripView.Reset();
    if (FrameRekindle(*LastLamp))
        FinalLampGripView.Emplace((MeadowCameraAim - MeadowCameraStart).Rotation(), MeadowCameraStart);
    const FVector RuinsLight = LastLamp->GetActorLocation();
    const FVector Toward = (Pillar->GetActorLocation() - RuinsLight).GetSafeNormal2D();
    const FVector Cross = FVector::CrossProduct(FVector::UpVector, Toward);
    CascadeViews.Reset();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(FinalRekindleCamera), false, GetPawn());
    const auto CameraClear = [&](const FVector& From, const FVector& To, const FCollisionQueryParams& Params)
    {
        return !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Camera,
            FCollisionShape::MakeSphere(14.f), Params);
    };
    for (const auto& Node : MeadowEncounters)
    {
        auto* Lamp = Node.Lamp.Get();
        const FVector Aim = Lamp->GetActorLocation() + FVector(0, 0, 34);
        FCollisionQueryParams LampQuery = Query;
        LampQuery.AddIgnoredActor(Lamp);
        const FVector Corner = Aim - Toward * 255 + Cross * 102 + FVector(0, 0, 118);
        const FVector Across = Aim - Toward * 165 - Cross * 222 + FVector(0, 0, 125);
        const FVector Position = CameraClear(Aim, Corner, LampQuery) ? Corner :
            CameraClear(Aim, Across, LampQuery) ? Across : Aim + FVector(0, 0, 245);
        CascadeViews.Emplace((Aim - Position).Rotation(), Position);
    }
    MeadowCameraStart = CascadeViews[0].GetLocation();
    MeadowCameraAim = MeadowCameraStart + CascadeViews[0].GetRotation().GetForwardVector() * 250.;
    MeadowCameraEndAim = Pillar->GetActorLocation() + FVector(0, 0, 640);
    MeadowCameraEnd = RuinsLight - Toward * 290 + Cross * 175 + FVector(0, 0, 470);
    if (!CameraClear(MeadowCameraEndAim, MeadowCameraEnd, Query))
        MeadowCameraEnd = Pillar->GetActorLocation() - Toward * 660 + FVector(0, 0, 460);
    bFinalLampShot = BeginMeadowCinematic(*Pillar->GetLevel(), 61.f);
    if (bFinalLampShot)
    {
        if (FinalLampGripView.IsSet())
        {
            if (auto* Hero = GetPawn<AAelorOpeningPawn>(); Hero && Hero->BeginLampLift())
                MeadowCamera->SetActorTransform(FinalLampGripView.GetValue());
            else
                FinalLampGripView.Reset();
        }
        FinalLightStage = 0;
        if (!FinalLampGripView.IsSet()) ShowFinalLightStage(1);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 final light network started"));
    }
    return bFinalLampShot;
}

void AAelorOpeningController::ShowFinalLightStage(int32 Stage)
{
    if (Stage <= FinalLightStage) return;
    FinalLightStage = Stage;
    if (MeadowEncounters.IsValidIndex(Stage - 1))
        if (auto* Lamp = MeadowEncounters[Stage - 1].Lamp.Get())
        {
            Lamp->FlashRouteLight();
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 route pulse stage=%d lamp=%s"), Stage, *Lamp->GetName());
        }
    if (Stage == BeaconTotal + 1) UpdateMeadowPillar();
}

void AAelorOpeningController::TickMeadowCinematic(float DeltaTime)
{
    constexpr float FinalGripDuration = 2.8f;
    const float GripTime = FinalLampGripView.IsSet() ? FinalGripDuration : 0.f;
    const float ShotDuration = bVillageRaidShot ? 15.f : bVillageCommissionShot ? 5.5f : bFirstSwordDrawShot ? 2.9f : bVillageReunionShot ? (VillageHomecomingGateView.IsSet() ? 18.5f : 16.f) : bPillarCrossingShot ? 4.f : (bMeadowArrivalShot || bRiversideArrivalShot) ? 6.f : bRiversideRescueScene ? 9.f : bRiversideScene ? 6.f : bFinalLampShot ? 8.f + GripTime : MeadowBossRevealSubject.IsValid() ? 5.f
        : bSlopeLampShot ? 4.f : bRuinsAmbushShot ? 2.1f : 3.6f;
    auto* Camera = MeadowCamera.Get();
    const float PreviousElapsed = MeadowShotElapsed;
    MeadowShotElapsed += DeltaTime;
    TickRiversideEntrance(PreviousElapsed);
    if (Camera && bPillarCrossingShot && MeadowShotElapsed >= ShotDuration)
        bShowRiversideArrivalReveal = true;
    if (!Camera || MeadowShotElapsed >= ShotDuration)
    {
        FinishMeadowCinematic(true);
        return;
    }
    if (bVillageRaidShot)
    {
        TickVillageRaid(PreviousElapsed);
        return;
    }
    if (bVillageCommissionShot)
    {
        TickVillageCommission(PreviousElapsed);
        return;
    }
    if (bFirstSwordDrawShot)
    {
        TickFirstSwordDraw();
        return;
    }
    if (bMeadowArrivalShot || bRiversideArrivalShot)
    {
        const auto& Views = bRiversideArrivalShot ? RiversideArrivalViews : MeadowArrivalViews;
        int32& CurrentView = bRiversideArrivalShot ? RiversideArrivalViewIndex : MeadowArrivalViewIndex;
        if (!Views.IsEmpty())
        {
            const float Progress = MeadowShotElapsed / ShotDuration * Views.Num();
            const int32 Index = FMath::Min(Views.Num() - 1, FMath::FloorToInt(Progress));
            const FChapterArrivalView& Shot = Views[Index];
            const float Alpha = FMath::SmoothStep(0.f, 1.f, Progress - Index);
            const FVector Position = FMath::Lerp(Shot.Start, Shot.End, Alpha);
            Camera->SetActorLocationAndRotation(Position, (Shot.Aim - Position).Rotation());
            if (Index != CurrentView)
            {
                if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
                if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(Shot.Caption);
                CurrentView = Index;
            }
            return;
        }
    }
    const float T = FMath::SmoothStep(0.f, ShotDuration, MeadowShotElapsed);
    FVector Position = FMath::Lerp(MeadowCameraStart, MeadowCameraEnd, T);
    FVector Aim = FMath::Lerp(MeadowCameraAim, MeadowCameraEndAim, T);
    if (bVillageReunionShot && !bVillageCreditsShown)
    {
        TickVillageReunion(PreviousElapsed);
        const bool bGateBeat = VillageHomecomingGateView.IsSet() && MeadowShotElapsed < 2.5f;
        if (bGateBeat)
        {
            const FTransform& View = VillageHomecomingGateView.GetValue();
            Position = View.GetLocation();
            Aim = Position + View.GetRotation().GetForwardVector() * 500.;
        }
        else
        {
            Position = FMath::Lerp(MeadowCameraStart, MeadowCameraEnd, T);
            Aim = FMath::Lerp(MeadowCameraAim, MeadowCameraEndAim, T);
        }
    }
    if (bRiversideRescueScene)
    {
        if (bRiversideRescueLamp)
            if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->TickLampLift(MeadowShotElapsed);
        if (!bRiversideRescueRevealed && MeadowShotElapsed >= 4.5f)
        {
            bRiversideRescueRevealed = true;
            PresentOrenRescue(true);
        }
        if (bRiversideRescueRevealed)
        {
            if (PreviousElapsed < 4.5f && PlayerCameraManager)
                PlayerCameraManager->SetGameCameraCutThisFrame();
            Camera->SetActorTransform(RiversideReleaseView);
            return;
        }
        TickRiversidePurification(MeadowShotElapsed);
    }
    else if (bSlopeLampShot)
    {
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->TickLampLift(MeadowShotElapsed);
    }
    else if (auto* Boss = MeadowBossRevealSubject.Get())
    {
        Boss->UpdateEncounterReveal(MeadowShotElapsed);
    }
    else if (bFinalLampShot)
    {
        if (MeadowShotElapsed < GripTime)
        {
            if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->TickLampLift(MeadowShotElapsed);
            Camera->SetActorTransform(FinalLampGripView.GetValue());
            return;
        }
        if (GripTime > 0.f && PreviousElapsed < GripTime)
        {
            if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
            if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
        }
        const float CascadeTime = MeadowShotElapsed - GripTime;
        const int32 Stage = FMath::Min(1 + FMath::FloorToInt(CascadeTime / 1.5f), BeaconTotal + 1);
        for (int32 Next = FinalLightStage + 1; Next <= Stage; ++Next) ShowFinalLightStage(Next);
        if (CascadeViews.IsValidIndex(Stage - 1))
        {
            const FTransform& View = CascadeViews[Stage - 1];
            Camera->SetActorLocationAndRotation(View.GetLocation(), View.GetRotation());
            return;
        }
        Position = MeadowCameraEnd + FVector(0, 0, 90.f * FMath::SmoothStep(4.5f, 8.f, CascadeTime));
        Aim = MeadowCameraEndAim;
    }
    else if (const auto* Wyvern = MeadowRevealSubject.Get())
    {
        Aim = FMath::Lerp(MeadowCameraAim, Wyvern->GetActorLocation(), FMath::SmoothStep(0.f, .9f, MeadowShotElapsed));
    }
    Camera->SetActorLocationAndRotation(Position, (Aim - Position).Rotation());
}

void AAelorOpeningController::FinishMeadowCinematic(bool bRestoreControl)
{
    if (!bMeadowCinematic) return;
    bMeadowCinematic = false;
    if (bVillageRaidShot) FinishVillageRaid();
    if (bVillageCommissionShot) FinishVillageCommission();
    if (bFirstSwordDrawShot)
    {
        bFirstSwordDrawShot = false;
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->StopFirstSwordDraw();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01b handback restore=%d elapsed=%.2f"), bRestoreControl, MeadowShotElapsed);
    }
    const bool bForestShot = bRuinsAmbushShot;
    bRuinsAmbushShot = false;
    if (bForestShot && bRestoreControl)
    {
        bRuinsAmbushSeen = true;
        RuinsAmbushStarts = GetWorld()->GetTimeSeconds() + .35;
        UE_LOG(LogTemp, Display, TEXT("Aelor: Forest Edge ambush handback elapsed=%.2f"), MeadowShotElapsed);
    }
    const bool bMeadowEntryReveal = bMeadowArrivalShot;
    bMeadowArrivalShot = false;
    MeadowArrivalViews.Reset();
    MeadowArrivalViewIndex = INDEX_NONE;
    const bool bCrossing = bPillarCrossingShot;
    const bool bReunion = bVillageReunionShot;
    const bool bArrivalReveal = bRiversideArrivalShot;
    bRiversideArrivalShot = false;
    RiversideArrivalViews.Reset();
    const bool bHadCamera = MeadowCamera.IsValid();
    bPillarCrossingShot = bVillageReunionShot = false;
    if (bReunion) RestoreVillageReunionPoses();
    if (bRiversideScene)
    {
        if (bRiversideEntranceFade && PlayerCameraManager) PlayerCameraManager->StopCameraFade();
        bRiversideEntranceFade = false;
        bRiversideScene = false;
        if (bRestoreControl) ArmRiversideBoss();
    }
    const bool bRescue = bRiversideRescueScene;
    bRiversideRescueScene = false;
    if (bRiversideRescueLamp)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
    bRiversideRescueLamp = false;
    if (bRescue && bRestoreControl && bHadCamera) FinishRiversideRescue();
    const bool bSlope = bSlopeLampShot;
    const bool bFinal = bFinalLampShot;
    bSlopeLampShot = bFinalLampShot = false;
    if (auto* Debris = MeadowRevealDebris.Get()) Debris->DestroyComponent();
    MeadowRevealDebris.Reset();
    if (auto* Boss = MeadowBossRevealSubject.Get(); Boss && bRestoreControl)
    {
        MeadowBossRevealsSeen.Add(Boss->MeadowId);
        Boss->ArmAfterIntro();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG04 %s handback elapsed=%.2f"),
            *Boss->MeadowId.ToString(), MeadowShotElapsed);
    }
    MeadowBossRevealSubject.Reset();
    if (bFinal)
    {
        CascadeViews.Reset();
        FinalLampGripView.Reset();
        for (const auto& Node : MeadowEncounters)
            if (auto* Lamp = Node.Lamp.Get()) Lamp->ResetRouteLight();
        UpdateMeadowPillar();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 final light handback elapsed=%.2f"), MeadowShotElapsed);
    }
    if (bSlope || bFinal)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
    if (bRestoreControl)
        if (auto* Wyvern = MeadowRevealSubject.Get()) Wyvern->ArmAfterReveal();
    MeadowRevealSubject.Reset();
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->RemoveFromParent();
    MeadowCinematicOverlay = nullptr;
    if (bRestoreControl)
    {
        if (GetPawn())
        {
            SetViewTarget(GetPawn());
            if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
        }
        if (HUD && Mode == EMode::Playing) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
        if (Mode == EMode::Playing) BindGameInput();
        if (bMeadowEntryReveal)
        {
            PresentMeadowArrivalObjective();
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG02 Meadow arrival handback elapsed=%.2f"), MeadowShotElapsed);
        }
        if (bFinal) SetFeedback(LOCTEXT("PillarOpen", "The three lights have opened the Riverside pillar."), 4.f);
        if (bSlope)
        {
            SetFeedback(LOCTEXT("MeadowSaved", "Beacon rekindled. Checkpoint saved."), 4.f, EFeedbackLane::SlopeCheckpoint);
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle handback elapsed=%.2f"), MeadowShotElapsed);
        }
    }
    if (auto* Camera = MeadowCamera.Get()) Camera->Destroy();
    MeadowCamera.Reset();
    if (!bRestoreControl) return;
    if (bCrossing)
    {
        PillarCrossingSettledAt = FPlatformTime::Seconds();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 settled elapsed=%.2f"), MeadowShotElapsed);
        TravelFromPillar(bShowRiversideArrivalReveal);
    }
    if (bArrivalReveal) NoteRiversideTravelControl();
    if (bReunion && bHadCamera) FinishVillageEpilogue();
}

void AAelorOpeningController::UpdateMeadowPillar()
{
    if (auto* Pillar = Cast<AAelorMeadowBeacon>(MeadowPillar.Get()))
    {
        const bool bOpen = bMeadowPillarUnlocked && !bFinalRekindlePending &&
            (!bFinalLampShot || FinalLightStage == BeaconTotal + 1);
        Pillar->SetActorHiddenInGame(!bOpen);
        Pillar->SetLit(bOpen, false);
    }
}

void UAelorOpeningSave::NormalizeLegacyBeaconHistory()
{
    const bool bMeadow = ChapterId == UChapterDirectorSubsystem::MeadowId;
    if ((!bMeadow && ChapterId != UChapterDirectorSubsystem::RiversideId &&
            Progress.Ending == EAelorEnding::None) || Version < 2 || Version > CurrentVersion)
        return;

    // Numbered slots 2, 4 and 5 did not become core beacons. The first ID
    // already matches the current Slope ID. Do not infer any light from an
    // anchor, aggregate count, inventory or a later light.
    const int32 CoreIndex[] = {0, INDEX_NONE, 1, INDEX_NONE, INDEX_NONE, 2};
    bool bLegacyLayout = Version == 2;
    for (int32 Index = 1; Index < UE_ARRAY_COUNT(CoreIndex); ++Index)
    {
        const FName OldId(*FString::Printf(TEXT("Meadow_Beacon%02d"), Index + 1));
        const FName OldAnchor(*FString::Printf(TEXT("Meadow_Beacon%02d_Checkpoint"), Index + 1));
        const bool bLit = LitBeaconIds.Remove(OldId) > 0;
        bLegacyLayout |= bLit || (bMeadow && CheckpointId == OldAnchor);
        if (bLit && CoreIndex[Index] != INDEX_NONE)
            LitBeaconIds.Add(Sites[CoreIndex[Index]].Beacon);
    }
    if (!bMeadow || !bLegacyLayout) return;

    FName Anchor = UChapterDirectorSubsystem::MeadowId;
    for (const auto& Site : Sites)
    {
        if (!LitBeaconIds.Contains(Site.Beacon)) continue;
        // A recorded light proves this node was cleared. Do not grant XP or
        // a claim, and do not mark newly added adjacent encounters defeated.
        DefeatedIds.Add(Site.Enemy);
        Anchor = Site.Checkpoint;
    }

    if (CheckpointId == UChapterDirectorSubsystem::MeadowId || CheckpointId == RuinsApproachTag ||
        CheckpointId == Sites[0].Checkpoint || CheckpointId == Sites[1].Checkpoint ||
        CheckpointId == Sites[2].Checkpoint)
    {
        if (CheckpointId != RuinsApproachTag || !HasForestRecovery(DefeatedIds, LitBeaconIds))
            CheckpointId = Anchor;
        return;
    }
    for (int32 Index = 2; Index <= UE_ARRAY_COUNT(CoreIndex); ++Index)
        if (CheckpointId == FName(*FString::Printf(TEXT("Meadow_Beacon%02d_Checkpoint"), Index)))
        {
            CheckpointId = Anchor;
            return;
        }
}

bool AAelorOpeningController::HasRiversideBeaconHistory(const TSet<FName>& Lit)
{
    if (Lit.Num() != BeaconTotal) return false;
    for (const auto& Site : Sites)
        if (!Lit.Contains(Site.Beacon)) return false;
    return true;
}

UAelorOpeningSave* AAelorOpeningController::MakeMeadowCheckpoint() const
{
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::MeadowId;
    Save->CheckpointId = UChapterDirectorSubsystem::MeadowId;
    for (const auto& Site : Sites)
        if (MeadowLit.Contains(Site.Beacon)) Save->CheckpointId = Site.Checkpoint;
    if (HasForestRecovery(MeadowDefeated, MeadowLit)) Save->CheckpointId = RuinsApproachTag;
    Save->Progress = State;
    Save->DefeatedIds = MeadowDefeated;
    Save->LitBeaconIds = MeadowLit;
    Save->MeadowRewardClaims = MeadowClaimed;
    Save->bMeadowCampaignEligible = !bMeadowEntrySeeded;
    return Save;
}

bool AAelorOpeningController::WriteMeadowCheckpoint(bool bAllowEntry)
{
    if (!IsMeadow() || (!bAllowEntry && MeadowDefeated.IsEmpty() && !bMeadowRunHasCheckpoint)) return false;
    auto* Save = MakeMeadowCheckpoint();
    const bool bSaved = bMeadowEntrySeeded ? UGameplayStatics::SaveGameToSlot(Save, MeadowSlot, 0)
        : WriteCampaignJournal(*Save);
    bMeadowRunHasCheckpoint |= bSaved;
    if (bSaved && MeadowLit.Num() == BeaconTotal && !bMeadowPillarUnlocked)
    {
        bMeadowPillarUnlocked = true;
        UpdateMeadowPillar();
    }
    return bSaved;
}

bool AAelorOpeningController::DecodeMeadowHistory(const UAelorOpeningSave& Save, int32 RouteCount, FName* RecoveryAnchor)
{
    TSet<FName> KnownDefeats, KnownBeacons, KnownClaims;
    KnownClaims.Add(ArrivalRestClaim);
    for (const FName Id : SlopeIds) KnownDefeats.Add(Id);
    if (RouteCount >= 2 && (Save.LitBeaconIds.Contains(Sites[0].Beacon) ||
        Save.LitBeaconIds.Contains(Sites[1].Beacon))) KnownDefeats.Add(WyvernId);
    if (RouteCount >= 3 && (Save.LitBeaconIds.Contains(Sites[1].Beacon) ||
        Save.LitBeaconIds.Contains(Sites[2].Beacon)))
        for (const FName Id : RuinsIds) KnownDefeats.Add(Id);

    FName Anchor = UChapterDirectorSubsystem::MeadowId;
    FName ContiguousAnchor = Anchor;
    bool bPreviousLit = true;
    bool bContiguous = true;
    for (int32 Index = 0; Index < RouteCount; ++Index)
    {
        const auto& Site = Sites[Index];
        const bool bLit = Save.LitBeaconIds.Contains(Site.Beacon);
        const bool bKnown = bPreviousLit || bLit;
        if (bKnown) KnownDefeats.Add(Site.Enemy);
        const bool bDefeated = bKnown && Save.DefeatedIds.Contains(Site.Enemy);
        if (bDefeated && !Site.Reward.IsNone()) KnownClaims.Add(Site.Reward);
        bPreviousLit = bDefeated && bLit;
        bContiguous &= bPreviousLit;
        if (bPreviousLit)
        {
            KnownBeacons.Add(Site.Beacon);
            Anchor = Site.Checkpoint;
            if (bContiguous) ContiguousAnchor = Anchor;
        }
    }
    // Journals written before the Forest checkpoint retain the Stone Bridge ID.
    const FName ResolvedAnchor = RouteCount == BeaconTotal && HasForestRecovery(Save.DefeatedIds, KnownBeacons)
        ? RuinsApproachTag : Anchor;
    if ((Save.CheckpointId != Anchor && Save.CheckpointId != ResolvedAnchor) ||
        KnownBeacons.Num() != Save.LitBeaconIds.Num()) return false;
    for (const FName Id : Save.DefeatedIds)
        if (!KnownDefeats.Contains(Id)) return false;
    for (const FName Id : Save.MeadowRewardClaims)
        if (!KnownClaims.Contains(Id)) return false;
    // Sparse legacy histories keep their recorded lights, but resume before
    // the first missing encounter rather than past the locked route.
    if (RecoveryAnchor) *RecoveryAnchor = bContiguous || Anchor == ContiguousAnchor ? ResolvedAnchor : ContiguousAnchor;
    return true;
}

bool AAelorOpeningController::ReadMeadowCheckpoint(FOpeningState& Out, TSet<FName>& Defeated, TSet<FName>& Lit,
    TSet<FName>& Claimed, FName& Anchor) const
{
    auto* Diagnostic = bMeadowEntrySeeded
        ? Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromSlot(MeadowSlot, 0)) : nullptr;
    if (Diagnostic) Diagnostic->NormalizeLegacyBeaconHistory();
    const UAelorOpeningSave* Save = bMeadowEntrySeeded ? Diagnostic : RunCheckpoint.Get();
    if (!Save || Save->ChapterId != UChapterDirectorSubsystem::MeadowId ||
        Save->bMeadowCampaignEligible == bMeadowEntrySeeded ||
        !DecodeMeadowHistory(*Save, MeadowEncounters.Num(), &Anchor)) return false;
    if (bMeadowEntrySeeded)
    {
        if (!Save->ResolveProgress(2, Out) ||
            Out.Inventory.Count(FAelorInventory::OldLamp) != 1 || !Out.Inventory.HasSwordEquipped()) return false;
    }
    else if (!DecodeCampaignCheckpoint(*Save, Out)) return false;
    Defeated = Save->DefeatedIds;
    Lit = Save->LitBeaconIds;
    Claimed = Save->MeadowRewardClaims;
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
    const AActor* Point = bRead ? FindMeadowRecoveryPoint(*MeadowLevel.Get(), Anchor, MeadowArrival.Get())
        : MeadowArrival.Get();
    if (!Point) return;
    if (!bRead)
    {
        Progress = MeadowEntryProgress;
        Defeated.Reset();
        Lit.Reset();
        Claimed.Reset();
    }
    Progress.CurrentHealth = Progress.MaxHealth;
    FinishMeadowCinematic(true);
    StopMeadowScore();
    if (!RestoreMeadow(Progress, *Point, Defeated, Lit, Claimed)) return;
    bSlopeRekindlePending = false;
    bMeadowCheckpointWritten = bMeadowRunHasCheckpoint = bRead;
    SetFeedback(LOCTEXT("MeadowRestored", "Meadow checkpoint restored."), 4.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow restored beacons=%d/3 xp=%d"), MeadowLit.Num(), State.XP);
}

bool AAelorOpeningController::RestoreMeadow(const FOpeningState& Progress, const AActor& Start,
    const TSet<FName>& Defeated, const TSet<FName>& Lit, const TSet<FName>& Claimed)
{
    TArray<TWeakObjectPtr<AAelorMeadowGuard>> RestoredSquad;
    const auto* SlopeSite = MeadowEncounters.IsValidIndex(0) ? MeadowEncounters[0].GuardSite.Get() : nullptr;
    const bool bSlopeReady = Lit.Contains(Sites[0].Beacon) ||
        (SlopeSite && SpawnMeadowSquad(*SlopeSite, false, Defeated, RestoredSquad));
    if (!bSlopeReady || !SpawnAt(Start, Progress, nullptr, nullptr))
    {
        for (const auto& Member : RestoredSquad) if (auto* Guard = Member.Get()) Guard->Retire();
        return false;
    }
    ResetBridgeEncounter(false);
    ResetRuinsEncounter();
    bFinalRekindlePending = false;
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
        if (Index == 0) Node.Squad = MoveTemp(RestoredSquad);
        if (Defeated.Contains(Sites[Index].Enemy)) SpawnMeadowReward(Index);
        else if (Index == 1 && Node.GuardSite.IsValid()) Node.Enemy = SpawnMeadowEnemy(*Node.GuardSite.Get(), Index);
        if (auto* Lamp = Node.Lamp.Get()) Lamp->SetLit(Lit.Contains(Sites[Index].Beacon), false);
    }
    UpdateMeadowPillar();
    ArrivalChapter = UChapterDirectorSubsystem::MeadowId;
    ArrivalProgress = Progress;
    CompleteArrival(false);
    return true;
}

#undef LOCTEXT_NAMESPACE
