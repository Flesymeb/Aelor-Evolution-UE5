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
    static constexpr int32 LightStrikeDamage = 34;
    static constexpr int32 FinisherDamage = 40;
    int32 SwordDamageBonus = 0;
    float SwordSwingRate = 1.f;
    const TCHAR* BowMeshPath = nullptr;
    float BowDrawSeconds = .89f;
    int32 BowDamageBonus = 0;
    int32 ArmorReductionPercent = 0;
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
    static const FName RidgeSword;
    static const FName PatrolBow;
    static const FName CaptainBow;
    static const FName RuinsWard;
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
    const FAelorItemDefinition* EquippedSword() const { return Find(InSlot(EAelorEquipmentSlot::Melee)); }
    bool HasSwordEquipped() const { return EquippedSword() != nullptr; }
    bool SortBag();
    int32 RoomFor(FName Id) const;
    bool TryAdd(FName Id, int32 Quantity);
    bool TrySplitStack(int32 Index, FName Expected, int32 Quantity);
    bool TryRemoveStackQuantity(int32 Index, FName Expected, int32 Quantity);
    bool TryClaimOpeningChest();
    bool TryClaimBowChest();
    bool TrySpendFieldArrow();
    const FAelorItemDefinition* EquippedBow() const { return Find(InSlot(EAelorEquipmentSlot::Ranged)); }
    bool HasBowEquipped() const { return EquippedBow() != nullptr; }
    int32 MitigateDamage(int32 Damage) const;
    bool TrySetEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip);
    bool TryBindQuickItem(FName Id);
    bool TryConsumeQuickItem(FName Expected);
    bool CanDiscard(FName Id) const;
    bool IsValid() const;
    static FAelorInventory DiagnosticKit();
};
