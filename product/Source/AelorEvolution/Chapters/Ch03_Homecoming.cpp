#include "Chapters/Ch01_Village.h"

#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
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
#include "TimerManager.h"
#include "UI/AelorOpeningUI.h"
#include "UObject/Package.h"

namespace AelorArrivalAssets
{
extern const TCHAR RiversideHomewardPortal[] =
    TEXT("/Game/Niagara/NiagaraSkills/Portal/NS_Portal.NS_Portal");
}

#define LOCTEXT_NAMESPACE "AelorHomecoming"

namespace
{
const FName HomecomingCheckpoint(TEXT("Ch01_Homecoming"));

struct FWelcomeRole
{
    const TCHAR* Tag;
    const TCHAR* Mesh;
    const TCHAR* Idle;
    const TCHAR* Greeting;
    FText Line;
    const TCHAR* OpeningTag;
    const TCHAR* RaidReaction = nullptr;
    FText OpeningLine;
};

const FWelcomeRole WelcomeRoles[] = {
    {TEXT("Village_Homecoming_Quartermaster"), AelorArrivalAssets::QuartermasterMesh,
        AelorArrivalAssets::QuartermasterIdle, AelorArrivalAssets::QuartermasterGreeting,
        LOCTEXT("QuartermasterWelcome", "Quartermaster: Welcome home, Oren. I'll keep the forge lit tonight."),
        TEXT("Village_Opening_Quartermaster")},
    {TEXT("Village_Homecoming_Scout"), AelorArrivalAssets::SparrowMesh,
        AelorArrivalAssets::SparrowIdle, nullptr,
        LOCTEXT("ScoutWelcome", "Scout: The meadow road is clear. You brought the lights back, Aelor."),
        TEXT("Village_Opening_Scout")},
    {TEXT("Village_Homecoming_Chandler"), AelorArrivalAssets::ChandlerMesh,
        AelorArrivalAssets::ChandlerIdle, AelorArrivalAssets::ChandlerGreeting,
        LOCTEXT("ChandlerWelcome", "Chandler: Set a candle in every window tonight. Oren is home."),
        TEXT("Village_Opening_Chandler"), AelorArrivalAssets::ChandlerAlarm,
        LOCTEXT("ChandlerRaid", "Chandler: I barred the shop when the shouting started. Isha was still at the market.")},
    {TEXT("Village_Homecoming_Herbalist"), AelorArrivalAssets::HerbalistMesh,
        AelorArrivalAssets::HerbalistIdle, AelorArrivalAssets::HerbalistWelcome,
        LOCTEXT("HerbalistWelcome", "Herbalist: Bring Oren inside. I've kept the kettle warm."),
        TEXT("Village_Opening_Herbalist"), AelorArrivalAssets::HerbalistAlarm,
        LOCTEXT("HerbalistRaid", "Herbalist: I saw them take the old keeper. The scout might know where they went.")}
};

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
    if (!bRiversideOrenRescued || bRiversideSavePending || !Start || !Lookout) return;
    if (!bRiversideCampaign || RiversideReturn.IsValid())
    {
        PresentRiversideVictoryLoot();
        return;
    }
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
        auto* Portal = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(AelorArrivalAssets::RiversideHomewardPortal);
        bool bEffectReady = false;
        if (Portal)
        {
#if WITH_EDITOR
            if (Portal->NeedsRequestCompile()) Portal->RequestCompile(false);
#endif
            auto* Effect = NewObject<UNiagaraComponent>(Gate, TEXT("HomewardPortal"));
            Effect->SetupAttachment(Gate->GetRootComponent());
            Effect->SetAutoActivate(false);
            Effect->SetAsset(Portal);
            Effect->SetRelativeLocation(FVector(0, 0, 70));
            Effect->SetRelativeScale3D(FVector(.58));
            Effect->SetSystemFixedBounds(FBox(FVector(-450), FVector(450)));
            Effect->RegisterComponent();
            // Keep the doorway and animated rim. Arena debris does not belong at this safe entrance.
            Effect->SetEmitterEnable(TEXT("BackgroundFloatingRocks"), false);
            Effect->SetEmitterEnable(TEXT("FlyingRocks"), false);
            Effect->Activate();
            bEffectReady = true;
        }
        else
        {
            bEffectReady = PresentChapterGateEffect(*Gate, 170., 300.);
        }
        RiversideReturn = Gate;
        PresentRiversideVictoryLoot();
        OnStateChanged.Broadcast();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward Gate ready at %s effect_ready=%d authored_portal=%d"),
            *Point.ToCompactString(), bEffectReady, Portal != nullptr);
        // Return control and present the Gate before starting the next level's background work.
        FTimerHandle PrefetchDelay;
        GetWorldTimerManager().SetTimer(PrefetchDelay, FTimerDelegate::CreateWeakLambda(this, [this]
        {
            if (IsRiverside() && IsPlaying() && bRiversideOrenRescued && RiversideReturn.IsValid())
                Director()->PrefetchVillageHomecoming();
        }), .25f, false);
        return;
    }
    PresentRiversideVictoryLoot();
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
    Save->bRiversideVictoryLootClaimed = bRiversideVictoryLootClaimed;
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
    VillageHomecomingGateView.Reset();
    Host->Tags.AddUnique(TEXT("Village_Homecoming_Isha"));
    const FVector Entry = Hero->GetActorLocation();
    const FVector Road = Hero->GetActorForwardVector().GetSafeNormal2D();
    const FVector Verge(-Road.Y, Road.X, 0);
    for (const FVector& Offset : {Road * 460. + Verge * 130., Road * 460. - Verge * 130.,
        Road * 380. + Verge * 150., Road * 380. - Verge * 150.})
    {
        FVector Point;
        if (FindStandingPoint(*Host, Entry + Offset, Hero, nullptr, Point) &&
            Host->SetActorLocation(Point, false, nullptr, ETeleportType::TeleportPhysics))
            break;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Homecoming entry=%s isha=%s"),
        *Entry.ToCompactString(), *Host->GetActorLocation().ToCompactString());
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
    StageVillageWelcome(*Host, *Hero, Oren);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Homeward cast staged now=%.6f"), FPlatformTime::Seconds());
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

    if (State.Ending == EAelorEnding::ReunionPending)
    {
        for (const auto& Waypoint : VillageApproach)
        {
            const auto* Gate = Waypoint.Get();
            if (!Gate || !Gate->ActorHasTag(TEXT("CH01ApproachVillageGate"))) continue;
            // Hold the opening approach and gate in one frame before cutting to the reunion.
            const FVector AimAtGate = Gate->GetActorLocation() + FVector(0, 0, 85);
            FCollisionQueryParams GateQuery(SCENE_QUERY_STAT(VillageHomecomingGate), false, Hero);
            GateQuery.AddIgnoredActor(Host);
            if (Oren) GateQuery.AddIgnoredActor(Oren);
            const FVector GateCoverage[] = {Entry + FVector(0, 0, 45)};
            if (FrameChapterSubject(AimAtGate, -Road, FVector::Dist2D(Entry, AimAtGate) + 250.,
                130., GateQuery, GateCoverage, {}, true))
                VillageHomecomingGateView.Emplace((AimAtGate - MeadowCameraStart).Rotation(), MeadowCameraStart);
            break;
        }
    }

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
        if (VillageHomecomingGateView.IsSet())
        {
            if (auto* Camera = MeadowCamera.Get()) Camera->SetActorTransform(VillageHomecomingGateView.GetValue());
        }
        else if (MeadowCinematicOverlay)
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

