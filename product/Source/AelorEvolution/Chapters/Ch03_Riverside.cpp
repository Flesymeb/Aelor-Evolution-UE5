#include "Chapters/Ch03_Riverside.h"

#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/Level.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorRiverside"

namespace
{
const FName LookoutTag(TEXT("Riverside_Lookout"));
const FName SupplyTag(TEXT("Riverside_PreparationSupply"));
const FName ArenaTag(TEXT("Riverside_RampageHome"));
constexpr int32 SupplyDraughts = 2;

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
            Floor.GetActor()->GetLevel() != &Level || Floor.ImpactNormal.Z < .75) continue;
        const FVector Candidate = Floor.ImpactPoint + FVector(0, 0, AAelorRiversideRampage::HalfHeight + 5.f);
        if (World->OverlapBlockingTestByProfile(Candidate, FQuat::Identity, TEXT("Pawn"),
            FCollisionShape::MakeCapsule(AAelorRiversideRampage::Radius, AAelorRiversideRampage::HalfHeight),
            Query)) continue;
        Center = Candidate;
        return true;
    }
    return false;
}

AAelorMeadowBeacon* SpawnPreparationSupply(ULevel& Level, const APlayerStart& Start,
    const AAelorRiversideLookout& Lookout)
{
    UWorld* World = Start.GetWorld();
    const FVector Anchor = Start.GetActorLocation();
    const FVector Offsets[] = {FVector(285, 0, 0), FVector(290, 200, 0), FVector(290, -200, 0),
        FVector(0, 320, 0), FVector(0, -320, 0)};
    for (const FVector& Offset : Offsets)
    {
        const FVector Site = Anchor + Start.GetActorRotation().RotateVector(Offset);
        if (FVector::DistSquared2D(Site, Lookout.GetActorLocation()) < FMath::Square(240.)) continue;
        FHitResult Floor;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideSupply), false, &Lookout);
        if (APawn* Hero = UGameplayStatics::GetPlayerPawn(World, 0)) Query.AddIgnoredActor(Hero);
        if (!World->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 60),
            Site - FVector(0, 0, 170), ECC_Visibility, Query) || !Floor.GetActor() ||
            Floor.GetActor()->GetLevel() != &Level || Floor.ImpactNormal.Z < .75 ||
            FMath::Abs(Anchor.Z - 88. - Floor.ImpactPoint.Z) > 55.) continue;

        const FVector StandingPoint = Floor.ImpactPoint + FVector(0, 0, 90);
        if (World->SweepTestByProfile(Anchor + FVector(0, 0, 8), StandingPoint, FQuat::Identity,
            TEXT("Pawn"), FCollisionShape::MakeCapsule(34.f, 80.f), Query)) continue;
        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = &Level;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Supply = World->SpawnActor<AAelorMeadowBeacon>(Floor.ImpactPoint + FVector(0, 0, 20),
            Start.GetActorRotation(), Spawn);
        if (!Supply) return nullptr;
        Supply->ConfigureReward();
        Supply->Kind = EOpeningLandmark::RiversideSupply;
        Supply->Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Supply->Tags.Add(SupplyTag);
        return Supply;
    }
    UE_LOG(LogTemp, Warning, TEXT("Aelor: no supported Riverside supply position beside arrival"));
    return nullptr;
}
}

