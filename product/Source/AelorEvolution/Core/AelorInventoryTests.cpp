#include "Core/AelorInventory.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Chapters/Ch01_Village.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorOpeningInventoryTest, "Aelor.Inventory.OpeningTransactions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorOpeningInventoryTest::RunTest(const FString&)
{
    using Slot = EAelorEquipmentSlot;
    FAelorInventory Items;
    TestTrue(TEXT("Empty bag is valid"), Items.IsValid());
    TestTrue(TEXT("Isha grants the lamp once"), Items.TryAdd(Items.OldLamp, 1));
    TestFalse(TEXT("Repeated Isha grant rejected"), Items.TryAdd(Items.OldLamp, 1));
    TestEqual(TEXT("Quest ownership is separate"), Items.Bag.Num(), 0);
    TestTrue(TEXT("Opening chest intake succeeds"), Items.TryClaimOpeningChest());
    TestFalse(TEXT("Repeat claim rejects the full transaction"), Items.TryClaimOpeningChest());
    TestEqual(TEXT("Exactly two remedies"), Items.Count(Items.HealingDraught), 2);
    TestFalse(TEXT("Sword ownership does not auto-equip"), Items.HasSwordEquipped());
    TestFalse(TEXT("Ranged slot rejects sword"), Items.TrySetEquipment(Items.PatrolSword, Slot::Ranged, true));
    TestTrue(TEXT("Wrong slot leaves the map empty"), Items.Equipped.IsEmpty());
    TestFalse(TEXT("Quest lamp protected"), Items.CanDiscard(Items.OldLamp));
    TestFalse(TEXT("First sword protected even before equip"), Items.CanDiscard(Items.PatrolSword));
    TestTrue(TEXT("Legal equip"), Items.TrySetEquipment(Items.PatrolSword, Slot::Melee, true));
    TestTrue(TEXT("Legal unequip"), Items.TrySetEquipment(Items.PatrolSword, Slot::Melee, false));
    TestEqual(TEXT("Unequip retains ownership"), Items.Count(Items.PatrolSword), 1);
    TestTrue(TEXT("Ordinary supply eligibility is distinct from protection"), Items.CanDiscard(Items.HealingDraught));

    FAelorInventory Full;
    TestTrue(TEXT("Isolated full-pack seed"), Full.TryAdd(Full.HealingDraught, FAelorInventory::Capacity * 5));
    TestEqual(TEXT("All 24 slots occupied"), Full.Bag.Num(), FAelorInventory::Capacity);
    TestFalse(TEXT("Full pack rejects claim"), Full.TryClaimOpeningChest());
    TestEqual(TEXT("No sword leaked from a failed claim"), Full.Count(Full.PatrolSword), 0);
    TestTrue(TEXT("Quest item can still be granted"), Full.TryAdd(Full.OldLamp, 1));

    // One spare slot permits the sword in a trial record but not its two
    // draughts. Failure must discard the complete trial record.
    FAelorInventory NearFull;
    TestTrue(TEXT("One spare slot"), NearFull.TryAdd(NearFull.HealingDraught, (FAelorInventory::Capacity - 1) * 5));
    TestFalse(TEXT("Reject partial grant atomically"), NearFull.TryClaimOpeningChest());
    TestEqual(TEXT("Neither entry committed"), NearFull.Count(NearFull.PatrolSword), 0);
    TestEqual(TEXT("Remaining slot was not consumed"), NearFull.Bag.Num(), FAelorInventory::Capacity - 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorSaveMigrationTest, "Aelor.Inventory.SaveMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorSaveMigrationTest::RunTest(const FString&)
{
    auto* Save = NewObject<UAelorOpeningSave>();
    Save->Progress.Step = EOpeningStep::Checkpoint;
    Save->Progress.bOldLamp = Save->Progress.bPatrolSword = Save->Progress.bSwordEquipped = true;
    Save->Progress.Medicine = 2;
    FOpeningState Migrated;
    TestTrue(TEXT("Village v1 decodes"), Save->ResolveProgress(1, Migrated));
    TestEqual(TEXT("V1 potion amount"), Migrated.Inventory.Count(FAelorInventory::HealingDraught), 2);
    TestTrue(TEXT("V1 equip retained"), Migrated.Inventory.HasSwordEquipped());
    TestTrue(TEXT("Repeating migration is idempotent"), Save->ResolveProgress(1, Migrated));
    TestEqual(TEXT("Sword not duplicated"), Migrated.Inventory.Count(FAelorInventory::PatrolSword), 1);
    Save->Version = 2;
    Save->Progress.XP = 110;
    Save->Progress.Medicine = 0;
    TestTrue(TEXT("Meadow v2 decodes"), Save->ResolveProgress(2, Migrated));
    TestEqual(TEXT("V2 XP retained"), Migrated.XP, 110);
    TestEqual(TEXT("V2 migrated without phantom potions"), Migrated.Inventory.Count(FAelorInventory::HealingDraught), 0);
    Save->Progress = Migrated;
    Save->Version = 3;
    auto& Inventory = Save->Progress.Inventory;
    TestTrue(TEXT("Draught stock"), Inventory.TryAdd(Inventory.HealingDraught, 2));
    TestTrue(TEXT("Bind draught"), Inventory.TryBindQuickItem(Inventory.HealingDraught));
    TestTrue(TEXT("V3 legacy inventory accepted"), Save->ResolveProgress(2, Migrated));
    TestTrue(TEXT("V3 ignores fields not in its schema"), Migrated.Inventory.QuickItem.IsNone());
    TestEqual(TEXT("V3 keeps authoritative stock"), Migrated.Inventory.Count(Inventory.HealingDraught), 2);
    Save->Version = 4;
    Save->Progress.XP = 0;
    TestTrue(TEXT("Village v4 decodes"), Save->ResolveProgress(1, Migrated));
    TestEqual(TEXT("Village v4 quickslot retained"), Migrated.Inventory.QuickItem, Inventory.HealingDraught);
    TestTrue(TEXT("Village v4 starts with no outpost wins"), Migrated.OutpostDefeats.IsEmpty());
    Save->Version = UAelorOpeningSave::CurrentVersion;
    TestTrue(TEXT("Current format decodes"), Save->ResolveProgress(2, Migrated));
    TestTrue(TEXT("Current format needs no legacy flags"), Migrated.Inventory.HasSwordEquipped());
    TestEqual(TEXT("Current schema restores binding"), Migrated.Inventory.QuickItem, Inventory.HealingDraught);
    TestFalse(TEXT("Cannot spend protected items"), Migrated.Inventory.TryConsumeQuickItem(Inventory.PatrolSword));
    TestTrue(TEXT("Debit one"), Migrated.Inventory.TryConsumeQuickItem(Inventory.HealingDraught));
    TestEqual(TEXT("Only one spent"), Migrated.Inventory.Count(Inventory.HealingDraught), 1);
    TestTrue(TEXT("Last charge debits"), Migrated.Inventory.TryConsumeQuickItem(Inventory.HealingDraught));
    TestTrue(TEXT("Last charge clears binding"), Migrated.Inventory.QuickItem.IsNone());
    TestFalse(TEXT("Cannot spend empty slot"), Migrated.Inventory.TryConsumeQuickItem(Inventory.HealingDraught));
    TestFalse(TEXT("Cannot bind missing charge"), Migrated.Inventory.TryBindQuickItem(Inventory.HealingDraught));
    TestFalse(TEXT("Cannot bind protected equipment"), Migrated.Inventory.TryBindQuickItem(Inventory.PatrolSword));
    Save->Version = 99;
    TestFalse(TEXT("Unknown version rejected"), Save->ResolveProgress(2, Migrated));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorBowChestInventoryTest, "Aelor.Inventory.BowChestTransactions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorBowChestInventoryTest::RunTest(const FString&)
{
    FAelorInventory Items;
    const auto Sword = FAelorInventory::PatrolSword;
    const auto Bow = FAelorInventory::PatrolBow;
    const auto Arrows = FAelorInventory::FieldArrow;
    const auto Draught = FAelorInventory::HealingDraught;
    TestTrue(TEXT("Opening sword retained"), Items.TryAdd(Sword, 1));
    TestTrue(TEXT("24 occupied slots"), Items.TryAdd(Draught, (FAelorInventory::Capacity - 1) * 5));
    TestFalse(TEXT("Full pack rejects both supplies"), Items.TryClaimBowChest());
    TestEqual(TEXT("No protected bow leaked"), Items.Count(Bow), 0);
    TestEqual(TEXT("No arrows leaked"), Items.Count(Arrows), 0);
    Items.Bag.Pop();
    TestFalse(TEXT("One free slot still rejects two grants atomically"), Items.TryClaimBowChest());
    TestEqual(TEXT("Failed partial intake retained free slot"), Items.Bag.Num(), FAelorInventory::Capacity - 1);
    Items.Bag.Pop();
    TestTrue(TEXT("Chest remains retryable after making room"), Items.TryClaimBowChest());
    TestFalse(TEXT("Claim cannot repeat"), Items.TryClaimBowChest());
    TestEqual(TEXT("Exactly one bow"), Items.Count(Bow), 1);
    TestEqual(TEXT("Starting arrows not duplicated"), Items.Count(Arrows), FAelorInventory::BowChestArrows);
    TestFalse(TEXT("Bow protected"), Items.CanDiscard(Bow));
    TestTrue(TEXT("Valid authoritative inventory"), Items.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorBowStockSaveTest, "Aelor.Inventory.BowStockSave",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorBowStockSaveTest::RunTest(const FString&)
{
    const auto Bow = FAelorInventory::PatrolBow;
    const auto Arrows = FAelorInventory::FieldArrow;
    const auto Range = EAelorEquipmentSlot::Ranged;
    auto* Save = NewObject<UAelorOpeningSave>();
    Save->Version = 5;
    auto& P = Save->Progress;
    P.Step = EOpeningStep::Checkpoint;
    P.XP = 110;
    P.Inventory = FAelorInventory::DiagnosticKit();
    P.bBowChestOpened = P.bBowChestClaimed = true;
    for (const FName Id : { FName(TEXT("Village_Outpost_Watch")), FName(TEXT("Village_Outpost_Reaver")) })
    {
        P.OutpostDefeats.Add(Id, FVector::ZeroVector);
        P.OutpostCollected.Add(Id);
    }
    TestTrue(TEXT("Legacy one-time claim"), P.Inventory.TryClaimBowChest());
    TestTrue(TEXT("Legacy drop grants"), P.Inventory.TryAdd(Arrows, 6));
    FOpeningState Decoded;
    TestTrue(TEXT("Version 5 accepted"), Save->ResolveProgress(1, Decoded));
    TestEqual(TEXT("Version 5 starts with 18 real arrows"), Decoded.Inventory.Count(Arrows), 18);
    TestFalse(TEXT("Bow must be slotted first"), P.Inventory.TrySpendFieldArrow());
    TestFalse(TEXT("Bow cannot take melee slot"), P.Inventory.TrySetEquipment(Bow, EAelorEquipmentSlot::Melee, true));
    TestTrue(TEXT("Equip ranged without replacing melee"), P.Inventory.TrySetEquipment(Bow, Range, true));
    TestFalse(TEXT("Version 5 rejects ranged equip"), Save->ResolveProgress(1, Decoded));
    P.bLegacyOutpostAward = Decoded.bLegacyOutpostAward;
    P.bTwoGuardOutpost = Decoded.bTwoGuardOutpost;
    Save->Version = UAelorOpeningSave::CurrentVersion;
    TestTrue(TEXT("One legal debit"), P.Inventory.TrySpendFieldArrow());
    ++P.FieldArrowsSpent;
    TestTrue(TEXT("Spent stock is a valid v6 record"), Save->ResolveProgress(1, Decoded));
    TestEqual(TEXT("Stock does not refund on decode"), Decoded.Inventory.Count(Arrows), 17);
    TestTrue(TEXT("Both equipment slots are retained"), Decoded.Inventory.HasSwordEquipped() && Decoded.Inventory.HasBowEquipped());
    TestFalse(TEXT("Protected grant cannot be duplicated"), Decoded.Inventory.TryClaimBowChest());

    ++P.FieldArrowsSpent;
    TestFalse(TEXT("Forged spend mismatch rejected"), Save->ResolveProgress(1, Decoded));
    --P.FieldArrowsSpent;
    TestTrue(TEXT("Inject excess stock for the negative case"), P.Inventory.TryAdd(Arrows, 1));
    TestFalse(TEXT("Refunded stock rejected"), Save->ResolveProgress(1, Decoded));
    TestTrue(TEXT("Remove injected excess"), P.Inventory.TrySpendFieldArrow());
    for (int32 Expected = 16; Expected >= 0; --Expected)
    {
        TestTrue(TEXT("One arrow removed per legal spend"), P.Inventory.TrySpendFieldArrow());
        ++P.FieldArrowsSpent;
        TestEqual(TEXT("Observed inventory stack"), P.Inventory.Count(Arrows), Expected);
    }
    TestFalse(TEXT("Empty quiver cannot debit"), P.Inventory.TrySpendFieldArrow());
    TestTrue(TEXT("Empty quiver can be restored"), Save->ResolveProgress(1, Decoded));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAelorPackStackTest, "Aelor.Inventory.PackStacks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAelorPackStackTest::RunTest(const FString&)
{
    FAelorInventory Pack;
    Pack.TryAdd(Pack.PatrolSword, 1);
    Pack.TryAdd(Pack.HealingDraught, 2);
    Pack.TryBindQuickItem(Pack.HealingDraught);
    TestFalse(TEXT("Whole stack cannot be split"), Pack.TrySplitStack(1, Pack.HealingDraught, 2));
    TestFalse(TEXT("Zero split rejected"), Pack.TrySplitStack(1, Pack.HealingDraught, 0));
    TestFalse(TEXT("ID guard rejects stale slot"), Pack.TrySplitStack(0, Pack.HealingDraught, 1));
    TestTrue(TEXT("Valid stack split"), Pack.TrySplitStack(1, Pack.HealingDraught, 1));
    TestEqual(TEXT("Separate one-unit stacks"), Pack.Bag.Num(), 3);
    TestEqual(TEXT("Total preserved"), Pack.Count(Pack.HealingDraught), 2);
    TestFalse(TEXT("Protected sword stays"), Pack.TryRemoveStackQuantity(0, Pack.PatrolSword, 1));
    TestTrue(TEXT("One stack removed"), Pack.TryRemoveStackQuantity(1, Pack.HealingDraught, 1));
    TestEqual(TEXT("Quick remains bound with one item left"), Pack.QuickItem, Pack.HealingDraught);
    TestTrue(TEXT("Last unit removed"), Pack.TryRemoveStackQuantity(1, Pack.HealingDraught, 1));
    TestTrue(TEXT("Quick cleared at zero"), Pack.QuickItem.IsNone());
    Pack.TryAdd(Pack.RidgeSword, 1);
    Pack.TrySetEquipment(Pack.RidgeSword, EAelorEquipmentSlot::Melee, true);
    TestFalse(TEXT("Equipped upgrade stays"), Pack.TryRemoveStackQuantity(1, Pack.RidgeSword, 1));
    TestTrue(TEXT("Valid pack"), Pack.IsValid());

    FAelorInventory Full;
    Full.TryAdd(Full.HealingDraught, FAelorInventory::Capacity * 5 - 1);
    TestFalse(TEXT("Full pack cannot split"), Full.TrySplitStack(0, Full.HealingDraught, 1));
    TestEqual(TEXT("One unit can still merge"), Full.RoomFor(Full.HealingDraught), 1);
    TestFalse(TEXT("Two units cannot be added atomically"), Full.TryAdd(Full.HealingDraught, 2));
    TestTrue(TEXT("One unit fills remaining capacity"), Full.TryAdd(Full.HealingDraught, 1));
    TestEqual(TEXT("No remaining capacity"), Full.RoomFor(Full.HealingDraught), 0);
    return true;
}
#endif
