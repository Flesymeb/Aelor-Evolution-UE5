#include "Chapters/Ch01_Village.h"
#include "Chapters/StoneBridgeCaptain.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundWave.h"

void AAelorOpeningController::StopMeadowScore()
{
    if (IsValid(MeadowMusic)) MeadowMusic->DestroyComponent();
    if (IsValid(FadingMeadowMusic)) FadingMeadowMusic->DestroyComponent();
    MeadowMusic = FadingMeadowMusic = nullptr;
    MeadowScore = EMeadowScore::Silent;
}

void AAelorOpeningController::UpdateMeadowScore()
{
    if (!IsLocalController() || !IsMeadow() || !GetPawn() || State.CurrentHealth <= 0.f)
    {
        if (MeadowScore != EMeadowScore::Silent) StopMeadowScore();
        return;
    }

    if (IsValid(FadingMeadowMusic) && FadingMeadowMusic->GetPlayState() == EAudioComponentPlayState::Stopped)
    {
        FadingMeadowMusic->DestroyComponent();
        FadingMeadowMusic = nullptr;
    }
    const auto* ActiveCaptain = MeadowRouteIndex() == 1
        ? Cast<AAelorStoneBridgeCaptain>(ActiveMeadowBoss()) : nullptr;
    const auto* Reveal = MeadowBossRevealSubject.Get();
    const bool bCaptainReveal = Reveal && !Reveal->IsGuardian();

    // Give the active cue a wider exit radius than the HUD's entry radius.
    // Crossing the HUD boundary while retreating should not restart playback.
    constexpr double CaptainScoreExitRadius = 1550.;
    const auto* RouteCaptain = MeadowRouteIndex() == 1 && MeadowEncounters.IsValidIndex(1)
        ? Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[1].Enemy.Get()) : nullptr;
    const bool bContinueCaptain = MeadowScore == EMeadowScore::Captain && RouteCaptain &&
        RouteCaptain->IsReady() && !RouteCaptain->IsDefeated() &&
        FVector::DistSquared2D(GetPawn()->GetActorLocation(), RouteCaptain->GetActorLocation()) <=
            FMath::Square(CaptainScoreExitRadius);
    const EMeadowScore Desired = bMeadowArrivalShot ? EMeadowScore::Silent :
        (ActiveCaptain || bCaptainReveal || bContinueCaptain) ? EMeadowScore::Captain : EMeadowScore::Exploration;
    if (Desired == MeadowScore)
    {
        if (IsValid(MeadowMusic) && MeadowMusic->GetPlayState() == EAudioComponentPlayState::Stopped)
            MeadowMusic->FadeIn(.65f, Desired == EMeadowScore::Captain ? .24f : .29f);
        return;
    }
    if (Desired == EMeadowScore::Silent)
    {
        StopMeadowScore();
        return;
    }

    if (IsValid(FadingMeadowMusic)) FadingMeadowMusic->DestroyComponent();
    FadingMeadowMusic = MeadowMusic;
    if (IsValid(FadingMeadowMusic)) FadingMeadowMusic->FadeOut(.8f, 0.f);
    MeadowMusic = nullptr;
    MeadowScore = Desired;

    const bool bBattle = Desired == EMeadowScore::Captain;
    const TCHAR* Path = bBattle
        ? TEXT("/Game/Assets/Sounds/Music/Dungeons_EndBossBattle.Dungeons_EndBossBattle")
        : TEXT("/Game/Evolution/Audio/Meadow/S_LongRoadAhead.S_LongRoadAhead");
    auto* Track = LoadObject<USoundWave>(nullptr, Path);
    if (Track)
    {
        MeadowMusic = UGameplayStatics::CreateSound2D(this, Track, 1.f, 1.f, 0.f, nullptr, false, false);
        if (IsValid(MeadowMusic))
        {
            MeadowMusic->SoundClassOverride = LoadObject<USoundClass>(nullptr,
                TEXT("/Game/CommonUI/Settings/Sound/Music.Music"));
            MeadowMusic->SetUISound(false);
            MeadowMusic->FadeIn(.65f, bBattle ? .24f : .29f);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow score %s component=%d time=%.3f"),
        bBattle ? TEXT("Captain") : TEXT("exploration"), IsValid(MeadowMusic), GetWorld()->GetTimeSeconds());
}
