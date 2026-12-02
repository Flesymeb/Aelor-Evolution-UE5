#include "Chapters/Ch03_Riverside.h"

#include "Components/CapsuleComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "AelorRiverside"

namespace
{
const FName LookoutTag(TEXT("Riverside_Lookout"));
}

AAelorRiversideLookout::AAelorRiversideLookout()
{
    Kind = EOpeningLandmark::RiversideLookout;
    Solid->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Solid->SetCanEverAffectNavigation(false);
}

bool AAelorOpeningController::IsRiverside() const
{
    return ActiveChapter == UChapterDirectorSubsystem::RiversideId;
}

AAelorOpeningController::EArrivalResult AAelorOpeningController::PrepareRiverside(
    ULevel* Level, const APlayerStart& Start)
{
    AAelorRiversideLookout* Destination = nullptr;
    for (AActor* Actor : Level->Actors)
        if (auto* Lookout = Cast<AAelorRiversideLookout>(Actor); IsValid(Lookout) && Lookout->ActorHasTag(LookoutTag))
        {
            if (Destination) return EArrivalResult::Rejected;
            Destination = Lookout;
        }
    if (!Destination || FVector::Dist2D(Start.GetActorLocation(), Destination->GetActorLocation()) < 200.)
        return EArrivalResult::Rejected;

    // Destination support must belong to this authored level, not a still-active source.
    FHitResult Floor;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RiversideArrival), false, GetPawn());
    Query.AddIgnoredActor(Destination);
    const FVector Anchor = Start.GetActorLocation();
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Anchor - FVector(0, 0, 45),
        Anchor - FVector(0, 0, 155), ECC_Visibility, Query) || !Floor.GetActor() ||
        Floor.GetActor()->GetLevel() != Level)
        return EArrivalResult::Rejected;

    FOpeningState Diagnostic;
    Diagnostic.Step = EOpeningStep::Checkpoint;
    Diagnostic.Inventory = FAelorInventory::DiagnosticKit();
    const bool bFromPillar = IsMeadow() && bMeadowRiversideTravel && HasRiversideBeaconHistory(MeadowLit);
    const bool bFromContinue = bContinueRequested;
    TSet<FName> Lit, Defeated, Claimed;
    if (bFromPillar)
    {
        Diagnostic = State;
        Lit = MeadowLit;
        Defeated = MeadowDefeated;
        Claimed = MeadowClaimed;
    }
    else if (bFromContinue)
    {
        int32 Slot;
        const auto* Save = ReadCampaignJournal(Slot, Diagnostic);
        if (!Save || Save->ChapterId != UChapterDirectorSubsystem::RiversideId)
            return EArrivalResult::Rejected;
        Lit = Save->LitBeaconIds;
        Defeated = Save->DefeatedIds;
        Claimed = Save->MeadowRewardClaims;
    }
    if (!SpawnAt(Start, Diagnostic, Destination, nullptr)) return EArrivalResult::Rejected;

    LockOldMeadow();
    LockOldRiverside();
    bRiversideCampaign = bFromPillar || bFromContinue;
    RiversideMeadowLit = MoveTemp(Lit);
    RiversideMeadowDefeated = MoveTemp(Defeated);
    RiversideMeadowClaimed = MoveTemp(Claimed);
    Isha.Reset();
    Chest.Reset();
    RiversideLookout = Destination;
    ArrivalProgress = Diagnostic;
    return EArrivalResult::Ready;
}

void AAelorOpeningController::LockOldRiverside()
{
    RiversideLookout.Reset();
    bLookoutInspected = false;
    bRiversideCampaign = bRiversideSavePending = false;
    RiversideMeadowLit.Reset();
    RiversideMeadowDefeated.Reset();
    RiversideMeadowClaimed.Reset();
}

void AAelorOpeningController::PresentRiversideArrival(bool bDirect)
{
    if (bRiversideCampaign && !bContinueRequested)
        bRiversideSavePending = !SaveRiversideProgress();
    if (bRiversideSavePending)
        SetFeedback(LOCTEXT("ArrivalSaveRetry", "Checkpoint unavailable. Press E to retry."), 0.f);
    else
        SetFeedback(LOCTEXT("LookoutArrival", "Follow the bank to the lookout. The old lamp is pulling toward the ruins."), 7.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside ready diagnostic_seed=%d direct=%d campaign_saved=%d xp=%d"),
        !bRiversideCampaign, bDirect, bRiversideCampaign && !bRiversideSavePending, State.XP);
}

bool AAelorOpeningController::SaveRiversideProgress()
{
    if (!IsRiverside() || !IsPlaying() || !bRiversideCampaign) return false;
    auto* Save = CastChecked<UAelorOpeningSave>(UGameplayStatics::CreateSaveGameObject(UAelorOpeningSave::StaticClass()));
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::RiversideId;
    Save->CheckpointId = UChapterDirectorSubsystem::RiversideId;
    Save->Progress = State;
    Save->DefeatedIds = RiversideMeadowDefeated;
    Save->LitBeaconIds = RiversideMeadowLit;
    Save->MeadowRewardClaims = RiversideMeadowClaimed;
    return WriteCampaignJournal(*Save);
}

void AAelorOpeningController::InspectRiversideLookout()
{
    if (bLookoutInspected) return;
    bLookoutInspected = true;
    UpdateFocus();
    SetFeedback(LOCTEXT("RiversideClue", "Oren's lampmark points to the ruins across the river. The pulse beneath them is the corrupted core."), 13.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside lookout surveyed campaign_write=0 reward=0"));
}

#undef LOCTEXT_NAMESPACE
