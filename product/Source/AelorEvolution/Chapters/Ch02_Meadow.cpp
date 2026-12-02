#include "Chapters/Ch02_Meadow.h"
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
const FName RuinsIds[] = {TEXT("Meadow_RuinsHound"), TEXT("Meadow_RuinsShield"), TEXT("Meadow_RuinsArcher")};
const FName RuinsHomes[] = {TEXT("Meadow_RuinsHoundHome"), TEXT("Meadow_RuinsShieldHome"),
    TEXT("Meadow_RuinsArcherHome")};
const FName RuinsApproachTag(TEXT("Meadow_RuinsApproach"));
constexpr float CampAlertRadius = 1500.f;
constexpr int32 LampXP = 30;
constexpr int32 BeaconTotal = UE_ARRAY_COUNT(Sites);
const FName PillarId(TEXT("Meadow_RiversidePillar"));
const FName WyvernId(TEXT("Meadow_StoneBridgeWyvern"));
const FName WindGapTag(TEXT("Meadow_StoneBridgeWindGap"));
constexpr TCHAR GuardianDebrisPath[] = TEXT("/Game/Effects/FallingPebbles/Niagara/NS_Pebbles.NS_Pebbles");
constexpr TCHAR LampLiftSource[] = TEXT("/Game/Evolution/Animation/A_AelorDrinkDraught.A_AelorDrinkDraught");

