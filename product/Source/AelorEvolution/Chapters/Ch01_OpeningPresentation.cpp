#include "Chapters/Ch01_Village.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Chapters/Ch01_Outpost.h"
#include "Components/AudioComponent.h"
#include "HAL/PlatformTime.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/Level.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UI/AelorOpeningUI.h"

void AAelorOpeningController::BindVillageSwordChest()
{
    auto* Target = Chest.Get();
    const auto* Template = BowChest.Get();
    if (!Target || !Template) return;

    FActorSpawnParameters Spawn;
    Spawn.OverrideLevel = Target->GetLevel();
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Presentation = GetWorld()->SpawnActor<AAelorOutpostLandmark>(
        Target->GetActorLocation(), Target->GetActorRotation(), Spawn);
    if (!Presentation) return;
    if (!Presentation->CopyChestPresentation(*Template))
    {
        Presentation->Destroy();
        return;
    }

    // The authored landmark still owns collision, interaction, and quest identity.
    Presentation->SetActorEnableCollision(false);
    Presentation->Tags.Add(TEXT("Village_PatrolSwordChestPresentation"));
    Target->Prop->SetVisibility(false);
    Presentation->PresentChest(false, State.Step >= EOpeningStep::ClaimSupplies,
        State.Step >= EOpeningStep::EquipSword, false);
    SwordChestPresentation = Presentation;
}

void AAelorOpeningController::PresentFirstSwordDraw()
{
    bFirstSwordDrawQueued = false;
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Hero || !State.Inventory.HasSwordEquipped()) return;
    const FVector Hand = Hero->GetMesh()->GetSocketLocation(TEXT("hand_r"));
    FCollisionQueryParams Query(SCENE_QUERY_STAT(FirstSwordDrawCamera), false, Hero);
    TArray<FBox, TInlineAllocator<4>> ChestObstructions;
    const FVector Preferred = Hero->GetActorRightVector() + Hero->GetActorForwardVector() * .7;
    FVector AwayFromChest = Preferred;
    if (const auto* Presentation = SwordChestPresentation.Get())
    {
        const FVector Away = (Hero->GetActorLocation() - Presentation->GetActorLocation()).GetSafeNormal2D();
        if (!Away.IsNearlyZero()) AwayFromChest = Away;
        TInlineComponentArray<UStaticMeshComponent*> Pieces(Presentation);
        for (const auto* Piece : Pieces)
            if (Piece->IsVisible() && Piece->GetStaticMesh())
                ChestObstructions.Add(Piece->Bounds.GetBox().ExpandBy(4.));
    }
    const FVector Torso = Hero->GetActorLocation() + FVector(0, 0, 31);
    const FVector GripSide = Torso + Hero->GetActorRightVector() * 37.;
    const FVector Subjects[] = {Hand, Torso, GripSide + FVector(0, 0, 35), GripSide - FVector(0, 0, 42)};
    const FVector Aim = FMath::Lerp(Hand, Torso, .36);
    // Use the player's side of the open chest, including when kneeling
    // moves the hand below the lid and off its standing-pose sightline.
    if (!FrameChapterSubject(Aim, AwayFromChest, 215., 60., Query, Subjects, ChestObstructions) &&
        !FrameChapterSubject(Aim, AwayFromChest, 175., 105., Query, {}, ChestObstructions) &&
        !FrameChapterSubject(Aim, Preferred, 185., 135., Query)) return;
    if (!BeginMeadowCinematic(*Hero->GetLevel(), 58.f)) return;
    bFirstSwordDrawShot = true;
    FirstSwordDrawAim = Aim;
    if (!Hero->PlayFirstSwordDraw())
    {
        FinishMeadowCinematic(true);
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG01b first sword draw started"));
}

void AAelorOpeningController::TickFirstSwordDraw()
{
    auto* Camera = MeadowCamera.Get();
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (!Camera || !Hero) return;

    const float Progress = FMath::SmoothStep(0.f, 2.9f, MeadowShotElapsed);
    const FVector Position = FMath::Lerp(MeadowCameraStart, MeadowCameraEnd, Progress);
    const FVector Hand = Hero->GetMesh()->GetSocketLocation(TEXT("hand_r"));
    const FVector ChestHeight = Hero->GetActorLocation() + FVector(0, 0, 31);
    const FVector Aim = FMath::Lerp(FirstSwordDrawAim, FMath::Lerp(Hand, ChestHeight, .32), .72);
    Camera->SetActorLocationAndRotation(Position, (Aim - Position).Rotation());
}

namespace
{
const FName CommissionLampName(TEXT("AelorCommissionLamp"));

bool PlayVillageClip(AAelorOpeningLandmark* Actor, const TCHAR* Path, bool bLoop)
{
    if (!Actor) return false;
    const auto* Rig = Actor->Person->GetSkeletalMeshAsset();
    auto* Clip = AelorArrivalAssets::FindLoaded<UAnimSequence>(Path);
    if (!Rig || !Clip || Rig->GetSkeleton() != Clip->GetSkeleton()) return false;
    Actor->Person->PlayAnimation(Clip, bLoop);
    return true;
}
}

