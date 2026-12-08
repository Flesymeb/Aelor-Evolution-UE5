#include "Core/AelorInventory.h"

#define LOCTEXT_NAMESPACE "AelorInventory"
const FName FAelorInventory::OldLamp(TEXT("OldLamp"));
const FName FAelorInventory::PatrolSword(TEXT("PatrolSword"));
const FName FAelorInventory::RidgeSword(TEXT("RidgeSword"));
const FName FAelorInventory::PatrolBow(TEXT("PatrolBow"));
const FName FAelorInventory::CaptainBow(TEXT("CaptainBow"));
const FName FAelorInventory::RuinsWard(TEXT("RuinsWard"));
const FName FAelorInventory::FieldArrow(TEXT("FieldArrow"));
const FName FAelorInventory::HealingDraught(TEXT("HealingDraught"));

const FAelorItemDefinition* FAelorInventory::Find(FName Id)
{
    static const FAelorItemDefinition Definitions[] = {
        {OldLamp, EAelorItemGroup::Quest, EAelorEquipmentSlot::Tool, 1, true,
            LOCTEXT("Lamp", "Old Lamp"), LOCTEXT("LampDesc", "Isha entrusted you with this lamp. It is bound to the ancient lantern road."),
            TEXT("/Game/FreeGameIconSampler/Scale128/fantasy/T_lantern.T_lantern")},
        {PatrolSword, EAelorItemGroup::Equipment, EAelorEquipmentSlot::Melee, 1, true,
            LOCTEXT("Sword", "Patrol Sword"), LOCTEXT("SwordDesc", "A village patrol blade. Equip it in the melee slot to use it in battle."),
            TEXT("/Game/Evolution/UI/T_SwordIcon.T_SwordIcon")},
        {RidgeSword, EAelorItemGroup::Equipment, EAelorEquipmentSlot::Melee, 1, false,
            LOCTEXT("RidgeSword", "Ridgewarden Sword"), LOCTEXT("RidgeSwordDesc", "A heavier blade recovered from the Watch Ridge guard."),
            TEXT("/Game/UI/Texture/T_UI_Weapon_Sword_0.T_UI_Weapon_Sword_0"), 10, .84f},
        {PatrolBow, EAelorItemGroup::Equipment, EAelorEquipmentSlot::Ranged, 1, true,
            LOCTEXT("Bow", "Patrol Bow"), LOCTEXT("BowDesc", "A short bow recovered from the outpost. Hold aim, then draw and release."),
            TEXT("/Game/Aelor/UI/Icons65/T_Bow.T_Bow"), 0, 1.f,
            TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Weapons/Bow/Acquired/Weapon/MedievalBows/SkeletalMeshes/Object_41.Object_41")},
        {CaptainBow, EAelorItemGroup::Equipment, EAelorEquipmentSlot::Ranged, 1, false,
            LOCTEXT("CaptainBow", "Captain's Horn Bow"), LOCTEXT("CaptainBowDesc", "A horn bow from Stone Bridge. Its longer draw delivers a heavier arrow."),
            TEXT("/Game/Evolution/UI/T_HornBowIcon.T_HornBowIcon"), 0, 1.f,
            TEXT("/Game/Aelor/Weapons/Bow/Acquired/Weapon/MedievalBows/SkeletalMeshes/Object_169.Object_169"), 1.15f, 12},
        {RuinsWard, EAelorItemGroup::Equipment, EAelorEquipmentSlot::Armor, 1, false,
            LOCTEXT("RuinsWard", "Ruins Ward"), LOCTEXT("RuinsWardDesc", "An old protective plate recovered from the Corrupted Guardian."),
            TEXT("/Game/FreeGameIconSampler/Scale128/fantasy/T_kite_shield.T_kite_shield"), 0, 1.f, nullptr, .89f, 0, 15},
        {FieldArrow, EAelorItemGroup::Consumables, EAelorEquipmentSlot::None, 30, false,
            LOCTEXT("Arrows", "Field Arrows"), LOCTEXT("ArrowsDesc", "Fletched arrows used by both bows."),
            TEXT("/Game/Evolution/UI/T_ArrowIcon.T_ArrowIcon")},
        {HealingDraught, EAelorItemGroup::Consumables, EAelorEquipmentSlot::None, 5, false,
            LOCTEXT("Draught", "Healing Draught"), LOCTEXT("DraughtDesc", "A village remedy that restores up to 35 health. Assign it to your quickslot to drink it."),
            TEXT("/Game/FreeGameIconSampler/Scale128/fantasy/T_health_potion.T_health_potion")}
    };
    for (const auto& Definition : Definitions)
        if (Definition.Id == Id) return &Definition;
    return nullptr;
}

int32 FAelorInventory::Count(FName Id) const
{
    const auto* Definition = Find(Id);
    if (!Definition) return 0;
    int32 Total = 0;
    for (const auto& Stack : Definition->Group == EAelorItemGroup::Quest ? Quest : Bag)
        if (Stack.Id == Id) Total += Stack.Quantity;
    return Total;
}

int32 FAelorInventory::MitigateDamage(int32 Damage) const
{
    const auto* Armor = Find(InSlot(EAelorEquipmentSlot::Armor));
    return Armor && Damage > 0
        ? FMath::Max(1, FMath::RoundToInt(Damage * (100 - Armor->ArmorReductionPercent) / 100.f))
        : Damage;
}

FName FAelorInventory::InSlot(EAelorEquipmentSlot Slot) const { return Equipped.FindRef(Slot); }

bool FAelorInventory::SortBag()
{
    TArray<FAelorItemStack> Ordered = Bag;
    Ordered.StableSort([](const FAelorItemStack& A, const FAelorItemStack& B)
    {
        const auto* Left = Find(A.Id);
        const auto* Right = Find(B.Id);
        if (Left && Right && Left->Group != Right->Group) return Left->Group < Right->Group;
        if ((Left != nullptr) != (Right != nullptr)) return Left != nullptr;
        return A.Id.LexicalLess(B.Id);
    });
    for (int32 Index = 0; Index < Bag.Num(); ++Index)
        if (Bag[Index].Id != Ordered[Index].Id)
        {
            Bag = MoveTemp(Ordered);
            return true;
        }
    return false;
}

int32 FAelorInventory::RoomFor(FName Id) const
{
    const auto* Definition = Find(Id);
    if (!Definition) return 0;
    const bool bQuest = Definition->Group == EAelorItemGroup::Quest;
    const auto& Stacks = bQuest ? Quest : Bag;
    int32 Room = bQuest ? FMath::Max(0, 1 - Quest.Num()) :
        FMath::Max(0, Capacity - Bag.Num()) * Definition->StackLimit;
    if (Definition->bProtected) return Room > 0 && Count(Id) == 0 ? 1 : 0;
    for (const auto& Stack : Stacks)
        if (Stack.Id == Id) Room += Definition->StackLimit - Stack.Quantity;
    return Room;
}

bool FAelorInventory::TryAdd(FName Id, int32 Quantity)
{
    const auto* Definition = Find(Id);
    if (!Definition || Quantity <= 0 || Quantity > RoomFor(Id)) return false;
    auto& Stacks = Definition->Group == EAelorItemGroup::Quest ? Quest : Bag;
    if (!Definition->bProtected)
        for (auto& Stack : Stacks)
            if (Stack.Id == Id && Quantity > 0)
            {
                const int32 Added = FMath::Min(Quantity, Definition->StackLimit - Stack.Quantity);
                Stack.Quantity += Added;
                Quantity -= Added;
            }
    while (Quantity > 0)
    {
        auto& Stack = Stacks.AddDefaulted_GetRef();
        Stack.Id = Id;
        Stack.Quantity = FMath::Min(Quantity, Definition->StackLimit);
        Quantity -= Stack.Quantity;
    }
    return true;
}

bool FAelorInventory::TrySplitStack(int32 Index, FName Expected, int32 Quantity)
{
    const auto* Item = Find(Expected);
    if (!Item || Item->bProtected || Item->StackLimit < 2 || Bag.Num() >= Capacity ||
        !Bag.IsValidIndex(Index) || Bag[Index].Id != Expected ||
        Quantity < 1 || Quantity >= Bag[Index].Quantity) return false;
    Bag[Index].Quantity -= Quantity;
    Bag.Add({Expected, Quantity});
    return true;
}

bool FAelorInventory::TryRemoveStackQuantity(int32 Index, FName Expected, int32 Quantity)
{
    if (!Bag.IsValidIndex(Index) || Bag[Index].Id != Expected || !CanDiscard(Expected) ||
        Quantity < 1 || Quantity > Bag[Index].Quantity) return false;
    Bag[Index].Quantity -= Quantity;
    if (Bag[Index].Quantity == 0) Bag.RemoveAt(Index);
    if (QuickItem == Expected && Count(Expected) == 0) QuickItem = NAME_None;
    return true;
}

bool FAelorInventory::TryClaimOpeningChest()
{
    FAelorInventory Proposed = *this;
    if (!Proposed.TryAdd(PatrolSword, 1) || !Proposed.TryAdd(HealingDraught, 2)) return false;
    *this = MoveTemp(Proposed);
    return true;
}

bool FAelorInventory::TryClaimBowChest()
{
    FAelorInventory Proposed = *this;
    if (!Proposed.TryAdd(PatrolBow, 1) || !Proposed.TryAdd(FieldArrow, BowChestArrows)) return false;
    *this = MoveTemp(Proposed);
    return true;
}

bool FAelorInventory::TrySpendFieldArrow()
{
    if (!HasBowEquipped()) return false;
    const int32 Index = Bag.IndexOfByPredicate([](const FAelorItemStack& Stack)
        { return Stack.Id == FieldArrow && Stack.Quantity > 0; });
    if (Index == INDEX_NONE) return false;
    if (--Bag[Index].Quantity == 0) Bag.RemoveAt(Index);
    return true;
}

bool FAelorInventory::TrySetEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip)
{
    const auto* Definition = Find(Id);
    if (!Definition || Definition->Slot == EAelorEquipmentSlot::None || Definition->Slot != Slot || Count(Id) != 1)
        return false;
    if (bEquip)
    {
        if (InSlot(Slot) == Id) return false;
        Equipped.Add(Slot, Id);
    }
    else
    {
        if (InSlot(Slot) != Id) return false;
        Equipped.Remove(Slot);
    }
    return true;
}