void ApplyMeadowCameraSettings(UCameraComponent& Camera)
{
    auto& Settings = Camera.PostProcessSettings;
    Settings.bOverride_BloomIntensity = true;
    Settings.BloomIntensity = .19f;
    Settings.bOverride_LensFlareIntensity = true;
    Settings.LensFlareIntensity = 0.f;
    Settings.bOverride_ColorCorrectionHighlightsMax = true;
    Settings.ColorCorrectionHighlightsMax = 1.f;
    Settings.bOverride_ColorGainHighlights = true;
    Settings.ColorGainHighlights = FVector4(.76, .78, .83, 1.);
    Settings.bOverride_LocalExposureHighlightContrastScale = true;
    Settings.LocalExposureHighlightContrastScale = .78f;
    Settings.bOverride_LocalExposureShadowContrastScale = true;
    Settings.LocalExposureShadowContrastScale = .68f;
    Settings.bOverride_BloomThreshold = true;
    Settings.BloomThreshold = 2.f;
}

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

    const bool bResume = bContinueRequested && !bArrivalDiagnostic;
    const bool bEarnedEntry = !bArrivalDiagnostic && !bResume &&
        ActiveChapter == UChapterDirectorSubsystem::VillageId && bVillagePortalRestored && CanUseVillagePortal(State);
    FOpeningState Entry = bEarnedEntry ? State : MeadowSeed();
    TSet<FName> Defeated, Lit, Claimed;
    const APlayerStart* Anchor = &Start;
    if (bResume)
    {
        int32 Slot;
        const auto* Save = ReadCampaignJournal(Slot, Entry);
        if (!Save || Save->ChapterId != UChapterDirectorSubsystem::MeadowId ||
            !DecodeMeadowHistory(*Save, Route.Num())) return EArrivalResult::Rejected;
        Defeated = Save->DefeatedIds;
        Lit = Save->LitBeaconIds;
        Claimed = Save->MeadowRewardClaims;
        if (Save->CheckpointId != UChapterDirectorSubsystem::MeadowId)
            Anchor = OneTagged<APlayerStart>(*Level, Save->CheckpointId);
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
            for (const auto& Previous : MeadowEncounters[0].Squad)
                if (const auto* PriorGuard = Previous.Get()) Query.AddIgnoredActor(PriorGuard);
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

void AAelorOpeningController::AlertMeadowCamp(const AAelorMeadowGuard& Source, const FVector& KnownPosition)
{
    const int32 Index = MeadowRouteIndex();
    if ((Index != 0 && Index != 2) || !IsMeadowGuardActive(Source)) return;
    for (const auto& Member : MeadowEncounters[Index].Squad)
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
    if (Defeated.MeadowId == WyvernId)
    {
        bBridgeVictoryPending = true;
        NextBridgeAttempt = 0.;
        TickBridgeApproach();
        return;
    }
    if (Index == 2 && Defeated.MeadowId != Sites[2].Enemy)
    {
        const bool bCleared = !NeedsRuinsAmbush();
        if (bCleared) bMeadowCheckpointWritten = WriteMeadowCheckpoint();
        SetFeedback(bCleared ? LOCTEXT("ForestCleared", "The forest patrol is defeated. Enter the ruins.")
            : LOCTEXT("ForestMemberDown", "An ambusher fell."), 3.f);
        return;
    }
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
    if (MeadowLit.Num() >= BeaconTotal - 1) Director()->PrefetchRiverside();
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
    else StartMeadowBossReveal(*Boss);
}

bool AAelorOpeningController::NeedsRuinsAmbush() const
{
    if (MeadowDefeated.Contains(Sites[2].Enemy)) return false;
    for (const FName Id : RuinsIds)
        if (!MeadowDefeated.Contains(Id)) return true;
    return false;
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
    bRuinsClueSeen = bRuinsSquadActive = false;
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
    if (MeadowRouteIndex() != 2 || !NeedsRuinsAmbush() || bRuinsSquadActive || !Clue || !Hero ||
        FVector::DistSquared2D(Hero->GetActorLocation(), Clue->GetActorLocation()) > FMath::Square(1000.) ||
        FMath::Abs(Hero->GetActorLocation().Z - Clue->GetActorLocation().Z) > 350.)
    {
        SetFeedback(LOCTEXT("LampNoTraces", "The Old Lamp finds no hidden traces here."), 2.f);
        return;
    }
    RuinsAmbushStarts = GetWorld()->GetTimeSeconds();
    bRuinsClueSeen = true;
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime))
        UGameplayStatics::PlaySoundAtLocation(this, Sound, Hero->GetActorLocation(), .8f);
    TickRuinsApproach();
    if (bRuinsSquadActive)
    {
        RuinsAttackAfter = GetWorld()->GetTimeSeconds() + 3.2;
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
        SetFeedback(LOCTEXT("LampRevealed", "The Old Lamp reveals a forest patrol. Strike first."), 3.f);
    }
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
        SetFeedback(LOCTEXT("ForestClue", "Dark tracks cross the road. F  ·  Reveal with the Old Lamp"), 5.f);
    }
    if (RuinsAmbushStarts == 0. && Offset.SizeSquared2D() <= FMath::Square(430.))
    {
        if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::GuardTell))
            UGameplayStatics::PlaySoundAtLocation(this, Sound, Clue->GetActorLocation());
        SetFeedback(LOCTEXT("ForestWarning", "Movement in the brush. Ready your weapon."), 3.f);
        RuinsAmbushStarts = Now + 2.2;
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
    RuinsAttackAfter = Now + 1.;
    bRuinsSquadActive = true;
    OnStateChanged.Broadcast();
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
    if (Index == 2 && NeedsRuinsAmbush()) return RuinsApproach();
    const auto& Node = MeadowEncounters[Index];
    if (!IsMeadowEncounterCleared(Index))
    {
        if (Index > 0) return Node.Enemy.IsValid() ? Node.Enemy.Get() : Node.GuardSite.Get();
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
    if (Index == 1 && NeedsBridgeWyvern())
        return BridgeWyvern.IsValid() && !bBridgeVictoryPending
            ? LOCTEXT("Wyvern", "Windgap Wyvern") : LOCTEXT("WindGap", "Bridge Approach");
    if (Index == 2 && NeedsRuinsAmbush()) return LOCTEXT("ForestEdge", "Forest Edge");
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
        : Index == 2 && NeedsRuinsAmbush()
            ? bRuinsSquadActive ? LOCTEXT("ClearAmbush", "Defeat the forest patrol")
                : bRuinsClueSeen ? LOCTEXT("ScoutForest", "Follow the tracks · F Reveal with the Old Lamp")
                    : LOCTEXT("ReachForest", "Follow the road to the forest edge")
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
            if (Index == 0) bSlopeRekindlePending = true;
            if (Index == 2 && MeadowLit.Num() == BeaconTotal) bFinalRekindlePending = true;
            Node.Lamp->SetLit(true, Index != 0);
            UE_LOG(LogTemp, Display, TEXT("Aelor: beacon_id=%s progress=%d/3 xp=%d"),
                *Site.Beacon.ToString(), MeadowLit.Num(), State.XP);
        }
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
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
            : LOCTEXT("MeadowSaved", "Beacon rekindled. Checkpoint saved."), 4.f);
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
    if (!Wyvern || !Wyvern->IsConfigured())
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

