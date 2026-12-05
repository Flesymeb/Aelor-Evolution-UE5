#include "Chapters/Ch01_Outpost.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/AssetManager.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "BrainComponent.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorOutpost"

static constexpr int32 ArrowResupplyFloor = 8;

namespace
{
const FName HoundId(TEXT("Village_Outpost_Hound"));
const FName Required[] = {TEXT("Village_Outpost_Watch"), TEXT("Village_Outpost_Reaver"), HoundId};
const FName Patrol[] = {TEXT("Village_Outpost_WatchPatrol"), TEXT("Village_Outpost_ReaverPatrol")};
const FName SafeTag(TEXT("Ch01_OutpostCheckpoint"));
constexpr int32 LegacyGuardXP = 55;
constexpr int32 GuardXP = 160;
constexpr int32 OutpostClearXP = 480;
constexpr int32 LegacyRidgeXP = 55;
constexpr int32 RidgeXP = 2650;
const FName RidgeId(TEXT("Village_WatchRidgeGuard"));
constexpr int32 DropArrows = 3;
constexpr TCHAR GateEffect[] = TEXT("/Game/Effects/Particles/Environmental/NS_WallPortal.NS_WallPortal");
constexpr TCHAR GateShaft[] = TEXT("/Game/ParagonMinions/FX/Meshes/Beams/SM_Recall_PlasmaBeam.SM_Recall_PlasmaBeam");
constexpr TCHAR GateMaterial[] = TEXT("/Game/Evolution/FX/M_MeadowPillarLight.M_MeadowPillarLight");
constexpr TCHAR DropMesh[] = TEXT("/Game/Viking_Village_Pack/Meshes/SM_Box_1.SM_Box_1");

template<class T>
T* UniqueTagged(ULevel& Level, FName Tag)
{
    T* Result = nullptr;
    for (AActor* Actor : Level.Actors)
        if (auto* Found = Cast<T>(Actor); IsValid(Found) && Found->ActorHasTag(Tag))
        {
            if (Result) return nullptr;
            Result = Found;
        }
    return Result;
}
}

AAelorOutpostGuard::AAelorOutpostGuard()
{
    SetStartingHealth(68);
    GetMesh()->SetRelativeScale3D(FVector(.91));
    GetCapsuleComponent()->InitCapsuleSize(40.f, 92.f);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -92));
}

AAelorOutpostLandmark::AAelorOutpostLandmark()
{
    Kind = EOpeningLandmark::BowChest;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LidHinge = CreateDefaultSubobject<USceneComponent>(TEXT("LidHinge"));
    LidHinge->SetupAttachment(Solid);
    Lid = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lid"));
    Lid->SetupAttachment(LidHinge);
    Lid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Lid->SetCanEverAffectNavigation(false);
    Supplies = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Supplies"));
    Supplies->SetupAttachment(Solid);
    Supplies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Supplies->SetCanEverAffectNavigation(false);
    Supplies->SetVisibility(false);
    LatchLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("LatchLight"));
    LatchLight->SetupAttachment(Solid);
    LatchLight->SetRelativeLocation(FVector(0, 0, 57));
    LatchLight->SetAttenuationRadius(155.f);
    LatchLight->SetIntensity(1000.f);
    LatchLight->SetCastShadows(false);
    LatchLight->SetLightColor(FLinearColor(1.f, .24f, .035f));
}

bool AAelorOutpostLandmark::CopyChestPresentation(const AAelorOutpostLandmark& Source)
{
    if (!Source.Prop->GetStaticMesh() || !Source.Lid->GetStaticMesh()) return false;
    const auto CopyMesh = [](UStaticMeshComponent& Target, const UStaticMeshComponent& Original)
    {
        Target.SetStaticMesh(Original.GetStaticMesh());
        Target.SetRelativeTransform(Original.GetRelativeTransform());
    };
    CopyMesh(*Prop, *Source.Prop);
    LidHinge->SetRelativeLocation(Source.LidHinge->GetRelativeLocation());
    CopyMesh(*Lid, *Source.Lid);
    LatchLight->SetIntensity(0.f);
    Interaction->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    return true;
}

void AAelorOutpostLandmark::PresentChest(bool bLocked, bool bOpen, bool bClaimed, bool bPlayCue)
{
    LidHinge->SetRelativeRotation(FRotator(bOpen ? -82.f : 0.f, 0.f, 0.f));
    Supplies->SetVisibility(bOpen && !bClaimed);
    LatchLight->SetVisibility(!bClaimed);
    LatchLight->SetLightColor(bLocked ? FLinearColor(1.f, .24f, .035f) : FLinearColor(.4f, 1.f, .32f));
    if (bPlayCue)
        if (auto* Cue = AelorArrivalAssets::FindLoaded<USoundBase>(
                bOpen ? AelorArrivalAssets::GuardTell : AelorArrivalAssets::BeaconChime))
            UGameplayStatics::PlaySoundAtLocation(this, Cue, GetActorLocation());
}

void AAelorOutpostLandmark::PresentDrop(FName Id, UStaticMesh* Mesh)
{
    Kind = EOpeningLandmark::OutpostDrop;
    DropId = Id;
    LatchLight->SetVisibility(false);
    Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Prop->SetStaticMesh(Mesh);
    if (Id == RidgeId && Mesh)
    {
        const auto* Heel = Mesh->FindSocket(UAelorPatrolBladeComponent::BladeHeel);
        const auto* Tip = Mesh->FindSocket(UAelorPatrolBladeComponent::BladeTip);
        if (Heel && Tip)
        {
            const FQuat Rotation = FQuat::FindBetweenNormals(
                (Tip->RelativeLocation - Heel->RelativeLocation).GetSafeNormal(), FVector::ForwardVector);
            const FBox Bounds = Mesh->GetBoundingBox().TransformBy(FTransform(Rotation));
            Prop->SetRelativeLocationAndRotation(FVector(0, 0, 5. - Bounds.Min.Z), Rotation);
        }
    }
    else Prop->SetRelativeScale3D(FVector(.30));
}

