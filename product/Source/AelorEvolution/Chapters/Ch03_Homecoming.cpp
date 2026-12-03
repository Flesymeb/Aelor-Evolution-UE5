#include "Chapters/Ch01_Village.h"

#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UI/AelorOpeningUI.h"

#define LOCTEXT_NAMESPACE "AelorHomecoming"

namespace
{
const FName HomecomingCheckpoint(TEXT("Ch01_Homecoming"));

bool PlayReunionClip(AAelorOpeningLandmark* CastMember, const TCHAR* Path, bool bLoop)
{
    auto* Clip = AelorArrivalAssets::FindLoaded<UAnimSequence>(Path);
    const auto* Mesh = CastMember ? CastMember->Person->GetSkeletalMeshAsset() : nullptr;
    if (!Clip || !Mesh || Clip->GetSkeleton() != Mesh->GetSkeleton()) return false;
    CastMember->Person->PlayAnimation(Clip, bLoop);
    return true;
}

bool FindStandingPoint(const AActor& Anchor, const FVector& Site, const APawn* Hero,
    const AActor* Avoid, FVector& StandingPoint)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(HomecomingFloor), false, Hero);
    Query.AddIgnoredActor(&Anchor);
    if (Avoid) Query.AddIgnoredActor(Avoid);
    FHitResult Floor;
    UWorld* World = Anchor.GetWorld();
    if (!World->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 90),
        Site - FVector(0, 0, 210), ECC_Visibility, Query) || Floor.bStartPenetrating ||
        !Floor.GetActor() || Floor.GetActor()->GetLevel() != Anchor.GetLevel() ||
        Floor.ImpactNormal.Z < .75 || FMath::Abs(Floor.ImpactPoint.Z + 88. - Site.Z) > 85.)
        return false;

    StandingPoint = Floor.ImpactPoint + FVector(0, 0, 90);
    return !World->OverlapBlockingTestByProfile(StandingPoint, FQuat::Identity, TEXT("Pawn"),
        FCollisionShape::MakeCapsule(34.f, 88.f), Query);
}
}

void AAelorOpeningController::PresentRiversideReturn()
{
    const auto* Start = RiversideArrival.Get();
    const auto* Lookout = RiversideLookout.Get();
    if (!bRiversideCampaign || !bRiversideOrenRescued || bRiversideSavePending ||
        RiversideReturn.IsValid() || !Start || !Lookout) return;
    if (RiversideRescueAssets && !RiversideRescueAssets->HasLoadCompleted()) return;

    const FVector Path = (Lookout->GetActorLocation() - Start->GetActorLocation()).GetSafeNormal2D();
    const FVector Side(-Path.Y, Path.X, 0);
    for (const FVector& Offset : {Path * 430., Path * 370. + Side * 205., Path * 370. - Side * 205., -Path * 280.})
    {
        const FVector Site = Start->GetActorLocation() + Offset;
        if (FVector::Dist2D(Site, Lookout->GetActorLocation()) < 235. ||
            (RiversideSupply.IsValid() && FVector::Dist2D(Site, RiversideSupply->GetActorLocation()) < 235.))
            continue;
        FVector Point;
        if (!FindStandingPoint(*Start, Site, GetPawn(), nullptr, Point)) continue;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(HomewardGateAccess), false, GetPawn());
        Query.AddIgnoredActor(Start);
        if (GetWorld()->SweepTestByProfile(Start->GetActorLocation() + FVector(0, 0, 12),
            Point + FVector(0, 0, 12), FQuat::Identity, TEXT("Pawn"),
            FCollisionShape::MakeCapsule(34.f, 74.f), Query)) continue;

        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = Start->GetLevel();
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Gate = GetWorld()->SpawnActor<AAelorOpeningLandmark>(Point, (-Path).Rotation(), Spawn);
        if (!Gate) continue;
        Gate->Tags.Add(TEXT("Riverside_HomewardGate"));
        Gate->Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Gate->Solid->SetCanEverAffectNavigation(false);
        if (auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(AelorArrivalAssets::RiversideReturn))
        {
            auto* Effect = NewObject<UNiagaraComponent>(Gate);
            Effect->SetupAttachment(Gate->GetRootComponent());
            Effect->SetAsset(System);
            Effect->SetSystemFixedBounds(FBox(FVector(-450), FVector(450)));
            Effect->RegisterComponent();
        }
        RiversideReturn = Gate;
        OnStateChanged.Broadcast();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward Gate ready at %s"), *Point.ToCompactString());
        return;
    }
    UE_LOG(LogTemp, Warning, TEXT("Aelor: Homeward Gate has no supported route near Riverside entry"));
}

void AAelorOpeningController::UseRiversideReturn()
{
    if (!bRiversideCampaign || !bRiversideOrenRescued || bRiversideSavePending || Director()->IsPending())
        return;
    ArrivalProgress = State;
    ArrivalProgress.Ending = EAelorEnding::ReunionPending;
    bReturnToVillage = true;
    if (!Director()->StreamToChapter(this, UChapterDirectorSubsystem::VillageId)) ShowArrivalFailure();
}

