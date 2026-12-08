#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/Level.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UI/AelorOpeningUI.h"

void UAelorOpeningSpringArm::UpdateDesiredArmLocation(
    bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
    Super::UpdateDesiredArmLocation(bDoTrace, bDoLocationLag, bDoRotationLag, DeltaTime);
    const auto* Hero = Cast<AAelorOpeningPawn>(GetOwner());
    if (!bDoTrace || !Hero || Hero->IsBowAiming())
    {
        ClosePitchOffset = CloseYawOffset = 0.f;
        return;
    }

    // Reframe the close fight without turning movement or the bow reticle.
    const FTransform Camera = GetSocketTransform(SocketName);
    const FRotator BaseView = Camera.Rotator();
    const FVector Torso = Hero->GetActorLocation() + FVector(0, 0, 30);
    const auto* Controller = Cast<AAelorOpeningController>(Hero->GetController());
    const AActor* Threat = Controller ? Controller->VillageCameraThreat() : nullptr;
    const FVector WeaponHand = Hero->GetMesh()->GetSocketLocation(TEXT("hand_r"));
    const FVector HeroFocus = FMath::Lerp(Torso, WeaponHand, .31);
    const FVector ThreatPosition = Threat ? Threat->GetActorLocation() : Torso;
    const double NearThreat = 1. - FMath::SmoothStep(440., 650., FVector::Dist2D(Torso, ThreatPosition));
    const FVector Focus = Threat
        ? FMath::Lerp(HeroFocus, ThreatPosition + FVector(0, 0, 28), FMath::Lerp(.26, .43, NearThreat)) : Torso;
    const FRotator Sight = (Focus - Camera.GetLocation()).Rotation();
    const double DownLimit = Threat ? -76. : -48.;
    const float Pitch = FMath::Clamp(FMath::FindDeltaAngleDegrees(BaseView.Pitch, Sight.Pitch), DownLimit, 16.);
    const double YawLimit = Threat ? FMath::Lerp(52., 140., NearThreat) : 18.;
    const float Yaw = FMath::Clamp(FMath::FindDeltaAngleDegrees(BaseView.Yaw, Sight.Yaw), -YawLimit, YawLimit);
    const float FrameWeight = Threat ? FMath::SmoothStep(0.f, .65f, CloseOffset) : CloseOffset;
    const float FrameTurnRate = Threat ? 235.f : 65.f;
    ClosePitchOffset = FMath::FInterpConstantTo(ClosePitchOffset, Pitch * FrameWeight, DeltaTime, FrameTurnRate);
    CloseYawOffset = FMath::FInterpConstantTo(CloseYawOffset, Yaw * FrameWeight, DeltaTime, FrameTurnRate);
    if (!Threat && FMath::IsNearlyZero(ClosePitchOffset, .05f) && FMath::IsNearlyZero(CloseYawOffset, .05f)) return;

    FRotator View(BaseView.Pitch + ClosePitchOffset, BaseView.Yaw + CloseYawOffset, BaseView.Roll);
    if (Threat)
    {
        // Keep the grip and the engaged guard in the same angular window during a retreat.
        const FRotator GripSight = (WeaponHand - Camera.GetLocation()).Rotation();
        const FRotator ThreatSight = (ThreatPosition + FVector(0, 0, 62) - Camera.GetLocation()).Rotation();
        const double GripYaw = FMath::FindDeltaAngleDegrees(View.Yaw, GripSight.Yaw);
        const double ThreatYaw = GripYaw + FMath::FindDeltaAngleDegrees(GripSight.Yaw, ThreatSight.Yaw);
        const double GripPitch = GripSight.Pitch - View.Pitch;
        const double ThreatPitch = ThreatSight.Pitch - View.Pitch;
        const double Weight = FMath::SmoothStep(0., .55, static_cast<double>(CloseOffset));
        const auto Fit = [Weight](double A, double B, double Margin)
        {
            const double Center = (A + B) * .5;
            const double Room = FMath::Max(0., Margin - FMath::Abs(A - B) * .5);
            return (Center - FMath::Clamp(Center, -Room, Room)) * Weight;
        };
        View.Yaw += Fit(GripYaw, ThreatYaw, 29.);
        View.Pitch += Fit(GripPitch, ThreatPitch, 16.);
    }
    RelativeSocketRotation = GetComponentTransform().GetRotation().Inverse() * View.Quaternion();
    UpdateChildTransforms();
}