void AAelorOpeningController::BindVillageApproach(const ULevel& Level)
{
    VillageMarketDetour.Reset();
    VillageDetourCheckedAt = -1.;
    VillageApproach.Reset();
    const FName ApproachTags[] = {TEXT("CH01ApproachMarketEntry"), TEXT("CH01ApproachMarketTurn"),
        TEXT("CH01ApproachVillageRoad"), TEXT("CH01ApproachVillageGate")};
    for (const FName Tag : ApproachTags)
        for (AActor* Actor : Level.Actors)
            if (IsValid(Actor) && Actor->IsA<ATargetPoint>() && Actor->ActorHasTag(Tag))
            {
                VillageApproach.Add(Actor);
                break;
            }
}

AActor* AAelorOpeningController::VillageApproachWaypoint() const
{
    const APawn* Hero = GetPawn();
    const auto* Host = Isha.Get();
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || State.Step != EOpeningStep::FindIsha ||
        !Hero || !Host || FVector::DistSquared2D(Hero->GetActorLocation(), Host->GetActorLocation()) < FMath::Square(370.))
        return nullptr;

    const FVector Position = Hero->GetActorLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageWaypoint), false, Hero);
    Query.AddIgnoredActor(Host);
    if (FVector::DistSquared2D(Position, Host->GetActorLocation()) <= FMath::Square(1100.) &&
        !GetWorld()->LineTraceTestByChannel(Position, Host->GetActorLocation(), ECC_Visibility, Query))
        return nullptr;

    // The retained donor placed these anchors around the gate and corners.
    // Prefer the furthest anchor in the direction of town that is reachable
    // by a waist-height sweep. Keep the horizontal leg below a short block.
    for (const auto& WeakPoint : VillageApproach)
        if (auto* Point = WeakPoint.Get())
        {
            const FVector Destination = Point->GetActorLocation();
            const double Distance = FVector::DistSquared2D(Position, Destination);
            if (Distance <= FMath::Square(160.) || Distance > FMath::Square(1600.)) continue;
            if (!GetWorld()->SweepTestByChannel(Position + FVector(0, 0, 20), Destination + FVector(0, 0, 20),
                FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(26.f), Query))
                return Point;
        }
    return nullptr;
}

TOptional<FVector> AAelorOpeningController::FindVillageMarketDetour() const
{
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    const auto* Host = Isha.Get();
    if (ActiveChapter != UChapterDirectorSubsystem::VillageId || State.Step != EOpeningStep::FindIsha ||
        !Hero || !Host) return {};

    const FVector Position = Hero->GetActorLocation();
    const FVector Goal = Host->GetActorLocation();
    if (FVector::DistSquared2D(Position, Goal) > FMath::Square(850.)) return {};
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now - VillageDetourCheckedAt < .35 && FVector::DistSquared2D(Position, VillageDetourOrigin) < FMath::Square(42.))
        return VillageMarketDetour;

    VillageDetourCheckedAt = Now;
    VillageDetourOrigin = Position;
    VillageMarketDetour.Reset();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageMarketDetour), false, Hero);
    Query.AddIgnoredActor(Host);
    const auto* Capsule = Hero->GetCapsuleComponent();
    const FCollisionShape Clearance = FCollisionShape::MakeSphere(Capsule->GetScaledCapsuleRadius() + 6.f);
    const auto WalkableLeg = [&](const FVector& From, const FVector& To)
    {
        return !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Pawn, Clearance, Query);
    };
    // Query at the player's waist so a stall that permits sight still blocks guidance.
    const FVector WaistGoal(Goal.X, Goal.Y, Position.Z);
    if (WalkableLeg(Position, WaistGoal)) return {};

    if (const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(
        GetWorld(), Position, Goal, const_cast<AAelorOpeningPawn*>(Hero)); Path && Path->IsValid() && !Path->IsPartial())
    {
        for (const FVector& Point : Path->PathPoints)
        {
            if (FVector::DistSquared2D(Position, Point) < FMath::Square(85.)) continue;
            const FVector Waist(Point.X, Point.Y, Position.Z);
            if (!WalkableLeg(Position, Waist)) break;
            VillageMarketDetour = Point + FVector(0, 0, 110);
            return VillageMarketDetour;
        }
    }

    // Older Village maps have no market navmesh. Find the shortest clear leg
    // around either side of the stall and reject candidates without a floor.
    const FVector Along = (Goal - Position).GetSafeNormal2D();
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Along);
    double Best = TNumericLimits<double>::Max();
    for (const double Advance : {0., 100., 200., 300.})
        for (const double Width : {-340., -235., -145., 145., 235., 340.})
        {
            const FVector Point = Position + Along * Advance + Side * Width;
            const double Cost = FVector::Dist2D(Point, Position) + FVector::Dist2D(Point, Goal);
            if (Cost >= Best || !WalkableLeg(Position, Point) || !WalkableLeg(Point, WaistGoal)) continue;
            FHitResult Ground;
            if (!GetWorld()->LineTraceSingleByChannel(Ground, Point, Point - FVector(0, 0, 170), ECC_Pawn, Query) ||
                Ground.ImpactNormal.Z < .70 || Ground.ImpactPoint.Z > Position.Z - 40.) continue;
            Best = Cost;
            VillageMarketDetour = Ground.ImpactPoint + FVector(0, 0, 110);
        }
    return VillageMarketDetour;
}