bool AAelorOpeningController::CommitVillageReturn(const FOpeningState& Progress)
{
    if (!bRiversideCampaign || !bRiversideRampageDefeated || !bRiversideOrenRescued || bRiversideSavePending)
        return false;
    auto* Save = NewObject<UAelorOpeningSave>();
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::VillageId;
    Save->CheckpointId = HomecomingCheckpoint;
    Save->Progress = Progress;
    Save->DefeatedIds = RiversideMeadowDefeated;
    Save->LitBeaconIds = RiversideMeadowLit;
    Save->MeadowRewardClaims = RiversideMeadowClaimed;
    Save->bMeadowCampaignEligible = true;
    Save->bRiversideLookoutSurveyed = bLookoutInspected;
    Save->bRiversideSupplyClaimed = bRiversideSupplyClaimed;
    Save->bRiversideRampageDefeated = true;
    Save->bRiversideOrenRescued = true;
    return WriteCampaignJournal(*Save);
}

bool AAelorOpeningController::SaveVillageEpilogue(const FOpeningState& Progress)
{
    FOpeningState PreviousProgress;
    int32 Slot;
    const auto* Previous = ReadCampaignJournal(Slot, PreviousProgress);
    if (!Previous || Previous->ChapterId != UChapterDirectorSubsystem::VillageId ||
        Previous->CheckpointId != HomecomingCheckpoint) return false;
    auto* Save = DuplicateObject<UAelorOpeningSave>(Previous, GetTransientPackage());
    Save->Progress = Progress;
    return WriteCampaignJournal(*Save);
}

void AAelorOpeningController::PresentVillageEpilogue()
{
    auto* Host = Isha.Get();
    APawn* Hero = GetPawn();
    if (!Host || !Hero) return;
    Host->Tags.AddUnique(TEXT("Village_Homecoming_Isha"));
    const FVector TowardHero = (Hero->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D();
    const FVector Side(-TowardHero.Y, TowardHero.X, 0);
    auto* Mesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(AelorArrivalAssets::OrenMesh);
    auto* Idle = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::OrenIdle);
    AAelorOpeningLandmark* Oren = nullptr;
    if (Mesh && Idle && Mesh->GetSkeleton() == Idle->GetSkeleton())
    {
        for (const FVector& Offset : {Side * 240., -Side * 240., -TowardHero * 230.})
        {
            FVector Point;
            if (!FindStandingPoint(*Host, Host->GetActorLocation() + Offset, Hero, nullptr, Point)) continue;
            FActorSpawnParameters Spawn;
            Spawn.OverrideLevel = Host->GetLevel();
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
            Oren = GetWorld()->SpawnActor<AAelorOpeningLandmark>(Point,
                (Host->GetActorLocation() - Point).Rotation(), Spawn);
            if (!Oren) continue;
            Oren->Tags.Add(TEXT("Village_Homecoming_Oren"));
            Oren->Person->SetSkeletalMesh(Mesh);
            Oren->Person->SetRelativeLocation(FVector(0, 0, -88));
            Oren->Person->PlayAnimation(Idle, true);
            Host->SetActorRotation((Point - Host->GetActorLocation()).GetSafeNormal2D().Rotation());
            break;
        }
    }
    VillageOren = Oren;
    if (auto* Lantern = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern))
    {
        for (AAelorOpeningLandmark* Resident : {Host, Oren})
        {
            if (!Resident) continue;
            auto* Lamp = NewObject<UStaticMeshComponent>(Resident);
            Lamp->SetStaticMesh(Lantern);
            Lamp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Lamp->SetupAttachment(Resident->GetRootComponent());
            Lamp->SetRelativeLocation(FVector(0, 95, -79));
            Lamp->RegisterComponent();
            auto* Glow = NewObject<UPointLightComponent>(Resident);
            Glow->SetupAttachment(Lamp);
            Glow->SetRelativeLocation(FVector(0, 0, 36));
            Glow->SetIntensity(2400.f);
            Glow->SetAttenuationRadius(480.f);
            Glow->SetLightColor(FLinearColor(1.f, .62f, .31f));
            Glow->RegisterComponent();
        }
    }

    if (State.Ending == EAelorEnding::Complete) return;
    const FVector IshaFocus = Host->GetActorLocation() + FVector(0, 0, 48);
    const FVector OrenFocus = Oren ? Oren->GetActorLocation() + FVector(0, 0, 48) : IshaFocus;
    const FVector CastFocus[] = {IshaFocus, OrenFocus};
    const FVector Aim = (IshaFocus + OrenFocus) * .5;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(HomecomingCamera), false, Hero);
    Query.AddIgnoredActor(Host);
    if (Oren) Query.AddIgnoredActor(Oren);
    // Shoot across the reunion from Isha's front quarter so her reach and Oren's response share a frame.
    const FVector TowardOren = (OrenFocus - IshaFocus).GetSafeNormal2D();
    const FVector FrontQuarter = (TowardOren * .65 - TowardHero).GetSafeNormal2D();
    const bool bFramed = Oren && (
        FrameChapterSubject(Aim, FrontQuarter, 440., 48., Query, CastFocus) ||
        FrameChapterSubject(Aim, -TowardHero, 480., 54., Query, CastFocus) ||
        FrameChapterSubject(Aim, -TowardHero, 390., 70., Query, CastFocus));
    if (bFramed)
    {
        const FVector TowardLens = (MeadowCameraStart - IshaFocus).GetSafeNormal2D();
        const FVector SceneFacing = (TowardOren + TowardLens * .85).GetSafeNormal2D();
        if (!SceneFacing.IsNearlyZero()) Host->SetActorRotation(SceneFacing.Rotation());
    }
    bVillageReunionShot = bFramed &&
        BeginMeadowCinematic(*Host->GetLevel(), 55.f);
    if (bVillageReunionShot)
    {
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(LOCTEXT("IshaReunion", "Isha: Father! I kept a lamp burning for you."));
        bVillageCreditsShown = false;
        if (State.Ending == EAelorEnding::CreditsPending)
        {
            MeadowShotElapsed = 8.f;
            PresentVillageCredits();
        }
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 started ending_stage=%d"), static_cast<int32>(State.Ending));
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: CG10 staging failed isha=%s oren=%s mesh=%d idle=%d"),
            *Host->GetActorLocation().ToCompactString(), *GetNameSafe(Oren), IsValid(Mesh), IsValid(Idle));
        SetFeedback(LOCTEXT("ReunionUnavailable", "The reunion could not start. Return to Title and choose Continue to retry."), 0.f);
    }
}