void AAelorOpeningPawn::SetMeadowCameraTreatment(bool bEnabled)
{
    if (bEnabled) ApplyMeadowCameraSettings(*View);
}

bool AAelorOpeningPawn::BeginLampLift()
{
    const FName Hand(TEXT("hand_l"));
    auto* HeroMesh = GetMesh();
    const auto* Rig = HeroMesh->GetSkeletalMeshAsset();
    auto* Lantern = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern);
    auto* Lift = LoadObject<UAnimSequence>(nullptr, LampLiftSource);
    if (!Lantern || !Lift || !Rig || Lift->GetSkeleton() != Rig->GetSkeleton() || !HeroMesh->DoesSocketExist(Hand))
        return false;

    CinematicLamp = NewObject<UStaticMeshComponent>(this);
    CinematicLamp->SetStaticMesh(Lantern);
    CinematicLamp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CinematicLamp->SetCanEverAffectNavigation(false);
    CinematicLamp->SetupAttachment(HeroMesh, Hand);
    CinematicLamp->RegisterComponent();
    // Reuse the off-hand raise from the Greystone draught clip and omit the drinking beat.
    LampLiftDuration = Lift->GetPlayLength() * .40f;
    HeroMesh->PlayAnimation(Lift, false);
    HeroMesh->SetPlayRate(0.f);
    if (bBowActive) Bow->SetVisibility(false);
    TickLampLift(0.f);
    return true;
}

void AAelorOpeningPawn::TickLampLift(float Elapsed)
{
    if (!CinematicLamp) return;
    const float Lift = FMath::SmoothStep(.28f, 1.55f, Elapsed);
    const float Lower = FMath::SmoothStep(2.45f, 3.80f, Elapsed);
    GetMesh()->SetPosition((Lift - Lower) * LampLiftDuration, false);
    const FTransform Palm = GetMesh()->GetSocketTransform(TEXT("hand_l"), RTS_World);
    const FBox Bounds = CinematicLamp->GetStaticMesh()->GetBoundingBox();
    const double Scale = 36. / FMath::Max(1., Bounds.GetSize().Z);
    const FVector Handle(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z);
    const FQuat Upright = FRotationMatrix::MakeFromXZ(GetActorForwardVector(), FVector::UpVector).ToQuat();
    const FVector Grip = Palm.TransformPosition(FVector(5, 0, 0));
    CinematicLamp->SetWorldTransform(FTransform(Upright, Grip - Upright.RotateVector(Handle * Scale), FVector(Scale)));
}

void AAelorOpeningPawn::EndLampLift()
{
    if (!CinematicLamp) return;
    CinematicLamp->DestroyComponent();
    CinematicLamp = nullptr;
    if (bBowActive) SetBowActive(true);
    if (auto* Anim = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim))
        GetMesh()->SetAnimInstanceClass(Anim);
}