bool AAelorOpeningController::BindOutpost(ULevel& Level)
{
    ClearOutpostRuntime(true);
    BowChest = UniqueTagged<AAelorOutpostLandmark>(Level, TEXT("Village_OutpostBowChest"));
    OutpostMarker = UniqueTagged<AAelorOpeningLandmark>(Level, TEXT("Village_OutpostRoute"));
    for (AActor* Actor : Level.Actors)
        if (auto* Start = Cast<APlayerStart>(Actor); IsValid(Start))
        {
            if (Start->PlayerStartTag == SafeTag) OutpostCheckpoint = Start;
            if (Start->PlayerStartTag == TEXT("Ch01_SwordCheckpoint")) VillageSwordCheckpoint = Start;
        }
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Patrol); ++Index)
    {
        OutpostSites.Add(Required[Index], UniqueTagged<ATargetPoint>(Level, Required[Index]));
        OutpostPatrol.Add(Required[Index], UniqueTagged<ATargetPoint>(Level, Patrol[Index]));
    }
    const bool bReady = BowChest.IsValid() && OutpostMarker.IsValid() && OutpostCheckpoint.IsValid() &&
        VillageSwordCheckpoint.IsValid() && OutpostSites.FindRef(Required[0]).IsValid() &&
        OutpostSites.FindRef(Required[1]).IsValid() && OutpostPatrol.FindRef(Required[0]).IsValid() &&
        OutpostPatrol.FindRef(Required[1]).IsValid();
    if (!bReady)
    {
        // Older copies remain playable through the sword checkpoint during map authoring.
        ClearOutpostRuntime(true);
        UE_LOG(LogTemp, Warning, TEXT("Aelor: Village outpost authored site set is incomplete"));
    }
    else if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
    {
        // Process the authored bounds after the streamed Village becomes visible.
        // A discarded serialized Recast actor must not leave the Outpost without nav data.
        if (auto* Bounds = UniqueTagged<AAelorMeadowNavBounds>(Level, TEXT("Village_OutpostNav")))
            Nav->OnNavigationBoundsUpdated(Bounds);
    }
    return bReady;
}

void AAelorOpeningController::ClearOutpostRuntime(bool bClearSites)
{
    for (const auto& Pair : OutpostGuards)
        if (auto* Sentry = Pair.Value.Get()) Sentry->Retire();
    for (const auto& Pair : OutpostDrops)
        if (auto* Drop = Pair.Value.Get()) Drop->Destroy();
    OutpostGuards.Reset();
    OutpostDrops.Reset();
    MeadowAttackOwners.Reset();
    NextOutpostAttempt = 0.;
    bOutpostEngaged = bOutpostActorsRestored = false;
    if (bClearSites)
    {
        OutpostAssets.Reset();
        OutpostRequestedAt = SwordEquippedAt = 0.;
        bReportedOutpostAssets = bReportedOutpostNav = false;
        BowChest.Reset();
        OutpostMarker.Reset();
        VillageSwordCheckpoint.Reset();
        OutpostCheckpoint.Reset();
        OutpostSites.Reset();
        OutpostPatrol.Reset();
    }
}

void AAelorOpeningController::PrimeOutpost()
{
    if (!BowChest.IsValid() || OutpostAssets || ActiveChapter != UChapterDirectorSubsystem::VillageId ||
        (State.bBowChestClaimed && State.bRidgeGuardDefeated && State.OutpostCollected.Num() == State.OutpostDefeats.Num())) return;
    using namespace AelorArrivalAssets;
    TArray<FSoftObjectPath> Paths;
    if (!HasClearedOutpost(State) || !State.bRidgeGuardDefeated)
        for (const TCHAR* Path : {GuardMesh, GuardIdle, GuardJog, GuardPatrolWalk, GuardRun, GuardAttack, GuardFlinch, GuardDeath}) Paths.Emplace(Path);
    if (!HasClearedOutpost(State))
        for (const TCHAR* Path : {WolfMesh, WolfIdle, WolfWalk, WolfRun, WolfBite, WolfHit, WolfDeath, FlankQuery})
            Paths.Emplace(Path);
    if (!State.OutpostDefeats.Contains(Required[0]))
        for (const TCHAR* Path : {WatchMesh, WatchIdle, WatchJog, WatchAttack, WatchChargeWindup,
            WatchFlinch, WatchDeath, OrenWalk, MeadowShield})
            Paths.Emplace(Path);
    for (const TCHAR* Path : {GuardTell, BeaconChime, DropMesh}) Paths.Emplace(Path);
    OutpostRequestedAt = FPlatformTime::Seconds();
    OutpostAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
    CSV_EVENT_GLOBAL(TEXT("AelorOutpostAssetsRequested"));
    UE_LOG(LogTemp, Display, TEXT("Aelor: outpost assets requested story_step=%d"), static_cast<int32>(State.Step));
}

void AAelorOpeningController::TickOutpost()
{
    if (!IsPlaying() || ActiveChapter != UChapterDirectorSubsystem::VillageId || !OutpostMarker.IsValid() || !GetPawn()) return;
    // Overlap the earlier Village objectives, never make these assets a
    // dependency of New Game possession or first movement.
    if (ArrivalRequestTime <= 0.) PrimeOutpost();
    if (!OutpostAssets || !OutpostAssets->HasLoadCompleted()) return;
    if (!bReportedOutpostAssets)
    {
        bReportedOutpostAssets = true;
        CSV_EVENT_GLOBAL(TEXT("AelorOutpostAssetsReady"));
        UE_LOG(LogTemp, Display, TEXT("Aelor: outpost asset batch completed request_ms=%.1f equip_ms=%.1f"),
            (FPlatformTime::Seconds() - OutpostRequestedAt) * 1000.,
            SwordEquippedAt > 0. ? (FPlatformTime::Seconds() - SwordEquippedAt) * 1000. : -1.);
    }
    if (State.Step == EOpeningStep::Checkpoint && !bOutpostActorsRestored &&
        GetWorld()->GetTimeSeconds() >= NextOutpostAttempt)
    {
        NextOutpostAttempt = GetWorld()->GetTimeSeconds() + .4;
        RestoreOutpostActors();
    }
}

