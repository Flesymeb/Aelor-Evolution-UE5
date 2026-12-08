#include "Chapters/Ch01_Village.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "AelorManualCheckpoint"

namespace
{
const FString ManualSlots[] = {TEXT("Aelor_Campaign_Manual_A"), TEXT("Aelor_Campaign_Manual_B")};
const FName FrontendMap(TEXT("/Game/Maps/L_Frontend"));

FText AnchorLabel(FName Anchor)
{
    if (Anchor == TEXT("Ch01_SwordCheckpoint")) return LOCTEXT("Sword", "Supply Chest");
    if (Anchor == TEXT("Ch01_OutpostCheckpoint")) return LOCTEXT("Outpost", "Abandoned Outpost");
    if (Anchor == TEXT("Ch01_Homecoming")) return LOCTEXT("Reunion", "Village Gate");
    if (Anchor == TEXT("Meadow_Beacon01_Checkpoint")) return LOCTEXT("Slope", "Slope Beacon");
    if (Anchor == TEXT("Meadow_StoneBridgeCheckpoint")) return LOCTEXT("Bridge", "Stone Bridge Beacon");
    if (Anchor == TEXT("Meadow_RuinsCheckpoint")) return LOCTEXT("Ruins", "Ruins Beacon");
    if (Anchor == TEXT("Meadow_RuinsApproach")) return LOCTEXT("Forest", "Ruins Approach");
    if (Anchor == UChapterDirectorSubsystem::MeadowId) return LOCTEXT("Road", "Meadow Road");
    return LOCTEXT("RiversideBank", "Riverside Landing");
}
}

UAelorOpeningSave* AAelorOpeningController::MakeVillageCheckpoint() const
{
    if (State.Ending == EAelorEnding::Complete && RunCheckpoint &&
        RunCheckpoint->CheckpointId == TEXT("Ch01_Homecoming"))
    {
        auto* Snapshot = DuplicateObject<UAelorOpeningSave>(RunCheckpoint.Get(), GetTransientPackage());
        Snapshot->Progress = State;
        return Snapshot;
    }
    auto* Save = NewObject<UAelorOpeningSave>();
    Save->Version = UAelorOpeningSave::CurrentVersion;
    Save->ChapterId = UChapterDirectorSubsystem::VillageId;
    Save->CheckpointId = State.OutpostDefeats.IsEmpty() ? TEXT("Ch01_SwordCheckpoint") : TEXT("Ch01_OutpostCheckpoint");
    Save->Progress = State;
    return Save;
}

const UAelorOpeningSave* AAelorOpeningController::PendingCampaignArrival(FOpeningState& Out) const
{
    const auto* Save = ArrivalCheckpoint.Get();
    return Save && DecodeCampaignCheckpoint(*Save, Out) ? Save : nullptr;
}

const UAelorOpeningSave* AAelorOpeningController::ReadManualJournal(
    int32& Slot, FOpeningState& Out, bool& bRejected, FName* RecoveryAnchor) const
{
    Slot = INDEX_NONE;
    bRejected = false;
    const UAelorOpeningSave* Latest = nullptr;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(ManualSlots); ++Index)
    {
        const FString& Name = ManualSlots[Index];
        if (!UGameplayStatics::DoesSaveGameExist(Name, 0)) continue;
        const auto* Save = ReadOpeningSaveSlot(Name);
        FOpeningState Decoded;
        FName ResolvedAnchor;
        if (!Save || Save->Version != UAelorOpeningSave::CurrentVersion || Save->CampaignGeneration <= 0 ||
            Save->ManualSavedAt.GetTicks() <= 0 || Save->ManualSavedAt > FDateTime::MaxValue() ||
            !DecodeCampaignCheckpoint(*Save, Decoded, &ResolvedAnchor))
        {
            bRejected = true;
            continue;
        }
        if (Latest && Latest->CampaignGeneration >= Save->CampaignGeneration) continue;
        Latest = Save;
        Slot = Index;
        if (RecoveryAnchor) *RecoveryAnchor = ResolvedAnchor;
        Out = MoveTemp(Decoded);
    }
    return Latest;
}