bool AAelorOpeningController::StartSlopeRekindle(AAelorMeadowBeacon& Beacon)
{
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero || bMeadowCinematic) return false;
    const FVector Flame = Beacon.GetActorLocation() + FVector(0, 0, 65);
    const FVector HeroUpper = Hero->GetActorLocation() + FVector(0, 0, 45);
    const FVector Axis = (Flame - HeroUpper).GetSafeNormal2D();
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Axis);
    MeadowCameraAim = FMath::Lerp(HeroUpper, Flame, .54);
    MeadowCameraEndAim = FMath::Lerp(HeroUpper, Flame, .74);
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
        MeadowCameraStart = MeadowCameraAim + Side * (Direction * 310.) - Axis * 65. + FVector(0, 0, 52);
        MeadowCameraEnd = MeadowCameraEndAim + Side * (Direction * 225.) - Axis * 28. + FVector(0, 0, 35);
        bFrameClear = !CameraBlocked(MeadowCameraAim, MeadowCameraStart) &&
            !CameraBlocked(MeadowCameraEndAim, MeadowCameraEnd) && !CameraBlocked(MeadowCameraStart, MeadowCameraEnd);
        if (bFrameClear) break;
    }
    if (!bFrameClear) return false;

    bSlopeLampShot = BeginMeadowCinematic(*Beacon.GetLevel(), 49.f);
    if (!bSlopeLampShot) return false;
    if (!Hero->BeginLampLift()) UE_LOG(LogTemp, Warning, TEXT("Aelor: CG05 lamp lift assets or socket unavailable"));
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle started"));
    return true;
}

bool AAelorOpeningController::StartMeadowBossReveal(AAelorStoneBridgeCaptain& Boss)
{
    FRotator CurrentView;
    GetPlayerViewPoint(MeadowCameraStart, CurrentView);
    const FVector BossUpper = Boss.GetActorLocation() + FVector(0, 0, 54);
    const FVector Toward = (BossUpper - MeadowCameraStart).GetSafeNormal2D();
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward);
    MeadowCameraAim = BossUpper;
    MeadowCameraEndAim = BossUpper;
    MeadowCameraEnd = MeadowCameraStart + Toward * (Boss.IsGuardian() ? 160. : 114.) +
        Side * (Boss.IsGuardian() ? 52. : -85.) + FVector(0, 0, Boss.IsGuardian() ? 75. : 25.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowBossRevealCamera), false, GetPawn());
    Query.AddIgnoredActor(&Boss);
    if (GetWorld()->SweepTestByChannel(MeadowCameraStart, MeadowCameraEnd, FQuat::Identity,
        ECC_Camera, FCollisionShape::MakeSphere(14), Query))
        MeadowCameraEnd = MeadowCameraStart;
    if (!BeginMeadowCinematic(*Boss.GetLevel(), Boss.IsGuardian() ? 47.f : 42.f)) return false;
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
    FRotator CurrentView;
    GetPlayerViewPoint(MeadowCameraStart, CurrentView);
    const FVector RuinsLight = MeadowEncounters.Last().Lamp->GetActorLocation();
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
    MeadowCameraEndAim = Pillar->GetActorLocation() + FVector(0, 0, 380);
    MeadowCameraEnd = RuinsLight - Toward * 290 + Cross * 175 + FVector(0, 0, 470);
    if (!CameraClear(MeadowCameraEndAim, MeadowCameraEnd, Query))
        MeadowCameraEnd = Pillar->GetActorLocation() - Toward * 660 + FVector(0, 0, 460);
    bFinalLampShot = BeginMeadowCinematic(*Pillar->GetLevel(), 61.f);
    if (bFinalLampShot)
    {
        FinalLightStage = 0;
        ShowFinalLightStage(1);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 final light network started"));
    }
    return bFinalLampShot;
}

void AAelorOpeningController::ShowFinalLightStage(int32 Stage)
{
    if (Stage <= FinalLightStage) return;
    FinalLightStage = Stage;
    if (MeadowEncounters.IsValidIndex(Stage - 1))
        if (auto* Lamp = MeadowEncounters[Stage - 1].Lamp.Get()) Lamp->FlashRouteLight();
    if (Stage == BeaconTotal + 1) UpdateMeadowPillar();
}