void AAelorOpeningController::RestoreOutpostActors()
{
    using namespace AelorArrivalAssets;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* NavData = Nav ? Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
    bool bReady = true;
    bool bAllNavReady = true;
    for (const FName Id : Required)
    {
        const bool bHound = Id == HoundId;
        if (bHound && HasClearedOutpost(State) && !State.OutpostDefeats.Contains(Id)) continue;
        if (const FVector* Location = State.OutpostDefeats.Find(Id))
        {
            if (!State.OutpostCollected.Contains(Id) && !OutpostDrops.FindRef(Id).IsValid())
            {
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                if (auto* Drop = GetWorld()->SpawnActor<AAelorOutpostLandmark>(
                        *Location, FRotator::ZeroRotator, Params))
                {
                    Drop->PresentDrop(Id, FindLoaded<UStaticMesh>(DropMesh));
                    OutpostDrops.Add(Id, Drop);
                }
                else bReady = false;
            }
            continue;
        }
        if (OutpostGuards.FindRef(Id).IsValid()) continue;
        const auto* Site = OutpostSites.FindRef(bHound ? Required[0] : Id).Get();
        const auto* PatrolEnd = OutpostPatrol.FindRef(bHound ? Required[0] : Id).Get();
        if (!Site || !PatrolEnd) return;
        FNavLocation Projected, PatrolProjected;
        const auto Project = [&](const FVector& Start, const FVector& End)
        {
            return Nav && Nav->ProjectPointToNavigation(Start, Projected, FVector(95, 95, 180)) &&
                Nav->ProjectPointToNavigation(End, PatrolProjected, FVector(95, 95, 180));
        };
        bool bRouteReady = false;
        if (bHound)
        {
            const auto* Other = OutpostSites.FindRef(Required[1]).Get();
            if (!Other) return;
            const FVector Watch = Site->GetActorLocation();
            const FVector Center = (Watch + Other->GetActorLocation()) * .5;
            const FVector Along = (Watch - Center).GetSafeNormal2D();
            const FVector Across = FVector::CrossProduct(FVector::UpVector, Along);
            // Place the hound on an open flank of the authored patrols, on the same nav island.
            for (double Offset : {235., -235., 360., -360.})
            {
                const FVector Start = Center + Across * Offset - Along * 116.;
                const FVector End = Start + Along * 250.;
                if (!NavData || !Project(Start, End) || FVector::DistSquared2D(Projected.Location,
                    PatrolProjected.Location) < FMath::Square(170.)) continue;
                FPathFindingQuery Path(this, *NavData, Projected.Location, PatrolProjected.Location);
                Path.SetAllowPartialPaths(false);
                FPathFindingQuery CampPath(this, *NavData, Projected.Location, Watch);
                CampPath.SetAllowPartialPaths(false);
                if (Nav->TestPathSync(Path) && Nav->TestPathSync(CampPath))
                {
                    bRouteReady = true;
                    break;
                }
            }
        }
        else bRouteReady = Project(Site->GetActorLocation(), PatrolEnd->GetActorLocation());
        if (!bRouteReady)
        {
            bReady = bAllNavReady = false;
            continue;
        }
        float RouteLength = 0.f;
        if (NavData)
        {
            FPathFindingQuery Route(this, *NavData, Projected.Location, PatrolProjected.Location);
            Route.SetAllowPartialPaths(false);
            const FPathFindingResult Result = Nav->FindPathSync(Route);
            if (Result.IsSuccessful() && Result.Path.IsValid()) RouteLength = Result.Path->GetLength();
        }
        const bool bWatch = Id == Required[0];
        if (bWatch && (!FindLoaded<USkeletalMesh>(WatchMesh) || !FindLoaded<UAnimSequence>(WatchIdle) ||
            !FindLoaded<UAnimSequence>(WatchJog) || !FindLoaded<UAnimSequence>(WatchAttack) ||
            !FindLoaded<UAnimSequence>(WatchChargeWindup) || !FindLoaded<UAnimSequence>(WatchFlinch) ||
            !FindLoaded<UAnimSequence>(WatchDeath) || !FindLoaded<UAnimSequence>(OrenWalk) ||
            !FindLoaded<UStaticMesh>(MeadowShield)))
        {
            bReady = false;
            continue;
        }
        if (bHound ? !FindLoaded<USkeletalMesh>(WolfMesh) || !FindLoaded<UAnimSequence>(WolfWalk) ||
            !FindLoaded<UAnimSequence>(WolfRun) || !FindLoaded<UAnimSequence>(WolfBite) :
            !FindLoaded<USkeletalMesh>(GuardMesh) || !FindLoaded<UAnimSequence>(GuardIdle) ||
            !FindLoaded<UAnimSequence>(GuardJog) || !FindLoaded<UAnimSequence>(GuardAttack) ||
            !FindLoaded<UAnimSequence>(GuardFlinch) || !FindLoaded<UAnimSequence>(GuardDeath))
        {
            bReady = false;
            continue;
        }
        FTransform Pose = Site->GetActorTransform();
        Pose.SetLocation(Projected.Location + FVector(0, 0, 94));
        if (bHound) Pose.SetRotation((PatrolProjected.Location - Projected.Location).GetSafeNormal2D().Rotation().Quaternion());
        auto* Sentry = GetWorld()->SpawnActorDeferred<AAelorOutpostGuard>(AAelorOutpostGuard::StaticClass(),
            Pose, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
        if (!Sentry) { bReady = false; continue; }
        Sentry->OutpostId = Id;
        if (bHound) Sentry->Role = EMeadowTacticalRole::Hound;
        else if (Id == Required[0]) Sentry->Role = EMeadowTacticalRole::Shield;
        Sentry->OutpostPatrolEnd = RouteLength >= 145.f ? PatrolProjected.Location : Projected.Location;
        Sentry->Tags.Add(Id);
        OutpostGuards.Add(Id, Sentry);
        Sentry->FinishSpawning(Pose);
        auto* Brain = Cast<AAelorMeadowGuardBrain>(Sentry->GetController());
        if (!Brain || !Brain->GetBrainComponent() || !Brain->GetBrainComponent()->IsRunning())
        {
            OutpostGuards.Remove(Id);
            Sentry->Retire();
            bReady = false;
            continue;
        }
        CSV_EVENT_GLOBAL(TEXT("AelorOutpostGuardRegistered %s"), *Id.ToString());
        UE_LOG(LogTemp, Display, TEXT("Aelor: Village outpost guard registered id=%s authored_home=%s authored_patrol=%s position=%s patrol=%s path_cm=%.1f equip_ms=%.1f"),
            *Id.ToString(), *Site->GetActorLocation().ToCompactString(), *PatrolEnd->GetActorLocation().ToCompactString(),
            *Projected.Location.ToCompactString(), *PatrolProjected.Location.ToCompactString(), RouteLength,
            SwordEquippedAt > 0. ? (FPlatformTime::Seconds() - SwordEquippedAt) * 1000. : -1.);
    }
    if (!bReportedOutpostNav && bAllNavReady && State.OutpostDefeats.IsEmpty())
    {
        bReportedOutpostNav = true;
        CSV_EVENT_GLOBAL(TEXT("AelorOutpostNavReady"));
        UE_LOG(LogTemp, Display, TEXT("Aelor: outpost navigation ready equip_ms=%.1f"),
            SwordEquippedAt > 0. ? (FPlatformTime::Seconds() - SwordEquippedAt) * 1000. : -1.);
    }
    const bool bReadinessChanged = bOutpostActorsRestored != bReady;
    bOutpostActorsRestored = bReady;
    if (bReadinessChanged) OnStateChanged.Broadcast();
}

bool AAelorOpeningController::IsRouteGuardActive(const AAelorMeadowGuard& GuardActor) const
{
    if (!GuardActor.IsOutpostGuard()) return IsMeadowGuardActive(GuardActor);
    if (GuardActor.OutpostId == RidgeId) return IsActiveRidgeGuard(GuardActor);
    return ActiveChapter == UChapterDirectorSubsystem::VillageId && IsPlaying() &&
        State.CurrentHealth > 0 && State.Step == EOpeningStep::Checkpoint &&
        OutpostGuards.FindRef(GuardActor.OutpostId).Get() == &GuardActor &&
        !State.OutpostDefeats.Contains(GuardActor.OutpostId);
}

const AActor* AAelorOpeningController::VillageCameraThreat() const
{
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || !IsPlaying()) return nullptr;
    const APawn* Hero = GetPawn();
    if (!Hero) return nullptr;
    const AAelorMeadowGuard* Threat = nullptr;
    constexpr double CloseThreatRange = 440.;
    constexpr double OutpostRetreatRange = 650.;
    double Best = OutpostRetreatRange;
    const auto Consider = [&](const AAelorMeadowGuard* Guard, double Range)
    {
        if (!Guard || Guard->IsDefeated()) return;
        const double Distance = FVector::Distance(Guard->GetActorLocation(), Hero->GetActorLocation());
        if (Distance >= Range) return;
        // Prefer a nearby guard in its attack window when another guard is
        // only marginally closer. Camera interpolation handles token changes.
        const double Score = Distance - (HoldsMeadowAttack(*Guard) ? 70. : 0.);
        if (Score >= Best) return;
        Threat = Guard;
        Best = Score;
    };
    if (bRidgeEngaged) Consider(RidgeGuard.Get(), CloseThreatRange);
    // A player moving back along the timber fence still needs to see the pursuing group.
    if (bOutpostEngaged)
        for (const auto& Guard : OutpostGuards) Consider(Guard.Value.Get(), OutpostRetreatRange);
    return Threat;
}

