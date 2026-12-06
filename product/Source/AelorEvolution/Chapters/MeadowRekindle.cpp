#include "Chapters/Ch01_Village.h"

#include "Animation/AnimSequence.h"
#include "Chapters/Ch02_Meadow.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

bool AAelorOpeningPawn::BeginLampLift(bool bHideDrawnSword)
{
    if (CinematicLamp) return false;
    const FName Hand(TEXT("hand_l"));
    auto* HeroMesh = GetMesh();
    const auto* Rig = HeroMesh->GetSkeletalMeshAsset();
    auto* Lantern = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::BeaconLantern);
    auto* Lift = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::LampRekindle);
    if (!Lantern || !Lift || !Rig || Lift->GetSkeleton() != Rig->GetSkeleton() || !HeroMesh->DoesSocketExist(Hand))
        return false;

    // The Greystone idle grip closes around the index and thumb at this hand-local
    // point. The lantern's stem was measured from the imported mesh, below its cap.
    const FVector GripInHand(7.25, -3.7, -2.8);
    const FVector StemInLantern(0, 0, -5.8);
    const double Scale = 36. / Lantern->GetBoundingBox().GetSize().Z;
    CinematicLampGrip = NewObject<USceneComponent>(this);
    CinematicLampGrip->SetupAttachment(HeroMesh, Hand);
    CinematicLampGrip->SetAbsolute(false, true, true);
    CinematicLampGrip->SetRelativeLocationAndRotation(GripInHand, GetActorRotation());
    CinematicLampGrip->RegisterComponent();

    CinematicLamp = NewObject<UStaticMeshComponent>(this);
    CinematicLamp->SetStaticMesh(Lantern);
    CinematicLamp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CinematicLamp->SetCanEverAffectNavigation(false);
    CinematicLamp->SetupAttachment(CinematicLampGrip);
    CinematicLamp->SetRelativeScale3D(FVector(Scale));
    CinematicLamp->SetRelativeLocation(-StemInLantern * Scale);
    CinematicLamp->RegisterComponent();
    // The adapted clip keeps the off-hand raise and Greystone's authored closed fingers.
    LampLiftDuration = Lift->GetPlayLength() * .40f;
    HeroMesh->PlayAnimation(Lift, false);
    HeroMesh->SetPlayRate(0.f);
    bRestoreLampLiftSword = bHideDrawnSword && Sword->IsVisible();
    if (bRestoreLampLiftSword) SetSwordVisible(false);
    bRestoreLampLiftBow = (bHideDrawnSword || bBowActive) && Bow->IsVisible();
    if (bRestoreLampLiftBow) Bow->SetVisibility(false);
    TickLampLift(0.f);
    return true;
}

void AAelorOpeningPawn::TickLampLift(float Elapsed)
{
    if (!CinematicLamp) return;
    const float Lift = FMath::SmoothStep(.28f, 1.55f, Elapsed);
    const float Lower = FMath::SmoothStep(2.45f, 3.80f, Elapsed);
    GetMesh()->SetPosition((Lift - Lower) * LampLiftDuration, false);

}

void AAelorOpeningPawn::EndLampLift()
{
    if (!CinematicLamp) return;
    CinematicLamp->DestroyComponent();
    CinematicLamp = nullptr;
    CinematicLampGrip->DestroyComponent();
    CinematicLampGrip = nullptr;
    if (bRestoreLampLiftSword)
    {
        bRestoreLampLiftSword = false;
        SetSwordVisible(true);
    }
    if (bRestoreLampLiftBow)
    {
        bRestoreLampLiftBow = false;
        Bow->SetVisibility(true);
    }
    if (auto* Anim = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim))
        GetMesh()->SetAnimInstanceClass(Anim);
}

bool AAelorOpeningController::FrameRekindle(AAelorMeadowBeacon& Beacon)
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
    return bFrameClear;
}

bool AAelorOpeningController::StartSlopeRekindle(AAelorMeadowBeacon& Beacon)
{
    if (!FrameRekindle(Beacon)) return false;
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    bSlopeLampShot = BeginMeadowCinematic(*Beacon.GetLevel(), 49.f);
    if (!bSlopeLampShot) return false;
    if (!Hero->BeginLampLift(true)) UE_LOG(LogTemp, Warning, TEXT("Aelor: CG05 lamp lift assets or socket unavailable"));
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG05 Slope rekindle started"));
    return true;
}

