#include "Chapters/Ch03_Riverside.h"

#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Sound/SoundBase.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/Level.h"
#include "Engine/StreamableManager.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "MaterialShaderPrecompileMode.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TimerManager.h"
#include "UI/AelorOpeningUI.h"

namespace AelorArrivalAssets
{
extern const TCHAR RiversideHomewardPortal[];
}

#define LOCTEXT_NAMESPACE "AelorRiverside"

namespace
{
const FName LookoutTag(TEXT("Riverside_Lookout"));
const FName SupplyTag(TEXT("Riverside_PreparationSupply"));
const FName VictoryLootTag(TEXT("Riverside_VictoryLoot"));
const FName ArenaTag(TEXT("Riverside_RampageHome"));
const FName ArenaMarkerTag(TEXT("Riverside_RuinsApproach"));
constexpr int32 SupplyDraughts = 2;
constexpr int32 VictoryDraughts = 3;
const FLinearColor CorruptionLight(1.f, .20f, .07f);
const FLinearColor PurificationLight(1.f, .72f, .30f);

bool FindArenaFloor(const ULevel& Level, const APlayerStart& Start,
    const AAelorRiversideLookout& Lookout, FVector& Center)
{
    const FVector LookoutPoint = Lookout.GetActorLocation();
    const FVector Forward = (LookoutPoint - Start.GetActorLocation()).GetSafeNormal2D();
    const FVector Right(-Forward.Y, Forward.X, 0);
    TArray<FVector, TInlineAllocator<5>> Sites;
    for (const AActor* Actor : Level.Actors)
        if (IsValid(Actor) && Actor->ActorHasTag(ArenaTag)) Sites.Add(Actor->GetActorLocation());
    if (Sites.Num() > 1) return false;
    if (Sites.IsEmpty())
    {
        Sites.Add(LookoutPoint + Forward * 820.);
        Sites.Add(LookoutPoint + Forward * 860. + Right * 440.);
        Sites.Add(LookoutPoint + Forward * 860. - Right * 440.);
        Sites.Add(LookoutPoint + Right * 990.);
        Sites.Add(LookoutPoint - Right * 990.);
    }

    for (const FVector& Site : Sites)
    {
        if (FVector::Dist2D(Site, Start.GetActorLocation()) < 1400.) continue;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideArenaFloor), false, &Lookout);
        UWorld* World = Start.GetWorld();
        FHitResult Floor;
        if (!World->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 160),
            Site - FVector(0, 0, 160), ECC_Visibility, Query) || !Floor.GetActor() ||
            ULevelInstanceSubsystem::GetOwningLevel(Floor.GetActor()->GetLevel(), true) != &Level || Floor.ImpactNormal.Z < .75) continue;
        const FVector Candidate = Floor.ImpactPoint + FVector(0, 0, AAelorRiversideRampage::HalfHeight + 5.f);
        if (World->OverlapBlockingTestByProfile(Candidate, FQuat::Identity, TEXT("Pawn"),
            FCollisionShape::MakeCapsule(AAelorRiversideRampage::Radius, AAelorRiversideRampage::HalfHeight),
            Query)) continue;
        Center = Candidate;
        return true;
    }
    return false;
}

AAelorMeadowBeacon* SpawnRiversidePickup(ULevel& Level, const APlayerStart& Start,
    const AAelorOpeningLandmark& Lookout, FName Tag, const AActor* Gate = nullptr, const AActor* SupplyToAvoid = nullptr)
{
    UWorld* World = Start.GetWorld();
    const FVector Anchor = Start.GetActorLocation();
    TArray<FVector, TInlineAllocator<32>> Offsets = {FVector(285, 0, 0), FVector(290, 200, 0),
        FVector(290, -200, 0), FVector(0, 320, 0), FVector(0, -320, 0)};
    if (Tag == VictoryLootTag)
    {
        Offsets.Emplace(-285, 0, 0);
        Offsets.Emplace(-310, 160, 0);
        Offsets.Emplace(-310, -160, 0);
        Offsets.Emplace(-400, 0, 0);
        // A live rescue can have both the Homeward Gate and unused supplies occupying
        // the short offsets. Sample the rest of the arrival clearing as well.
        for (const double Radius : {430., 560., 690.})
            for (int32 Bearing = 0; Bearing < 8; ++Bearing)
                Offsets.Add(FRotator(0, Bearing * 45., 0).RotateVector(FVector(Radius, 0, 0)));
    }
    // Two landmark interaction radii must fit between the spoils and the Gate.
    constexpr double HomewardInteractionClearance = 450.;
    int32 Reserved = 0, Unsupported = 0, Obstructed = 0;
    for (const FVector& Offset : Offsets)
    {
        const FVector Site = Anchor + Start.GetActorRotation().RotateVector(Offset);
        if (FVector::DistSquared2D(Site, Lookout.GetActorLocation()) < FMath::Square(240.) ||
            (Gate && FVector::DistSquared2D(Site, Gate->GetActorLocation()) < FMath::Square(HomewardInteractionClearance)) ||
            (SupplyToAvoid && FVector::DistSquared2D(Site, SupplyToAvoid->GetActorLocation()) < FMath::Square(235.)))
        {
            ++Reserved;
            continue;
        }
        FHitResult Floor;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideSupply), false, &Lookout);
        Query.AddIgnoredActor(&Start);
        if (Gate) Query.AddIgnoredActor(Gate);
        if (SupplyToAvoid) Query.AddIgnoredActor(SupplyToAvoid);
        if (APawn* Hero = UGameplayStatics::GetPlayerPawn(World, 0)) Query.AddIgnoredActor(Hero);
        if (!World->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 60),
            Site - FVector(0, 0, 170), ECC_Visibility, Query) || !Floor.GetActor() ||
            Floor.GetActor()->GetLevel() != &Level || Floor.ImpactNormal.Z < .75 ||
            FMath::Abs(Anchor.Z - 88. - Floor.ImpactPoint.Z) > 55.)
        {
            ++Unsupported;
            continue;
        }

        const FVector StandingPoint = Floor.ImpactPoint + FVector(0, 0, 90);
        if (World->SweepTestByProfile(Anchor + FVector(0, 0, 8), StandingPoint, FQuat::Identity,
            TEXT("Pawn"), FCollisionShape::MakeCapsule(34.f, 80.f), Query))
        {
            ++Obstructed;
            continue;
        }
        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = &Level;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Supply = World->SpawnActor<AAelorMeadowBeacon>(Floor.ImpactPoint + FVector(0, 0, 20),
            Start.GetActorRotation(), Spawn);
        if (!Supply) return nullptr;
        Supply->ConfigureReward();
        Supply->Kind = EOpeningLandmark::RiversideSupply;
        Supply->Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Supply->Tags.Add(Tag);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside pickup %s at %s gate_clearance=%.0f"),
            *Tag.ToString(), *Supply->GetActorLocation().ToCompactString(),
            Gate ? FVector::Dist2D(Site, Gate->GetActorLocation()) : 0.);
        return Supply;
    }
    UE_LOG(LogTemp, Warning, TEXT("Aelor: Riverside pickup %s has no supported position reserved=%d unsupported=%d obstructed=%d"),
        *Tag.ToString(), Reserved, Unsupported, Obstructed);
    return nullptr;
}