bool AAelorOpeningController::VillageCombatUncommitted() const
{
    return ActiveChapter == UChapterDirectorSubsystem::VillageId &&
        ((!HasClearedOutpost(State) &&
          (bOutpostEngaged || !State.OutpostDefeats.IsEmpty())) ||
         (bRidgeEngaged && !State.bRidgeGuardDefeated));
}

bool AAelorOpeningController::TakeRouteGuardHit(AAelorMeadowGuard& GuardActor, int32 Amount,
    bool bBlockable, bool* bDefended)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (!IsPlaying() || !IsRouteGuardActive(GuardActor) || State.CurrentHealth <= 0 || Amount <= 0 ||
        Now < MeadowPlayerRecoveryUntil) return false;
    Amount = State.Inventory.MitigateDamage(Amount);
    if (auto* Hero = GetPawn<AAelorOpeningPawn>())
    {
        if (Hero->IsDodgeInvulnerable()) return false;
        const bool bGuarded = Hero->DefendAgainst(GuardActor, Amount, bBlockable);
        if (bDefended) *bDefended = bGuarded;
        if (!bGuarded || Amount >= State.CurrentHealth)
        {
            Hero->CancelDodge();
            Hero->CancelDraught();
            Hero->CancelStrike();
            Hero->CancelBow();
        }
    }
    MeadowPlayerRecoveryUntil = Now + .48;
    if (Amount <= 0) return false;
    State.CurrentHealth = FMath::Max(0, State.CurrentHealth - Amount);
    OnStateChanged.Broadcast();
    if (GuardActor.IsOutpostGuard())
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: outpost landed id=%s health=%d"), *GuardActor.OutpostId.ToString(), State.CurrentHealth);
        if (!State.CurrentHealth)
            GetWorldTimerManager().SetTimerForNextTick(this, &AAelorOpeningController::RestoreOutpostCheckpoint);
    }
    else
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: sentry landed a legal hit health=%d"), State.CurrentHealth);
        if (!State.CurrentHealth)
            GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
            {
                if (IsMeadow() && IsPlaying()) ReloadMeadowCheckpoint();
            }));
    }
    return true;
}

void AAelorOpeningController::RestoreOutpostCheckpoint()
{
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || State.CurrentHealth != 0) return;
    if (!VillageRetryProgress.IsSet())
    {
        SetFeedback(LOCTEXT("NoRetryCheckpoint", "No safe checkpoint is available. Return to Title to recover."), 0.f);
        TogglePause();
        return;
    }
    FOpeningState Saved = VillageRetryProgress.GetValue();
    Saved.CurrentHealth = Saved.MaxHealth;
    const APlayerStart* Anchor = HasClearedOutpost(Saved) ? OutpostCheckpoint.Get() : VillageSwordCheckpoint.Get();
    const bool bRestored = Anchor && SpawnAt(*Anchor, Saved, BowChest.Get(), Chest.Get());
    const APlayerStart* Fallback = VillageSwordCheckpoint.Get();
    if (!bRestored && (!Fallback || Fallback == Anchor || !SpawnAt(*Fallback, Saved, BowChest.Get(), Chest.Get())))
    {
        SetFeedback(LOCTEXT("RetryBlocked", "Checkpoint blocked. Return to Title to recover."), 0.f);
        TogglePause();
        return;
    }
    ClearOutpostRuntime(false);
    ClearRidge(false);
    State = MoveTemp(Saved);
    bCheckpointWritten = bVillageRetrySaved;
    MeadowPlayerRecoveryUntil = 0.;
    BindGameInput();
    PrimeOutpost();
    if (State.bBowChestClaimed)
        if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeBowAssets();
    if (auto* Crate = BowChest.Get())
        Crate->PresentChest(!HasClearedOutpost(State),
            State.bBowChestOpened, State.bBowChestClaimed, false);
    if (!State.Inventory.QuickItem.IsNone())
        if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeDraughtAssets();
    UpdateFocus();
    SetFeedback(bVillageRetrySaved ? LOCTEXT("Restored", "Back at the last safe checkpoint.") :
        LOCTEXT("RestoredUnsaved", "Retrying from the sword checkpoint. Campaign autosave is still unavailable."), 5.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Outpost retry restored journal_saved=%d health=%d defeats=%d"),
        bVillageRetrySaved, State.CurrentHealth, State.OutpostDefeats.Num());
}

void AAelorOpeningController::OnRouteGuardDefeated(AAelorMeadowGuard& GuardActor)
{
    if (!GuardActor.IsOutpostGuard()) { OnMeadowGuardDefeated(GuardActor); return; }
    if (GuardActor.OutpostId == RidgeId) { FinishRidge(GuardActor); return; }
    if (!IsRouteGuardActive(GuardActor) || !GuardActor.IsDefeated()) return;
    const auto* Site = OutpostSites.FindRef(GuardActor.OutpostId).Get();
    const FVector Center = GuardActor.GetActorLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(OutpostLootGround), false, &GuardActor);
    if (GetPawn()) Query.AddIgnoredActor(GetPawn());
    FHitResult Hit;
    FVector Location = Site ? Site->GetActorLocation() : Center - FVector(0, 0, 52);
    if (GetWorld()->LineTraceSingleByChannel(Hit, Center, Center - FVector(0, 0, 160), ECC_Visibility, Query) &&
        Hit.ImpactNormal.Z > .72f && !Hit.bStartPenetrating && !Cast<APawn>(Hit.GetActor()))
        Location = Hit.ImpactPoint + FVector(0, 0, 5);
    State.OutpostDefeats.Add(GuardActor.OutpostId, Location);
    bOutpostActorsRestored = false;
    NextOutpostAttempt = 0.;
    const bool bClear = HasClearedOutpost(State);
    AwardExperience(GuardXP + (bClear ? OutpostClearXP : 0));
    if (bClear)
    {
        bOutpostEngaged = false;
        if (auto* Crate = BowChest.Get()) Crate->PresentChest(false, false, false, true);
        bCheckpointWritten = SaveVillageProgress();
        SetFeedback(bCheckpointWritten
            ? LOCTEXT("Clear", "Outpost clear. The bow chest is unlocked.")
            : LOCTEXT("ClearUnsaved", "Bow chest unlocked. Checkpoint not saved."), 5.f);
    }
    else SetFeedback(FText::Format(LOCTEXT("GuardsRemaining", "Outpost guards remaining: {0}."),
        UE_ARRAY_COUNT(Required) - State.OutpostDefeats.Num()), 4.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: outpost defeated id=%s count=%d xp=%d checkpoint=%d"),
        *GuardActor.OutpostId.ToString(), State.OutpostDefeats.Num(), State.XP, bClear && bCheckpointWritten);
}

