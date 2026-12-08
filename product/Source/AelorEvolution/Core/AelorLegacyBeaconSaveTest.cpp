#if WITH_DEV_AUTOMATION_TESTS

#include "Chapters/Ch01_Village.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorLegacyBeaconSaveTest, "Aelor.Save.LegacyBeaconHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorLegacyBeaconSaveTest::RunTest(const FString&)
{
    const FName Slope(TEXT("Meadow_Beacon01"));
    const FName Bridge(TEXT("Meadow_StoneBridgeBeacon"));
    const FName Ruins(TEXT("Meadow_RuinsBeacon"));
    const FName CaptainReward(TEXT("Meadow_CaptainReward"));
    const FName GuardianReward(TEXT("Meadow_GuardianReward"));
    auto* Save = NewObject<UAelorOpeningSave>();
    Save->Version = 11;
    Save->ChapterId = UChapterDirectorSubsystem::MeadowId;
    Save->CampaignGeneration = 42;
    Save->bMeadowCampaignEligible = true;
    Save->Progress.Step = EOpeningStep::Checkpoint;
    Save->Progress.XP = 34400;
    Save->Progress.RecalculateProgression();
    Save->Progress.Inventory = FAelorInventory::DiagnosticKit();
    // Give the serialized fixtures earned Village access so the same
    // campaign decoder used by Manual can authenticate the entire record.
    TestTrue(TEXT("Starter bow earned"), Save->Progress.Inventory.TryClaimBowChest());
    Save->Progress.bBowChestOpened = Save->Progress.bBowChestClaimed = true;
    Save->Progress.bRidgeGuardDefeated = Save->Progress.bVillagePortalRestored = true;
    for (const FName Guard : {FName(TEXT("Village_Outpost_Watch")), FName(TEXT("Village_Outpost_Reaver"))})
        Save->Progress.OutpostDefeats.Add(Guard, FVector::ZeroVector);
    Save->Progress.bTwoGuardOutpost = true;
    TestTrue(TEXT("Previously earned Captain Bow"), Save->Progress.Inventory.TryAdd(FAelorInventory::CaptainBow, 1));
    Save->CheckpointId = TEXT("Meadow_Beacon06_Checkpoint");
    Save->LitBeaconIds = {TEXT("Meadow_Beacon03"), TEXT("Meadow_Beacon04"), TEXT("Meadow_Beacon06")};
    Save->MeadowRewardClaims = {CaptainReward, GuardianReward};

    const auto Reload = [](UAelorOpeningSave& Record) -> UAelorOpeningSave*
    {
        TArray<uint8> Bytes;
        if (!UGameplayStatics::SaveGameToMemory(&Record, Bytes)) return nullptr;
        auto* Loaded = Cast<UAelorOpeningSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        if (Loaded) Loaded->NormalizeLegacyBeaconHistory();
        return Loaded;
    };

    auto* Partial = Reload(*Save);
    if (!TestNotNull(TEXT("Tagged legacy save deserializes"), Partial)) return false;
    FName Recovery;
    TestTrue(TEXT("Sparse history validates"), AAelorOpeningController::DecodeMeadowHistory(*Partial, 3, &Recovery));
    TestEqual(TEXT("Sparse recovery starts before the first missing encounter"), Recovery, UChapterDirectorSubsystem::MeadowId);
    TestEqual(TEXT("Only two core lamps recorded"), Partial->LitBeaconIds.Num(), 2);
    TestTrue(TEXT("Bridge and Ruins lit, Slope not inferred"), Partial->LitBeaconIds.Contains(Bridge) &&
        Partial->LitBeaconIds.Contains(Ruins) && !Partial->LitBeaconIds.Contains(Slope));
    TestFalse(TEXT("No Pillar for a partial set"), AAelorOpeningController::HasRiversideBeaconHistory(Partial->LitBeaconIds));
    TestTrue(TEXT("Both claims retained"), Partial->MeadowRewardClaims.Num() == 2 &&
        Partial->MeadowRewardClaims.Contains(CaptainReward) && Partial->MeadowRewardClaims.Contains(GuardianReward));
    TestEqual(TEXT("XP unchanged"), Partial->Progress.XP, Save->Progress.XP);
    TestEqual(TEXT("Bow unchanged"), Partial->Progress.Inventory.Count(FAelorInventory::CaptainBow), 1);
    TestEqual(TEXT("Read preserves generation"), Partial->CampaignGeneration, int64{42});

    Partial->Version = UAelorOpeningSave::CurrentVersion;
    auto* Reopened = Reload(*Partial);
    if (!TestNotNull(TEXT("Canonical sparse save survives another round-trip"), Reopened)) return false;
    TestTrue(TEXT("Canonical sparse save validates"), AAelorOpeningController::DecodeMeadowHistory(*Reopened, 3, &Recovery));
    FOpeningState ManualProgress;
    FName ManualAnchor;
    TestTrue(TEXT("Manual metadata accepts canonical sparse history"),
        AAelorOpeningController::DecodeCampaignCheckpoint(*Reopened, ManualProgress, &ManualAnchor));
    TestEqual(TEXT("Manual metadata matches sparse travel"), ManualAnchor, Recovery);
    TestEqual(TEXT("Sparse journal keeps its stored Ruins ID"), Reopened->CheckpointId, FName(TEXT("Meadow_RuinsCheckpoint")));
    TestEqual(TEXT("No duplicate claim after reopening"), Reopened->MeadowRewardClaims.Num(), 2);
    TestEqual(TEXT("No inferred lights after reopening"), Reopened->LitBeaconIds.Num(), 2);

    Save->LitBeaconIds.Add(Slope);
    Save->LitBeaconIds.Add(TEXT("Meadow_Beacon02"));
    Save->LitBeaconIds.Add(TEXT("Meadow_Beacon05"));
    auto* Complete = Reload(*Save);
    if (!TestNotNull(TEXT("Complete legacy save deserializes"), Complete)) return false;
    TestTrue(TEXT("Complete legacy history validates"), AAelorOpeningController::DecodeMeadowHistory(*Complete, 3, &Recovery));
    TestEqual(TEXT("Final safety anchor"), Recovery, FName(TEXT("Meadow_RuinsCheckpoint")));
    TestTrue(TEXT("Exactly three explicit mapped IDs allow Pillar"), AAelorOpeningController::HasRiversideBeaconHistory(Complete->LitBeaconIds));

    Save->ChapterId = Save->CheckpointId = UChapterDirectorSubsystem::RiversideId;
    auto* Riverside = Reload(*Save);
    if (!TestNotNull(TEXT("Legacy Riverside save deserializes"), Riverside)) return false;
    FOpeningState Progress;
    TestTrue(TEXT("Earned Riverside Continue stays usable"), AAelorOpeningController::DecodeCampaignCheckpoint(*Riverside, Progress));
    TestEqual(TEXT("Riverside retains claimed bow"), Progress.Inventory.Count(FAelorInventory::CaptainBow), 1);

    Save->ChapterId = UChapterDirectorSubsystem::MeadowId;
    Save->CheckpointId = TEXT("Meadow_Beacon06_Checkpoint");
    Save->LitBeaconIds.Reset();
    Save->MeadowRewardClaims.Reset();
    auto* NoIds = Reload(*Save);
    if (!TestNotNull(TEXT("Save without per-lamp IDs deserializes"), NoIds)) return false;
    TestTrue(TEXT("No-ID save returns to entry"), AAelorOpeningController::DecodeMeadowHistory(*NoIds, 3, &Recovery));
    TestEqual(TEXT("Last legacy anchor does not imply any lamp"), NoIds->LitBeaconIds.Num(), 0);
    TestEqual(TEXT("No-ID recovery anchor"), Recovery, UChapterDirectorSubsystem::MeadowId);
    TestFalse(TEXT("No-ID state cannot open a new Pillar"), AAelorOpeningController::HasRiversideBeaconHistory(NoIds->LitBeaconIds));

    Complete->Version = UAelorOpeningSave::CurrentVersion;
    auto* Modern = Reload(*Complete);
    if (!TestNotNull(TEXT("Modern full route deserializes"), Modern)) return false;
    TestTrue(TEXT("Manual metadata accepts modern 3/3"),
        AAelorOpeningController::DecodeCampaignCheckpoint(*Modern, ManualProgress, &ManualAnchor));
    TestEqual(TEXT("Modern Manual metadata keeps Ruins recovery"), ManualAnchor, FName(TEXT("Meadow_RuinsCheckpoint")));
    // Some valid journals predate the explicit Forest checkpoint ID.
    Modern->CheckpointId = TEXT("Meadow_StoneBridgeCheckpoint");
    Modern->LitBeaconIds.Remove(Ruins);
    Modern->MeadowRewardClaims.Remove(GuardianReward);
    Modern->DefeatedIds.Remove(TEXT("Meadow_CorruptedGuardian"));
    for (const FName Guard : {FName(TEXT("Meadow_RuinsHound")), FName(TEXT("Meadow_RuinsShield")),
        FName(TEXT("Meadow_RuinsArcher"))})
        Modern->DefeatedIds.Add(Guard);
    TestTrue(TEXT("Older Stone Bridge record with Forest clear is readable"),
        AAelorOpeningController::DecodeCampaignCheckpoint(*Modern, ManualProgress, &ManualAnchor));
    TestEqual(TEXT("Manual metadata matches Forest recovery"), ManualAnchor, FName(TEXT("Meadow_RuinsApproach")));

    Complete->DefeatedIds.Remove(TEXT("Meadow_StoneBridgeCaptain"));
    auto* Inconsistent = Reload(*Complete);
    if (!TestNotNull(TEXT("Modern test fixture deserializes"), Inconsistent)) return false;
    TestFalse(TEXT("Modern save is not silently repaired"), AAelorOpeningController::DecodeMeadowHistory(*Inconsistent, 3));

    return true;
}

#endif