FVector UAelorOpeningSpringArm::BlendLocations(const FVector& Desired, const FVector& Hit, bool bBlocked, float DeltaTime)
{
    const FVector Origin = GetComponentLocation() + TargetOffset;
    const double FullDistance = FVector::Distance(Origin, Desired);
    if (FullDistance < UE_SMALL_NUMBER) return Desired;

    const FRotator YawRotation(0.f, GetTargetRotation().Yaw, 0.f);
    const FVector Forward = YawRotation.Vector();
    const FVector Side = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorCloseCamera), false, GetOwner());
    const FCollisionShape Lens = FCollisionShape::MakeSphere(ProbeSize);
    const auto SweepFrom = [&](const FVector& Start, const FVector& Destination)
    {
        FHitResult CameraHit, VisibilityHit;
        const bool bCameraHit = GetWorld()->SweepSingleByChannel(CameraHit, Start, Destination,
            FQuat::Identity, ProbeChannel, Lens, Query);
        // Thin Village props can block the view without blocking the Camera channel.
        const bool bVisibilityHit = GetWorld()->SweepSingleByChannel(VisibilityHit, Start, Destination,
            FQuat::Identity, ECC_Visibility, Lens, Query);
        if (!bCameraHit && !bVisibilityHit) return Destination;
        const FHitResult& Closest = bCameraHit && (!bVisibilityHit || CameraHit.Time <= VisibilityHit.Time)
            ? CameraHit : VisibilityHit;
        return Closest.bStartPenetrating ? Start : FVector(Closest.Location);
    };

    const auto* Hero = Cast<AAelorOpeningPawn>(GetOwner());
    const auto* Controller = Hero ? Cast<AAelorOpeningController>(Hero->GetController()) : nullptr;
    const AActor* Threat = Controller && !Hero->IsBowAiming() ? Controller->VillageCameraThreat() : nullptr;
    struct FCameraBody
    {
        FVector Center;
        double Radius;
        double HalfHeight;
    };
    TArray<FCameraBody, TInlineAllocator<4>> NearbyBodies;
    struct FPoseSample
    {
        FVector Center;
        double Radius;
        bool bThreat;
    };
    TArray<FPoseSample, TInlineAllocator<48>> GuardSilhouettes;
    TArray<FPoseSample, TInlineAllocator<4>> HeroSilhouette;
    const auto AddPoseSample = [](const USkeletalMeshComponent& Mesh, FName Bone, double Radius,
        auto& Samples, bool bThreat = false)
    {
        if (Mesh.DoesSocketExist(Bone)) Samples.Add({Mesh.GetSocketLocation(Bone), Radius, bThreat});
    };
    FVector ThreatTell = Threat ? Threat->GetActorLocation() + FVector(0, 0, 42) : Origin;
    if (const auto* ThreatCharacter = Cast<ACharacter>(Threat))
        if (const auto* ThreatMesh = ThreatCharacter->GetMesh(); ThreatMesh->DoesSocketExist(TEXT("head")))
            ThreatTell = ThreatMesh->GetSocketLocation(TEXT("head"));
    if (Threat)
    {
        TArray<FOverlapResult> Overlaps;
        GetWorld()->OverlapMultiByObjectType(Overlaps, Origin, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(520.f), Query);
        for (const FOverlapResult& Overlap : Overlaps)
        {
            const auto* NearbyPawn = Cast<ACharacter>(Overlap.GetActor());
            const auto* Capsule = NearbyPawn ? NearbyPawn->GetCapsuleComponent() : nullptr;
            if (!Capsule || Capsule != Overlap.GetComponent()) continue;
            const FBoxSphereBounds MeshBounds = NearbyPawn->GetMesh()->Bounds;
            // Shoulder and head geometry extends beyond the movement capsule.
            NearbyBodies.Add({FVector(Capsule->GetComponentLocation().X, Capsule->GetComponentLocation().Y, MeshBounds.Origin.Z),
                FMath::Max<double>(Capsule->GetScaledCapsuleRadius(), FMath::Min(MeshBounds.BoxExtent.X, MeshBounds.BoxExtent.Y)),
                FMath::Max<double>(Capsule->GetScaledCapsuleHalfHeight(), MeshBounds.BoxExtent.Z)});
            // These pose samples cover armor and arms that extend beyond the
            // collision capsule during windups and reactions.
            const TPair<FName, double> PosePoints[] = {
                {TEXT("head"), 24.}, {TEXT("spine_03"), 37.},
                {TEXT("upperarm_l"), 30.}, {TEXT("upperarm_r"), 30.},
                {TEXT("lowerarm_l"), 23.}, {TEXT("lowerarm_r"), 23.},
                {TEXT("hand_l"), 21.}, {TEXT("hand_r"), 21.}
            };
            const USkeletalMeshComponent& Mesh = *NearbyPawn->GetMesh();
            const bool bActiveThreat = NearbyPawn == Threat;
            for (const auto& Point : PosePoints)
                AddPoseSample(Mesh, Point.Key, Point.Value, GuardSilhouettes, bActiveThreat);
            // A shoulder, bent forearm or shield arm can cover the grip between joint samples.
            const TPair<FName, FName> Limbs[] = {
                {TEXT("pelvis"), TEXT("spine_03")},
                {TEXT("upperarm_l"), TEXT("lowerarm_l")}, {TEXT("lowerarm_l"), TEXT("hand_l")},
                {TEXT("upperarm_r"), TEXT("lowerarm_r")}, {TEXT("lowerarm_r"), TEXT("hand_r")}
            };
            for (const auto& Limb : Limbs)
                if (Mesh.DoesSocketExist(Limb.Key) && Mesh.DoesSocketExist(Limb.Value))
                    GuardSilhouettes.Add({(Mesh.GetSocketLocation(Limb.Key) + Mesh.GetSocketLocation(Limb.Value)) * .5,
                        Limb.Key == FName(TEXT("pelvis")) ? 40. : 27., bActiveThreat});
            Query.AddIgnoredActor(NearbyPawn);
        }
        Query.AddIgnoredActor(Threat);
        AddPoseSample(*Hero->GetMesh(), TEXT("head"), 22., HeroSilhouette);
        AddPoseSample(*Hero->GetMesh(), TEXT("spine_03"), 31., HeroSilhouette);
        AddPoseSample(*Hero->GetMesh(), TEXT("upperarm_l"), 23., HeroSilhouette);
        AddPoseSample(*Hero->GetMesh(), TEXT("upperarm_r"), 23., HeroSilhouette);
    }
    const FVector ClearDesired = SweepFrom(Origin, Desired);
    const float SafeFraction = FMath::Clamp(
        static_cast<float>(FVector::Distance(Origin, ClearDesired) / FullDistance), 0.f, 1.f);
    // Retract immediately. Recover the regular shoulder gradually as the wall clears.
    ArmFraction = FMath::Min(SafeFraction, FMath::FInterpTo(ArmFraction, SafeFraction, DeltaTime, 9.f));
    const FVector Base = FMath::Lerp(Origin, Desired, ArmFraction);
    const FVector HeroCenter = Origin - FVector(0, 0, 12);
    const FVector ThreatCenter = Threat ? Threat->GetActorLocation() + FVector(0, 0, 28) : FVector::ZeroVector;
    const auto PairSeparation = [&](const FVector& LensPosition)
    {
        return FMath::Min(FMath::PointDistToSegment(HeroCenter, LensPosition, ThreatCenter),
            FMath::PointDistToSegment(ThreatCenter, LensPosition, HeroCenter));
    };
    const bool bBladeVisible = Hero && Hero->Sword->IsVisible();
    const FVector WeaponRead = bBladeVisible
        ? Hero->Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel)
        : HeroCenter - FVector::UpVector * 44.;
    const FVector BladeTip = bBladeVisible
        ? Hero->Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip) : WeaponRead;
    const FVector BladeMid = FMath::Lerp(WeaponRead, BladeTip, .5);
    const FVector WeaponHand = Threat ? Hero->GetMesh()->GetSocketLocation(TEXT("hand_r")) : HeroCenter;
    const auto FightObstruction = [&](const FVector& LensPosition)
    {
        double Amount = 0.;
        for (const FCameraBody& Body : NearbyBodies)
        {
            // Weight vertical clearance by the actual guard capsule and
            // sample the visible blade as well as the combatants' torsos.
            const double HeightRatio = Body.Radius / FMath::Max(Body.HalfHeight, 1.);
            const FVector Scale(1., 1., HeightRatio);
            const FVector From = (LensPosition - Body.Center) * Scale;
            const auto Coverage = [&](const FVector& Subject)
            {
                const FVector To = (Subject - Body.Center) * Scale;
                // A blade can legitimately enter the target's bounds. Score the
                // intervening foreground separately from that final contact.
                const FVector TowardLens = (From - To).GetSafeNormal();
                const FVector End = To + TowardLens * FMath::Min(56., .4 * FVector::Distance(From, To));
                const double Clearance = FMath::PointDistToSegment(FVector::ZeroVector, From, End);
                return 1. - FMath::SmoothStep(Body.Radius, Body.Radius + 42., Clearance);
            };
            const double BladeCover = .40 * Coverage(WeaponHand) + .30 * Coverage(WeaponRead) +
                .20 * Coverage(BladeMid) + .10 * Coverage(BladeTip);
            Amount = FMath::Max(Amount, FMath::Max(.75 * Coverage(HeroCenter), BladeCover));
        }
        const auto PoseCoverage = [&](const FPoseSample& Sample, const FVector& Subject)
        {
            const FVector Ray = Subject - LensPosition;
            const double Depth = Ray.Size();
            if (Depth <= UE_SMALL_NUMBER) return 0.;
            const FVector Direction = Ray / Depth;
            const double OccluderDepth = FVector::DotProduct(Sample.Center - LensPosition, Direction);
            if (OccluderDepth >= Depth) return 0.;
            const double Clearance = FMath::PointDistToSegment(Sample.Center, LensPosition, Subject);
            return (1. - FMath::SmoothStep(Sample.Radius - 4., Sample.Radius + 20., Clearance)) *
                FMath::SmoothStep(0., 24., Depth - OccluderDepth);
        };
        for (const FPoseSample& Sample : GuardSilhouettes)
        {
            const double GripCover = FMath::Max(PoseCoverage(Sample, WeaponHand), PoseCoverage(Sample, WeaponRead));
            const double BladeCover = .80 * GripCover + .15 * PoseCoverage(Sample, BladeMid) +
                .05 * PoseCoverage(Sample, BladeTip);
            const double TellCover = Sample.bThreat ? 0. : .67 * PoseCoverage(Sample, ThreatTell);
            Amount = FMath::Max3(Amount, BladeCover, TellCover);
        }
        for (const FPoseSample& Sample : HeroSilhouette)
        {
            const double GripCover = .6 * PoseCoverage(Sample, WeaponRead) + .4 * PoseCoverage(Sample, WeaponHand);
            Amount = FMath::Max3(Amount, .7 * GripCover + .3 * PoseCoverage(Sample, BladeMid),
                .64 * PoseCoverage(Sample, ThreatTell));
        }
        return Amount;
    };
    const float Contraction = 1.f - FMath::SmoothStep(165.f, 270.f, static_cast<float>(FullDistance * ArmFraction));
    const float Overlap = Threat ? 1.f - FMath::SmoothStep(42.f, 112.f, PairSeparation(Base)) : 0.f;
    const auto ForegroundDistance = [&](const FVector& LensPosition)
    {
        double Distance = FVector::Distance(LensPosition, ThreatCenter);
        for (const FCameraBody& Body : NearbyBodies)
            Distance = FMath::Min(Distance, FVector::Distance(LensPosition, Body.Center));
        return Distance;
    };
    const float Foreground = Threat ? 1.f - FMath::SmoothStep(195.f, 325.f,
        static_cast<float>(ForegroundDistance(Base))) : 0.f;
    FCollisionQueryParams SightQuery = Query;
    SightQuery.bTraceComplex = true;
    const auto BehindTimber = [&](const FVector& LensPosition, const FVector& Subject)
    {
        return GetWorld()->LineTraceTestByChannel(LensPosition, Subject, ECC_Visibility, SightQuery);
    };
    const float BodyCover = Threat ? static_cast<float>(FightObstruction(Base)) : 0.f;
    const auto SceneObstruction = [&](const FVector& LensPosition)
    {
        const auto GripRadius = FCollisionShape::MakeSphere(14.f);
        const bool bGripBlocked = GetWorld()->SweepTestByChannel(LensPosition, WeaponHand,
            FQuat::Identity, ECC_Visibility, GripRadius, SightQuery);
        return (BehindTimber(LensPosition, HeroCenter) ? 2. : 0.) +
            (bGripBlocked ? 4. : 0.) +
            (BehindTimber(LensPosition, WeaponRead) ? 2. : 0.) +
            (BehindTimber(LensPosition, BladeMid) ? 1. : 0.) +
            (BehindTimber(LensPosition, ThreatTell) ? 2. : 0.);
    };
    const float GripCover = Threat && SceneObstruction(Base) > 0. ? 1.f : BodyCover;
    const float Reframe = FMath::Max(FMath::Max3(Contraction, Overlap, Foreground),
        FMath::SmoothStep(0.f, .53f, GripCover));
    CloseOffset = FMath::FInterpTo(CloseOffset, Reframe, DeltaTime, 12.f);
    if (CloseOffset < .01f && CameraOffset.SizeSquared() < 1.) return Base;

    // Test elevated offsets from a clear vertical pivot. A diagonal sweep
    // from the shoulders can hit the fence before reaching the open angle above it.
    const auto SweepTo = [&](const FVector& Destination)
    {
        const FVector Direct = SweepFrom(Origin, Destination);
        if (!Threat || Destination.Z - Origin.Z < 65. || Direct.Equals(Destination, 1.)) return Direct;
        const FVector Pivot = SweepFrom(Origin, FVector(Origin.X, Origin.Y, Destination.Z));
        const FVector Raised = SweepFrom(Pivot, Destination);
        return FVector::DistSquared(Raised, Destination) < FVector::DistSquared(Direct, Destination)
            ? Raised : Direct;
    };

    // Score rear clearance first so a free shoulder keeps both the hero and the space ahead in frame.
    const auto Clearance = [&](const FVector& Position)
    {
        const FVector Offset = Position - Origin;
        const double RearClearance = -FVector::DotProduct(Offset, Forward);
        const double LateralClearance = FMath::Abs(FVector::DotProduct(Offset, Side));
        // A recovered lens can still crop the hero if it runs too far sideways.
        const double ShoulderLimit = Threat ? 335. : FMath::Max(72., RearClearance * .55);
        const double RearScore = Threat ? FMath::Min(RearClearance, 320.) : RearClearance;
        const double ExcessShoulder = FMath::Max(0., LateralClearance - ShoulderLimit);
        double Score = RearScore + LateralClearance * .40 - ExcessShoulder * 2.;
        // Favor a three-quarter angle before resorting to a steep overhead view.
        Score += Threat ? FMath::Min(Offset.Z, 180.) * .43 - FMath::Max(0., Offset.Z - 180.) * .85
                        : Offset.Z * .43;
        if (Threat)
        {
            const double HeroDistance = FVector::Distance(Position, HeroCenter);
            Score -= 3.8 * FMath::Max(0., 260. - HeroDistance);
            // Read the hand and telegraph together without choosing a shot
            // that puts the camera inside the nearer combatant.
            const double ThreatDistance = FVector::Distance(Position, ThreatCenter);
            Score -= 3. * FMath::Max(0., 158. - ThreatDistance);
            if (FVector::DotProduct((ThreatCenter - Position).GetSafeNormal(),
                (HeroCenter - Position).GetSafeNormal()) < .66) Score -= 390.;
            const bool bObscured = GetWorld()->LineTraceTestByChannel(Position, ThreatCenter, ECC_Visibility, Query);
            Score += bObscured ? -155. : 475. * FMath::SmoothStep(28.f, 100.f, PairSeparation(Position));
            const FVector GripRay = (WeaponHand - Position).GetSafeNormal();
            for (const FCameraBody& Body : NearbyBodies)
            {
                const FVector ToBody = Body.Center - Position;
                const double Depth = FVector::DotProduct(ToBody, GripRay);
                const double GripDepth = FVector::Distance(Position, WeaponHand);
                if (Depth <= 0. || Depth >= GripDepth) continue;
                const double Spread = (ToBody - Depth * GripRay).Size() / Depth;
                Score -= 360. * (1. - FMath::SmoothStep(.14, .42, Spread)) *
                    FMath::SmoothStep(0., 135., GripDepth - Depth);
            }
            Score -= 4.5 * FMath::Max(0., 290. - ForegroundDistance(Position));
            Score -= 1050. * FightObstruction(Position);
        }
        return Score;
    };
    const FVector AimOffset = Desired - Origin;
    const double ShoulderSign = FVector::DotProduct(AimOffset, Side) >= 0. ? 1. : -1.;
    const FVector Shoulder = Side * (130. * ShoulderSign);
    const FVector Lift = FVector::UpVector * 106.;
    const FVector Rear = Forward * -125.;
    const FVector Candidates[] = {
        Base + (Rear + Lift + Shoulder) * CloseOffset,
        Base + (Rear + Lift - Shoulder) * CloseOffset,
        Base + (Rear + FVector::UpVector * 168.) * CloseOffset,
        Base + (Rear * 1.55 + FVector::UpVector * 115.) * CloseOffset,
        Base + (Lift + Shoulder) * CloseOffset,
        Base + (Lift - Shoulder) * CloseOffset
    };
    FVector OpenView = Base;
    const auto ScoreView = [&](const FVector& Position)
    {
        double Score = Clearance(Position);
        if (Threat)
        {
            Score -= 650. * SceneObstruction(Position);
            const double GripGap = FMath::PointDistToSegment(WeaponHand, Position, HeroCenter);
            Score += 360. * FMath::SmoothStep(18., 65., GripGap);
        }
        return Score;
    };
    double BestScore = ScoreView(OpenView);
    const FVector CurrentView = SweepTo(Base + CameraOffset);
    const double CurrentObstruction = Threat
        ? FMath::Max3(FightObstruction(CurrentView), FMath::Min(1., SceneObstruction(CurrentView) * .5),
            1. - FMath::SmoothStep(115., 255., FVector::Distance(CurrentView, HeroCenter))) : 0.;
    const double PreviousSide = FVector::DotProduct(CameraOffset, Side);
    const auto Consider = [&](const FVector& Candidate)
    {
        const FVector ClearView = SweepTo(Candidate);
        double Score = ScoreView(ClearView);
        if (Threat)
        {
            const double CandidateSide = FVector::DotProduct(ClearView - Base, Side);
            const double Travel = FVector::Distance(CurrentView, ClearView);
            Score -= .65 * FMath::Min(Travel, 400.) * (1. - CurrentObstruction);
            // Avoid swinging across the fight as the attack owner changes between guards.
            if (PreviousSide * CandidateSide < 0.)
                Score -= 285. * (1. - CurrentObstruction) * FMath::SmoothStep(55., 165., FMath::Abs(PreviousSide)) *
                    FMath::SmoothStep(55., 165., FMath::Abs(CandidateSide));
        }
        if (Score <= BestScore + 4.) return;
        OpenView = ClearView;
        BestScore = Score;
    };
    if (Threat) Consider(Base + CameraOffset);
    for (const FVector& Candidate : Candidates) Consider(Candidate);
    if (Threat)
    {
        // A high shoulder can keep the near guard outside the lens while a fence blocks the rear.
        const FVector High = Origin + FVector::UpVector * (205. * CloseOffset);
        Consider(High + (Rear + Shoulder * 1.5) * CloseOffset);
        Consider(High + (Rear - Shoulder * 1.5) * CloseOffset);
        Consider(High + Rear * CloseOffset);
        const FVector Overhead = Origin + FVector::UpVector * (285. * CloseOffset);
        Consider(Overhead + (Rear + Shoulder) * CloseOffset);
        Consider(Overhead + (Rear - Shoulder) * CloseOffset);
        Consider(Origin + (Rear + Lift + Shoulder * 1.6) * CloseOffset);
        Consider(Origin + (Rear + Lift - Shoulder * 1.6) * CloseOffset);
        Consider(High + (Rear * 1.25 + Shoulder * 2.) * CloseOffset);
        Consider(High + (Rear * 1.25 - Shoulder * 2.) * CloseOffset);
        // When a guard is between the hero and the lens, a farther rear shot
        // still stacks their silhouettes. Offer a side angle above the fence.
        const FVector OrbitBase = Origin + (Rear * 2. + FVector::UpVector * 170.) * CloseOffset;
        const FVector OrbitSide = Shoulder * (2.6 * CloseOffset);
        Consider(OrbitBase + OrbitSide);
        Consider(OrbitBase - OrbitSide);
        const FVector RaisedRear = Origin + (Rear * 1.65 + FVector::UpVector * 255.) * CloseOffset;
        Consider(RaisedRear + OrbitSide * .72);
        Consider(RaisedRear - OrbitSide * .72);
        // When the fence shortens rear travel, look across the fight from
        // either flank so the foreground body can clear the weapon side.
        const FVector Lateral = Side * (310. * CloseOffset);
        const FVector Flank = Origin + FVector::UpVector * (157. * CloseOffset) + Rear * (.55 * CloseOffset);
        Consider(Flank + Lateral);
        Consider(Flank - Lateral);
        Consider(Flank + Lateral - Rear * (.85 * CloseOffset));
        Consider(Flank - Lateral - Rear * (.85 * CloseOffset));
        // Face across the line between the combatants when the player's view
        // direction is nearly parallel to the fence or a foreground guard.
        const FVector FightAxis = (ThreatCenter - HeroCenter).GetSafeNormal2D();
        const FVector Broadside = FVector::CrossProduct(FVector::UpVector, FightAxis) * (370. * CloseOffset);
        const FVector GripSide = (WeaponHand - HeroCenter).GetSafeNormal2D();
        const FVector FightCenter = FMath::Lerp(Origin, ThreatCenter, .25) +
            FVector::UpVector * (195. * CloseOffset);
        Consider(FightCenter + Broadside);
        Consider(FightCenter - Broadside);
        // Give the weapon side of the current pose a clear shot around the shoulder.
        if (!GripSide.IsNearlyZero())
        {
            const FVector GripFlank = Origin + (GripSide * 315. + FVector::UpVector * 152.) * CloseOffset;
            Consider(GripFlank + Rear * (.55 * CloseOffset));
            Consider(GripFlank - Rear * (.55 * CloseOffset));
        }
        if (FMath::Max(BodyCover, CurrentObstruction) > .14)
        {
            const FVector AboveFight = FightCenter + FVector::UpVector * (96. * CloseOffset);
            Consider(AboveFight + Broadside * .87);
            Consider(AboveFight - Broadside * .87);
            const FVector Elevated = Origin + (FVector::UpVector * 340. + Rear) * CloseOffset;
            Consider(Elevated + Broadside * .64);
            Consider(Elevated - Broadside * .64);
            Consider(Origin + (FVector::UpVector * 400. + Rear) * CloseOffset);
        }
    }

    if (Threat)
        CameraOffset = FMath::VInterpConstantTo(CameraOffset, OpenView - Base, DeltaTime,
            FMath::Lerp(620.f, 1550.f, static_cast<float>(CurrentObstruction)));
    else
        CameraOffset = FMath::VInterpTo(CameraOffset, OpenView - Base, DeltaTime, 11.f);
    FVector Smoothed = SweepTo(Base + CameraOffset);
    if (Threat)
    {
        const auto Obstruction = [&](const FVector& Position)
        {
            return SceneObstruction(Position) + FightObstruction(Position);
        };
        const double SmoothedObstruction = Obstruction(Smoothed);
        if (SmoothedObstruction > Obstruction(OpenView) + .08)
        {
            // The interpolated shoulder may cross a rail or a foreground guard.
            // Prefer a clearer swept step while keeping the existing slew limit.
            const FVector ClearLane = SweepFrom(CurrentView, OpenView);
            const FVector Step = FMath::VInterpConstantTo(CurrentView, ClearLane, DeltaTime, 1550.f);
            if (Obstruction(Step) < SmoothedObstruction) Smoothed = Step;
        }
    }
    CameraOffset = Smoothed - Base;
    return Smoothed;
}