bool AAelorOpeningController::CanUseVillagePortal(const FOpeningState& Progress)
{
    if (Progress.Step != EOpeningStep::Checkpoint || !Progress.bBowChestClaimed ||
        !Progress.bRidgeGuardDefeated || Progress.Inventory.Count(FAelorInventory::OldLamp) != 1 ||
        Progress.Inventory.Count(FAelorInventory::PatrolSword) != 1 ||
        Progress.Inventory.Count(FAelorInventory::PatrolBow) != 1) return false;
    return HasClearedOutpost(Progress);
}

void AAelorOpeningController::UseVillagePortal()
{
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || State.CurrentHealth <= 0 ||
        !CanUseVillagePortal(State) || Director()->IsPending()) return;
    if (!State.bVillagePortalRestored)
    {
        State.bVillagePortalRestored = true;
        if (!SaveVillageProgress())
        {
            State.bVillagePortalRestored = false;
            SetFeedback(WithInteractKey(LOCTEXT("GateSaveFailed", "Checkpoint unavailable. Press {0} to restore the gate again.")), 0.f);
            return;
        }
        PresentVillageGate();
        if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::BeaconChime))
            UGameplayStatics::PlaySoundAtLocation(this, Sound, RidgeMarker->GetActorLocation());
        SetFeedback(LOCTEXT("GateRestored", "The Old Lamp restored the Meadow Gate."), 4.f);
        return;
    }
    if (!Director()->StreamToChapter(this, UChapterDirectorSubsystem::MeadowId)) ShowArrivalFailure();
}

void AAelorOpeningController::PresentVillageGate()
{
    if (!State.bVillagePortalRestored || !RidgeMarker.IsValid() || VillageGateAssets) return;
    const TWeakObjectPtr<AAelorOpeningLandmark> Gate = RidgeMarker;
    TArray<FSoftObjectPath> Paths = {FSoftObjectPath(GateEffect), FSoftObjectPath(GateShaft),
        FSoftObjectPath(GateMaterial)};
    VillageGateAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
        MoveTemp(Paths), FStreamableDelegate::CreateWeakLambda(this, [this, Gate]
        {
            auto* Marker = Gate.Get();
            auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(GateEffect);
            if (!Marker || Marker != RidgeMarker.Get() || !State.bVillagePortalRestored) return;
            auto* Root = Marker->GetRootComponent();
            if (System)
            {
#if WITH_EDITOR
                if (System->NeedsRequestCompile()) System->RequestCompile(false);
#endif
                auto* Effect = NewObject<UNiagaraComponent>(Marker, TEXT("MeadowGateSparks"));
                Effect->SetupAttachment(Root);
                Effect->SetAutoActivate(false);
                Effect->SetAsset(System);
                Effect->SetRelativeLocation(FVector(0, 0, 65));
                Effect->SetRelativeScale3D(FVector(.55));
                Effect->SetSystemFixedBounds(FBox(FVector(-450), FVector(450)));
                Effect->RegisterComponent();
                for (const FNiagaraEmitterHandle& Emitter : System->GetEmitterHandles())
                    if (Emitter.GetName() != FName(TEXT("Sparkle")))
                        Effect->SetEmitterEnable(Emitter.GetName(), false);
                Effect->Activate();
            }

            auto* Mesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(GateShaft);
            auto* Material = AelorArrivalAssets::FindLoaded<UMaterialInterface>(GateMaterial);
            if (Mesh && Material)
            {
                // The Meadow donor's soft shafts form a narrower doorway at the Village landmark.
                const FBox Bounds = Mesh->GetBoundingBox();
                const FVector Size = Bounds.GetSize().ComponentMax(FVector(1));
                const int32 Longest = Size.GetMax() == Size.Z ? 2 : Size.GetMax() == Size.X ? 0 : 1;
                FVector Axis = FVector::ZeroVector;
                Axis[Longest] = 1.;
                constexpr double Height = 370.;
                FVector Scale = FVector(195.) / Size;
                Scale[Longest] = Height / Size[Longest];
                const FQuat Upright = FQuat::FindBetweenNormals(Axis, FVector::UpVector);
                for (const double Angle : {0., UE_PI / 3., 2. * UE_PI / 3.})
                {
                    const FQuat Rotation = FQuat(FVector::UpVector, Angle) * Upright;
                    auto* Shaft = NewObject<UStaticMeshComponent>(Marker);
                    Shaft->SetupAttachment(Root);
                    Shaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Shaft->SetCanEverAffectNavigation(false);
                    Shaft->SetCastShadow(false);
                    Shaft->SetStaticMesh(Mesh);
                    Shaft->SetMaterial(0, Material);
                    Shaft->SetRelativeTransform(FTransform(Rotation, FVector(0, 0, Height * .5 - 65.) -
                        Rotation.RotateVector(Bounds.GetCenter() * Scale), Scale));
                    Shaft->RegisterComponent();
                }
            }

            auto* Light = NewObject<UPointLightComponent>(Marker, TEXT("MeadowGateLamplight"));
            Light->SetupAttachment(Root);
            Light->SetRelativeLocation(FVector(0, 0, 60));
            Light->SetLightColor(FLinearColor(1.f, .55f, .19f));
            Light->SetIntensity(1900.f);
            Light->SetAttenuationRadius(540.f);
            Light->SetCastShadows(false);
            Light->RegisterComponent();
            UE_LOG(LogTemp, Display, TEXT("Aelor: restored Meadow Gate sparks=%d shafts=%d"),
                System != nullptr, Mesh && Material);
        }));
}