void AAelorOpeningController::StageVillageWelcome(AAelorOpeningLandmark& Host, const APawn& Hero, AActor* Oren, bool bOpening)
{
    VillageResidents.SetNum(UE_ARRAY_COUNT(WelcomeRoles));
    VillageGreetingsHeard.Reset();
    const FVector Forward = (Hero.GetActorLocation() - Host.GetActorLocation()).GetSafeNormal2D();
    const FVector Side(-Forward.Y, Forward.X, 0);
    for (int32 Index = 0; Index < VillageResidents.Num(); ++Index)
    {
        const FWelcomeRole& ResidentRole = WelcomeRoles[Index];
        const auto* Supply = Chest.Get();
        const FVector Anchor = bOpening && Index == 0 && Supply
            ? Supply->GetActorLocation() + FVector(0, 0, 88) : Host.GetActorLocation();
        auto* Mesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(ResidentRole.Mesh);
        if (!Mesh) continue;
        const double Sign = Index % 2 == 0 ? 1. : -1.;
        // Keep the opening Chandler beside the market rather than on the
        // last approach to the commission. The reunion uses its own blocking.
        const bool bMarketChandler = bOpening && Index == 2;
        const FVector AlongRoad = Index < 2 ? FVector::ZeroVector : Forward * (Index == 2 ? 435. : 660.);
        const double LateralSetback = bMarketChandler ? 115. : 0.;
        for (const FVector& Offset : {AlongRoad + Side * Sign * 280. - Forward * 225.,
            AlongRoad + Side * Sign * 290. + Forward * 120., AlongRoad + Side * Sign * 360. - Forward * 55.,
            AlongRoad + Side * Sign * 230. + Forward * 255., AlongRoad + Side * -Sign * 300.})
        {
            const FVector Site = Anchor + Offset + FMath::Sign(FVector::DotProduct(Offset, Side)) * Side * LateralSetback;
            if (bMarketChandler && FVector::DotProduct(Offset, Forward) > 260.) continue;
            if (FVector::Dist2D(Site, Hero.GetActorLocation()) < 205. ||
                (bOpening && Supply && FVector::Dist2D(Site, Supply->GetActorLocation()) < 205.) ||
                (Oren && FVector::Dist2D(Site, Oren->GetActorLocation()) < 205.)) continue;
            if (FVector::Dist2D(Site, Host.GetActorLocation()) < 205. ||
                VillageResidents.ContainsByPredicate([&](const auto& Nearby)
                {
                    return Nearby.IsValid() && FVector::Dist2D(Site, Nearby->GetActorLocation()) < 205.;
                })) continue;
            FVector Point;
            if (!FindStandingPoint(Host, Site, &Hero, Oren, Point)) continue;

            FActorSpawnParameters Spawn;
            Spawn.OverrideLevel = Host.GetLevel();
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
            auto* Resident = GetWorld()->SpawnActor<AAelorOpeningLandmark>(Point,
                (Anchor - Point).GetSafeNormal2D().Rotation(), Spawn);
            if (!Resident) continue;
            Resident->Tags.Add(bOpening ? ResidentRole.OpeningTag : ResidentRole.Tag);
            Resident->Solid->SetCanEverAffectNavigation(false);
            Resident->Person->SetSkeletalMesh(Mesh);
            if (ResidentRole.Mesh == AelorArrivalAssets::QuartermasterMesh)
            {
                // The donor's combat portal is part of the mesh. Hide its two
                // material slots on this civilian instance only.
                for (FName SlotName : {FName(TEXT("M04_Rings_skin04")), FName(TEXT("M05_Portal_skin05"))})
                {
                    const int32 Material = Resident->Person->GetMaterialIndex(SlotName);
                    for (int32 LOD = 0; Material != INDEX_NONE && LOD < Mesh->GetLODNum(); ++LOD)
                        Resident->Person->ShowMaterialSection(Material, INDEX_NONE, false, LOD);
                }
            }
            Resident->Person->SetRelativeLocation(FVector(0, 0, -90));
            if (ResidentRole.Mesh == AelorArrivalAssets::HerbalistMesh)
            {
                // Morigesh's weapon is skinned into the mesh. Keep both weapon
                // bones hidden for civilian idle, raid reaction and greeting.
                Resident->Person->HideBoneByName(TEXT("weapon_l"), PBO_None);
                Resident->Person->HideBoneByName(TEXT("weapon_r"), PBO_None);
            }
            PlayReunionClip(Resident, ResidentRole.Idle, true);
            VillageResidents[Index] = Resident;
            UE_LOG(LogTemp, Display, TEXT("Aelor: Village welcome role=%s at %s"), ResidentRole.Tag, *Point.ToCompactString());
            break;
        }
    }
}