namespace
{
void ApplyMeadowCameraSettings(UCameraComponent& Camera)
{
    auto& Settings = Camera.PostProcessSettings;
    Settings.bOverride_BloomIntensity = true;
    Settings.BloomIntensity = .10f;
    Settings.bOverride_LensFlareIntensity = true;
    Settings.LensFlareIntensity = 0.f;
    Settings.bOverride_ColorCorrectionHighlightsMax = true;
    Settings.ColorCorrectionHighlightsMax = 1.f;
    Settings.bOverride_ColorGainHighlights = true;
    Settings.ColorGainHighlights = FVector4(.70, .73, .78, 1.);
    Settings.bOverride_LocalExposureHighlightContrastScale = true;
    Settings.LocalExposureHighlightContrastScale = .78f;
    Settings.bOverride_LocalExposureShadowContrastScale = true;
    Settings.LocalExposureShadowContrastScale = .68f;
    Settings.bOverride_BloomThreshold = true;
    Settings.BloomThreshold = 3.f;
}
}

void AAelorOpeningPawn::SetMeadowCameraTreatment(bool bEnabled)
{
    if (bEnabled) ApplyMeadowCameraSettings(*View);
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
    auto* Lens = Camera->GetCameraComponent();
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId)
    {
        auto& Settings = Lens->PostProcessSettings;
        Settings.bOverride_BloomIntensity = true;
        Settings.BloomIntensity = .08f;
    }
    else
        ApplyMeadowCameraSettings(*Lens);
    Lens->PostProcessSettings.bOverride_MotionBlurAmount = true;
    Lens->PostProcessSettings.MotionBlurAmount = 0.f;
    Lens->bConstrainAspectRatio = false;
    MeadowCamera = Camera;
    MeadowShotElapsed = 0.f;
    bMeadowCinematic = true;
    Hero->StopSprint();
    Hero->CancelDodge();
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
    if (PlayerCameraManager) PlayerCameraManager->SetGameCameraCutThisFrame();
    return true;
}