void AAelorOpeningController::AddressIsha(bool bCommission)
{
    auto* Host = Isha.Get();
    const APawn* Hero = GetPawn();
    if (!Host || !Hero) return;
    Host->SetActorRotation((Hero->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D().Rotation());
    const FText Line = bCommission
        ? NSLOCTEXT("AelorOpening", "Commission", "Isha: Veyn took my father, Oren. Take our Old Lamp, Aelor. Your sword is in the supply chest.")
        : State.Ending == EAelorEnding::Complete
            ? NSLOCTEXT("AelorOpening", "IshaHome", "Isha: Father is home. I can hear him singing to the lamps again.")
            : State.Step < EOpeningStep::EquipSword
                ? NSLOCTEXT("AelorOpening", "IshaSupplies", "Isha: Take the patrol sword and the draughts. The old road is dangerous now.")
                : NSLOCTEXT("AelorOpening", "IshaRoad", "Isha: Follow the old road past the outpost. The lamp will show you where he went.");

    if (bCommission)
    {
        const FVector HostCenter = Host->GetActorLocation();
        const FVector HeroCenter = Hero->GetActorLocation();
        const FVector BetweenActors = (HeroCenter - HostCenter).GetSafeNormal2D(UE_SMALL_NUMBER, Host->GetActorForwardVector());
        const FVector Side = FVector::CrossProduct(FVector::UpVector, BetweenActors);
        const FVector IshaFace = HostCenter + FVector(0, 0, 72);
        const FVector HeroFace = HeroCenter + FVector(0, 0, 68);
        const FVector IshaReach = HostCenter + BetweenActors * 30. + FVector(0, 0, 30);
        const FVector HeroReach = HeroCenter + Hero->GetActorForwardVector() * 34. + FVector(0, 0, 26);
        const FVector Aim = (IshaFace + HeroFace + IshaReach + HeroReach) * .25;
        const FVector Subjects[] = {IshaFace, HeroFace, IshaReach, HeroReach,
            HeroReach - Hero->GetActorRightVector() * 32. - FVector(0, 0, 30)};
        // Check both faces and the lamp's receiving lane against the market's detailed collision.
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageCommissionCamera), true, Host);
        Query.AddIgnoredActor(Hero);
        const double Distance = FMath::Max(320., FVector::Dist2D(HostCenter, HeroCenter) * 1.65);
        const bool bFramed =
            FrameChapterSubject(Aim, Side, Distance, 30., Query, Subjects, {}, true) ||
            FrameChapterSubject(Aim, -Side, Distance, 30., Query, Subjects, {}, true) ||
            FrameChapterSubject(Aim, Side, Distance * .78, 42., Query, Subjects, {}, true) ||
            FrameChapterSubject(Aim, -Side, Distance * .78, 42., Query, Subjects, {}, true);
        if (bFramed && BeginMeadowCinematic(*Host->GetLevel(), 54.f))
        {
            bVillageCommissionShot = true;
            const FVector TowardLens = (MeadowCameraStart - HostCenter).GetSafeNormal2D();
            const FVector Facing = (TowardLens + BetweenActors * .42).GetSafeNormal2D();
            const FVector LensFromHero = (MeadowCameraStart - HeroCenter).GetSafeNormal2D();
            if (FVector::DotProduct(Hero->GetActorForwardVector(), LensFromHero) < .25)
            {
                // Turn the receiving shoulder into view on the alternate market angle.
                const FVector ReceivingFacing = (LensFromHero - BetweenActors * .58).GetSafeNormal2D();
                if (APawn* ReceivingHero = GetPawn())
                    ReceivingHero->SetActorRotation(ReceivingFacing.Rotation());
            }
            const FVector ShoulderRight = (Host->Person->GetSocketLocation(TEXT("upperarm_r")) -
                Host->Person->GetSocketLocation(TEXT("upperarm_l"))).GetSafeNormal2D();
            const FVector MeshForward = FVector::CrossProduct(ShoulderRight, FVector::UpVector);
            if (!MeshForward.IsNearlyZero())
            {
                const double Turn = FMath::FindDeltaAngleDegrees(MeshForward.Rotation().Yaw, Facing.Rotation().Yaw);
                Host->AddActorWorldRotation(FRotator(0, Turn, 0));
            }

            // Own the offering prop with the shot so natural completion and skip share cleanup.
            const FName Hand(TEXT("hand_r"));
            auto* Camera = MeadowCamera.Get();
            auto* Lantern = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern);
            if (Camera && Lantern && Host->Person->DoesSocketExist(Hand))
            {
                auto* Offering = NewObject<UStaticMeshComponent>(Camera, CommissionLampName);
                Camera->AddInstanceComponent(Offering);
                Offering->SetStaticMesh(Lantern);
                Offering->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Offering->SetCanEverAffectNavigation(false);
                Offering->SetupAttachment(Host->Person, Hand);
                Offering->SetAbsolute(false, true, true);
                const FTransform Wrist = Host->Person->GetSocketTransform(Hand);
                const FVector Fingers = Host->Person->GetSocketLocation(TEXT("middle_01_r"));
                const FVector Grip = Host->Person->DoesSocketExist(TEXT("middle_01_r")) ?
                    FMath::Lerp(Wrist.GetLocation(), Fingers, .68) : Wrist.GetLocation();
                const double Scale = 36. / Lantern->GetBoundingBox().GetSize().Z;
                Offering->SetRelativeLocation(Wrist.InverseTransformPosition(Grip));
                Offering->SetRelativeScale3D(FVector(Scale));
                Offering->RegisterComponent();
            }
            if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(Line);
            UE_LOG(LogTemp, Display, TEXT("Aelor: Village commission camera staged"));
            return;
        }
    }
    if (bCommission && PlayVillageClip(Host, AelorArrivalAssets::IshaReach, false))
    {
        FTimerHandle RestoreIdle;
        const TWeakObjectPtr<AAelorOpeningLandmark> Speaker = Host;
        GetWorldTimerManager().SetTimer(RestoreIdle, FTimerDelegate::CreateWeakLambda(Host, [Speaker]
        {
            PlayVillageClip(Speaker.Get(), AelorArrivalAssets::IshaIdle, true);
        }), 1.7f, false);
    }

    SetFeedback(Line, bCommission ? 9.f : 5.f, EFeedbackLane::Dialogue);
}