bool AAelorOpeningController::BeginMeadowCinematic(ULevel& Level, float FieldOfView)
{
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero || bMeadowCinematic) return false;
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = &Level;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Camera = GetWorld()->SpawnActor<ACameraActor>(MeadowCameraStart,
        (MeadowCameraAim - MeadowCameraStart).Rotation(), Spawn);
    if (!Camera) return false;
    Camera->GetCameraComponent()->SetFieldOfView(FieldOfView);
    ApplyMeadowCameraSettings(*Camera->GetCameraComponent());
    auto* Lens = Camera->GetCameraComponent();
    Lens->PostProcessSettings.bOverride_MotionBlurAmount = true;
    Lens->PostProcessSettings.MotionBlurAmount = 0.f;
    Lens->bConstrainAspectRatio = false;
    MeadowCamera = Camera;
    MeadowShotElapsed = 0.f;
    bMeadowCinematic = true;
    Hero->CancelStrike();
    Hero->CancelDraught();
    Hero->CancelBow();
    Hero->StopJumping();
    Hero->ConsumeMovementInputVector();
    Hero->GetCharacterMovement()->StopMovementImmediately();
    FlushPressedKeys();
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    MeadowCinematicOverlay = CreateWidget<UAelorSlopeRekindleOverlay>(this, UAelorSlopeRekindleOverlay::StaticClass());
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->AddToViewport(5);
    SetViewTarget(Camera);
    return true;
}