bool AAelorOpeningController::FrameChapterSubject(const FVector& Aim, const FVector& TowardCamera,
    double Distance, double Height, FCollisionQueryParams Query, TConstArrayView<FVector> CastFocus,
    TConstArrayView<FBox> VisibleObstructions, bool bHeroInFrame, double MinimumFacingDot)
{
    const FVector Forward = TowardCamera.GetSafeNormal2D();
    if (Forward.IsNearlyZero()) return false;
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
    const auto Clear = [&](const FVector& From, const FVector& To)
    {
        for (const FBox& Obstruction : VisibleObstructions)
            if (FMath::LineBoxIntersection(Obstruction, From, To, To - From)) return false;
        const auto Lens = FCollisionShape::MakeSphere(15.f);
        return !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Camera, Lens, Query) &&
            !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Visibility, Lens, Query);
    };
    const APawn* Hero = GetPawn();
    const auto ClearShot = [&](const FVector& Position)
    {
        const double FacingDot = VisibleObstructions.IsEmpty() ? MinimumFacingDot : FMath::Max(.45, MinimumFacingDot);
        if (FVector::DotProduct((Position - Aim).GetSafeNormal2D(), Forward) < FacingDot) return false;
        if (!Clear(Aim, Position)) return false;
        for (const FVector& Focus : CastFocus)
        {
            if (!Clear(Focus, Position)) return false;
            if (Hero && !bHeroInFrame && VisibleObstructions.IsEmpty() && FMath::PointDistToSegmentSquared(Hero->GetActorLocation() + FVector(0, 0, 35),
                Focus, Position) < FMath::Square(100.)) return false;
        }
        return true;
    };
    for (const double Angle : {.33, -.33, 0., .8, -.8, 1.45, -1.45, 3.14})
    {
        const FVector Axis = Forward * FMath::Cos(Angle) + Side * FMath::Sin(Angle);
        for (const double Lift : {0., 125., 235.})
        {
            const FVector Start = Aim + Axis * Distance + FVector::UpVector * (Height + Lift);
            const FVector End = Aim + Axis * (Distance * .88) + Side * 28. +
                FVector::UpVector * (Height + Lift + 12.);
            if (!ClearShot(Start) || !ClearShot(End) || !Clear(Start, End)) continue;
            MeadowCameraStart = Start;
            MeadowCameraEnd = End;
            MeadowCameraAim = MeadowCameraEndAim = Aim;
            return true;
        }
    }
    return false;
}

