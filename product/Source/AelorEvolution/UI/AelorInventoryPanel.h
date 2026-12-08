#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Containers/Ticker.h"
#include "Core/AelorInventory.h"
#include "AelorInventoryPanel.generated.h"

class ASceneCapture2D;
class UDragDropOperation;
class UImage;
class UHorizontalBox;
class UVerticalBox;
class UTextBlock;
class UTextureRenderTarget2D;

UCLASS()
class UAelorInventoryButton : public UButton
{
    GENERATED_BODY()
public:
    FSimpleDelegate Action;
    void Connect() { OnClicked.AddDynamic(this, &ThisClass::Dispatch); }
private:
    UFUNCTION() void Dispatch() { Action.ExecuteIfBound(); }
};

UCLASS()
class UAelorInventoryPanel : public UUserWidget
{
    GENERATED_BODY()
public:
    TSharedRef<SWidget> KeyboardTarget();
    void Refresh();
    void CaptureHero();
    void ReleaseHero();

protected:
    void NativeOnInitialized() override;
    void NativeDestruct() override;
    TSharedRef<SWidget> RebuildWidget() override;
    FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
    void NativeOnDragDetected(const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& Operation) override;
    bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
    FReply NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
    enum class EFilter : uint8 { All, Equipment, Consumables, Quest };
    void ChangeFilter(EFilter Next);
    void Select(int32 Index);
    void SelectCell(int32 Index);
    void ChangeEquipment();
    void ApplyEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip);
    void SortPack();
    void ChangeQuickItem();
    void BeginQuantity(bool bDiscard);
    void AdjustQuantity(int32 Delta);
    void ConfirmQuantity();
    void CancelQuantity();
    void RefreshQuantity();
    void Close();
    void RenderHeroPortrait();
    FTSTicker::FDelegateHandle PortraitTicker;
    void ShowSlot(EAelorEquipmentSlot EquipmentSlot);
    bool Matches(FName Id) const;

    UPROPERTY() TArray<TObjectPtr<UAelorInventoryButton>> Tabs;
    UPROPERTY() TArray<TObjectPtr<UAelorInventoryButton>> Cells;
    UPROPERTY() TArray<TObjectPtr<UImage>> Icons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> Quantities;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> QuestCell;
    UPROPERTY() TObjectPtr<UImage> QuestIcon;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> SwordAction;
    UPROPERTY() TObjectPtr<UTextBlock> SwordActionText;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> QuickAction;
    UPROPERTY() TObjectPtr<UTextBlock> QuickActionText;
    UPROPERTY() TObjectPtr<UTextBlock> PackQuickText;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> MeleeButton;
    UPROPERTY() TObjectPtr<UTextBlock> MeleeText;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> RangedButton;
    UPROPERTY() TObjectPtr<UTextBlock> RangedText;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> ArmorButton;
    UPROPERTY() TObjectPtr<UTextBlock> ArmorText;
    UPROPERTY() TObjectPtr<UTextBlock> CapacityText;
    UPROPERTY() TObjectPtr<UTextBlock> NameText;
    UPROPERTY() TObjectPtr<UTextBlock> DetailText;
    UPROPERTY() TObjectPtr<UTextBlock> StateText;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UHorizontalBox> StackActions;
    UPROPERTY() TObjectPtr<UVerticalBox> QuantityControls;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> SplitAction;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> DiscardAction;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> LessQuantity;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> MoreQuantity;
    UPROPERTY() TObjectPtr<UAelorInventoryButton> ConfirmStackAction;
    UPROPERTY() TObjectPtr<UTextBlock> QuantityText;
    UPROPERTY() TObjectPtr<UTextBlock> ConfirmStackText;
    UPROPERTY() TObjectPtr<UImage> HeroImage;
    UPROPERTY() TObjectPtr<UTextureRenderTarget2D> HeroTexture;
    TWeakObjectPtr<ASceneCapture2D> CaptureActor;
    TArray<int32> VisibleBagIndices;
    int32 PressedCell = INDEX_NONE;
    EFilter Filter = EFilter::All;
    int32 Selection = INDEX_NONE;
    int32 Quantity = 0;
    int32 StackCountAtPrompt = 0;
    FName StackIdAtPrompt;
    bool bDiscardQuantity = false;
    bool bClosing = false;
    FKey PendingCloseKey;
};