void AAelorOpeningController::TickVillageCommission(float PreviousElapsed)
{
    constexpr float OfferAt = .40f;
    constexpr float ReceiveAt = 1.3f;
    if (PreviousElapsed < OfferAt && MeadowShotElapsed >= OfferAt)
        PlayVillageClip(Isha.Get(), AelorArrivalAssets::IshaReach, false);
    if (auto* Hero = GetPawn<AAelorOpeningPawn>())
    {
        if (PreviousElapsed < ReceiveAt && MeadowShotElapsed >= ReceiveAt)
        {
            bVillageCommissionLamp = Hero->BeginLampLift();
            if (bVillageCommissionLamp)
                if (auto* Camera = MeadowCamera.Get())
                    if (auto* Offering = FindObjectFast<UStaticMeshComponent>(Camera, CommissionLampName))
                        Offering->DestroyComponent();
            UE_LOG(LogTemp, Display, TEXT("Aelor: Village commission lamp presented=%d"), bVillageCommissionLamp);
        }
        if (bVillageCommissionLamp) Hero->TickLampLift(MeadowShotElapsed - ReceiveAt);
    }
    if (PreviousElapsed < 2.5f && MeadowShotElapsed >= 2.5f)
        PlayVillageClip(Isha.Get(), AelorArrivalAssets::IshaIdle, true);
}