void AAelorOpeningController::PlayForestWarning(const FVector& Position)
{
    auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(AelorArrivalAssets::GuardTell);
    if (!Sound) return;
    auto* Attenuation = NewObject<USoundAttenuation>(this);
    Attenuation->Attenuation.bAttenuate = true;
    Attenuation->Attenuation.bSpatialize = true;
    Attenuation->Attenuation.AttenuationShapeExtents = FVector(260.);
    Attenuation->Attenuation.FalloffDistance = 1500.f;
    UGameplayStatics::PlaySoundAtLocation(this, Sound, Position, FRotator::ZeroRotator,
        .9f, 1.f, 0.f, Attenuation);
}

void AAelorOpeningController::StartMeadowArrivalReveal()
{
    const APawn* Hero = GetPawn();
    const auto* FirstLamp = MeadowEncounters.IsEmpty() ? nullptr : MeadowEncounters[0].Lamp.Get();
    if (!Hero || !FirstLamp || !MeadowLevel.IsValid()) return;
    const FVector Entry = Hero->GetActorLocation();
    const FVector Road = (FirstLamp->GetActorLocation() - Entry).GetSafeNormal2D();
    if (Road.IsNearlyZero()) return;

    const FVector LookDownRoad = FMath::Lerp(Entry, FirstLamp->GetActorLocation(), .55) + FVector(0, 0, 190);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowArrivalReveal), false, Hero);
    if (!FrameChapterSubject(LookDownRoad, -Road, FVector::Dist2D(Entry, LookDownRoad) + 265., 425., Query))
        return;
    MeadowArrivalViews.Reset();
    MeadowArrivalViewIndex = INDEX_NONE;
    MeadowArrivalViews.Add({MeadowCameraStart, MeadowCameraEnd, MeadowCameraAim,
        NSLOCTEXT("AelorMeadow", "ArrivalSlope", "Slope Camp")});

    const auto AddLandmark = [&](int32 Index, const FVector& Approach, const TCHAR* MeshPrefix,
        const FText& Caption)
    {
        if (!MeadowEncounters.IsValidIndex(Index)) return;
        const auto* Lamp = MeadowEncounters[Index].Lamp.Get();
        if (!Lamp) return;
        const FVector Location = Lamp->GetActorLocation();
        const FVector LampAim = Location + FVector(0, 0, 105);
        FBox Composition(LampAim - FVector(70.), LampAim + FVector(70.));
        for (const AActor* Actor : MeadowLevel->Actors)
        {
            const auto* Scenery = Cast<AStaticMeshActor>(Actor);
            const auto* Component = Scenery ? Scenery->GetStaticMeshComponent() : nullptr;
            const UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
            if (!Mesh || !Mesh->GetName().StartsWith(MeshPrefix) ||
                FVector::DistSquared2D(Location, Scenery->GetActorLocation()) > FMath::Square(2600.))
                continue;
            Composition += Component->Bounds.GetBox();
        }
        const FVector Aim = Composition.GetCenter() + FVector(0, 0, 45);
        const FVector FromRoad = (Approach - Location).GetSafeNormal2D();
        const FVector Side = FromRoad.RotateAngleAxis(Index == 1 ? 72. : -42., FVector::UpVector);
        const double Span = FMath::Max(Composition.GetExtent().X, Composition.GetExtent().Y);
        const double Distance = FMath::Max(2100., Span * 2.25);
        const double Height = FMath::Max(530., Composition.GetExtent().Z * 1.15);
        FCollisionQueryParams LandmarkQuery = Query;
        LandmarkQuery.AddIgnoredActor(Lamp);
        if (FrameChapterSubject(Aim, Side, Distance, Height, LandmarkQuery) ||
            FrameChapterSubject(Aim, -Side, Distance, Height, LandmarkQuery) ||
            FrameChapterSubject(LampAim, Side, Distance, Height + 400., LandmarkQuery))
            MeadowArrivalViews.Add({MeadowCameraStart, MeadowCameraEnd, MeadowCameraAim, Caption});
    };
    const auto* Bridge = MeadowEncounters.IsValidIndex(1) ? MeadowEncounters[1].Lamp.Get() : nullptr;
    if (Bridge)
    {
        const FVector Crossing = Bridge->GetActorLocation();
        const auto* Approach = BridgeApproach();
        const FVector NearSide = Approach ? Approach->GetActorLocation() : FirstLamp->GetActorLocation();
        const auto* Ruins = MeadowEncounters.IsValidIndex(2) ? MeadowEncounters[2].Lamp.Get() : nullptr;
        const FVector Forward = Ruins ? (Ruins->GetActorLocation() - Crossing).GetSafeNormal2D()
            : (Crossing - NearSide).GetSafeNormal2D();
        const FVector IntoCrossing = (Crossing - NearSide).GetSafeNormal2D();
        FCollisionQueryParams RoadQuery = Query;
        RoadQuery.AddIgnoredActor(Bridge);
        const auto FindRoad = [&](const FVector& Point, FVector& Focus)
        {
            FHitResult Floor;
            if (!GetWorld()->LineTraceSingleByChannel(Floor, Point + FVector(0, 0, 600),
                Point - FVector(0, 0, 1000), ECC_Visibility, RoadQuery) || Floor.ImpactNormal.Z < .65)
                return false;
            Focus = Floor.ImpactPoint + FVector(0, 0, 64);
            return true;
        };
        FVector Near, Deck, Far;
        const bool bRouteFound = FindRoad(Crossing - IntoCrossing * 1000., Near) &&
            FindRoad(Crossing - IntoCrossing * 260., Deck) &&
            FindRoad(Crossing + Forward * 1650., Far);
        const FText Caption = NSLOCTEXT("AelorMeadow", "ArrivalBridge", "Stone Bridge");
        if (bRouteFound)
        {
            const FVector Aim = (Near + Deck + Far) / 3. + FVector(0, 0, 32);
            const FVector Shoulder = FVector::CrossProduct(FVector::UpVector, IntoCrossing);
            const FVector RouteFocus[] = {Near, Deck, Far};
            if (FrameChapterSubject(Aim, -IntoCrossing + Shoulder * .64, 2650., 1150., RoadQuery, RouteFocus) ||
                FrameChapterSubject(Aim, -IntoCrossing - Shoulder * .64, 2650., 1150., RoadQuery, RouteFocus))
                MeadowArrivalViews.Add({MeadowCameraStart, MeadowCameraEnd, MeadowCameraAim, Caption});
        }
        if (MeadowArrivalViews.Num() == 1)
            AddLandmark(1, NearSide, TEXT("SM_Arch_Flat"), Caption);
    }
    AddLandmark(2, Bridge ? Bridge->GetActorLocation() : FirstLamp->GetActorLocation(),
        TEXT("SM_Ruins_Wall"), NSLOCTEXT("AelorMeadow", "ArrivalRuins", "Final Ruins"));

    const auto& Opening = MeadowArrivalViews[0];
    MeadowCameraStart = Opening.Start;
    MeadowCameraEnd = Opening.End;
    MeadowCameraAim = MeadowCameraEndAim = Opening.Aim;
    bMeadowArrivalShot = BeginMeadowCinematic(*MeadowLevel.Get(), 65.f);
    if (!bMeadowArrivalShot)
    {
        MeadowArrivalViews.Reset();
        return;
    }
    if (MeadowCinematicOverlay) MeadowCinematicOverlay->SetCaption(Opening.Caption);
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG02 Meadow arrival started views=%d"), MeadowArrivalViews.Num());
}

