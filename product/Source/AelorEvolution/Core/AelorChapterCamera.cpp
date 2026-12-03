#include "Chapters/Ch01_Village.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UI/AelorOpeningUI.h"

FVector UAelorOpeningSpringArm::BlendLocations(const FVector& Desired, const FVector& Hit, bool bBlocked, float DeltaTime)
{
    const FVector Origin = GetComponentLocation() + TargetOffset;
    const double FullDistance = FVector::Distance(Origin, Desired);
    if (FullDistance < UE_SMALL_NUMBER) return Desired;

    const float SafeFraction = bBlocked
        ? FMath::Clamp(static_cast<float>(FVector::Distance(Origin, Hit) / FullDistance), 0.f, 1.f) : 1.f;
    // Retract immediately on obstruction. Let the camera recover into the newly clear space gradually.
    ArmFraction = FMath::Min(SafeFraction, FMath::FInterpTo(ArmFraction, SafeFraction, DeltaTime, 9.f));
    const FVector Base = FMath::Lerp(Origin, Desired, ArmFraction);
    const float Close = 1.f - FMath::SmoothStep(55.f, 155.f, static_cast<float>(FullDistance * ArmFraction));
    CloseOffset = FMath::FInterpTo(CloseOffset, Close, DeltaTime, 16.f);
    if (CloseOffset < .01f) return Base;

    // Keep an elevated shoulder view when a stall or wall leaves very little boom travel.
    const FVector Side = FRotationMatrix(FRotator(0.f, GetTargetRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
    const FVector Shoulder = Base + (FVector(0, 0, 44) + Side * 58.) * CloseOffset;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorCloseCamera), false, GetOwner());
    FHitResult Clearance;
    if (GetWorld()->SweepSingleByChannel(Clearance, Base, Shoulder, FQuat::Identity, ProbeChannel,
        FCollisionShape::MakeSphere(ProbeSize), Query)) return Clearance.bStartPenetrating ? Base : FVector(Clearance.Location);
    return Shoulder;
}

namespace
{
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
    double Distance, double Height, FCollisionQueryParams Query, TConstArrayView<FVector> CastFocus)
{
    const FVector Forward = TowardCamera.GetSafeNormal2D();
    if (Forward.IsNearlyZero()) return false;
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
    const auto Clear = [&](const FVector& From, const FVector& To)
    {
        const auto Lens = FCollisionShape::MakeSphere(15.f);
        return !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Camera, Lens, Query) &&
            !GetWorld()->SweepTestByChannel(From, To, FQuat::Identity, ECC_Visibility, Lens, Query);
    };
    const APawn* Hero = GetPawn();
    const auto ClearShot = [&](const FVector& Position)
    {
        if (!Clear(Aim, Position)) return false;
        for (const FVector& Focus : CastFocus)
        {
            if (!Clear(Focus, Position)) return false;
            if (Hero && FMath::PointDistToSegmentSquared(Hero->GetActorLocation() + FVector(0, 0, 35),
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
    const auto AddCut = [this]()
    {
        RiversideArrivalViews.Emplace((MeadowCameraAim - MeadowCameraStart).Rotation(), MeadowCameraStart);
    };

    const FVector OrenFocus = Oren->GetActorLocation() + FVector(0, 0, 20);
    if (Frame(OrenFocus, 405., 56.)) AddCut();
    if (Core)
    {
        const FVector CoreFocus = Core->GetActorLocation();
        if (Frame(CoreFocus, 550., 160.)) AddCut();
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
            RiversideArrivalViews.Insert(FTransform((MeadowCameraAim - MeadowCameraStart).Rotation(),
                MeadowCameraStart), 0);
        }
    }
    if (RiversideArrivalViews.IsEmpty()) return false;
    const FTransform& OpeningView = RiversideArrivalViews[0];
    MeadowCameraStart = OpeningView.GetLocation();
    MeadowCameraAim = MeadowCameraStart + OpeningView.GetRotation().GetForwardVector();
    RiversideArrivalViewIndex = 0;
    bRiversideArrivalShot = BeginMeadowCinematic(*Oren->GetLevel(), 62.f);
    if (bRiversideArrivalShot && MeadowCinematicOverlay)
        MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorRiverside", "ArrivalReveal",
            "Follow the riverbank to the ruins. Oren is bound beside the corruption core."));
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
