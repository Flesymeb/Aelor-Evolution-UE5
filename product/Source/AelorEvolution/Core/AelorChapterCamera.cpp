#include "Chapters/Ch01_Village.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/World.h"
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
    ApplyMeadowCameraSettings(*Camera->GetCameraComponent());
    auto* Lens = Camera->GetCameraComponent();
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

void AAelorOpeningController::StartPillarCrossing(AAelorOpeningLandmark& Target)
{
    bMeadowRiversideTravel = true;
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