void AAelorOpeningController::PresentMeadowArrivalObjective()
{
    if (MeadowArrivalRest.IsValid())
    {
        SetFeedback(NSLOCTEXT("AelorOpening", "MeadowArrivalRest",
            "Recover at the trail cache before heading to Slope Camp."), 7.f);
        return;
    }
    SetFeedback(NSLOCTEXT("AelorOpening", "MeadowArrival",
        "Oren kept these lights burning. Rekindle the lamp road to find where Veyn took him."),
        10.f, EFeedbackLane::Dialogue);
}

bool AAelorOpeningController::StartRiversideArrivalReveal()
{
    auto* Oren = RiversideOren.Get();
    auto* Core = RiversideCore.Get();
    const auto* Lookout = RiversideLookout.Get();
    if (!Oren || !Lookout) return false;

    FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideArrivalReveal), false, GetPawn());
    Query.AddIgnoredActor(Oren);
    if (Core) Query.AddIgnoredActor(Core);
    if (auto* Bindings = RiversideBindings.Get()) Query.AddIgnoredActor(Bindings);

    RiversideArrivalViews.Reset();
    const FVector LookoutPoint = Lookout->GetActorLocation();
    const auto Frame = [&](const FVector& Aim, double Distance, double Height,
        TConstArrayView<FVector> Focus = {})
    {
        return FrameChapterSubject(Aim, LookoutPoint - Aim, Distance, Height, Query, Focus);
    };
    const auto MakeCut = [this](const FText& Caption) -> FChapterArrivalView
    {
        return {MeadowCameraStart, MeadowCameraEnd, MeadowCameraAim, Caption};
    };

    const FVector OrenFocus = Oren->GetActorLocation() + FVector(0, 0, 20);
    // The imported Oren mesh faces local +Y. The captive pose lifts his chin.
    const FVector OrenFront = Oren->GetActorRightVector();
    const FVector CaptiveAim = Oren->GetActorLocation() + FVector(0, 0, 52);
    const FVector CaptiveCoverage[] = {CaptiveAim + FVector(0, 0, 35), CaptiveAim - FVector(0, 0, 72)};
    const bool bCaptiveFramed = FrameChapterSubject(CaptiveAim, OrenFront, 315., 115., Query,
        CaptiveCoverage, {}, false, .72) ||
        FrameChapterSubject(CaptiveAim, OrenFront, 270., 110., Query, CaptiveCoverage, {}, false, .52);
    if (bCaptiveFramed)
        RiversideArrivalViews.Add(MakeCut(NSLOCTEXT("AelorRiverside", "ArrivalCaptive", "Oren is still alive.")));
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 captive framed=%d facing=%s camera=%s origin=%s"),
        bCaptiveFramed, *OrenFront.ToCompactString(), *MeadowCameraStart.ToCompactString(),
        *Oren->GetActorLocation().ToCompactString());
    if (Core)
    {
        const FVector CoreFocus = Core->GetActorLocation();
        if (Frame(CoreFocus, 550., 160.))
            RiversideArrivalViews.Add(MakeCut(NSLOCTEXT("AelorRiverside", "ArrivalCore",
                "The corruption core holds him here.")));
        const FVector Pair[] = {OrenFocus, CoreFocus};
        const FVector Center = (CoreFocus + OrenFocus) * .5;
        const FVector Bankward = (LookoutPoint - Center).GetSafeNormal2D();
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Bankward);
        const FVector ApproachFocus = FMath::Lerp(Center, LookoutPoint, .55);
        const FVector PanoramaFocus[] = {OrenFocus, CoreFocus, ApproachFocus};
        const FVector Aim = FMath::Lerp(Center, ApproachFocus, .4);
        if (FrameChapterSubject(Aim, Side, 1420., 380., Query, PanoramaFocus) ||
            FrameChapterSubject(Aim, -Side, 1420., 380., Query, PanoramaFocus) ||
            Frame(Center, 1260., 280., Pair))
        {
            // Start with the bank and arena, then cut to the captive and the core.
            RiversideArrivalViews.Insert(MakeCut(NSLOCTEXT("AelorRiverside", "ArrivalVista",
                "The lamp road ends at the riverside ruins.")), 0);
        }
    }
    if (RiversideArrivalViews.IsEmpty()) return false;
    const FChapterArrivalView& OpeningView = RiversideArrivalViews[0];
    MeadowCameraStart = OpeningView.Start;
    MeadowCameraAim = OpeningView.Aim;
    RiversideArrivalViewIndex = 0;
    bRiversideArrivalShot = BeginMeadowCinematic(*Oren->GetLevel(), 62.f);
    if (bRiversideArrivalShot && MeadowCinematicOverlay)
        MeadowCinematicOverlay->SetCaption(OpeningView.Caption);
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 Riverside reveal started=%d shots=%d subject=%s core=%s"),
        bRiversideArrivalShot, RiversideArrivalViews.Num(), *Oren->GetName(), *GetNameSafe(Core));
    return bRiversideArrivalShot;
}