AAelorRiversideLookout::AAelorRiversideLookout()
{
    Kind = EOpeningLandmark::RiversideLookout;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Solid->SetCanEverAffectNavigation(false);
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
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Anchor - FVector(0, 0, 45),
        Anchor - FVector(0, 0, 155), ECC_Visibility, Query) || !Floor.GetActor() ||
        Floor.GetActor()->GetLevel() != Level)
        return EArrivalResult::Rejected;

    FOpeningState Diagnostic;
    Diagnostic.Step = EOpeningStep::Checkpoint;
    Diagnostic.Inventory = FAelorInventory::DiagnosticKit();
    const bool bFromPillar = IsMeadow() && bMeadowRiversideTravel && HasRiversideBeaconHistory(MeadowLit);
    const bool bFromContinue = bContinueRequested && !bArrivalDiagnostic;
    const bool bEligiblePillar = bFromPillar && !bMeadowEntrySeeded && !bArrivalDiagnostic;
    bool bSurveyed = false;
    bool bClaimedSupply = false;
    bool bDefeatedRampage = false;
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
        int32 Slot;
        const auto* Save = ReadCampaignJournal(Slot, Diagnostic);
        if (!Save || Save->ChapterId != UChapterDirectorSubsystem::RiversideId)
            return EArrivalResult::Rejected;
        Lit = Save->LitBeaconIds;
        Defeated = Save->DefeatedIds;
        Claimed = Save->MeadowRewardClaims;
        bSurveyed = Save->bRiversideLookoutSurveyed;
        bClaimedSupply = Save->bRiversideSupplyClaimed;
        bDefeatedRampage = Save->bRiversideRampageDefeated;
    }
    if (!bFromContinue && !bFromPillar)
    {
        Diagnostic.bBowChestOpened = Diagnostic.bBowChestClaimed = Diagnostic.Inventory.TryClaimBowChest();
        Diagnostic.Inventory.TrySetEquipment(FAelorInventory::PatrolBow, EAelorEquipmentSlot::Ranged, true);
    }
    if (!SpawnAt(Start, Diagnostic, Destination, nullptr)) return EArrivalResult::Rejected;

    LockOldMeadow();
    LockOldRiverside();
    bRiversideCampaign = bEligiblePillar || bFromContinue;
    bLookoutInspected = bSurveyed;
    bRiversideSupplyClaimed = bClaimedSupply;
    bRiversideRampageDefeated = bDefeatedRampage;
    RiversideArrival = const_cast<APlayerStart*>(&Start);
    RiversideRecoveryState = Diagnostic;
    bRiversideArenaReady = !bDefeatedRampage && FindArenaFloor(*Level, Start, *Destination, RiversideArenaCenter);
    if (bRiversideArenaReady)
    {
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
    else if (!bDefeatedRampage)
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Riverside arena has no supported Rampage home"));
    if (!bClaimedSupply) RiversideSupply = SpawnPreparationSupply(*Level, Start, *Destination);
    UpdateRiversideSupply();
    RiversideMeadowLit = MoveTemp(Lit);
    RiversideMeadowDefeated = MoveTemp(Defeated);
    RiversideMeadowClaimed = MoveTemp(Claimed);
    Isha.Reset();
    Chest.Reset();
    RiversideLookout = Destination;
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
    RiversideLookout.Reset();
    bRiversideArenaReady = bRiversideRampageDefeated = bRiversidePackChanged = false;
    if (auto* Supply = RiversideSupply.Get()) Supply->Destroy();
    RiversideSupply.Reset();
    bLookoutInspected = bRiversideSupplyClaimed = false;
    bRiversideCampaign = bRiversideSavePending = false;
    RiversideMeadowLit.Reset();
    RiversideMeadowDefeated.Reset();
    RiversideMeadowClaimed.Reset();
}

void AAelorOpeningController::PresentRiversideArrival(bool bDirect)
{
    if (bRiversideCampaign && !bContinueRequested)
        CommitRiversideState();
    if (bRiversideArenaReady)
        RiversideBossAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
            AAelorRiversideRampage::AssetPaths(), FStreamableDelegate(), -5);
    if (bRiversideSavePending)
        SetFeedback(LOCTEXT("ArrivalSaveRetry", "Checkpoint unavailable. Press E to retry."), 0.f);
    else if (!bLookoutInspected)
        SetFeedback(LOCTEXT("LookoutArrival", "Follow the bank to the lookout. The old lamp is pulling toward the ruins."), 7.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside ready diagnostic_seed=%d direct=%d campaign_saved=%d xp=%d"),
        !bRiversideCampaign, bDirect, bRiversideCampaign && !bRiversideSavePending, State.XP);
}

bool AAelorOpeningController::SaveRiversideProgress()
{
    if (!IsRiverside() || !IsPlaying() || !bRiversideCampaign) return false;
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
    Save->bRiversideRampageDefeated = bRiversideRampageDefeated;
    return WriteCampaignJournal(*Save);
}

void AAelorOpeningController::InspectRiversideLookout()
{
    if (bLookoutInspected) return;
    bLookoutInspected = true;
    UpdateRiversideSupply();
    CommitRiversideState();
    UpdateFocus();
    SetFeedback(bRiversideSavePending
        ? LOCTEXT("ClueSaveRetry", "Oren's lampmark leads to the corrupted core. Checkpoint unavailable. Press E to retry.")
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
        ? LOCTEXT("SupplySaveRetry", "Two healing draughts taken. Checkpoint unavailable. Press E to retry.")
        : LOCTEXT("SupplyClaimed", "Two healing draughts added to your pack."),
        bRiversideSavePending ? 0.f : 5.f);
}