constexpr int32 RiversideLumenAtlasSize = 4608;

IConsoleVariable* FindLumenAtlasSize()
{
    return IConsoleManager::Get().FindConsoleVariable(TEXT("r.LumenScene.SurfaceCache.AtlasSize"));
}
}

AAelorRiversideLookout::AAelorRiversideLookout()
{
    Kind = EOpeningLandmark::RiversideLookout;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Solid->SetCanEverAffectNavigation(false);
}

void AAelorRiversideLookout::BeginPlay()
{
    Super::BeginPlay();
    if (IsNetMode(NM_DedicatedServer)) return;

    auto& Console = IConsoleManager::Get();
    const IConsoleVariable* Quality = Console.FindConsoleVariable(TEXT("sg.GlobalIlluminationQuality"));
    IConsoleVariable* AtlasSize = FindLumenAtlasSize();
    if (!Quality || Quality->GetInt() < 2 || !AtlasSize || AtlasSize->GetInt() >= RiversideLumenAtlasSize ||
        (AtlasSize->GetFlags() & ECVF_SetByMask) >= ECVF_SetByCommandline) return;

    // The Homeward view exceeds High's default atlas while the arena and
    // riverbanks share the cache. Keep the larger atlas scoped to this level.
    PreviousLumenAtlasSize = AtlasSize->GetInt();
    AtlasSize->SetWithCurrentPriority(RiversideLumenAtlasSize);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Lumen atlas %d -> %d"),
        PreviousLumenAtlasSize.GetValue(), AtlasSize->GetInt());
}

void AAelorRiversideLookout::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (PreviousLumenAtlasSize.IsSet())
    {
        if (IConsoleVariable* AtlasSize = FindLumenAtlasSize();
            AtlasSize && AtlasSize->GetInt() == RiversideLumenAtlasSize &&
            (AtlasSize->GetFlags() & ECVF_SetByMask) < ECVF_SetByCommandline)
        {
            AtlasSize->SetWithCurrentPriority(PreviousLumenAtlasSize.GetValue());
            UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Lumen atlas restored to %d"), AtlasSize->GetInt());
        }
        PreviousLumenAtlasSize.Reset();
    }
    Super::EndPlay(EndPlayReason);
}

bool AAelorOpeningController::IsRiverside() const
{
    return ActiveChapter == UChapterDirectorSubsystem::RiversideId;
}

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareRiverside(
    ULevel* Level, const APlayerStart& Start)
{
    AAelorRiversideLookout* Destination = nullptr;
    for (AActor* Actor : Level->Actors)
        if (auto* Lookout = Cast<AAelorRiversideLookout>(Actor); IsValid(Lookout) && Lookout->ActorHasTag(LookoutTag))
        {
            if (Destination) return EArrivalResult::Rejected;
            Destination = Lookout;
        }
    if (!Destination || FVector::Dist2D(Start.GetActorLocation(), Destination->GetActorLocation()) < 200.)
        return EArrivalResult::Rejected;

    // Destination support must belong to this authored level, not a still-active source.
    FHitResult Floor;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideArrival), false, GetPawn());
    Query.AddIgnoredActor(Destination);
    const FVector Anchor = Start.GetActorLocation();
    GetWorld()->LineTraceSingleByChannel(Floor, Anchor - FVector(0, 0, 45),
        Anchor - FVector(0, 0, 155), ECC_Visibility, Query);
    const AActor* Support = Floor.GetActor();
    const ULevel* SupportLevel = Support ? ULevelInstanceSubsystem::GetOwningLevel(Support->GetLevel(), true) : nullptr;
    if (SupportLevel != Level)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Riverside landing support rejected actor=%s owner=%s expected=%s"),
            *GetNameSafe(Support), *GetNameSafe(SupportLevel), *GetNameSafe(Level));
        return EArrivalResult::Rejected;
    }

    FOpeningState Diagnostic;
    Diagnostic.Step = EOpeningStep::Checkpoint;
    Diagnostic.Inventory = FAelorInventory::DiagnosticKit();
    const bool bFromPillar = (IsMeadow() || bFreshPillarArrival) && bMeadowRiversideTravel && HasRiversideBeaconHistory(MeadowLit);
    const bool bFromContinue = bContinueRequested && !bArrivalDiagnostic;
    const bool bEligiblePillar = bFromPillar && !bMeadowEntrySeeded && !bArrivalDiagnostic;
    bool bSurveyed = false;
    bool bClaimedSupply = false;
    bool bClaimedVictoryLoot = false;
    bool bDefeatedRampage = false;
    bool bRescued = false;
    TSet<FName> Lit, Defeated, Claimed;
    if (bFromPillar)
    {
        Diagnostic = State;
        Lit = MeadowLit;
        Defeated = MeadowDefeated;
        Claimed = MeadowClaimed;
    }
    else if (bFromContinue)
    {
        const auto* Save = PendingCampaignArrival(Diagnostic);
        if (!Save || Save->ChapterId != UChapterDirectorSubsystem::RiversideId)
            return EArrivalResult::Rejected;
        Lit = Save->LitBeaconIds;
        Defeated = Save->DefeatedIds;
        Claimed = Save->MeadowRewardClaims;
        bSurveyed = Save->bRiversideLookoutSurveyed;
        bClaimedSupply = Save->bRiversideSupplyClaimed;
        bDefeatedRampage = Save->bRiversideRampageDefeated;
        bRescued = bDefeatedRampage && Save->bRiversideOrenRescued;
        bClaimedVictoryLoot = bRescued && Save->bRiversideVictoryLootClaimed;
    }
    if (!bFromContinue && !bFromPillar)
    {
        Diagnostic.bBowChestOpened = Diagnostic.bBowChestClaimed = Diagnostic.Inventory.TryClaimBowChest();
        Diagnostic.Inventory.TrySetEquipment(FAelorInventory::PatrolBow, EAelorEquipmentSlot::Ranged, true);
    }
    FVector ArenaCenter = FVector::ZeroVector;
    const bool bArenaSupported = FindArenaFloor(*Level, Start, *Destination, ArenaCenter);
    if (!bArenaSupported && !bDefeatedRampage)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Riverside arena has no supported Rampage home"));
        return EArrivalResult::Rejected;
    }

    auto CommitEntry = [&]
    {
        if (!bEligiblePillar) return true;

        // Campaign promotion requires the committed source checkpoint as well as
        // the live crossing. A failed landing leaves that checkpoint available.
        const auto* Source = RunCheckpoint.Get();
        if (!Source || Source->ChapterId != UChapterDirectorSubsystem::MeadowId ||
            !Source->bMeadowCampaignEligible || !HasRiversideBeaconHistory(Source->LitBeaconIds))
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: campaign crossing requires a saved three-lamp Meadow checkpoint"));
            return false;
        }

        auto* Save = NewObject<UAelorOpeningSave>();
        Save->Version = UAelorOpeningSave::CurrentVersion;
        Save->ChapterId = Save->CheckpointId = UChapterDirectorSubsystem::RiversideId;
        Save->Progress = Diagnostic;
        Save->LitBeaconIds = Lit;
        Save->DefeatedIds = Defeated;
        Save->MeadowRewardClaims = Claimed;
        return WriteCampaignJournal(*Save);
    };
    if (!SpawnAt(Start, Diagnostic, Destination, nullptr, CommitEntry)) return EArrivalResult::Rejected;

    bFreshPillarArrival = false;
    LockOldMeadow();
    LockOldRiverside();
    bRiversideCampaign = bEligiblePillar || bFromContinue;
    bLookoutInspected = bSurveyed;
    bRiversideSupplyClaimed = bClaimedSupply;
    bRiversideVictoryLootClaimed = bClaimedVictoryLoot;
    bRiversideRampageDefeated = bDefeatedRampage;
    RiversideArrival = const_cast<APlayerStart*>(&Start);
    RiversideRecoveryState = Diagnostic;
    bRiversideOrenRescued = bRescued;
    RiversideArenaCenter = ArenaCenter;
    bRiversideArenaReady = bArenaSupported;
    if (bRiversideArenaReady && !bDefeatedRampage)
    {
        FActorSpawnParameters MarkerSpawn;
        MarkerSpawn.OverrideLevel = Level;
        auto* Marker = GetWorld()->SpawnActor<ATargetPoint>(
            RiversideArenaCenter - FVector(0, 0, AAelorRiversideRampage::HalfHeight - 40.),
            FRotator::ZeroRotator, MarkerSpawn);
        if (Marker)
        {
            Marker->Tags.Add(ArenaMarkerTag);
            RiversideArenaMarker = Marker;
        }
        if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
        {
            FActorSpawnParameters Spawn;
            Spawn.OverrideLevel = Level;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            RiversideNavBounds = GetWorld()->SpawnActor<AAelorMeadowNavBounds>(
                RiversideArenaCenter, FRotator::ZeroRotator, Spawn);
            if (auto* Bounds = RiversideNavBounds.Get()) Nav->OnNavigationBoundsUpdated(Bounds);
        }
    }
    if (!bClaimedSupply) RiversideSupply = SpawnRiversidePickup(*Level, Start, *Destination, SupplyTag);
    UpdateRiversideSupply();
    RiversideMeadowLit = MoveTemp(Lit);
    RiversideMeadowDefeated = MoveTemp(Defeated);
    RiversideMeadowClaimed = MoveTemp(Claimed);
    Isha.Reset();
    Chest.Reset();
    RiversideLookout = Destination;
    BuildRiversideRescueProps(*Level);
    ArrivalProgress = Diagnostic;
    return EArrivalResult::Ready;
}

