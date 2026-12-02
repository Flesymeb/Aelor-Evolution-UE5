#include "Chapters/Ch01_Village.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UI/AelorOpeningUI.h"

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
        Settings.bOverride_AutoExposureBias = true;
        // A live return inherits the bright Riverside exposure. A title
        // resume opens a fresh Village view and uses the map's normal grade.
        Settings.AutoExposureBias = bContinueRequested ? 0.f : -9.f;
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
    const auto* Arrival = RiversideArrival.Get();
    const auto* Lookout = RiversideLookout.Get();
    if (!Oren || !Arrival || !Lookout) return false;

    FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideArrivalReveal), false, GetPawn());
    Query.AddIgnoredActor(Oren);
    if (auto* Core = RiversideCore.Get()) Query.AddIgnoredActor(Core);
    if (auto* Bindings = RiversideBindings.Get()) Query.AddIgnoredActor(Bindings);
    const FVector Aim = Oren->GetActorLocation() + FVector(0, 0, 36);
    if (!FrameChapterSubject(Aim, Lookout->GetActorLocation() - Aim, 540., 85., Query))
        return false;
    bRiversideArrivalShot = BeginMeadowCinematic(*Oren->GetLevel(), 62.f);
    if (bRiversideArrivalShot && MeadowCinematicOverlay)
        MeadowCinematicOverlay->SetCaption(NSLOCTEXT("AelorRiverside", "ArrivalReveal",
            "Beyond the river, Oren is held beside the rift."));
    UE_LOG(LogTemp, Display, TEXT("Aelor: CG06 Riverside reveal started=%d subject=%s"),
        bRiversideArrivalShot, *Oren->GetName());
    return bRiversideArrivalShot;
}

void AAelorOpeningController::StartPillarCrossing(AAelorOpeningLandmark& Target)
{
    bMeadowRiversideTravel = true;
    bShowRiversideArrivalReveal = false;
    Director()->PrefetchRiverside();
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