FText AAelorOpeningController::DescribeManualCheckpoint(int64& Generation) const
{
    int32 Slot;
    FOpeningState Progress;
    bool bRejected = false;
    FName RecoveryAnchor;
    const auto* Save = ReadManualJournal(Slot, Progress, bRejected, &RecoveryAnchor);
    Generation = Save ? Save->CampaignGeneration : 0;
    if (!Save) return bRejected
        ? LOCTEXT("Unreadable", "The manual checkpoint is damaged or incompatible. Auto Continue is still available if you have an autosave.")
        : LOCTEXT("Empty", "No manual checkpoint yet.");

    const FText Chapter = Save->ChapterId == UChapterDirectorSubsystem::MeadowId ? LOCTEXT("Meadow", "Meadow")
        : Save->ChapterId == UChapterDirectorSubsystem::RiversideId ? LOCTEXT("Riverside", "Riverside")
        : LOCTEXT("Village", "Village");
    const FText Stamp = FText::AsDateTime(Save->ManualSavedAt, EDateTimeStyle::Medium, EDateTimeStyle::Short, TEXT("Etc/UTC"));
    const FText Description = FText::Format(LOCTEXT("SlotDetails", "{0} · {1}\n{2} UTC"),
        Chapter, AnchorLabel(RecoveryAnchor), Stamp);
    return bRejected ? FText::Format(LOCTEXT("Fallback", "{0}\nRecovered the last readable manual checkpoint."), Description)
        : Description;
}

FText AAelorOpeningController::ManualSaveBlockReason() const
{
    if (Mode != EMode::Paused || Director()->IsPending())
        return LOCTEXT("Travel", "Manual checkpoints are unavailable during travel.");
    if (bArrivalDiagnostic || (IsMeadow() && bMeadowEntrySeeded) || (IsRiverside() && !bRiversideCampaign))
        return LOCTEXT("Diagnostic", "Manual checkpoints are only available in the campaign.");
    if (bVillageRaidShot || bVillageCommissionShot || bFirstSwordDrawShot || bFirstSwordDrawQueued ||
        bVillageReunionShot || bMeadowCinematic || bRiversideScene || bRiversideRescueScene)
        return LOCTEXT("Scene", "Manual checkpoints are unavailable during a scene.");
    if (!CanChangePackStacks(true))
        return LOCTEXT("Safe", "Manual checkpoints are available only when safe and out of combat.");
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId && State.Step != EOpeningStep::Checkpoint)
        return LOCTEXT("First", "Reach the first sword checkpoint to save here.");
    return FText::GetEmpty();
}

FText AAelorOpeningController::SaveManualCheckpoint(int64 ExpectedGeneration)
{
    if (const FText Blocked = ManualSaveBlockReason(); !Blocked.IsEmpty()) return Blocked;
    int32 LatestSlot;
    FOpeningState Decoded;
    bool bRejected;
    const auto* Latest = ReadManualJournal(LatestSlot, Decoded, bRejected);
    const int64 Generation = Latest ? Latest->CampaignGeneration : 0;
    if (Generation != ExpectedGeneration || Generation == MAX_int64)
        return LOCTEXT("SaveChanged", "The slot changed. Review it before saving again.");

    auto* Save = IsMeadow() ? MakeMeadowCheckpoint() : IsRiverside() ? MakeRiversideCheckpoint() : MakeVillageCheckpoint();
    if (!DecodeCampaignCheckpoint(*Save, Decoded))
        return LOCTEXT("InvalidProgress", "This progress could not be saved. Your previous checkpoint is unchanged.");
    Save->CampaignGeneration = Generation + 1;
    Save->ManualSavedAt = FDateTime::UtcNow();
    const FString& Target = ManualSlots[LatestSlot == 0 ? 1 : 0];
    TArray<uint8> Data, ReadBack;
    if (!UGameplayStatics::SaveGameToMemory(Save, Data) ||
        !UGameplayStatics::SaveDataToSlot(Data, Target, 0) ||
        !UGameplayStatics::LoadDataFromSlot(ReadBack, Target, 0) || ReadBack != Data)
        return LOCTEXT("WriteFailed", "Manual checkpoint could not be written. Your last readable checkpoint is unchanged.");

    RunCheckpoint = Save;
    if (IsMeadow()) bMeadowCheckpointWritten = bMeadowRunHasCheckpoint = true;
    else if (IsRiverside()) RiversideRecoveryState = State;
    else if (State.Ending == EAelorEnding::None)
    {
        VillageRetryProgress = State;
        bVillageRetrySaved = bCheckpointWritten = true;
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: manual checkpoint saved generation=%lld chapter=%s anchor=%s xp=%d"),
        static_cast<long long>(Save->CampaignGeneration), *Save->ChapterId.ToString(), *Save->CheckpointId.ToString(), State.XP);
    return LOCTEXT("Saved", "Manual checkpoint saved.");
}

