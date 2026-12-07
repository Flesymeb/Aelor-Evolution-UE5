#include "Chapters/Ch01_Village.h"
#include "Chapters/RiversideRampage.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Core/ChapterArrivalAssets.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundWave.h"

namespace
{
constexpr float ScoreFadeIn = .65f;
constexpr float ScoreFadeOut = .8f;

void ReleaseScoreComponent(TObjectPtr<UAudioComponent>& Component)
{
    if (IsValid(Component))
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter score release id=%u cue=%s time=%.3f"),
            Component->GetUniqueID(), *GetNameSafe(Component->Sound),
            Component->GetWorld() ? Component->GetWorld()->GetTimeSeconds() : 0.);
        Component->Stop();
        Component->DestroyComponent();
    }
    Component = nullptr;
}
}

void AAelorOpeningController::StopMeadowScore()
{
    ReleaseScoreComponent(MeadowMusic);
    ReleaseScoreComponent(FadingMeadowMusic);
    MeadowScoreFadeDeadline = 0.;
    RiversideScoreRetreatSince = -1.;
    MeadowScore = EMeadowScore::Silent;
}

void AAelorOpeningController::UpdateMeadowScore()
{
    // A cinematic tick can begin travel before this update runs.
    if (Mode != EMode::Playing) return;

    const APawn* Hero = GetPawn();
    if (!IsLocalController() || (!IsMeadow() && !IsRiverside()) || !Hero || State.CurrentHealth <= 0.f)
    {
        if (MeadowScore != EMeadowScore::Silent) StopMeadowScore();
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    if (IsValid(FadingMeadowMusic) && (Now >= MeadowScoreFadeDeadline ||
        FadingMeadowMusic->GetPlayState() == EAudioComponentPlayState::Stopped))
        ReleaseScoreComponent(FadingMeadowMusic);

    EMeadowScore Desired = EMeadowScore::Exploration;
    if (IsMeadow())
    {
        const int32 RouteIndex = MeadowRouteIndex();
        const auto* Boss = RouteIndex > 0 && MeadowEncounters.IsValidIndex(RouteIndex)
            ? Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[RouteIndex].Enemy.Get()) : nullptr;
        const auto* Reveal = MeadowBossRevealSubject.Get();
        const auto* Subject = Reveal ? Reveal : Boss;
        if (bMeadowArrivalShot)
            Desired = EMeadowScore::Silent;
        else if (Subject && !Subject->IsDefeated())
        {
            const EMeadowScore BossScore = Subject->IsGuardian() ? EMeadowScore::Guardian : EMeadowScore::Captain;
            // Keep the score steady around the HUD threshold, then release on retreat.
            constexpr double ScoreExitRadius = 1550.;
            const bool bRetainScore = MeadowScore == BossScore && Subject->IsReady() &&
                FVector::DistSquared2D(Hero->GetActorLocation(), Subject->GetActorLocation()) <=
                    FMath::Square(ScoreExitRadius);
            if (Reveal || ActiveMeadowBoss() == Subject || bRetainScore) Desired = BossScore;
        }
    }
    else if (bRiversideArrivalShot)
        Desired = EMeadowScore::Silent;
    else
    {
        Desired = EMeadowScore::RiversideExploration;
        const bool bBossPresent = RiversideBoss.IsValid() && !bRiversideRampageDefeated;
        if (bBossPresent && (bRiversideScene || ActiveRiversideBoss()))
        {
            Desired = EMeadowScore::Rampage;
            RiversideScoreRetreatSince = -1.;
        }
        else if (bBossPresent && bRiversideBossRevealed && MeadowScore == EMeadowScore::Rampage)
        {
            // A dodge can cross the combat leash for a few frames. Give the music
            // its own exit margin and require a sustained retreat before fading.
            constexpr double ScoreExitRadius = AAelorRiversideRampage::Leash + 250.;
            constexpr double ScoreRetreatSeconds = 2.;
            const bool bOutsideArena = FVector::DistSquared2D(Hero->GetActorLocation(), RiversideArenaCenter) >
                FMath::Square(ScoreExitRadius);
            if (!bOutsideArena)
                RiversideScoreRetreatSince = -1.;
            else if (RiversideScoreRetreatSince < 0.)
                RiversideScoreRetreatSince = Now;
            if (RiversideScoreRetreatSince < 0. || Now - RiversideScoreRetreatSince < ScoreRetreatSeconds)
                Desired = EMeadowScore::Rampage;
        }
        else
            RiversideScoreRetreatSince = -1.;
    }

    const float Volume = Desired == EMeadowScore::Guardian ? .19f :
        (Desired == EMeadowScore::Exploration ? .29f : .24f);
    if (Desired == MeadowScore)
    {
        if (IsValid(MeadowMusic) && MeadowMusic->GetPlayState() == EAudioComponentPlayState::Stopped)
            MeadowMusic->FadeIn(ScoreFadeIn, Volume);
        return;
    }
    if (Desired == EMeadowScore::Silent)
    {
        StopMeadowScore();
        return;
    }

    ReleaseScoreComponent(FadingMeadowMusic);
    FadingMeadowMusic = MeadowMusic;
    if (IsValid(FadingMeadowMusic))
    {
        FadingMeadowMusic->FadeOut(ScoreFadeOut, 0.f);
        MeadowScoreFadeDeadline = Now + ScoreFadeOut;
    }
    MeadowMusic = nullptr;
    MeadowScore = Desired;

    const TCHAR* Path = TEXT("/Game/Evolution/Audio/Meadow/S_LongRoadAhead.S_LongRoadAhead");
    if (Desired == EMeadowScore::Captain)
        Path = TEXT("/Game/Assets/Sounds/Music/Dungeons_EndBossBattle.Dungeons_EndBossBattle");
    else if (Desired == EMeadowScore::Guardian)
        Path = TEXT("/Game/Evolution/Audio/Meadow/S_TheDescent.S_TheDescent");
    else if (Desired == EMeadowScore::RiversideExploration)
        Path = AelorArrivalAssets::RiversideExplorationScore;
    else if (Desired == EMeadowScore::Rampage)
        Path = AelorArrivalAssets::RiversideBossScore;
    if (auto* Track = LoadObject<USoundWave>(nullptr, Path))
    {
        MeadowMusic = UGameplayStatics::CreateSound2D(this, Track, 1.f, 1.f, 0.f, nullptr, false, false);
        if (IsValid(MeadowMusic))
        {
            MeadowMusic->SoundClassOverride = LoadObject<USoundClass>(nullptr,
                TEXT("/Game/CommonUI/Settings/Sound/Music.Music"));
            MeadowMusic->SetUISound(false);
            MeadowMusic->FadeIn(ScoreFadeIn, Volume);
            UE_LOG(LogTemp, Display, TEXT("Aelor: chapter score start id=%u cue=%s time=%.3f"),
                MeadowMusic->GetUniqueID(), *GetNameSafe(Track), Now);
        }
    }
}
