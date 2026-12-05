#include "Chapters/Ch01_Village.h"
#include "Chapters/RiversideRampage.h"
#include "Chapters/StoneBridgeCaptain.h"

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
    MeadowScore = EMeadowScore::Silent;
}

void AAelorOpeningController::UpdateMeadowScore()
{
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
        const auto* Captain = MeadowRouteIndex() == 1 && MeadowEncounters.IsValidIndex(1)
            ? Cast<AAelorStoneBridgeCaptain>(MeadowEncounters[1].Enemy.Get()) : nullptr;
        const auto* Reveal = MeadowBossRevealSubject.Get();
        const bool bCaptainReveal = Reveal && !Reveal->IsGuardian() && !Reveal->IsDefeated();

        // Avoid restarting the cue as the player crosses the HUD boundary.
        constexpr double CaptainScoreExitRadius = 1550.;
        const bool bContinueCaptain = MeadowScore == EMeadowScore::Captain && Captain &&
            Captain->IsReady() && !Captain->IsDefeated() &&
            FVector::DistSquared2D(Hero->GetActorLocation(), Captain->GetActorLocation()) <=
                FMath::Square(CaptainScoreExitRadius);
        if (bMeadowArrivalShot) Desired = EMeadowScore::Silent;
        else if ((Captain && ActiveMeadowBoss() == Captain) || bCaptainReveal || bContinueCaptain)
            Desired = EMeadowScore::Captain;
    }
    else if (bRiversideArrivalShot)
        Desired = EMeadowScore::Silent;
    else if (!bRiversideRampageDefeated && (bRiversideScene || ActiveRiversideBoss() ||
        (MeadowScore == EMeadowScore::Rampage && bRiversideBossRevealed &&
         FVector::DistSquared2D(Hero->GetActorLocation(), RiversideArenaCenter) <=
             FMath::Square(AAelorRiversideRampage::Leash))))
        Desired = EMeadowScore::Rampage;

    const float Volume = Desired == EMeadowScore::Exploration ? .29f : .24f;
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
    else if (Desired == EMeadowScore::Rampage)
        Path = TEXT("/Game/Assets/Sounds/Music/Ice_BossBattle01.Ice_BossBattle01");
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