FText AAelorOpeningController::LoadManualCheckpoint(int64 ExpectedGeneration)
{
    if (Mode != EMode::Title)
        if (const FText Blocked = ManualSaveBlockReason(); !Blocked.IsEmpty()) return Blocked;
    if (Director()->IsPending()) return LOCTEXT("Travel", "Manual checkpoints are unavailable during travel.");
    int32 Slot;
    FOpeningState Progress;
    bool bRejected = false;
    const auto* Save = ReadManualJournal(Slot, Progress, bRejected);
    if (!Save || Save->CampaignGeneration != ExpectedGeneration)
        return LOCTEXT("LoadChanged", "The manual checkpoint changed or could not be read. Auto Continue is unaffected.");
    if (Mode == EMode::Title)
    {
        BeginManualResume(*Save, MoveTemp(Progress));
        return FText::GetEmpty();
    }
    // Pause can load the same chapter. Reopen the streaming shell so that the
    // destination uses the canonical arrival path without duplicate actors.
    if (!Director()->QueueManualLoad(*GetWorld(), *Save))
        return LOCTEXT("LoadUnavailable", "The manual checkpoint could not open. Try again from the title screen.");
    ArrivalChapter = Save->ChapterId;
    Mode = EMode::Loading;
    SetPause(false);
    OpenMenu();
    UGameplayStatics::OpenLevel(this, FrontendMap, true, TEXT("AelorManualLoad"));
    return FText::GetEmpty();
}

void AAelorOpeningController::BeginManualResume(const UAelorOpeningSave& Save, FOpeningState Progress)
{
    ArrivalCheckpoint = &Save;
    ArrivalProgress = MoveTemp(Progress);
    bContinueRequested = true;
    UE_LOG(LogTemp, Display, TEXT("Aelor: manual checkpoint load generation=%lld chapter=%s anchor=%s xp=%d"),
        static_cast<long long>(Save.CampaignGeneration), *Save.ChapterId.ToString(), *Save.CheckpointId.ToString(), ArrivalProgress.XP);
    if (!Director()->StreamToChapter(this, Save.ChapterId)) ShowArrivalFailure();
}

bool UChapterDirectorSubsystem::QueueManualLoad(UWorld& World, const UAelorOpeningSave& Snapshot)
{
    if (ManualLoadIntent || IsPending() || !FPackageName::DoesPackageExist(FrontendMap.ToString())) return false;
    ManualLoadIntent = &Snapshot;
    ManualSourceWorldId = World.GetUniqueID();
    return true;
}

const UAelorOpeningSave* UChapterDirectorSubsystem::TakeManualLoad(UWorld& World)
{
    if (ManualSourceWorldId == World.GetUniqueID() || !World.URL.HasOption(TEXT("AelorManualLoad"))) return nullptr;
    const auto* Intent = ManualLoadIntent.Get();
    ManualLoadIntent = nullptr;
    return Intent;
}

#undef LOCTEXT_NAMESPACE