bool FAelorInventory::TryBindQuickItem(FName Id)
{
    if (Id == QuickItem) return false;
    if (Id != NAME_None && (Id != HealingDraught || Count(Id) <= 0)) return false;
    QuickItem = Id;
    return true;
}

bool FAelorInventory::TryConsumeQuickItem(FName Expected)
{
    if (Expected != HealingDraught || QuickItem != Expected) return false;
    const int32 Index = Bag.IndexOfByPredicate([Expected](const FAelorItemStack& Stack)
        { return Stack.Id == Expected && Stack.Quantity > 0; });
    if (Index == INDEX_NONE) return false;
    if (--Bag[Index].Quantity == 0) Bag.RemoveAt(Index);
    if (Count(Expected) == 0) QuickItem = NAME_None;
    return true;
}

bool FAelorInventory::CanDiscard(FName Id) const
{
    const auto* Definition = Find(Id);
    return Definition && !Definition->bProtected && Count(Id) > 0 &&
        (Definition->Slot == EAelorEquipmentSlot::None || InSlot(Definition->Slot) != Id);
}

bool FAelorInventory::IsValid() const
{
    if (Bag.Num() > Capacity || Quest.Num() > 1) return false;
    TSet<FName> Unique;
    const auto ValidStacks = [&Unique](const TArray<FAelorItemStack>& Stacks, bool bQuest)
    {
        for (const auto& Stack : Stacks)
        {
            const auto* Definition = Find(Stack.Id);
            if (!Definition || (Definition->Group == EAelorItemGroup::Quest) != bQuest ||
                Stack.Quantity < 1 || Stack.Quantity > Definition->StackLimit) return false;
            if (Definition->bProtected)
            {
                if (Unique.Contains(Stack.Id)) return false;
                Unique.Add(Stack.Id);
            }
        }
        return true;
    };
    if (!ValidStacks(Bag, false) || !ValidStacks(Quest, true)) return false;
    for (const auto& Pair : Equipped)
    {
        const auto* Definition = Find(Pair.Value);
        if (!Definition || Pair.Key == EAelorEquipmentSlot::None || Definition->Slot != Pair.Key || Count(Pair.Value) != 1)
            return false;
    }
    return QuickItem == NAME_None || (QuickItem == HealingDraught && Count(QuickItem) > 0);
}

FAelorInventory FAelorInventory::DiagnosticKit()
{
    FAelorInventory Items;
    Items.TryAdd(OldLamp, 1);
    Items.TryAdd(PatrolSword, 1);
    Items.TrySetEquipment(PatrolSword, EAelorEquipmentSlot::Melee, true);
    return Items;
}
#undef LOCTEXT_NAMESPACE