void AAelorOpeningController::LockOldRiverside()
{
    RetireRiversideBoss();
    if (auto* Bounds = RiversideNavBounds.Get()) Bounds->Destroy();
    RiversideNavBounds.Reset();
    RiversideBossAssets.Reset();
    RiversideArrival.Reset();
    if (auto* ReturnPoint = RiversideReturn.Get()) ReturnPoint->Destroy();
    RiversideReturn.Reset();
    RiversideCore.Reset();
    RiversideOren.Reset();
    RiversideBindings.Reset();
    RiversideOrenChains.Reset();
    RiversideRescueAssets.Reset();
    RiversideRescueAfter = 0.;
    bRiversideOrenRescued = false;
    RiversideLookout.Reset();
    if (auto* Marker = RiversideArenaMarker.Get()) Marker->Destroy();
    RiversideArenaMarker.Reset();
    bRiversideArenaReady = bRiversideRampageDefeated = bRiversidePackChanged = false;
    if (auto* Supply = RiversideSupply.Get()) Supply->Destroy();
    RiversideSupply.Reset();
    if (auto* Loot = RiversideVictoryLoot.Get()) Loot->Destroy();
    RiversideVictoryLoot.Reset();
    bRiversideVictoryLootClaimed = false;
    bLookoutInspected = bRiversideSupplyClaimed = false;
    bRiversideCampaign = bRiversideSavePending = false;
    RiversideMeadowLit.Reset();
    RiversideMeadowDefeated.Reset();
    RiversideMeadowClaimed.Reset();
}

void AAelorOpeningController::PresentRiversideArrival(bool bDirect)
{
    if (bRiversideArenaReady && !bRiversideRampageDefeated)
    {
        TArray<FSoftObjectPath> ArenaPaths = AAelorRiversideRampage::AssetPaths();
        if (GetWorld()->WorldType == EWorldType::PIE)
            ArenaPaths.Emplace(AelorArrivalAssets::RiversideBossScore);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside arena assets queued now=%.6f"), FPlatformTime::Seconds());
        RiversideBossAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
            MoveTemp(ArenaPaths), FStreamableDelegate::CreateWeakLambda(this, [this]
            {
                if (IsRiverside())
                    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside arena package load complete now=%.6f"),
                        FPlatformTime::Seconds());
            }), -5);
    }
    TArray<FSoftObjectPath> RescuePaths;
    for (const TCHAR* Path : AelorArrivalAssets::RiversideRescue) RescuePaths.Emplace(Path);
    RescuePaths.Emplace(AelorArrivalAssets::RiversideHomewardPortal);
    RiversideRescueAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(RescuePaths),
        FStreamableDelegate::CreateWeakLambda(this, [this]
        {
            if (IsRiverside() && bRiversideOrenRescued) PresentRiversideReturn();
        }), -5);
    const bool bReveal = bShowRiversideArrivalReveal;
    bShowRiversideArrivalReveal = false;
    if (!bReveal || !StartRiversideArrivalReveal()) NoteRiversideTravelControl();
    if (bRiversideOrenRescued) PresentRiversideReturn();
    if (bRiversideSavePending)
        SetFeedback(WithInteractKey(LOCTEXT("ArrivalSaveRetry", "Checkpoint unavailable. Press {0} to retry.")), 0.f);
    else if (!bLookoutInspected)
        SetFeedback(LOCTEXT("LookoutArrival", "Follow the bank to the lookout. The old lamp is pulling toward the ruins."), 7.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside ready diagnostic_seed=%d direct=%d campaign_saved=%d xp=%d"),
        !bRiversideCampaign, bDirect, bRiversideCampaign && !bRiversideSavePending, State.XP);
}

void AAelorOpeningController::NoteRiversideTravelControl()
{
    if (PillarCrossingSettledAt <= 0.) return;
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 settlement-to-control ms=%.1f"),
        (FPlatformTime::Seconds() - PillarCrossingSettledAt) * 1000.);
    PillarCrossingSettledAt = 0.;
}

