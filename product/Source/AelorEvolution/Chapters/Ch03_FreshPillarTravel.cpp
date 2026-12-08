#include "Chapters/Ch01_Village.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if !UE_BUILD_SHIPPING
namespace
{
TAutoConsoleVariable<int32> FreshPillarTrial(TEXT("HoH.PillarFreshWorld"), 0,
    TEXT("Opt-in development trial for an earned Pillar crossing through a fresh shell world."));
}
#endif

void AAelorOpeningController::TravelFromPillar(bool bReveal)
{
#if !UE_BUILD_SHIPPING
    const bool bTrial = FreshPillarTrial.GetValueOnGameThread() != 0 ||
        FParse::Param(FCommandLine::Get(), TEXT("AelorPillarFreshWorld"));
    if (bTrial && IsMeadow() && bMeadowRiversideTravel && !bMeadowEntrySeeded && HasRiversideBeaconHistory(MeadowLit))
    {
        using Chapters = UChapterDirectorSubsystem;
        int32 Slot;
        FOpeningState Checkpoint;
        const UAelorOpeningSave* Source = ReadCampaignJournal(Slot, Checkpoint);
        if (!Source || Source->ChapterId != Chapters::MeadowId ||
            !Source->bMeadowCampaignEligible || !HasRiversideBeaconHistory(Source->LitBeaconIds))
        {
            ShowArrivalFailure();
            return;
        }

        auto* Intent = NewObject<UAelorOpeningSave>(Director());
        Intent->Progress = State;
        Intent->LitBeaconIds = MeadowLit;
        Intent->DefeatedIds = MeadowDefeated;
        Intent->MeadowRewardClaims = MeadowClaimed;
        const double SettledAt = PillarCrossingSettledAt > 0. ? PillarCrossingSettledAt : FPlatformTime::Seconds();
        if (!Director()->QueueFreshPillarWorld(*GetWorld(), *Intent, SettledAt, bReveal))
        {
            ShowArrivalFailure();
            return;
        }
        BeginArrival(Chapters::RiversideId, SettledAt, false);
        UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/L_Frontend")), true, TEXT("AelorPillarFreshWorld"));
        return;
    }
#endif
    bShowRiversideArrivalReveal = bReveal;
    if (!Director()->StreamToChapter(this, UChapterDirectorSubsystem::RiversideId)) ShowArrivalFailure();
}

bool AAelorOpeningController::ResumeFreshPillarWorld()
{
    // The URL option alone grants nothing. It must match an in-memory intent.
    const UAelorOpeningSave* Intent = Director()->TakeFreshPillarWorld(
        *GetWorld(), PillarCrossingSettledAt, bShowRiversideArrivalReveal);
    if (!Intent) return false;

    State = Intent->Progress;
    MeadowLit = Intent->LitBeaconIds;
    MeadowDefeated = Intent->DefeatedIds;
    MeadowClaimed = Intent->MeadowRewardClaims;
    bMeadowEntrySeeded = false;
    bMeadowRiversideTravel = true;
    bFreshPillarArrival = true;
    if (!Director()->StreamToChapter(this, UChapterDirectorSubsystem::RiversideId)) ShowArrivalFailure();
    return true;
}

void AAelorOpeningController::RecoverFreshPillarMeadow()
{
    using Chapters = UChapterDirectorSubsystem;
    UE_LOG(LogTemp, Warning, TEXT("Aelor: fresh Pillar arrival failed; requesting committed Meadow recovery"));
    bFreshPillarRollback = true;
    bContinueRequested = true;
    if (Director()->StreamToChapter(this, Chapters::MeadowId)) return;
    bFreshPillarRollback = false;
    ShowArrivalFailure();
}
