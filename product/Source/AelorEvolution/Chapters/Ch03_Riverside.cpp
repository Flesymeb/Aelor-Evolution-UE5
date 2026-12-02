#include "Chapters/Ch03_Riverside.h"

#include "Components/CapsuleComponent.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"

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
    const bool bFromPillar = IsMeadow() && bMeadowRiversideTravel;
    if (bFromPillar) Diagnostic = State;
    if (!SpawnAt(Start, Diagnostic, Destination, nullptr)) return EArrivalResult::Rejected;

    LockOldMeadow();
    bMeadowRiversideTravel = bFromPillar;
    LockOldRiverside();
    Isha.Reset();
    Chest.Reset();
    RiversideLookout = Destination;
    ArrivalProgress = Diagnostic;
    bContinueRequested = false;
    return EArrivalResult::Ready;
}

void AAelorOpeningController::LockOldRiverside()
{
    RiversideLookout.Reset();
    bLookoutInspected = false;
}

void AAelorOpeningController::PresentRiversideArrival(bool bDirect)
{
    SetFeedback(LOCTEXT("LookoutArrival", "Follow the bank to the lookout. The old lamp is pulling toward the ruins."), 7.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside ready diagnostic_seed=%d direct=%d campaign_write=0 xp=%d"),
        !bMeadowRiversideTravel, bDirect, State.XP);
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