void AAelorOpeningController::SetVillageRaidReaction(const AActor* Threat)
{
    for (int32 Index = 0; Index < VillageResidents.Num(); ++Index)
    {
        auto* Resident = VillageResidents[Index].Get();
        const FWelcomeRole& ResidentRole = WelcomeRoles[Index];
        if (!Resident || !ResidentRole.RaidReaction) continue;
        if (Threat)
        {
            const FVector Facing = Threat->GetActorLocation() - Resident->GetActorLocation();
            Resident->SetActorRotation(Facing.GetSafeNormal2D().Rotation());
            const bool bPlayed = PlayReunionClip(Resident, ResidentRole.RaidReaction, false);
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 civilian reaction role=%s played=%d"), ResidentRole.OpeningTag, bPlayed);
        }
        else PlayReunionClip(Resident, ResidentRole.Idle, true);
    }
}

void AAelorOpeningController::GreetVillageResident(int32 Index, const AActor& Visitor)
{
    if (!VillageResidents.IsValidIndex(Index)) return;
    auto* Resident = VillageResidents[Index].Get();
    if (!Resident) return;
    const FVector Site = Resident->GetActorLocation();
    FVector Facing = (Visitor.GetActorLocation() - Site).GetSafeNormal2D();
    if (bVillageReunionShot && MeadowCamera.IsValid())
        Facing += (MeadowCamera->GetActorLocation() - Site).GetSafeNormal2D() * .8;
    Resident->SetActorRotation(Facing.GetSafeNormal2D().Rotation());
    const FWelcomeRole& ResidentRole = WelcomeRoles[Index];
    if (ResidentRole.RaidReaction && State.Ending == EAelorEnding::None) return;
    if (!ResidentRole.Greeting || !PlayReunionClip(Resident, ResidentRole.Greeting, false)) return;
    const auto* Clip = AelorArrivalAssets::FindLoaded<UAnimSequence>(ResidentRole.Greeting);
    const TWeakObjectPtr<AAelorOpeningLandmark> Actor = Resident;
    FTimerHandle Timer;
    GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Resident, [Actor, Index]
    {
        PlayReunionClip(Actor.Get(), WelcomeRoles[Index].Idle, true);
    }), Clip->GetPlayLength(), false);
}