UAelorOpeningSave* AAelorOpeningController::MakeRiversideCheckpoint() const
{
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::RiversideId;
    Save->CheckpointId = UChapterDirectorSubsystem::RiversideId;
    Save->Progress = State;
    Save->DefeatedIds = RiversideMeadowDefeated;
    Save->LitBeaconIds = RiversideMeadowLit;
    Save->MeadowRewardClaims = RiversideMeadowClaimed;
    Save->bRiversideLookoutSurveyed = bLookoutInspected;
    Save->bRiversideSupplyClaimed = bRiversideSupplyClaimed;
    Save->bRiversideVictoryLootClaimed = bRiversideVictoryLootClaimed;
    Save->bRiversideRampageDefeated = bRiversideRampageDefeated;
    Save->bRiversideOrenRescued = bRiversideOrenRescued;
    return Save;
}

bool AAelorOpeningController::SaveRiversideProgress()
{
    if (!IsRiverside() || (!IsPlaying() && Mode != EMode::Skills && Mode != EMode::Inventory) || !bRiversideCampaign) return false;
    return WriteCampaignJournal(*MakeRiversideCheckpoint());
}

void AAelorOpeningController::InspectRiversideLookout()
{
    if (bLookoutInspected) return;
    bLookoutInspected = true;
    UpdateRiversideSupply();
    CommitRiversideState();
    UpdateFocus();
    SetFeedback(bRiversideSavePending
        ? WithInteractKey(LOCTEXT("ClueSaveRetry", "Oren's lampmark leads to the corrupted core. Checkpoint unavailable. Press {0} to retry."))
        : LOCTEXT("RiversideClue", "Oren's lampmark points to the ruins across the river. The pulse beneath them is the corrupted core."),
        bRiversideSavePending ? 0.f : 13.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside lookout surveyed campaign=%d save_pending=%d"),
        bRiversideCampaign, bRiversideSavePending);
}

void AAelorOpeningController::UpdateRiversideSupply()
{
    if (auto* Supply = RiversideSupply.Get())
    {
        Supply->SetActorHiddenInGame(!bLookoutInspected || bRiversideSupplyClaimed);
        Supply->SetActorEnableCollision(bLookoutInspected && !bRiversideSupplyClaimed);
    }
}

void AAelorOpeningController::ClaimRiversideSupply()
{
    if (!bLookoutInspected || bRiversideSupplyClaimed || !RiversideSupply.IsValid()) return;
    if (!State.Inventory.TryAdd(FAelorInventory::HealingDraught, SupplyDraughts))
    {
        SetFeedback(LOCTEXT("SupplyFull", "Your pack is full. The draughts will stay here."), 5.f);
        return;
    }

    bRiversideSupplyClaimed = true;
    UpdateRiversideSupply();
    CommitRiversideState();
    UpdateFocus();
    SetFeedback(bRiversideSavePending
        ? WithInteractKey(LOCTEXT("SupplySaveRetry", "Two healing draughts taken. Checkpoint unavailable. Press {0} to retry."))
        : LOCTEXT("SupplyClaimed", "Two healing draughts added to your pack."),
        bRiversideSavePending ? 0.f : 5.f);
}

void AAelorOpeningController::PresentRiversideVictoryLoot()
{
    if (!bRiversideOrenRescued || bRiversideSavePending ||
        bRiversideVictoryLootClaimed || RiversideVictoryLoot.IsValid()) return;
    const auto* Start = RiversideArrival.Get();
    const auto* Lookout = RiversideLookout.Get();
    if (Start && Lookout)
        RiversideVictoryLoot = SpawnRiversidePickup(*Start->GetLevel(), *Start, *Lookout, VictoryLootTag,
            RiversideReturn.Get(), bRiversideSupplyClaimed ? nullptr : RiversideSupply.Get());
}