AActor* AAelorOpeningController::RidgeApproachObjective() const
{
    const APawn* RoutePawn = GetPawn();
    if (!RoutePawn || !RidgeApproach.IsValid() || !RidgeOpening.IsValid()) return nullptr;
    const FVector Entrance = RidgeApproach->GetActorLocation();
    const FVector Opening = RidgeOpening->GetActorLocation();
    const FVector Inward = (Opening - Entrance).GetSafeNormal2D();
    const FVector Position = RoutePawn->GetActorLocation();
    const double Along = FVector::DotProduct(Position - Entrance, Inward);
    const double Width = FMath::Abs(FVector::DotProduct(Position - Entrance,
        FVector::CrossProduct(Inward, FVector::UpVector)));
    if (Along >= FVector::Dist2D(Entrance, Opening) - 30.) return nullptr;
    return (Along < -45. || Width > 72.) ? RidgeApproach.Get() : RidgeOpening.Get();
}

AActor* AAelorOpeningController::OutpostObjective() const
{
    if (State.bBowChestClaimed)
    {
        if (State.bRidgeGuardDefeated) return RidgeMarker.Get();
        if (AActor* Approach = RidgeApproachObjective()) return Approach;
        if (RidgeGuard.IsValid()) return RidgeGuard.Get();
        return RidgeSite.Get();
    }
    if (HasClearedOutpost(State)) return BowChest.Get();
    return OutpostMarker.Get();
}

FText AAelorOpeningController::OutpostObjectiveText() const
{
    if (!BowChest.IsValid()) return LOCTEXT("RouteMissing", "The outpost route is not yet open");
    if (State.bBowChestClaimed)
    {
        if (CanUseVillagePortal(State) && RidgeMarker.IsValid())
            return State.bVillagePortalRestored ? LOCTEXT("ReachGate", "Enter the Meadow Gate")
                : LOCTEXT("RestoreGate", "Restore the Meadow Gate with the Old Lamp");
        if (State.bRidgeGuardDefeated) return LOCTEXT("RidgeClear", "Watch Ridge secured");
        if (!RidgeMarker.IsValid()) return LOCTEXT("RidgeMissing", "Outpost clear");
        if (!State.Inventory.HasBowEquipped()) return LOCTEXT("EquipBow", "Equip the patrol bow in your pack");
        return LOCTEXT("ReachRidge", "Secure Watch Ridge");
    }
    const int32 Remaining = HasClearedOutpost(State) ? 0 : UE_ARRAY_COUNT(Required) - State.OutpostDefeats.Num();
    if (Remaining > 0)
    {
        const bool bPatrolPresent = State.OutpostDefeats.Num() +
            Algo::CountIf(OutpostGuards, [](const auto& Pair)
                { return Pair.Value.IsValid() && !Pair.Value->IsDefeated(); }) == UE_ARRAY_COUNT(Required);
        if (!bPatrolPresent) return LOCTEXT("OutpostPreparing", "Approach the outpost · Patrol not yet in place");
        return FText::Format(LOCTEXT("Remaining", "Clear the outpost  ·  {0} remaining"), Remaining);
    }
    return State.bBowChestOpened ? LOCTEXT("TakeBow", "Take the patrol bow") : LOCTEXT("OpenBow", "Open the bow chest");
}

AAelorOpeningLandmark* AAelorOpeningController::FindOutpostFocus() const
{
    if (auto* Crate = BowChest.Get(); !State.bBowChestClaimed && Crate && CanUse(*Crate)) return Crate;
    AAelorOutpostLandmark* Nearest = nullptr;
    double Best = TNumericLimits<double>::Max();
    for (const auto& Pair : OutpostDrops)
        if (auto* Drop = Pair.Value.Get(); Drop && CanUse(*Drop))
        {
            const double Distance = GetPawn()->GetSquaredDistanceTo(Drop);
            if (Distance < Best) { Best = Distance; Nearest = Drop; }
        }
    if (Nearest) return Nearest;
    // Bow resupply and the Gate can share an interaction range. Give the
    // available chapter objective priority so the optional refill cannot capture Enter.
    if (auto* Gate = RidgeMarker.Get(); Gate && CanUseVillagePortal(State) && CanUse(*Gate)) return Gate;
    if (auto* Crate = BowChest.Get(); State.bBowChestClaimed && Crate && CanUse(*Crate)) return Crate;
    if (auto* First = Chest.Get(); !bCheckpointWritten && !VillageCombatUncommitted() && First && CanUse(*First))
        return First;
    return nullptr;
}

bool AAelorOpeningController::HasOutpostFocus() const
{
    const auto* Site = Focus.Get();
    return Site && (Site->Kind == EOpeningLandmark::BowChest || Site->Kind == EOpeningLandmark::OutpostDrop);
}

FText AAelorOpeningController::OutpostPrompt(const AAelorOpeningLandmark& Target) const
{
    if (const auto* Drop = Cast<AAelorOutpostLandmark>(&Target); Drop && Target.Kind == EOpeningLandmark::OutpostDrop)
        return Drop->DropId == RidgeId ? WithInteractKey(LOCTEXT("CollectSword", "{0}   Collect Ridgewarden Sword")) :
            WithInteractKey(LOCTEXT("PickUp", "{0}   Collect three field arrows"));
    if (State.bBowChestClaimed)
    {
        if (VillageCombatUncommitted()) return LOCTEXT("ResupplyCombatPrompt", "Resupply available after combat");
        return WithInteractKey(LOCTEXT("ResupplyPrompt", "{0}   Replenish field arrows"));
    }
    const int32 Remaining = HasClearedOutpost(State) ? 0 : UE_ARRAY_COUNT(Required) - State.OutpostDefeats.Num();
    if (Remaining > 0) return FText::Format(LOCTEXT("Locked", "Bow chest locked  ·  {0} remaining"), Remaining);
    return State.bBowChestOpened ? WithInteractKey(LOCTEXT("Claim", "{0}   Take bow and arrows")) : WithInteractKey(LOCTEXT("Open", "{0}   Open bow chest"));
}