void AAelorOpeningController::FinishVillageCommission()
{
    bVillageCommissionShot = false;
    if (bVillageCommissionLamp)
        if (auto* Hero = GetPawn<AAelorOpeningPawn>()) Hero->EndLampLift();
    bVillageCommissionLamp = false;
    if (auto* Host = Isha.Get())
    {
        if (const APawn* Hero = GetPawn())
            Host->SetActorRotation((Hero->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D().Rotation());
        PlayVillageClip(Host, AelorArrivalAssets::IshaIdle, true);
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Village commission handback elapsed=%.2f"), MeadowShotElapsed);
}

void AAelorOpeningController::PresentVillageRaid()
{
    auto* Host = Isha.Get();
    const APawn* Hero = GetPawn();
    if (!Host || !Hero) return;
    const FVector Market = Host->GetActorLocation();
    const FVector TowardRoad = (Hero->GetActorLocation() - Market).GetSafeNormal2D();
    const FVector Side(-TowardRoad.Y, TowardRoad.X, 0);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageRaidFloor), false, Hero);
    Query.AddIgnoredActor(Host);

    const auto Stage = [&](const TCHAR* MeshPath, const TCHAR* Clip, TConstArrayView<FVector> Sites,
        const AAelorOpeningLandmark* Avoid) -> AAelorOpeningLandmark*
    {
        auto* Mesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(MeshPath);
        if (!Mesh)
        {
            UE_LOG(LogTemp, Warning, TEXT("Aelor: CG01 cast mesh unavailable %s"), MeshPath);
            return nullptr;
        }
        for (const FVector& Site : Sites)
        {
            if (Avoid && FVector::DistSquared2D(Site, Avoid->GetActorLocation()) < FMath::Square(115.))
                continue;
            FHitResult Floor;
            if (!GetWorld()->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 160),
                Site - FVector(0, 0, 240), ECC_Visibility, Query) ||
                !Floor.GetActor() || Floor.GetActor()->GetLevel() != Host->GetLevel() ||
                Floor.ImpactNormal.Z < .72 ||
                FMath::Abs(Floor.ImpactPoint.Z + 88. - Site.Z) > 85.)
                continue;

            const FVector Center = FVector(Floor.ImpactPoint) + FVector(0, 0, 89);
            if (GetWorld()->OverlapBlockingTestByProfile(Center, FQuat::Identity, TEXT("Pawn"),
                FCollisionShape::MakeCapsule(31.f, 83.f), Query))
                continue;
            FActorSpawnParameters Spawn;
            Spawn.OverrideLevel = Host->GetLevel();
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            auto* Actor = GetWorld()->SpawnActor<AAelorOpeningLandmark>(Center, (-TowardRoad).Rotation(), Spawn);
            if (!Actor) continue;
            Actor->SetActorEnableCollision(false);
            Actor->Person->SetSkeletalMeshAsset(Mesh);
            Actor->Person->SetRelativeLocation(FVector(0, 0, -89));
            if (!PlayVillageClip(Actor, Clip, true))
            {
                UE_LOG(LogTemp, Warning, TEXT("Aelor: CG01 cast animation unavailable %s"), Clip);
                Actor->Destroy();
                return nullptr;
            }
            Query.AddIgnoredActor(Actor);
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 actor staged mesh=%s at=%s"),
                *Mesh->GetName(), *Center.ToCompactString());
            return Actor;
        }
        UE_LOG(LogTemp, Warning, TEXT("Aelor: CG01 could not find market footing for %s"), *Mesh->GetName());
        return nullptr;
    };

    // Sample the existing road and market approach rather than placing
    // the cast at a single offset that can intersect stall geometry.
    const FVector OrenSites[] = {FVector(-1350, 2700, 206), FVector(-1220, 2740, 220),
        Market + TowardRoad * 270. + Side * 135., FVector(-1150, 2570, 248)};
    const FVector CaptorSites[] = {FVector(-1200, 2640, 236), FVector(-1100, 2600, 248),
        FVector(-1310, 2830, 205), Market + TowardRoad * 415. + Side * 135.};
    RaidExitDelta = FVector::ZeroVector;
    bRaidWideEscortFrame = false;

    // Check from foot to head against both narrow props and full-height walls.
    // Trim the staging capsule slightly so uneven stones do not register as walls.
    const auto Walkable = [&](const FVector& Start, const FVector& Delta)
    {
        FVector Previous = Start;
        for (int32 Index = 1; Index <= 8; ++Index)
        {
            FVector Sample = Start + Delta * (Index / 8.);
            FHitResult Floor;
            if (!GetWorld()->LineTraceSingleByChannel(Floor, Sample + FVector(0, 0, 90),
                Sample - FVector(0, 0, 190), ECC_Visibility, Query) ||
                !Floor.GetActor() || Floor.GetActor()->GetLevel() != Host->GetLevel() ||
                Floor.ImpactNormal.Z < .66) return false;
            Sample.Z = Floor.ImpactPoint.Z + 89;
            if (FMath::Abs(Sample.Z - Previous.Z) > 38. || GetWorld()->SweepTestByProfile(
                Previous + FVector(0, 0, 10), Sample + FVector(0, 0, 10), FQuat::Identity,
                TEXT("Pawn"), FCollisionShape::MakeCapsule(24.f, 72.f), Query))
                return false;
            Previous = Sample;
        }
        return true;
    };
    const auto StagePair = [&](TConstArrayView<FVector> OrenMarks, TConstArrayView<FVector> CaptorMarks)
    {
        RaidCaptor.Reset();
        RaidOren = Stage(AelorArrivalAssets::OrenMesh, AelorArrivalAssets::OrenIdle, OrenMarks, nullptr);
        if (!RaidOren.IsValid()) return;
        RaidCaptor = Stage(AelorArrivalAssets::GuardMesh, AelorArrivalAssets::GuardIdle, CaptorMarks, RaidOren.Get());
        if (!RaidCaptor.IsValid()) return;
        RaidOrenStart = RaidOren->GetActorLocation();
        RaidCaptorStart = RaidCaptor->GetActorLocation();
        RaidCaptor->SetActorRotation((RaidOrenStart - RaidCaptorStart).GetSafeNormal2D().Rotation());

        // Prefer the road toward the gate and keep the two actors in a single shot.
        for (const double Distance : {440., 335., 235., 175.})
            for (const FVector& Axis : {TowardRoad, (TowardRoad + Side).GetSafeNormal2D(),
                (TowardRoad - Side).GetSafeNormal2D(), Side, -Side})
            {
                const FVector Delta = Axis * Distance;
                if (!Walkable(RaidOrenStart, Delta) || !Walkable(RaidCaptorStart, Delta)) continue;
                RaidExitDelta = Delta;
                return;
            }
    };
    StagePair(OrenSites, CaptorSites);
    if (RaidExitDelta.IsNearlyZero() && RaidOren.IsValid() && RaidCaptor.IsValid())
    {
        // The market stalls can leave both marks individually clear with no
        // shared line out. Restage on the open approach before showing the cast.
        const FVector RoadOren[] = {FVector(-2450, 2440, 205), FVector(-2670, 2470, 205),
            FVector(-3140, 2440, 205), FVector(-3850, 2470, 205)};
        const FVector RoadCaptor[] = {FVector(-2330, 2540, 205), FVector(-2540, 2555, 205),
            FVector(-3020, 2540, 205), FVector(-3730, 2570, 205)};
        AAelorOpeningLandmark* MarketOren = RaidOren.Get();
        AAelorOpeningLandmark* MarketCaptor = RaidCaptor.Get();
        StagePair(RoadOren, RoadCaptor);
        if (RaidExitDelta.IsNearlyZero())
        {
            if (RaidOren.IsValid()) RaidOren->Destroy();
            if (RaidCaptor.IsValid()) RaidCaptor->Destroy();
            RaidOren = MarketOren;
            RaidCaptor = MarketCaptor;
            RaidOrenStart = MarketOren->GetActorLocation();
            RaidCaptorStart = MarketCaptor->GetActorLocation();
        }
        else
        {
            MarketOren->Destroy();
            MarketCaptor->Destroy();
        }
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 escort path length_cm=%.1f"), RaidExitDelta.Size2D());

    const FVector Aim = Host->GetActorLocation() + FVector(0, 0, 45);
    const FVector OrenFocus = RaidOren.IsValid() ? RaidOren->GetActorLocation() + FVector(0, 0, 38) : Aim;
    const FVector CaptorFocus = RaidCaptor.IsValid() ? RaidCaptor->GetActorLocation() + FVector(0, 0, 55) : OrenFocus;
    const FVector Action = (OrenFocus + CaptorFocus) * .5;
    const FVector CastFocus[] = {OrenFocus, CaptorFocus};
    if (!FrameChapterSubject(Action, Side, 440., 130., Query, CastFocus) &&
        !FrameChapterSubject(Action, -Side, 420., 95., Query, CastFocus) &&
        !FrameChapterSubject(OrenFocus, TowardRoad, 375., 55., Query) &&
        !FrameChapterSubject(Aim, TowardRoad, 350., 45., Query))
    {
        FinishVillageRaid();
        return;
    }
    // The final cut returns to the same exterior viewpoint that gameplay will use.
    // Never move the actual pawn to a cinematic mark.
    VillageRaidHandbackView = FTransform(Hero->GetViewRotation(), Hero->GetPawnViewLocation());
    if (auto* FacingHero = GetPawn<AAelorOpeningPawn>())
    {
        FMinimalViewInfo View;
        FacingHero->CalcCamera(0.f, View);
        VillageRaidHandbackView = FTransform(View.Rotation, View.Location);
    }
    bVillageRaidExteriorFrame = false;
    if (!BeginMeadowCinematic(*Host->GetLevel(), 58.f))
    {
        FinishVillageRaid();
        return;
    }
    bVillageRaidShot = true;
    VillageRaidLastTickTime = FPlatformTime::Seconds();
    if (auto* Ambience = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::VillageRaidAmbience))
    {
        // The raid bed follows the scene clock. Camera cuts only move spatial effects.
        VillageRaidBed = UGameplayStatics::CreateSound2D(this, Ambience, .84f, 1.f, 0.f, nullptr, false, false);
        if (VillageRaidBed)
        {
            VillageRaidBed->SetUISound(false);
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 ambience staged cue=%s duration=%.2f"),
                *Ambience->GetName(), Ambience->GetDuration());
        }
    }
    if (MeadowCinematicOverlay)
        MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorOpening", "RaidStart", "Oren! Get back from the road!"));
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 start oren=%d captor=%d"), RaidOren.IsValid(), RaidCaptor.IsValid());
}