void AAelorOpeningController::ClaimRiversideVictoryLoot()
{
    auto* Loot = RiversideVictoryLoot.Get();
    if (!bRiversideOrenRescued || bRiversideSavePending || bRiversideVictoryLootClaimed || !Loot) return;
    FAelorInventory BeforeClaim = State.Inventory;
    if (!State.Inventory.TryAdd(FAelorInventory::HealingDraught, VictoryDraughts))
    {
        SetFeedback(LOCTEXT("VictoryLootFull", "Your pack is full. The victory spoils will stay here."), 5.f);
        return;
    }
    bRiversideVictoryLootClaimed = true;
    if (bRiversideCampaign && !SaveRiversideProgress())
    {
        State.Inventory = MoveTemp(BeforeClaim);
        bRiversideVictoryLootClaimed = false;
        SetFeedback(LOCTEXT("VictoryLootRetry", "Checkpoint unavailable. The victory spoils will stay here."), 5.f);
        return;
    }
    RiversideRecoveryState = State;
    RiversideVictoryLoot.Reset();
    Loot->Destroy();
    UpdateFocus();
    SetFeedback(LOCTEXT("VictoryLootClaimed", "Victory spoils: three healing draughts added to your pack."), 5.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside victory loot claimed campaign=%d"), bRiversideCampaign);
}

AActor* AAelorOpeningController::RiversideObjective() const
{
    if (bRiversideRampageDefeated)
    {
        if (RiversideReturn.IsValid()) return RiversideReturn.Get();
        if (bRiversideOrenRescued && RiversideOren.IsValid()) return RiversideOren.Get();
        if (RiversideCore.IsValid()) return RiversideCore.Get();
        return RiversideLookout.Get();
    }
    if (!bLookoutInspected) return RiversideLookout.Get();
    if (auto* Boss = ActiveRiversideBoss()) return Boss;
    auto* Marker = RiversideArenaMarker.Get();
    auto* Supply = RiversideSupply.Get();
    const APawn* Hero = GetPawn();
    if (!bRiversideBossRevealed && !bRiversideSupplyClaimed && Supply &&
        (!Marker || (Hero && Supply->InRange(*Hero))))
        return Supply;
    return Marker;
}

FText AAelorOpeningController::RiversideObjectiveName() const
{
    if (RiversideReturn.IsValid()) return LOCTEXT("HomewardGate", "Homeward Gate");
    if (bRiversideRampageDefeated) return bRiversideOrenRescued ? LOCTEXT("Aftermath", "Riverside Refuge")
        : LOCTEXT("Core", "Corrupted Core");
    if (!bLookoutInspected) return LOCTEXT("LookoutName", "Riverside Lookout");
    if (RiversideSupply.IsValid() && RiversideObjective() == RiversideSupply.Get())
        return LOCTEXT("Preparation", "Riverside Supplies");
    if (const auto* Boss = ActiveRiversideBoss()) return Boss->EncounterName();
    return LOCTEXT("Ruins", "Riverside Ruins");
}

FText AAelorOpeningController::RiversideObjectiveText() const
{
    if (RiversideReturn.IsValid()) return LOCTEXT("ReturnHome", "Return to the village");
    if (bRiversideRampageDefeated) return bRiversideOrenRescued
        ? LOCTEXT("Rescued", "Oren is safe. The rift is closed.")
        : LOCTEXT("PurifyCore", "Purify the core with the Old Lamp");
    if (!bLookoutInspected) return LOCTEXT("ReachLookout", "Survey the riverside lookout");
    if (ActiveRiversideBoss()) return LOCTEXT("DefeatRampage", "Defeat the Rift Rampage");
    if (RiversideSupply.IsValid() && RiversideObjective() == RiversideSupply.Get())
        return LOCTEXT("CollectPreparation", "Prepare with the riverside supplies");
    return bRiversideArenaReady ? LOCTEXT("ReachArena", "Approach the ruins beyond the lookout")
        : LOCTEXT("LookoutComplete", "Lookout surveyed");
}

void AAelorOpeningController::CommitRiversideState()
{
    bRiversideSavePending = bRiversideCampaign && !SaveRiversideProgress();
    if (!bRiversideSavePending)
    {
        RiversideRecoveryState = State;
        if (bRiversideOrenRescued) PresentRiversideReturn();
    }
}

bool AAelorOpeningController::CanFightRiverside(const AAelorRiversideRampage& Boss) const
{
    const APawn* Hero = GetPawn();
    return IsRiverside() && IsPlaying() && Hero && State.CurrentHealth > 0 && bRiversideBossRevealed &&
        !bRiversideRampageDefeated && RiversideBoss.Get() == &Boss;
}

AAelorRiversideRampage* AAelorOpeningController::ActiveRiversideBoss() const
{
    auto* Boss = RiversideBoss.Get();
    return Boss && Boss->IsEngaged() ? Boss : nullptr;
}

void AAelorOpeningController::TickRiverside()
{
    const APawn* Hero = GetPawn();
    if (!IsPlaying() || !Hero || bRiversideSavePending) return;
    if (bRiversideRampageDefeated)
    {
        if (!bRiversideOrenRescued && GetWorld()->GetTimeSeconds() >= RiversideRescueAfter)
        {
            RiversideRescueAfter = GetWorld()->GetTimeSeconds() + 1.;
            StartRiversideRescue();
        }
        return;
    }
    if (!bRiversideArenaReady) return;
    const double ArenaDistanceSq = FVector::DistSquared2D(RiversideArenaCenter, Hero->GetActorLocation());
    if (ArenaDistanceSq > FMath::Square(2400.)) return;
    if (auto* StagedBoss = RiversideBoss.Get())
    {
        if (!bLookoutInspected || !StagedBoss->IsHidden() || ArenaDistanceSq > FMath::Square(760.)) return;
        auto* Mesh = StagedBoss->GetMesh();
        const int32 SlotCount = Mesh->GetNumMaterials();
        int32 ReadySlots = 0;
        for (int32 Index = 0; Index < SlotCount; ++Index)
            if (const auto* Material = Mesh->GetMaterial(Index);
                Material && !Material->IsCompiling() && Material->IsComplete())
                ++ReadySlots;
        const bool bPSOPending = Mesh->IsPSOPrecaching();
        const bool bRenderReady = SlotCount > 0 && ReadySlots == SlotCount && !bPSOPending;
        if (!bRenderReady && FPlatformTime::Seconds() < RiversideBossRenderDeadline) return;
        const auto* HeroCapsule = Cast<UCapsuleComponent>(Hero->GetRootComponent());
        const double RequiredGap = StagedBoss->GetCapsuleComponent()->GetScaledCapsuleRadius() +
            (HeroCapsule ? HeroCapsule->GetScaledCapsuleRadius() : 34.) + 10.;
        if (FVector::DistSquared2D(StagedBoss->GetActorLocation(), Hero->GetActorLocation()) <
            FMath::Square(RequiredGap)) return;

        StagedBoss->SetActorRotation((Hero->GetActorLocation() - StagedBoss->GetActorLocation())
            .GetSafeNormal2D().Rotation());
        StagedBoss->SetActorEnableCollision(true);
        StagedBoss->SetActorHiddenInGame(false);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Rampage first reveal ready_slots=%d/%d pso_pending=%d timed_out=%d predicted_lod=%d registered=%d render_state=%d morph_curves=%d"),
            ReadySlots, SlotCount, bPSOPending, !bRenderReady, Mesh->GetPredictedLODLevel(), Mesh->IsRegistered(),
            Mesh->IsRenderStateCreated(), Mesh->GetMorphTargetCurves().Num());
        BeginRiversideBossScene(*StagedBoss, false);
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* Arrival = RiversideArrival.Get();
    if (Now < RiversideSpawnAttemptAt || !Nav || !Arrival ||
        (GetWorld()->WorldType == EWorldType::PIE && RiversideBossAssets && !RiversideBossAssets->HasLoadCompleted()) ||
        !AAelorRiversideRampage::AssetsReady()) return;
    RiversideSpawnAttemptAt = Now + 1.;
    FNavLocation Home;
    if (!Nav->ProjectPointToNavigation(RiversideArenaCenter, Home, FVector(85, 85, 240))) return;
    const FVector AimAtHero = (Hero->GetActorLocation() - RiversideArenaCenter).GetSafeNormal2D();
    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Arrival->GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    auto* Boss = GetWorld()->SpawnActor<AAelorRiversideRampage>(
        RiversideArenaCenter, AimAtHero.Rotation(), Spawn);
    if (!Boss) return;
    if (!Boss->GetController()) { Boss->Destroy(); return; }
    Boss->Tags.Add(ArenaTag);
    RiversideBoss = Boss;
    Boss->SetActorEnableCollision(false);
    Boss->SetActorHiddenInGame(true);
    auto* Mesh = Boss->GetMesh();
#if WITH_EDITOR
    TSet<UMaterialInterface*> Requested;
    for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
    {
        auto* Material = Mesh->GetMaterial(Index);
        if (!Material || Requested.Contains(Material)) continue;
        Requested.Add(Material);
        if (!Material->IsComplete() && !Material->IsCompiling())
            Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
    }
#endif
    Mesh->PrestreamTextures(20.f, true);
    Mesh->PrecachePSOs();
    RiversideBossRenderDeadline = FPlatformTime::Seconds() + 8.;
}

void AAelorOpeningController::BeginRiversideBossScene(AAelorRiversideRampage& Boss, bool bPhaseTwo)
{
    if (!IsPlaying() || RiversideBoss.Get() != &Boss || !GetPawn()) return;
    if (bPhaseTwo) Boss.HoldForScene(true);
    const FVector At = Boss.GetActorLocation() + FVector(0, 0, 80);
    const FVector TowardPlayer = (GetPawn()->GetActorLocation() - At).GetSafeNormal2D();
    const FVector Side(-TowardPlayer.Y, TowardPlayer.X, 0);
    MeadowCameraStart = At + TowardPlayer * 570 + Side * 170 + FVector(0, 0, 70);
    MeadowCameraEnd = At + TowardPlayer * (bPhaseTwo ? 430 : 530) - Side * 115 + FVector(0, 0, 86);
    FHitResult Obstruction;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideBossCamera), false, &Boss);
    for (FVector* CameraPoint : {&MeadowCameraStart, &MeadowCameraEnd})
        if (GetWorld()->SweepSingleByChannel(Obstruction, At, *CameraPoint, FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(26.f), Query))
            *CameraPoint = Obstruction.Location + (At - *CameraPoint).GetSafeNormal() * 35.;
    MeadowCameraAim = MeadowCameraEndAim = At;
    bRiversideScene = BeginMeadowCinematic(*Boss.GetLevel(), bPhaseTwo ? 49.f : 55.f);
    bRiversideEntranceFade = bRiversideScene && !bPhaseTwo && PlayerCameraManager;
    if (bRiversideEntranceFade)
    {
        PlayerCameraManager->SetManualCameraFade(1.f, FLinearColor::Black, false);
        if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(Boss.EncounterName());
    }
    else if (bRiversideScene && !bPhaseTwo) Boss.HoldForScene(false);
    else if (!bRiversideScene) ArmRiversideBoss();
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside boss scene phase=%d started=%d"),
        bPhaseTwo ? 2 : 1, bRiversideScene);
}