AActor* AAelorOpeningController::RiversideObjective() const
{
    if (!bLookoutInspected) return RiversideLookout.Get();
    if (!bRiversideSupplyClaimed && RiversideSupply.IsValid()) return RiversideSupply.Get();
    return ActiveRiversideBoss();
}

FText AAelorOpeningController::RiversideObjectiveName() const
{
    if (!bLookoutInspected) return LOCTEXT("LookoutName", "Riverside Lookout");
    if (!bRiversideSupplyClaimed && RiversideSupply.IsValid()) return LOCTEXT("Preparation", "Riverside Supplies");
    if (const auto* Boss = ActiveRiversideBoss()) return Boss->EncounterName();
    return LOCTEXT("Ruins", "Riverside Ruins");
}

FText AAelorOpeningController::RiversideObjectiveText() const
{
    if (!bLookoutInspected) return LOCTEXT("ReachLookout", "Survey the riverside lookout");
    if (bRiversideRampageDefeated) return LOCTEXT("RampageDefeated", "The Rift Rampage is defeated");
    if (ActiveRiversideBoss()) return LOCTEXT("DefeatRampage", "Defeat the Rift Rampage");
    if (!bRiversideSupplyClaimed && RiversideSupply.IsValid()) return LOCTEXT("CollectPreparation", "Prepare with the riverside supplies");
    return bRiversideArenaReady ? LOCTEXT("ReachArena", "Approach the ruins beyond the lookout")
        : LOCTEXT("LookoutComplete", "Lookout surveyed");
}

void AAelorOpeningController::CommitRiversideState()
{
    bRiversideSavePending = bRiversideCampaign && !SaveRiversideProgress();
    if (!bRiversideSavePending) RiversideRecoveryState = State;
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
    if (!IsPlaying() || !Hero || !bLookoutInspected || bRiversideRampageDefeated ||
        bRiversideSavePending || !bRiversideArenaReady) return;
    if (RiversideBoss.IsValid()) return;
    if (FVector::DistSquared2D(RiversideArenaCenter, Hero->GetActorLocation()) > FMath::Square(760.)) return;
    const double Now = GetWorld()->GetTimeSeconds();
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* Arrival = RiversideArrival.Get();
    if (Now < RiversideSpawnAttemptAt || !Nav || !Arrival || !AAelorRiversideRampage::AssetsReady()) return;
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
    BeginRiversideBossScene(*Boss, false);
}

void AAelorOpeningController::BeginRiversideBossScene(AAelorRiversideRampage& Boss, bool bPhaseTwo)
{
    if (!IsPlaying() || RiversideBoss.Get() != &Boss || !GetPawn()) return;
    Boss.HoldForScene();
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
    if (!bRiversideScene) ArmRiversideBoss();
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside boss scene phase=%d started=%d"),
        bPhaseTwo ? 2 : 1, bRiversideScene);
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

bool AAelorOpeningController::TakeRiversideHit(AAelorRiversideRampage& Boss, int32 Damage)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (!CanFightRiverside(Boss) || Damage <= 0 || Now < RiversideHitRecoveryUntil ||
        FVector::DistSquared2D(RiversideArenaCenter, GetPawn()->GetActorLocation()) >
            FMath::Square(AAelorRiversideRampage::Leash)) return false;
    RiversideHitRecoveryUntil = Now + .53;
    if (auto* Hero = GetPawn<AAelorOpeningPawn>())
    {
        Hero->CancelStrike();
        Hero->CancelBow();
        Hero->CancelDraught();
        if (State.CurrentHealth > Damage) Hero->ReactToMeadowHit(Boss.GetActorLocation());
    }
    State.CurrentHealth = FMath::Max(0, State.CurrentHealth - Damage);
    OnStateChanged.Broadcast();
    if (State.CurrentHealth == 0)
        GetWorldTimerManager().SetTimerForNextTick(this, &AAelorOpeningController::RetryRiversideFight);
    return true;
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
    State.XP = FMath::Min(State.XP, MAX_int32 - 1300) + 1300;
    CommitRiversideState();
    SetFeedback(bRiversideSavePending
        ? LOCTEXT("RampageSaveRetry", "Rampage defeated. Checkpoint unavailable. Press E to retry.")
        : LOCTEXT("RampageVictory", "Rift Rampage defeated. +1,300 XP"),
        bRiversideSavePending ? 0.f : 9.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage defeated xp=%d save_pending=%d"),
        State.XP, bRiversideSavePending);
}

#undef LOCTEXT_NAMESPACE