void AAelorOpeningController::UseOutpostTarget(AAelorOpeningLandmark& Target)
{
    if (Target.Kind == EOpeningLandmark::OutpostDrop)
    {
        auto* Drop = Cast<AAelorOutpostLandmark>(&Target);
        if (!Drop || OutpostDrops.FindRef(Drop->DropId).Get() != Drop) return;
        if (Drop->DropId == RidgeId)
        {
            if (!State.bRidgeGuardDefeated || State.bRidgeSwordClaimed || VillageCombatUncommitted()) return;
            FAelorInventory Previous = State.Inventory;
            if (!State.Inventory.TryAdd(FAelorInventory::RidgeSword, 1))
            {
                SetFeedback(LOCTEXT("FullRidgeSword", "Pack full. The sword stays here."), 4.f);
                return;
            }
            State.bRidgeSwordClaimed = true;
            if (!SaveVillageProgress())
            {
                State.Inventory = MoveTemp(Previous);
                State.bRidgeSwordClaimed = false;
                SetFeedback(LOCTEXT("SaveRidgeSwordFailed", "Checkpoint unavailable. The sword stays here."), 4.f);
                return;
            }
            bCheckpointWritten = true;
            OutpostDrops.Remove(RidgeId);
            Drop->Destroy();
            SetFeedback(LOCTEXT("RidgeSwordTaken", "Ridgewarden Sword collected."), 4.f);
            UpdateFocus();
            return;
        }
        if (State.OutpostCollected.Contains(Drop->DropId)) return;
        if (!State.Inventory.TryAdd(FAelorInventory::FieldArrow, DropArrows))
        {
            SetFeedback(LOCTEXT("FullDrop", "Pack full. The arrows stay here."), 4.f);
            return;
        }
        State.OutpostCollected.Add(Drop->DropId);
        OutpostDrops.Remove(Drop->DropId);
        Drop->Destroy();
        if (!VillageCombatUncommitted()) bCheckpointWritten = SaveVillageProgress();
        SetFeedback(LOCTEXT("PickedUp", "Collected three field arrows."), 3.f);
    }
    else if (&Target == BowChest.Get() && State.bBowChestClaimed)
    {
        const auto* Hero = Cast<AAelorOpeningPawn>(GetPawn());
        if (!Hero || !IsPlaying() || State.CurrentHealth <= 0 || Director()->IsPending() ||
            Hero->IsBusyForInventory() || Hero->IsBowAiming() || VillageCombatUncommitted())
        {
            SetFeedback(LOCTEXT("ResupplyBusy", "Resupply when safe and your weapon is lowered."), 3.f);
            return;
        }

        const int32 Arrows = State.Inventory.Count(FAelorInventory::FieldArrow);
        const int32 Missing = ArrowResupplyFloor - Arrows;
        if (Missing <= 0)
        {
            SetFeedback(LOCTEXT("ResupplyFull", "Your quiver has enough field arrows."), 3.f);
            return;
        }

        const FAelorInventory Before = State.Inventory;
        if (!State.Inventory.TryAdd(FAelorInventory::FieldArrow, Missing))
        {
            SetFeedback(LOCTEXT("ResupplyPackFull", "Make room in your pack for field arrows."), 4.f);
            return;
        }

        // This floor is below the chest grant. The existing journal records the
        // net drawdown against earned stock, so replenishment credits that balance.
        static_assert(ArrowResupplyFloor <= FAelorInventory::BowChestArrows);
        State.FieldArrowsSpent -= Missing;
        if (!SaveVillageProgress())
        {
            State.Inventory = Before;
            State.FieldArrowsSpent += Missing;
            SetFeedback(LOCTEXT("ResupplySaveFailed", "Checkpoint unavailable. Arrow resupply can be retried."), 4.f);
            return;
        }

        bCheckpointWritten = true;
        SetFeedback(FText::Format(LOCTEXT("ResupplySaved", "Field arrows replenished to {0}. Checkpoint saved."),
            FText::AsNumber(ArrowResupplyFloor)), 4.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: outpost arrow resupply before=%d after=%d saved=1"), Arrows, ArrowResupplyFloor);
    }
    else if (&Target == BowChest.Get())
    {
        if (!HasClearedOutpost(State))
        {
            SetFeedback(OutpostPrompt(Target), 3.f);
            return;
        }
        if (!State.bBowChestOpened)
        {
            State.bBowChestOpened = true;
            BowChest->PresentChest(false, true, false, true);
            bCheckpointWritten = SaveVillageProgress();
            SetFeedback(LOCTEXT("Opened", "Bow chest opened. The supplies are inside."), 4.f);
        }
        else if (State.Inventory.TryClaimBowChest())
        {
            State.bBowChestClaimed = true;
            if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) Hero->PrimeBowAssets();
            BowChest->PresentChest(false, true, true, false);
            bCheckpointWritten = SaveVillageProgress();
            SetFeedback(bCheckpointWritten ? LOCTEXT("Claimed", "Patrol Bow and 12 field arrows taken. Checkpoint saved.")
                : LOCTEXT("ClaimUnsaved", "Patrol Bow and arrows taken. Checkpoint not saved."), 5.f);
        }
        else SetFeedback(LOCTEXT("FullChest", "Make room in your pack. The bow and arrows stay in the chest."), 5.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: bow chest opened=%d claimed=%d bow=%d arrows=%d saved=%d"),
            State.bBowChestOpened, State.bBowChestClaimed, State.Inventory.Count(FAelorInventory::PatrolBow),
            State.Inventory.Count(FAelorInventory::FieldArrow), bCheckpointWritten);
    }
    UpdateFocus();
}

bool AAelorOpeningController::HasClearedOutpost(const FOpeningState& Progress)
{
    const auto& Defeats = Progress.OutpostDefeats;
    return Defeats.Contains(Required[0]) && Defeats.Contains(Required[1]) &&
        (Defeats.Contains(HoundId) || Progress.bTwoGuardOutpost);
}

bool AAelorOpeningController::ValidateOutpostProgress(const FOpeningState& Progress)
{
    for (const auto& Pair : Progress.OutpostDefeats)
        if (!Algo::Find(Required, Pair.Key) || Pair.Value.ContainsNaN()) return false;
    for (const auto Id : Progress.OutpostCollected)
        if (!Progress.OutpostDefeats.Contains(Id)) return false;
    // A checkpoint never commits one defeat from a still-active fight.
    const int32 Count = Progress.OutpostDefeats.Num();
    const int32 ArrowGrant = Progress.OutpostCollected.Num() * DropArrows +
        (Progress.bBowChestClaimed ? FAelorInventory::BowChestArrows : 0);
    const bool bCleared = HasClearedOutpost(Progress);
    if (Progress.bTwoGuardOutpost && (!bCleared || Count != UE_ARRAY_COUNT(Patrol))) return false;
    const int32 OutpostXP = Progress.bLegacyOutpostAward ? Count * LegacyGuardXP
        : Count * GuardXP + (bCleared ? OutpostClearXP : 0);
    const int32 RidgeAward = Progress.XP - OutpostXP;
    const bool bValidRidgeAward = Progress.bRidgeGuardDefeated
        ? RidgeAward == RidgeXP || RidgeAward == LegacyRidgeXP
        : RidgeAward == 0;
    return (Count == 0 || bCleared) && (!Progress.bLegacyOutpostAward || bCleared) &&
        Progress.HasValidProgression() && bValidRidgeAward &&
        (!Progress.bRidgeGuardDefeated || Progress.bBowChestClaimed) &&
        Progress.FieldArrowsSpent >= 0 && Progress.FieldArrowsSpent <= ArrowGrant &&
        (Progress.bBowChestClaimed || Progress.FieldArrowsSpent == 0) &&
        (!Progress.bBowChestOpened || bCleared) &&
        (!Progress.bBowChestClaimed || Progress.bBowChestOpened) &&
        Progress.Inventory.Count(FAelorInventory::PatrolBow) == static_cast<int32>(Progress.bBowChestClaimed) &&
        Progress.Inventory.Count(FAelorInventory::FieldArrow) == ArrowGrant - Progress.FieldArrowsSpent;
}