void AAelorOpeningController::TickRiversideEntrance(float PreviousElapsed)
{
    if (!bRiversideEntranceFade || !PlayerCameraManager) return;
    // A view through the entrance camera requests the same draw passes as the reveal.
    constexpr float DrawLead = 1.5f;
    constexpr float FadeEnd = DrawLead + .3f;
    if (PreviousElapsed >= FadeEnd) return;
    const float Opacity = 1.f - FMath::SmoothStep(DrawLead, FadeEnd, MeadowShotElapsed);
    PlayerCameraManager->SetManualCameraFade(Opacity, FLinearColor::Black, false);
    if (PreviousElapsed < DrawLead && MeadowShotElapsed >= DrawLead)
    {
        if (auto* Boss = RiversideBoss.Get()) Boss->HoldForScene(false);
        if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(FText::GetEmpty());
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG07 first reveal camera lead-in complete"));
    }
}

void AAelorOpeningController::ArmRiversideBoss()
{
    if (auto* Boss = RiversideBoss.Get())
    {
        bRiversideBossRevealed = true;
        Boss->ArmAfterScene();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside boss scene handed back phase=%d"), Boss->Phase());
    }
}

bool AAelorOpeningController::TakeRiversideHit(AAelorRiversideRampage& Boss, int32 Damage, bool bBlockable)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (!CanFightRiverside(Boss) || Damage <= 0 || Now < RiversideHitRecoveryUntil ||
        FVector::DistSquared2D(RiversideArenaCenter, GetPawn()->GetActorLocation()) >
            FMath::Square(AAelorRiversideRampage::Leash)) return false;

    Damage = State.Inventory.MitigateDamage(Damage);
    bool bGuarded = false;
    if (auto* Hero = GetPawn<AAelorOpeningPawn>())
    {
        if (Hero->IsDodgeInvulnerable()) return false;
        const int32 IncomingDamage = Damage;
        bGuarded = Hero->DefendAgainst(Boss, Damage, bBlockable);
        if (bGuarded)
        {
            UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage contact guarded damage=%d incoming=%d"),
                Damage, IncomingDamage);
        }
        else
        {
            Hero->CancelDodge();
            Hero->CancelStrike();
            Hero->CancelBow();
            Hero->CancelDraught();
            if (State.CurrentHealth > Damage) Hero->ReactToMeadowHit(Boss.GetActorLocation());
        }
    }
    RiversideHitRecoveryUntil = Now + .53;
    State.CurrentHealth = FMath::Max(0, State.CurrentHealth - Damage);
    OnStateChanged.Broadcast();
    if (State.CurrentHealth == 0)
        GetWorldTimerManager().SetTimerForNextTick(this, &AAelorOpeningController::RetryRiversideFight);
    return !bGuarded; // Guard already emitted its own contact feedback.
}

void AAelorOpeningController::RetryRiversideFight()
{
    const auto* Start = RiversideArrival.Get();
    if (!IsRiverside() || !IsPlaying() || State.CurrentHealth != 0 || !Start) return;
    FOpeningState Recovery = RiversideRecoveryState;
    Recovery.CurrentHealth = Recovery.MaxHealth;
    if (!SpawnAt(*Start, Recovery, RiversideLookout.Get(), RiversideBoss.Get()))
    {
        SetFeedback(LOCTEXT("RiversideRetryBlocked", "The riverside checkpoint is blocked."), 0.f);
        return;
    }
    RetireRiversideBoss();
    State = MoveTemp(Recovery);
    RebuildPackDrops();
    if (auto* Hero = GetPawn<AAelorOpeningPawn>())
    {
        if (State.bBowChestClaimed) Hero->PrimeBowAssets();
        if (!State.Inventory.QuickItem.IsNone()) Hero->PrimeDraughtAssets();
    }
    BindGameInput();
    UpdateFocus();
    SetFeedback(LOCTEXT("RiversideRetry", "Riverside checkpoint restored."), 4.f);
}

void AAelorOpeningController::RetireRiversideBoss()
{
    if (bRiversideScene) FinishMeadowCinematic(false);
    if (auto* Boss = RiversideBoss.Get()) Boss->Destroy();
    RiversideBoss.Reset();
    bRiversideBossRevealed = false;
    RiversideHitRecoveryUntil = RiversideSpawnAttemptAt = 0.;
}

void AAelorOpeningController::OnRiversideRampageDefeated(AAelorRiversideRampage& Boss)
{
    if (!IsRiverside() || RiversideBoss.Get() != &Boss || bRiversideRampageDefeated) return;
    bRiversideRampageDefeated = true;
    RiversideRescueAfter = GetWorld()->GetTimeSeconds() + 2.5;
    // Fixed victory award takes an earned 34,400 XP Meadow checkpoint to level 30.
    AwardExperience(22150);
    CommitRiversideState();
    SetFeedback(bRiversideSavePending
        ? WithInteractKey(LOCTEXT("RampageSaveRetry", "Rampage defeated. Checkpoint unavailable. Press {0} to retry."))
        : LOCTEXT("RampageVictory", "Rift Rampage defeated."),
        bRiversideSavePending ? 0.f : 9.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage defeated xp=%d save_pending=%d"),
        State.XP, bRiversideSavePending);
}