void AAelorOpeningController::TickVillageWelcome()
{
    const APawn* Hero = GetPawn();
    if (!Hero || !Feedback.IsEmpty()) return;
    for (int32 Index = 0; Index < VillageResidents.Num(); ++Index)
    {
        const auto* Resident = VillageResidents[Index].Get();
        if (!Resident || VillageGreetingsHeard.Contains(Index) ||
            FVector::DistSquared(Hero->GetActorLocation(), Resident->GetActorLocation()) > FMath::Square(360.))
            continue;
        if (State.Step == EOpeningStep::FindIsha && Index == 2)
        {
            const auto* Host = Isha.Get();
            if (Host && FVector::DistSquared2D(Hero->GetActorLocation(), Host->GetActorLocation()) < FMath::Square(350.))
                continue;
        }
        VillageGreetingsHeard.Add(Index);
        GreetVillageResident(Index, *Hero);
        FText Line = WelcomeRoles[Index].Line;
        if (State.Ending == EAelorEnding::None)
        {
            if (Index == 0)
                Line = State.Inventory.HasSwordEquipped()
                    ? LOCTEXT("QuartermasterEquipped", "Quartermaster: Keep that edge up. The outpost guards rush in pairs.")
                    : LOCTEXT("QuartermasterOpening", "Quartermaster: Your patrol sword and draughts are in that chest, Aelor.");
            else if (Index == 1)
                Line = State.bBowChestClaimed
                    ? LOCTEXT("ScoutArmed", "Scout: Watch Ridge overlooks the road. Make that bow count.")
                    : LOCTEXT("ScoutOpening", "Scout: They took the outpost. Clear the guards and you can reach the bow chest.");
            else Line = WelcomeRoles[Index].OpeningLine;
        }
        SetFeedback(Line, 5.f, EFeedbackLane::Dialogue);
        return;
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
    const float GateBeat = VillageHomecomingGateView.IsSet() ? 2.5f : 0.f;
    const float Previous = PreviousElapsed - GateBeat;
    const float Elapsed = MeadowShotElapsed - GateBeat;
    if (Previous < 0.f && Elapsed >= 0.f)
    {
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(LOCTEXT("IshaReunion", "Isha: Father! I kept a lamp burning for you."));
        if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    if (Previous < .25f && Elapsed >= .25f)
    {
        const bool bPlayed = PlayReunionClip(Isha.Get(), AelorArrivalAssets::IshaReach, false);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 Isha reaches out played=%d"), bPlayed);
    }
    if (Previous < 2.75f && Elapsed >= 2.75f)
    {
        PlayReunionClip(Isha.Get(), AelorArrivalAssets::IshaLowerHand, false);
        const bool bPlayed = PlayReunionClip(VillageOren.Get(), AelorArrivalAssets::OrenReunion, false);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(LOCTEXT("OrenReunion", "Oren: I saw it, Isha. It brought me home."));
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG10 Oren responds played=%d"), bPlayed);
    }
    if (Previous < 4.8f && Elapsed >= 4.8f)
    {
        const auto* Host = Isha.Get();
        const auto* Quartermaster = VillageResidents.IsValidIndex(0) ? VillageResidents[0].Get() : nullptr;
        const auto* Scout = VillageResidents.IsValidIndex(1) ? VillageResidents[1].Get() : nullptr;
        if (Host && Quartermaster && Scout)
        {
            const FVector Lift(0, 0, 45);
            TArray<FVector> Group = {Host->GetActorLocation() + Lift, Quartermaster->GetActorLocation() + Lift,
                Scout->GetActorLocation() + Lift};
            FVector Aim = Group[0] + Group[1] + Group[2];
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageWelcomeCamera), false, GetPawn());
            Query.AddIgnoredActor(Host);
            Query.AddIgnoredActor(Quartermaster);
            Query.AddIgnoredActor(Scout);
            if (const auto* Oren = VillageOren.Get())
            {
                Query.AddIgnoredActor(Oren);
                Group.Add(Oren->GetActorLocation() + Lift);
                Aim += Group.Last();
            }
            Aim /= Group.Num();
            if (FrameChapterSubject(Aim, MeadowCameraStart - Aim, 650., 100., Query, Group))
            {
                if (auto* Camera = MeadowCamera.Get())
                    Camera->SetActorLocationAndRotation(MeadowCameraStart, (Aim - MeadowCameraStart).Rotation());
                if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
            }
            GreetVillageResident(0, *Host);
            if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(WelcomeRoles[0].Line);
        }
    }
    if (Previous < 6.25f && Elapsed >= 6.25f && MeadowCinematicOverlay &&
        VillageResidents.IsValidIndex(1) && VillageResidents[1].IsValid())
    {
        if (const auto* Host = Isha.Get()) GreetVillageResident(1, *Host);
        MeadowCinematicOverlay->SetCaption(WelcomeRoles[1].Line);
    }
    if (Elapsed >= 8.f) PresentVillageCredits();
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
        SetFeedback(WithInteractKey(LOCTEXT("EndingSaveRetry", "Checkpoint unavailable. Press {0} to save the homecoming again.")), 0.f);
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