void AAelorOpeningController::StartPillarCrossing(AAelorOpeningLandmark& Target)
{
    bMeadowRiversideTravel = true;
    bShowRiversideArrivalReveal = false;
    Director()->PrefetchRiverside();
    Director()->NotePillarInteraction();
    FRotator ViewRotation;
    GetPlayerViewPoint(MeadowCameraStart, ViewRotation);
    MeadowCameraAim = Target.GetActorLocation() + FVector(0, 0, 250);
    MeadowCameraEndAim = MeadowCameraAim + FVector(0, 0, 350);
    const FVector Toward = (MeadowCameraAim - MeadowCameraStart).GetSafeNormal2D();
    MeadowCameraEnd = MeadowCameraStart + Toward * 140. + FVector(0, 0, 110);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PillarCrossingCamera), false, GetPawn());
    Query.AddIgnoredActor(&Target);
    if (GetWorld()->SweepTestByChannel(MeadowCameraStart, MeadowCameraEnd, FQuat::Identity,
        ECC_Camera, FCollisionShape::MakeSphere(14.f), Query)) MeadowCameraEnd = MeadowCameraStart;
    bPillarCrossingShot = BeginMeadowCinematic(*Target.GetLevel(), 57.f);
    if (bPillarCrossingShot)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 live crossing started"));
    }
    else if (!Director()->StreamToChapter(this, UChapterDirectorSubsystem::RiversideId))
        ShowArrivalFailure();
}