void AAelorOpeningController::BuildRiversideRescueProps(ULevel& Level)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorBuildRiversideRescueProps);
    for (AActor* Actor : Level.Actors)
    {
        if (!IsValid(Actor)) continue;
        if (Actor->ActorHasTag(TEXT("CH03Core"))) RiversideCore = Actor;
        if (Actor->ActorHasTag(TEXT("CH03Oren"))) RiversideOren = Actor;
        if (Actor->ActorHasTag(TEXT("CH03OrenBindings"))) RiversideBindings = Actor;
    }
    const auto* Lookout = RiversideLookout.Get();
    const FVector TowardBank = Lookout ? (Lookout->GetActorLocation() - RiversideArenaCenter).GetSafeNormal2D()
        : FVector::ForwardVector;
    const FVector Side = FVector::CrossProduct(FVector::UpVector, TowardBank);
    if (!RiversideCore.IsValid() && bRiversideArenaReady)
    {
        auto* SealMesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::RiversideCoreSeal);
        // Keep the same surveyed footprint and frame anchor. Center the imported pivot
        // from its real bounds so the stone sits on the traced bank, not below it.
        constexpr double SealRadius = 120.;
        constexpr double Clearance = 630.;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideSealFloor), false, GetPawn());
        FVector Point = FVector::ZeroVector;
        bool bGrounded = false;
        for (const FVector& Axis : {Side, -Side, (-TowardBank + Side).GetSafeNormal2D(),
            (-TowardBank - Side).GetSafeNormal2D(), -TowardBank})
        {
            const FVector Site = RiversideArenaCenter + Axis * Clearance;
            FHitResult Floor;
            if (!GetWorld()->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 160),
                Site - FVector(0, 0, 320), ECC_Visibility, Query) || !Floor.GetActor() ||
                Floor.GetActor()->GetLevel() != &Level || Floor.ImpactNormal.Z < .8f ||
                FMath::Abs(Floor.ImpactPoint.Z - RiversideArenaCenter.Z + AAelorRiversideRampage::HalfHeight) > 125.)
                continue;
            Point = Floor.ImpactPoint + FVector(0, 0, 112.);
            bGrounded = true;
            break;
        }
        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = &Level;
        if (!bGrounded)
            UE_LOG(LogTemp, Warning, TEXT("Aelor: Riverside seal has no supported site clear of Rampage"));
        if (auto* Core = bGrounded ? GetWorld()->SpawnActor<AActor>(Point, FRotator::ZeroRotator, Spawn) : nullptr)
        {
            auto* Anchor = NewObject<USceneComponent>(Core);
            Core->SetRootComponent(Anchor);
            Anchor->RegisterComponent();
            Core->SetActorLocationAndRotation(Point, TowardBank.Rotation());
            Core->Tags.Add(TEXT("CH03Core"));
            RiversideCore = Core;
            UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside seal point=%s boss_clearance_cm=%.1f radius_cm=%.1f"),
                *Point.ToCompactString(), FVector::Dist2D(Point, RiversideArenaCenter), SealRadius);
            const auto AddStone = [&](FName Name, UStaticMesh* Mesh, const FVector& Size,
                const FVector& Center, const FQuat& Orientation)
            {
                if (!Mesh) return;
                const FBox Bounds = Mesh->GetBounds().GetBox();
                const FVector MeshSize = Bounds.GetSize().ComponentMax(FVector(1.));
                // Orientation maps the asset dimensions to the seal's local axes.
                const FVector Target = Orientation.UnrotateVector(Size).GetAbs();
                const FVector Scale = Target / MeshSize;
                auto* Stone = NewObject<UStaticMeshComponent>(Core, Name);
                Stone->SetupAttachment(Anchor);
                Stone->SetStaticMesh(Mesh);
                Stone->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Stone->SetCanEverAffectNavigation(false);
                Stone->SetRelativeTransform(FTransform(Orientation,
                    Center - Orientation.RotateVector(Bounds.GetCenter() * Scale), Scale));
                Stone->RegisterComponent();
            };
            AddStone(TEXT("RuinSealPlinth"), SealMesh, FVector(105, 208, 37),
                FVector(0, 0, -94.5), FQuat::Identity);
            AddStone(TEXT("CarvedRuinSeal"), SealMesh, FVector(65, 143, 194),
                FVector(0, 0, 19), FQuat::Identity);
            // Fit Dark Ruins masonry inside the open edge without moving the facade or plinth.
            if (auto* Backing = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::RiversideSealBacking))
            {
                const FVector Dimensions = Backing->GetBounds().BoxExtent;
                FQuat Upright = FQuat::Identity;
                if (Dimensions.Z <= FMath::Min(Dimensions.X, Dimensions.Y))
                    Upright = FQuat(FVector::RightVector, HALF_PI);
                else if (Dimensions.Y < Dimensions.X)
                    Upright = FQuat(FVector::UpVector, HALF_PI);
                // CG06 looks along the bank-facing axis. In that view the open edge
                // is on local -Y. Close only that return, preserving the broken crest.
                AddStone(TEXT("RuinSealBacking"), Backing, FVector(63, 29, 168),
                    FVector(0, -59, 5), Upright);
            }
            if (!bRiversideOrenRescued)
            {
                if (auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(AelorArrivalAssets::RiversideCorruption))
                {
                    auto* Effect = NewObject<UNiagaraComponent>(Core, TEXT("RuinSealCorruption"));
                    Effect->SetupAttachment(Anchor);
                    Effect->SetAutoActivate(false);
                    Effect->SetAsset(System);
                    Effect->SetRelativeLocation(FVector(26, 0, 28));
                    Effect->SetRelativeScale3D(FVector(.38));
                    Effect->SetSystemFixedBounds(FBox(FVector(-550.), FVector(550.)));
                    Effect->RegisterComponent();
                    Effect->Activate();
                }

                auto* Light = NewObject<UPointLightComponent>(Core);
                Light->SetupAttachment(Anchor);
                Light->SetLightColor(CorruptionLight);
                Light->SetIntensity(3600.f);
                Light->SetAttenuationRadius(720.f);
                Light->SetCastShadows(false);
                Light->RegisterComponent();
            }
        }
    }
    auto* OrenVisual = AelorArrivalAssets::FindLoaded<USkeletalMesh>(AelorArrivalAssets::OrenMesh);
    auto* Bound = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenBound);
    auto* OrenIdle = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenIdle);
    if (bRiversideArenaReady && !RiversideOren.IsValid() && OrenVisual && Bound && OrenIdle &&
        OrenVisual->GetSkeleton() == Bound->GetSkeleton() && OrenVisual->GetSkeleton() == OrenIdle->GetSkeleton())
    {
        const auto* Arrival = RiversideArrival.Get();
        if (Arrival)
        {
            const FVector Forward = (RiversideArenaCenter - Arrival->GetActorLocation()).GetSafeNormal2D();
            const auto* Core = RiversideCore.Get();
            TArray<FVector, TInlineAllocator<5>> Sites;
            if (Core)
            {
                const FVector NearSeal = Core->GetActorLocation() + TowardBank * 380.;
                Sites.Add(NearSeal + Side * 155.);
                Sites.Add(NearSeal - Side * 155.);
            }
            Sites.Add(RiversideArenaCenter + Side * 300.);
            Sites.Add(RiversideArenaCenter - Side * 300.);
            Sites.Add(RiversideArenaCenter + Forward * 320.);
            FHitResult Floor;
            for (const FVector& Site : Sites)
            {
                FCollisionQueryParams Query(SCENE_QUERY_STAT(OrenStand), false, GetPawn());
                if (!GetWorld()->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 130),
                    Site - FVector(0, 0, 400), ECC_Visibility, Query) || !Floor.GetActor() ||
                    Floor.GetActor()->GetLevel() != &Level || Floor.ImpactNormal.Z < .72f) continue;
                FActorSpawnParameters Spawn;
                Spawn.OverrideLevel = &Level;
                Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
                auto* Oren = GetWorld()->SpawnActor<AAelorOpeningLandmark>(
                    Floor.ImpactPoint + FVector(0, 0, 86), (-Forward).Rotation(), Spawn);
                if (!Oren) continue;
                Oren->Tags.Add(TEXT("CH03Oren"));
                Oren->Person->SetSkeletalMesh(OrenVisual);
                Oren->Person->SetRelativeLocation(FVector(0, 0, -86));
                Oren->Person->PlayAnimation(bRiversideOrenRescued ? OrenIdle : Bound, true);
                RiversideOren = Oren;
                if (!bRiversideOrenRescued)
                {
                    Oren->Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Oren->Prop->SetStaticMesh(AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::OrenChains));
                    Oren->Prop->SetRelativeLocation(FVector(0, 0, -37));
                    RiversideOrenChains = Oren->Prop;
                }
                break;
            }
        }
    }
    if (bRiversideOrenRescued) PresentOrenRescue(false);
}