void AAelorOpeningController::PresentVillageCredits()
{
    RestoreVillageReunionPoses();
    bVillageCreditsShown = true;
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->ShowCredits();
    if (State.Ending != EAelorEnding::ReunionPending) return;

    FOpeningState AtCredits = State;
    AtCredits.Ending = EAelorEnding::CreditsPending;
    if (SaveVillageEpilogue(AtCredits))
        State = MoveTemp(AtCredits);
    else
        UE_LOG(LogTemp, Warning, TEXT("Aelor: CG10 credits checkpoint could not be saved"));
}

void AAelorOpeningController::TickVillageReunion(float PreviousElapsed)
{
    if (PreviousElapsed < .25f && MeadowShotElapsed >= .25f)
    {
        const bool bPlayed = PlayReunionClip(Isha.Get(), AelorArrivalAssets::IshaReach, false);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 Isha reaches out played=%d"), bPlayed);
    }
    if (PreviousElapsed < 2.75f && MeadowShotElapsed >= 2.75f)
    {
        PlayReunionClip(Isha.Get(), AelorArrivalAssets::IshaLowerHand, false);
        const bool bPlayed = PlayReunionClip(VillageOren.Get(), AelorArrivalAssets::OrenReunion, false);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(LOCTEXT("OrenReunion", "Oren: I saw it, Isha. It brought me home."));
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 Oren responds played=%d"), bPlayed);
    }
    if (MeadowShotElapsed >= 8.f) PresentVillageCredits();
}

void AAelorOpeningController::RestoreVillageReunionPoses()
{
    if (auto* Host = Isha.Get(); Host && VillageOren.IsValid())
        Host->SetActorRotation((VillageOren->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D().Rotation());
    PlayReunionClip(Isha.Get(), AelorArrivalAssets::IshaIdle, true);
    PlayReunionClip(VillageOren.Get(), AelorArrivalAssets::OrenIdle, true);
}

void AAelorOpeningController::FinishVillageEpilogue()
{
    if ((State.Ending != EAelorEnding::ReunionPending && State.Ending != EAelorEnding::CreditsPending) ||
        !VillageOren.IsValid()) return;
    FOpeningState Completed = State;
    Completed.Ending = EAelorEnding::Complete;
    if (!SaveVillageEpilogue(Completed))
    {
        SetFeedback(LOCTEXT("EndingSaveRetry", "Checkpoint unavailable. Press E to save the homecoming again."), 0.f);
        return;
    }
    State = MoveTemp(Completed);
    Mode = EMode::Ending;
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    OpenMenu();
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 settled and saved"));
}

void AAelorOpeningController::ContinueEpilogue()
{
    if (Mode != EMode::Ending) return;
    if (Menu)
    {
        Menu->DeactivateWidget();
        Menu->RemoveFromParent();
    }
    Mode = EMode::Playing;
    if (HUD) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
    BindGameInput();
    OnStateChanged.Broadcast();
}

#undef LOCTEXT_NAMESPACE