void AAelorOpeningController::SetVillageRaidPaused(bool bPaused)
{
    if (IsValid(VillageRaidBed)) VillageRaidBed->SetPaused(bPaused);
    if (IsValid(VillageRaidImpact)) VillageRaidImpact->SetPaused(bPaused);
    // Time spent in the pause menu is intentional and must not trigger a seek.
    VillageRaidLastTickTime = FPlatformTime::Seconds();
}

void AAelorOpeningController::TickVillageRaid(float PreviousElapsed)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorCG01Tick);
    auto* Camera = MeadowCamera.Get();
    auto* Host = Isha.Get();
    if (!Camera || !Host) return;
    const auto Crossed = [&](float Time) { return PreviousElapsed < Time && MeadowShotElapsed >= Time; };
    constexpr float RaidBedStart = .35f;
    constexpr float ExteriorCut = 13.15f;
    const double Now = FPlatformTime::Seconds();
    const double WallDelta = Now - VillageRaidLastTickTime;
    const double ShotDelta = MeadowShotElapsed - PreviousElapsed;
    VillageRaidLastTickTime = Now;
    const bool bAudioRanAhead = WallDelta - ShotDelta > .45;
    if (bAudioRanAhead)
    {
        TRACE_BOOKMARK(TEXT("Aelor CG01 gap %.1f ms, shot %.3f"), WallDelta * 1000., MeadowShotElapsed);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 frame gap wall_s=%.3f scene_s=%.3f elapsed=%.3f"),
            WallDelta, ShotDelta, MeadowShotElapsed);
    }
    if (IsValid(VillageRaidBed) && MeadowShotElapsed >= RaidBedStart && MeadowShotElapsed < ExteriorCut &&
        (Crossed(RaidBedStart) || bAudioRanAhead))
    {
        // Streaming can stall the scene clock while the audio device continues.
        // Resume at the shot position as soon as the scene starts advancing again.
        TRACE_CPUPROFILER_EVENT_SCOPE(AelorCG01RaidBedSeek);
        const float CueTime = MeadowShotElapsed - RaidBedStart;
        VillageRaidBed->Play(CueTime);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 ambience cue_time=%.2f elapsed=%.2f resync=%d"),
            CueTime, MeadowShotElapsed, bAudioRanAhead);
    }
    if (Crossed(1.8f))
    {
        PlayVillageClip(RaidCaptor.Get(), AelorArrivalAssets::GuardAttack, false);
        SetVillageRaidReaction(RaidCaptor.Get());
        if (RaidCaptor.IsValid())
        {
            auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::GuardTell);
            if (Sound)
            {
                VillageRaidImpact = UGameplayStatics::SpawnSound2D(this, Sound, .75f, 1.f, 0.f,
                    nullptr, false, false);
                if (VillageRaidImpact) VillageRaidImpact->SetUISound(false);
                UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 raid cue=%s elapsed=%.2f"),
                    *Sound->GetName(), MeadowShotElapsed);
            }
        }
    }
    if (Crossed(2.3f))
    {
        PlayVillageClip(RaidOren.Get(), AelorArrivalAssets::OrenBound, true);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorOpening", "RaidOren", "Oren: Isha, the lamp! Keep it away from Veyn!"));
    }
    constexpr float EscortStart = 4.4f;
    constexpr float ReactionCut = 9.f;
    if (Crossed(EscortStart) && !RaidExitDelta.IsNearlyZero())
    {
        FCollisionQueryParams LensQuery(SCENE_QUERY_STAT(VillageEscortCamera), false, GetPawn());
        LensQuery.AddIgnoredActor(Host);
        LensQuery.AddIgnoredActor(RaidOren.Get());
        LensQuery.AddIgnoredActor(RaidCaptor.Get());
        const FVector OrenFocus = RaidOrenStart + FVector(0, 0, 45);
        const FVector CaptorFocus = RaidCaptorStart + FVector(0, 0, 67);
        const FVector EscortFocus[] = {OrenFocus, CaptorFocus, OrenFocus + RaidExitDelta, CaptorFocus + RaidExitDelta};
        const FVector Aim = (OrenFocus + CaptorFocus + RaidExitDelta) * .5;
        const FVector Side = FVector::CrossProduct(FVector::UpVector, RaidExitDelta).GetSafeNormal();
        bRaidWideEscortFrame = FrameChapterSubject(Aim, Side, 700., 180., LensQuery, EscortFocus) ||
            FrameChapterSubject(Aim, -Side, 700., 180., LensQuery, EscortFocus);
        if (bRaidWideEscortFrame && PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 escort framing=%d elapsed=%.2f oren=%s captor=%s"),
            bRaidWideEscortFrame, MeadowShotElapsed, *RaidOrenStart.ToCompactString(),
            *RaidCaptorStart.ToCompactString());
        PlayVillageClip(RaidOren.Get(), AelorArrivalAssets::OrenWalk, true);
        PlayVillageClip(RaidCaptor.Get(), AelorArrivalAssets::GuardJog, true);
        if (auto* Captor = RaidCaptor.Get())
            if (auto* Anim = Captor->Person->GetSingleNodeInstance()) Anim->SetPlayRate(.48f);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorOpening", "RaidCaptor", "Raider: Keep moving. Veyn is waiting."));
    }
    if (MeadowShotElapsed >= EscortStart && PreviousElapsed < ReactionCut && !RaidExitDelta.IsNearlyZero())
    {
        FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(VillageRaidEscort), false, GetPawn());
        FloorQuery.AddIgnoredActor(Host);
        const double Fraction = FMath::Clamp((MeadowShotElapsed - EscortStart) / (ReactionCut - EscortStart), 0.f, 1.f);
        const auto MoveCast = [&](AAelorOpeningLandmark* Actor, const FVector& Start)
        {
            if (!Actor) return;
            FVector Site = Start + RaidExitDelta * Fraction;
            FHitResult Floor;
            if (GetWorld()->LineTraceSingleByChannel(Floor, Site + FVector(0, 0, 95),
                Site - FVector(0, 0, 185), ECC_Visibility, FloorQuery) &&
                Floor.GetActor() && Floor.GetActor()->GetLevel() == Host->GetLevel())
                Site.Z = Floor.ImpactPoint.Z + 89.;
            Actor->SetActorLocationAndRotation(Site, RaidExitDelta.Rotation());
        };
        MoveCast(RaidOren.Get(), RaidOrenStart);
        MoveCast(RaidCaptor.Get(), RaidCaptorStart);
    }
    if (Crossed(ReactionCut))
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(AelorCG01ReactionCut);
        if (const auto* Oren = RaidOren.Get())
        {
            const AActor* Captor = RaidCaptor.Get();
            UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 reaction elapsed=%.2f oren_cm=%.1f captor_cm=%.1f oren=%s captor=%s"),
                MeadowShotElapsed, FVector::Dist2D(Oren->GetActorLocation(), RaidOrenStart),
                Captor ? FVector::Dist2D(Captor->GetActorLocation(), RaidCaptorStart) : 0.,
                *Oren->GetActorLocation().ToCompactString(),
                Captor ? *Captor->GetActorLocation().ToCompactString() : TEXT("absent"));
            Host->SetActorRotation((Oren->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D().Rotation());
        }
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VillageRaidReaction), false, GetPawn());
        Query.AddIgnoredActor(Host);
        if (auto* Oren = RaidOren.Get()) Query.AddIgnoredActor(Oren);
        if (auto* Captor = RaidCaptor.Get()) Query.AddIgnoredActor(Captor);
        const FVector Toward = (Camera->GetActorLocation() - Host->GetActorLocation()).GetSafeNormal2D();
        if (FrameChapterSubject(Host->GetActorLocation() + FVector(0, 0, 47), Toward, 230., 43., Query))
        {
            Camera->SetActorLocationAndRotation(MeadowCameraStart, (MeadowCameraAim - MeadowCameraStart).Rotation());
            if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
        }
        PlayVillageClip(Host, AelorArrivalAssets::IshaReach, false);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorOpening", "RaidIsha", "Isha: Father!"));
    }
    if (Crossed(11.6f))
    {
        if (auto* Captor = RaidCaptor.Get()) Captor->SetActorHiddenInGame(true);
        if (auto* Oren = RaidOren.Get()) Oren->SetActorHiddenInGame(true);
        if (MeadowCinematicOverlay)
            MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorOpening", "RaidOath", "Isha: Aelor will come. I'll meet him at the market."));
    }
    if (Crossed(ExteriorCut) && !VillageRaidHandbackView.GetLocation().IsNearlyZero())
    {
        Camera->SetActorTransform(VillageRaidHandbackView);
        bVillageRaidExteriorFrame = true;
        if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
        if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(FText::GetEmpty());
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 exterior handback view elapsed=%.2f position=%s"),
            MeadowShotElapsed, *VillageRaidHandbackView.GetLocation().ToCompactString());
    }
    if (bVillageRaidExteriorFrame) return;

    const bool bReaction = MeadowShotElapsed >= ReactionCut;
    const float ShotStart = bReaction ? ReactionCut : bRaidWideEscortFrame ? EscortStart : 0.f;
    const FVector Position = FMath::Lerp(MeadowCameraStart, MeadowCameraEnd,
        FMath::SmoothStep(ShotStart, bReaction ? 15.f : ReactionCut, MeadowShotElapsed));
    FVector Aim = MeadowCameraAim;
    if (bReaction)
        Aim = Host->GetActorLocation() + FVector(0, 0, 47);
    else if (!bRaidWideEscortFrame && MeadowShotElapsed >= EscortStart)
        Aim += RaidExitDelta * FMath::Clamp((MeadowShotElapsed - EscortStart) / (ReactionCut - EscortStart), 0.f, 1.f);
    Camera->SetActorLocationAndRotation(Position, (Aim - Position).Rotation());
}

void AAelorOpeningController::FinishVillageRaid()
{
    const bool bWasPlaying = bVillageRaidShot;
    bVillageRaidShot = false;
    if (IsValid(VillageRaidBed))
    {
        VillageRaidBed->Stop();
        VillageRaidBed->DestroyComponent();
    }
    VillageRaidBed = nullptr;
    if (IsValid(VillageRaidImpact))
    {
        VillageRaidImpact->Stop();
        VillageRaidImpact->DestroyComponent();
    }
    VillageRaidImpact = nullptr;
    if (auto* Captor = RaidCaptor.Get()) Captor->Destroy();
    if (auto* Oren = RaidOren.Get()) Oren->Destroy();
    RaidCaptor.Reset();
    RaidOren.Reset();
    if (bWasPlaying)
    {
        SetVillageRaidReaction(nullptr);
        PlayVillageClip(Isha.Get(), AelorArrivalAssets::IshaIdle, true);
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG01 cleaned up elapsed=%.2f"), MeadowShotElapsed);
    }
}