void AAelorOpeningController::TickMeadowCinematic(float DeltaTime)
{
    const float ShotDuration = bRiversideRescueScene ? 9.f : bRiversideScene ? 6.f : bFinalLampShot ? 8.f : MeadowBossRevealSubject.IsValid() ? 5.f
        : bSlopeLampShot ? 4.f : 3.6f;
    auto* Camera = MeadowCamera.Get();
    MeadowShotElapsed += DeltaTime;
    if (!Camera || MeadowShotElapsed >= ShotDuration)
    {
        FinishMeadowCinematic(true);
        return;
    }
    const float T = FMath::SmoothStep(0.f, ShotDuration, MeadowShotElapsed);
    FVector Position = FMath::Lerp(MeadowCameraStart, MeadowCameraEnd, T);
    FVector Aim = FMath::Lerp(MeadowCameraAim, MeadowCameraEndAim, T);
    if (bRiversideRescueScene)
    {
        if (bRiversideRescueLamp)
            if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->TickLampLift(MeadowShotElapsed);
        if (!bRiversideRescueRevealed && MeadowShotElapsed >= 4.5f)
        {
            bRiversideRescueRevealed = true;
            PresentOrenRescue(true);
        }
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
        const int32 Stage = FMath::Min(1 + FMath::FloorToInt(MeadowShotElapsed / 1.5f), BeaconTotal + 1);
        for (int32 Next = FinalLightStage + 1; Next <= Stage; ++Next) ShowFinalLightStage(Next);
        if (CascadeViews.IsValidIndex(Stage - 1))
        {
            const FTransform& View = CascadeViews[Stage - 1];
            Camera->SetActorLocationAndRotation(View.GetLocation(), View.GetRotation());
            return;
        }
        Position = MeadowCameraEnd + FVector(0, 0, 90.f * FMath::SmoothStep(4.5f, ShotDuration, MeadowShotElapsed));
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
    if (bRiversideScene)
    {
        bRiversideScene = false;
        if (bRestoreControl) ArmRiversideBoss();
    }
    const bool bRescue = bRiversideRescueScene;
    bRiversideRescueScene = false;
    if (bRiversideRescueLamp)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
    bRiversideRescueLamp = false;
    if (bRescue && bRestoreControl && MeadowCamera.IsValid()) FinishRiversideRescue();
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
        UpdateMeadowPillar();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 final light handback elapsed=%.2f"), MeadowShotElapsed);
    }
    if (bSlope)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
    if (bRestoreControl)
        if (auto* Wyvern = MeadowRevealSubject.Get()) Wyvern->ArmAfterReveal();
    MeadowRevealSubject.Reset();
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->RemoveFromParent();
    MeadowCinematicOverlay = nullptr;
    if (bRestoreControl)
    {
        if (GetPawn()) SetViewTarget(GetPawn());
        if (HUD && Mode == EMode::Playing) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
        if (Mode == EMode::Playing) BindGameInput();
        if (bFinal) SetFeedback(LOCTEXT("PillarOpen", "The three lights have opened the Riverside pillar."), 4.f);
        if (bSlope)
        {
            SetFeedback(LOCTEXT("MeadowSaved", "Beacon rekindled. Checkpoint saved."), 4.f);
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle handback elapsed=%.2f"), MeadowShotElapsed);
        }
    }
    if (auto* Camera = MeadowCamera.Get()) Camera->Destroy();
    MeadowCamera.Reset();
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

bool AAelorOpeningController::HasRiversideBeaconHistory(const TSet<FName>& Lit)
{
    if (Lit.Num() != BeaconTotal) return false;
    for (const auto& Site : Sites)
        if (!Lit.Contains(Site.Beacon)) return false;
    return true;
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
    Save->bMeadowCampaignEligible = !bMeadowEntrySeeded;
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

bool AAelorOpeningController::DecodeMeadowHistory(const UAelorOpeningSave& Save, int32 RouteCount)
{
    TSet<FName> KnownDefeats, KnownBeacons, KnownClaims;
    for (const FName Id : SlopeIds) KnownDefeats.Add(Id);
    if (RouteCount >= 2 && Save.LitBeaconIds.Contains(Sites[0].Beacon)) KnownDefeats.Add(WyvernId);
    if (RouteCount >= 3 && Save.LitBeaconIds.Contains(Sites[1].Beacon))
        for (const FName Id : RuinsIds) KnownDefeats.Add(Id);

    FName Anchor = UChapterDirectorSubsystem::MeadowId;
    bool bPreviousLit = true;
    for (int32 Index = 0; Index < RouteCount; ++Index)
    {
        const auto& Site = Sites[Index];
        if (bPreviousLit) KnownDefeats.Add(Site.Enemy);
        const bool bDefeated = bPreviousLit && Save.DefeatedIds.Contains(Site.Enemy);
        if (bDefeated && !Site.Reward.IsNone()) KnownClaims.Add(Site.Reward);
        bPreviousLit = bDefeated && Save.LitBeaconIds.Contains(Site.Beacon);
        if (bPreviousLit)
        {
            KnownBeacons.Add(Site.Beacon);
            Anchor = Site.Checkpoint;
        }
    }
    if (Save.CheckpointId != Anchor || KnownBeacons.Num() != Save.LitBeaconIds.Num()) return false;
    for (const FName Id : Save.DefeatedIds)
        if (!KnownDefeats.Contains(Id)) return false;
    for (const FName Id : Save.MeadowRewardClaims)
        if (!KnownClaims.Contains(Id)) return false;
    return true;
}

bool AAelorOpeningController::ReadMeadowCheckpoint(FOpeningState& Out, TSet<FName>& Defeated, TSet<FName>& Lit,
    TSet<FName>& Claimed, FName& Anchor) const
{
    int32 Slot;
    const auto* Save = bMeadowEntrySeeded
        ? Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromSlot(MeadowSlot, 0))
        : ReadCampaignJournal(Slot, Out);
    if (!Save || Save->ChapterId != UChapterDirectorSubsystem::MeadowId ||
        Save->bMeadowCampaignEligible == bMeadowEntrySeeded ||
        !DecodeMeadowHistory(*Save, MeadowEncounters.Num())) return false;
    if (bMeadowEntrySeeded && (!Save->ResolveProgress(2, Out) ||
        Out.Inventory.Count(FAelorInventory::OldLamp) != 1 || !Out.Inventory.HasSwordEquipped())) return false;
    Defeated = Save->DefeatedIds;
    Lit = Save->LitBeaconIds;
    Claimed = Save->MeadowRewardClaims;
    Anchor = Save->CheckpointId;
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
    FinishMeadowCinematic(true);
    if (!RestoreMeadow(Progress, *Point, Defeated, Lit, Claimed)) return;
    bSlopeRekindlePending = false;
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
        else if (Defeated.Contains(Sites[Index].Enemy)) SpawnMeadowReward(Index);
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
