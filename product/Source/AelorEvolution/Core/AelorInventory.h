#pragma once

#include "CoreMinimal.h"
#include "AelorInventory.generated.h"

UENUM()
enum class EAelorItemGroup : uint8 { Equipment, Consumables, Quest };

UENUM()
enum class EAelorEquipmentSlot : uint8 { None, Melee, Ranged, Armor, Tool };

struct FAelorItemDefinition
{
    FName Id;
    EAelorItemGroup Group;
    EAelorEquipmentSlot Slot;
    int32 StackLimit;
    bool bProtected;
    FText Name;
    FText Description;
    const TCHAR* IconPath;
};

USTRUCT()
struct FAelorItemStack
{
    GENERATED_BODY()
    UPROPERTY() FName Id;
    UPROPERTY() int32 Quantity = 0;
};

USTRUCT()
struct FAelorInventory
{
    GENERATED_BODY()
    static constexpr int32 Capacity = 24;
    static const FName OldLamp;
    static const FName PatrolSword;
    static const FName PatrolBow;
    static const FName FieldArrow;
    static constexpr int32 BowChestArrows = 12;
    static const FName HealingDraught;

    UPROPERTY() TArray<FAelorItemStack> Bag;
    UPROPERTY() TArray<FAelorItemStack> Quest;
    UPROPERTY() TMap<EAelorEquipmentSlot, FName> Equipped;
    UPROPERTY() FName QuickItem;

    static const FAelorItemDefinition* Find(FName Id);
    int32 Count(FName Id) const;
    FName InSlot(EAelorEquipmentSlot Slot) const;
    bool HasSwordEquipped() const { return InSlot(EAelorEquipmentSlot::Melee) == PatrolSword; }
    bool TryAdd(FName Id, int32 Quantity);
    bool TryClaimOpeningChest();
    bool TryClaimBowChest();
    bool TrySpendFieldArrow();
    bool HasBowEquipped() const { return InSlot(EAelorEquipmentSlot::Ranged) == PatrolBow; }
    bool TrySetEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip);
    bool TryBindQuickItem(FName Id);
    bool TryConsumeQuickItem(FName Expected);
    bool CanDiscard(FName Id) const;
    bool IsValid() const;
    static FAelorInventory DiagnosticKit();
};