void AAelorOpeningController::BindRidge(ULevel& Level)
{
    ClearRidge(true);
    RidgeMarker = UniqueTagged<AAelorOpeningLandmark>(Level, TEXT("Village_WatchRidgeRoute"));
    if (auto* Gate = RidgeMarker.Get())
    {
        Gate->Interaction->SetCollisionResponseToAllChannels(ECR_Ignore);
        Gate->Interaction->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
        Gate->Interaction->SetGenerateOverlapEvents(true);
        Gate->Interaction->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    }
    RidgeApproach = UniqueTagged<ATargetPoint>(Level, TEXT("Village_WatchRidgeApproach"));
    RidgeOpening = UniqueTagged<ATargetPoint>(Level, TEXT("Village_WatchRidgeOpening"));
    RidgeSite = UniqueTagged<ATargetPoint>(Level, RidgeId);
    RidgePatrol = UniqueTagged<ATargetPoint>(Level, TEXT("Village_WatchRidgePatrol"));
}

bool AAelorOpeningController::IsActiveRidgeGuard(const AAelorMeadowGuard& Candidate) const
{
    return ActiveChapter == UChapterDirectorSubsystem::VillageId && IsPlaying() &&
        State.CurrentHealth > 0 && State.bBowChestClaimed && !State.bRidgeGuardDefeated &&
        RidgeGuard.Get() == &Candidate;
}

void AAelorOpeningController::ClearRidge(bool bClearSites)
{
    if (auto* Sentry = RidgeGuard.Get()) Sentry->Retire();
    RidgeGuard.Reset();
    NextRidgeAttempt = 0.;
    bRidgeEngaged = false;
    if (bClearSites)
    {
        RidgeApproach.Reset();
        RidgeOpening.Reset();
        RidgeSite.Reset();
        RidgePatrol.Reset();
        RidgeMarker.Reset();
        VillageGateAssets.Reset();
    }
}

void AAelorOpeningController::TickRidge()
{
    using namespace AelorArrivalAssets;
    if (State.bRidgeGuardDefeated)
    {
        RestoreRidgeSwordDrop();
        return;
    }
    auto* Site = RidgeSite.Get();
    auto* End = RidgePatrol.Get();
    auto* PlayerPawn = GetPawn().Get();
    if (!IsPlaying() || ActiveChapter != UChapterDirectorSubsystem::VillageId || !State.bBowChestClaimed ||
        State.bRidgeGuardDefeated || RidgeGuard.IsValid() || !Site || !End || !PlayerPawn || !RidgeMarker.IsValid() ||
        !OutpostAssets || !OutpostAssets->HasLoadCompleted() ||
        FVector::DistSquared2D(PlayerPawn->GetActorLocation(), Site->GetActorLocation()) > FMath::Square(630.f) ||
        GetWorld()->GetTimeSeconds() < NextRidgeAttempt) return;
    NextRidgeAttempt = GetWorld()->GetTimeSeconds() + .35;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation Center, PatrolEnd;
    const FVector QueryExtent(75, 75, 100);
    if (!Nav || !Nav->ProjectPointToNavigation(Site->GetActorLocation(), Center, QueryExtent) ||
        !Nav->ProjectPointToNavigation(End->GetActorLocation(), PatrolEnd, QueryExtent) ||
        !FindLoaded<USkeletalMesh>(GuardMesh) || !FindLoaded<UAnimSequence>(GuardAttack)) return;
    FTransform Pose = Site->GetActorTransform();
    Pose.SetLocation(Center.Location + FVector(0, 0, 94));
    auto* Sentry = GetWorld()->SpawnActorDeferred<AAelorOutpostGuard>(AAelorOutpostGuard::StaticClass(), Pose,
        nullptr, nullptr, ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
    if (!Sentry) return;
    Sentry->OutpostId = RidgeId;
    Sentry->OutpostPatrolEnd = PatrolEnd.Location;
    Sentry->Tags.Add(RidgeId);
    RidgeGuard = Sentry;
    Sentry->FinishSpawning(Pose);
    auto* Brain = Cast<AAelorMeadowGuardBrain>(Sentry->GetController());
    if (!Brain || !Brain->GetBrainComponent() || !Brain->GetBrainComponent()->IsRunning())
    {
        RidgeGuard.Reset();
        Sentry->Retire();
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Watch Ridge guard registered position=%s patrol=%s"),
        *Center.Location.ToCompactString(), *PatrolEnd.Location.ToCompactString());
}

void AAelorOpeningController::RestoreRidgeSwordDrop()
{
    if (!IsPlaying() || ActiveChapter != UChapterDirectorSubsystem::VillageId || State.Ending != EAelorEnding::None ||
        State.bRidgeSwordClaimed || OutpostDrops.FindRef(RidgeId).IsValid() ||
        !RidgeSite.IsValid() || !RidgePatrol.IsValid() || !RidgeMarker.IsValid()) return;

    // Use the farther authored patrol anchor to keep pickup and gate prompts apart.
    const FVector Gate = RidgeMarker->GetActorLocation();
    const FVector Site = RidgeSite->GetActorLocation();
    const FVector PatrolEnd = RidgePatrol->GetActorLocation();
    const FVector Anchor = FVector::DistSquared2D(Gate, PatrolEnd) > FVector::DistSquared2D(Gate, Site) ? PatrolEnd : Site;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation Ground;
    if (!Nav || !Nav->ProjectPointToNavigation(Anchor, Ground, FVector(100, 100, 250))) return;
    auto* Mesh = LoadObject<UStaticMesh>(nullptr, AelorArrivalAssets::RidgeSword);
    if (!Mesh) return;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (auto* Drop = GetWorld()->SpawnActor<AAelorOutpostLandmark>(Ground.Location, FRotator::ZeroRotator, Params))
    {
        Drop->PresentDrop(RidgeId, Mesh);
        Drop->Tags.Add(TEXT("Village_RidgewardenSword"));
        OutpostDrops.Add(RidgeId, Drop);
    }
}

void AAelorOpeningController::FinishRidge(AAelorMeadowGuard& Candidate)
{
    if (!IsActiveRidgeGuard(Candidate) || !Candidate.IsDefeated()) return;
    State.bRidgeGuardDefeated = true;
    AwardExperience(RidgeXP);
    bRidgeEngaged = false;
    bCheckpointWritten = SaveVillageProgress();
    SetFeedback(bCheckpointWritten ? LOCTEXT("RidgeDefeat", "Watch Ridge is secure. Collect the guard’s sword before leaving.") :
        LOCTEXT("RidgeDefeatUnsaved", "Ridge secure. Checkpoint not saved."), 5.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Watch Ridge secured xp=%d arrows=%d saved=%d"),
        State.XP, State.Inventory.Count(FAelorInventory::FieldArrow), bCheckpointWritten);
}

#undef LOCTEXT_NAMESPACE