bool AAelorOpeningController::StartRiversideRescue()
{
    auto* Core = RiversideCore.Get();
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    auto* Oren = RiversideOren.Get();
    if (!Core || !Hero || !Oren || (RiversideRescueAssets && !RiversideRescueAssets->HasLoadCompleted()))
        return false;

    const FVector CoreFocus = Core->GetActorLocation();
    const FVector OrenFocus = Oren->GetActorLocation() + FVector(0, 0, 46);
    const FVector OrenCoverage[] = {
        Oren->GetActorLocation() + FVector(0, 0, 135),
        Oren->GetActorLocation() - FVector(0, 0, 72)
    };
    const auto* Lookout = RiversideLookout.Get();
    const FVector Bank = Lookout ? Lookout->GetActorLocation() : Hero->GetActorLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideRescueCamera), false, Hero);
    Query.AddIgnoredActor(Oren);
    Query.AddIgnoredActor(Core);
    if (auto* Bindings = RiversideBindings.Get()) Query.AddIgnoredActor(Bindings);

    // Frame the standing silhouette before playing the release from its crouched pose.
    if (!FrameChapterSubject(OrenFocus, Bank - OrenFocus, 470., 38., Query, OrenCoverage) &&
        !FrameChapterSubject(OrenFocus, CoreFocus - OrenFocus, 445., 55., Query, OrenCoverage) &&
        !FrameChapterSubject(OrenFocus, Bank - OrenFocus, 375., 55., Query, OrenCoverage))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: CG09 no clear release angle, using the gameplay viewpoint"));
        FRotator UnusedRotation;
        GetPlayerViewPoint(MeadowCameraStart, UnusedRotation);
        MeadowCameraEnd = MeadowCameraStart;
    }
    RiversideReleaseView = FTransform((OrenFocus - MeadowCameraStart).Rotation(), MeadowCameraStart);
    const FVector ReleaseEnd = MeadowCameraEnd;
    const FVector Pair[] = {CoreFocus, OrenFocus};
    const FVector Center = (CoreFocus + OrenFocus) * .5;
    if (!FrameChapterSubject(Center, Bank - Center, 610., 125., Query, Pair) &&
        !FrameChapterSubject(CoreFocus, Bank - CoreFocus, 420., 105., Query))
    {
        MeadowCameraStart = RiversideReleaseView.GetLocation();
        MeadowCameraEnd = ReleaseEnd;
        MeadowCameraAim = MeadowCameraEndAim = OrenFocus;
    }
    bRiversideRescueScene = BeginMeadowCinematic(*Core->GetLevel(), 52.f);
    if (bRiversideRescueScene)
    {
        bRiversideRescueRevealed = false;
        bRiversideRescueLamp = Hero->BeginLampLift();
        SetFeedback(LOCTEXT("RescueInProgress", "The Old Lamp burns away the rift."), 0.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG09 started oren_binding=%d"), RiversideOren.IsValid());
    }
    else RiversideRescueAfter = GetWorld()->GetTimeSeconds() + 1.;
    return bRiversideRescueScene;
}

void AAelorOpeningController::FinishRiversideRescue()
{
    if (!bRiversideRampageDefeated || bRiversideOrenRescued) return;
    bRiversideOrenRescued = true;
    if (!bRiversideRescueRevealed) PresentOrenRescue(true);
    CommitRiversideState();
    SetFeedback(bRiversideSavePending
        ? WithInteractKey(LOCTEXT("RescueRetry", "The rift is sealed. Checkpoint unavailable. Press {0} to retry."))
        : LOCTEXT("RescueComplete", "The rift is sealed. Oren is free."),
        bRiversideSavePending ? 0.f : 8.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG09 completed checkpoint_pending=%d"), bRiversideSavePending);
}

void AAelorOpeningController::PresentOrenRescue(bool bAnimate)
{
    if (auto* Core = RiversideCore.Get())
    {
        if (auto* Effect = Core->FindComponentByClass<UNiagaraComponent>())
        {
            Effect->DeactivateImmediate();
            Effect->DestroyComponent();
        }
        Core->SetActorEnableCollision(false);
        Core->Tags.AddUnique(TEXT("CH03CorePurified"));
        if (auto* Light = Core->FindComponentByClass<UPointLightComponent>()) Light->SetVisibility(false);
        if (bAnimate)
            if (auto* Cue = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime))
                UGameplayStatics::PlaySoundAtLocation(this, Cue, Core->GetActorLocation());
    }
    if (auto* Bindings = RiversideBindings.Get())
    {
        Bindings->SetActorHiddenInGame(true);
        Bindings->SetActorEnableCollision(false);
    }
    if (auto* Chains = RiversideOrenChains.Get()) Chains->SetVisibility(false);
    auto* Oren = Cast<AAelorOpeningLandmark>(RiversideOren.Get());
    if (!Oren) return;
    Oren->SetActorHiddenInGame(false);
    auto* Idle = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenIdle);
    const auto* Mesh = Oren->Person->GetSkeletalMeshAsset();
    if (!Idle || !Mesh || Idle->GetSkeleton() != Mesh->GetSkeleton()) return;
    auto* Release = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenRelease);
    if (!bAnimate || !Release || Release->GetSkeleton() != Mesh->GetSkeleton())
    {
        Oren->Person->PlayAnimation(Idle, true);
        return;
    }
    Oren->Person->PlayAnimation(Release, false);
    const TWeakObjectPtr<AAelorOpeningLandmark> Actor = Oren;
    FTimerHandle ReleaseTimer;
    GetWorldTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(Oren, [Actor]
    {
        if (auto* Freed = Actor.Get())
            if (auto* Loop = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenIdle))
                Freed->Person->PlayAnimation(Loop, true);
    }), Release->GetPlayLength(), false);
}

void AAelorOpeningController::TickRiversidePurification(float Elapsed)
{
    auto* Core = RiversideCore.Get();
    auto* Light = Core ? Core->FindComponentByClass<UPointLightComponent>() : nullptr;
    if (!Light) return;
    const float Pulse = FMath::SmoothStep(1.8f, 4.5f, Elapsed);
    Light->SetLightColor(FMath::Lerp(CorruptionLight, PurificationLight, Pulse));
    Light->SetIntensity(FMath::Lerp(3600.f, 9500.f, Pulse));
    if (Pulse >= .9f)
        if (auto* Effect = Core->FindComponentByClass<UNiagaraComponent>(); Effect && Effect->IsActive())
            Effect->Deactivate();
}

#undef LOCTEXT_NAMESPACE
