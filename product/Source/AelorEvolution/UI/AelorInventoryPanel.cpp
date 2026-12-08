#include "UI/AelorInventoryPanel.h"
#include "UI/AelorTheme.h"
#include "Chapters/Ch01_Village.h"
#include "Core/AelorControls.h"

#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PointLightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Containers/Ticker.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Input/Events.h"

#define LOCTEXT_NAMESPACE "AelorPack"
namespace
{
const FLinearColor Ivory(.94f, .88f, .72f);
const FLinearColor Brass(.95f, .74f, .44f);
const FLinearColor Muted(.75f, .68f, .57f);
constexpr int32 QuestIndex = FAelorInventory::Capacity;

void Row(UVerticalBox& Parent, UWidget& Child, float Top = 0)
{
    Parent.AddChildToVerticalBox(&Child)->SetPadding(FMargin(0, Top, 0, 0));
}

void Column(UHorizontalBox& Parent, UWidget& Child, float Left = 0)
{
    Parent.AddChildToHorizontalBox(&Child)->SetPadding(FMargin(Left, 0, 0, 0));
}

USizeBox* Fit(UWidgetTree& Tree, UWidget& Child, float W, float H)
{
    auto* Box = Tree.ConstructWidget<USizeBox>();
    if (W > 0) Box->SetWidthOverride(W);
    if (H > 0) Box->SetHeightOverride(H);
    Box->AddChild(&Child);
    return Box;
}

void Style(UButton& Button, bool bGrid, bool bSelected = false)
{
    FButtonStyle S = Button.GetStyle();
    S.SetNormal(AelorTheme::Art(bSelected ? TEXT("T_ButtonHover") :
        bGrid ? TEXT("T_IconSlot") : TEXT("T_Button"), true));
    S.SetHovered(AelorTheme::Art(TEXT("T_ButtonHover"), true));
    S.SetPressed(AelorTheme::Art(TEXT("T_ButtonPressed"), true));
    auto Disabled = AelorTheme::Art(bGrid ? TEXT("T_IconSlot") : TEXT("T_Button"), true);
    Disabled.TintColor = FSlateColor(bGrid ? FLinearColor(.85f, .78f, .65f, .85f)
        : FLinearColor(.62f, .60f, .57f, .85f));
    S.SetDisabled(Disabled);
    S.SetNormalPadding(FMargin(0));
    S.SetPressedPadding(FMargin(0, 1, 0, 0));
    Button.SetStyle(S);
    Button.SetColorAndOpacity(FLinearColor::White);
}

void PutLabel(UButton& Button, UTextBlock& Label)
{
    auto* Scale = NewObject<UScaleBox>(&Button);
    Scale->SetStretch(EStretch::ScaleToFit);
    Scale->SetStretchDirection(EStretchDirection::DownOnly);
    Scale->AddChild(&Label);
    auto* LabelSlot = CastChecked<UButtonSlot>(Button.AddChild(Scale));
    LabelSlot->SetPadding(FMargin(19, 11, 19, 13));
    LabelSlot->SetHorizontalAlignment(HAlign_Fill);
    LabelSlot->SetVerticalAlignment(VAlign_Fill);
    Label.SetJustification(ETextJustify::Center);
}

void SetIcon(UImage& Icon, const FAelorItemDefinition* Item)
{
    if (Item && Item->IconPath && Item->IconPath[0])
        if (auto* Texture = LoadObject<UTexture2D>(nullptr, Item->IconPath))
        {
            Icon.SetBrushFromTexture(Texture);
            Icon.SetVisibility(ESlateVisibility::HitTestInvisible);
            return;
        }
    Icon.SetVisibility(ESlateVisibility::Hidden);
}
}

void UAelorInventoryPanel::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    SetIsFocusable(true);
}

void UAelorInventoryPanel::NativeDestruct()
{
    ReleaseHero();
    Super::NativeDestruct();
}

TSharedRef<SWidget> UAelorInventoryPanel::KeyboardTarget()
{
    return Tabs.IsEmpty() ? TakeWidget() : Tabs[0]->TakeWidget();
}

FReply UAelorInventoryPanel::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape || Event.GetKey() == AelorControls::GetKey(EKeys::I))
    {
        // Wait for release inside this modal. Closing on key-down can hand a held
        // Escape/I back to Enhanced Input and immediately open another modal.
        if (!Event.IsRepeat()) PendingCloseKey = Event.GetKey();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UAelorInventoryPanel::NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (PendingCloseKey.IsValid() && Event.GetKey() == PendingCloseKey)
    {
        PendingCloseKey = FKey();
        if (Quantity > 0) CancelQuantity();
        else Close();
        return FReply::Handled();
    }
    return Super::NativeOnKeyUp(Geometry, Event);
}

TSharedRef<SWidget> UAelorInventoryPanel::RebuildWidget()
{
    if (WidgetTree->RootWidget) return Super::RebuildWidget();
    auto& Tree = *WidgetTree;
    auto* Root = Tree.ConstructWidget<UCanvasPanel>();
    WidgetTree->RootWidget = Root;
    auto* Scale = Tree.ConstructWidget<UScaleBox>();
    Scale->SetStretch(EStretch::ScaleToFit);
    Scale->SetStretchDirection(EStretchDirection::DownOnly);
    auto* ScalePlace = Root->AddChildToCanvas(Scale);
    ScalePlace->SetAnchors(FAnchors(0, 0, 1, 1));
    ScalePlace->SetOffsets(FMargin(26));

    auto* Surface = Tree.ConstructWidget<UOverlay>();
    Scale->AddChild(Fit(Tree, *Surface, 1120, 704));
    Surface->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_MenuFrame"), true, FVector2D(1120, 704)));
    auto* Body = Tree.ConstructWidget<UVerticalBox>();
    Surface->AddChildToOverlay(Body)->SetPadding(FMargin(46, 35, 46, 38));

    auto NewButton = [&](FName Id, FSimpleDelegate Action, bool bGrid = false)
    {
        auto* Button = Tree.ConstructWidget<UAelorInventoryButton>(UAelorInventoryButton::StaticClass(), Id);
        Button->Action = MoveTemp(Action);
        Button->Connect();
        Style(*Button, bGrid);
        return Button;
    };
    auto Label = [&](FText Value, float Size, FLinearColor Color = Ivory, bool bHeading = false)
        { return AelorTheme::Text(Tree, Value, Size, Color, bHeading); };
    auto ButtonWithLabel = [&](FName Id, FText Value, FSimpleDelegate Action)
    {
        auto* Button = NewButton(Id, MoveTemp(Action));
        PutLabel(*Button, *Label(Value, 18));
        return Button;
    };

    auto* Header = Tree.ConstructWidget<UHorizontalBox>();
    auto* Title = Label(LOCTEXT("Title", "Inventory"), 38, Ivory, true);
    Header->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    auto* Back = ButtonWithLabel(TEXT("InventoryClose"), LOCTEXT("Close", "Close   Esc"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::Close));
    auto* SortButton = ButtonWithLabel(TEXT("PackSort"), LOCTEXT("Sort", "Sort pack"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::SortPack));
    SortButton->SetToolTipText(LOCTEXT("SortHelp", "Sort all carried items by category and item."));
    Column(*Header, *Fit(Tree, *SortButton, 142, 49));
    Column(*Header, *Fit(Tree, *Back, 142, 49), 10);
    Row(*Body, *Header);
    Row(*Body, *Label(LOCTEXT("Subheading", "Aelor’s travelling kit"), 19, Brass), 0);

    auto* Columns = Tree.ConstructWidget<UHorizontalBox>();
    Row(*Body, *Columns, 17);
    auto* BagColumn = Tree.ConstructWidget<UVerticalBox>();
    Column(*Columns, *Fit(Tree, *BagColumn, 425, 0));
    auto* Filters = Tree.ConstructWidget<UHorizontalBox>();
    Row(*BagColumn, *Filters);
    const FText FilterText[] = {LOCTEXT("All", "All"), LOCTEXT("Gear", "Gear"),
        LOCTEXT("Supplies", "Supplies"), LOCTEXT("Quest", "Quest")};
    const FName FilterNames[] = {TEXT("PackAll"), TEXT("PackGear"), TEXT("PackSupplies"), TEXT("PackQuest")};
    constexpr float TabWidths[] = {80, 84, 122, 96};
    for (int32 Index = 0; Index < 4; ++Index)
    {
        auto* Tab = ButtonWithLabel(FilterNames[Index], FilterText[Index],
            FSimpleDelegate::CreateUObject(this, &ThisClass::ChangeFilter, static_cast<EFilter>(Index)));
        Tabs.Add(Tab);
        Column(*Filters, *Fit(Tree, *Tab, TabWidths[Index], 54), Index ? 6.f : 0.f);
    }
    CapacityText = Label(FText::GetEmpty(), 17, Muted);
    Row(*BagColumn, *CapacityText, 8);

    auto MakeCell = [&](int32 Index, UImage*& OutIcon, UTextBlock*& OutCount)
    {
        auto* Cell = NewButton(Index == QuestIndex ? FName(TEXT("PackQuestItem")) :
            FName(*FString::Printf(TEXT("PackCell%02d"), Index)),
            FSimpleDelegate::CreateUObject(this, &ThisClass::SelectCell, Index), true);
        auto* Stack = Tree.ConstructWidget<UOverlay>();
        Stack->SetVisibility(ESlateVisibility::HitTestInvisible);
        OutIcon = Tree.ConstructWidget<UImage>();
        auto* Picture = Stack->AddChildToOverlay(OutIcon);
        Picture->SetPadding(FMargin(9));
        Picture->SetHorizontalAlignment(HAlign_Fill);
        Picture->SetVerticalAlignment(VAlign_Fill);
        OutCount = Label(FText::GetEmpty(), 15, Ivory);
        auto* CountPlace = Stack->AddChildToOverlay(OutCount);
        CountPlace->SetHorizontalAlignment(HAlign_Right);
        CountPlace->SetVerticalAlignment(VAlign_Bottom);
        CountPlace->SetPadding(FMargin(0, 0, 6, 1));
        auto* CellContent = CastChecked<UButtonSlot>(Cell->AddChild(Stack));
        CellContent->SetHorizontalAlignment(HAlign_Fill);
        CellContent->SetVerticalAlignment(VAlign_Fill);
        CellContent->SetPadding(FMargin(0));
        return Cell;
    };
    for (int32 R = 0; R < 4; ++R)
    {
        auto* Line = Tree.ConstructWidget<UHorizontalBox>();
        Row(*BagColumn, *Line, 5);
        for (int32 C = 0; C < 6; ++C)
        {
            UImage* Icon;
            UTextBlock* Count;
            auto* Cell = MakeCell(R * 6 + C, Icon, Count);
            Cells.Add(Cell);
            Icons.Add(Icon);
            Quantities.Add(Count);
            Column(*Line, *Fit(Tree, *Cell, 64, 64), C ? 5 : 0);
        }
    }
    auto* QuestLine = Tree.ConstructWidget<UHorizontalBox>();
    UImage* QuestArt;
    UTextBlock* QuestCount;
    QuestCell = MakeCell(QuestIndex, QuestArt, QuestCount);
    QuestIcon = QuestArt;
    Column(*QuestLine, *Fit(Tree, *QuestCell, 53, 53));
    auto* QuestLabel = QuestLine->AddChildToHorizontalBox(Label(LOCTEXT("QuestSpace", "Quest items"), 18, Brass));
    QuestLabel->SetPadding(FMargin(12, 0, 0, 0));
    QuestLabel->SetVerticalAlignment(VAlign_Center);
    Row(*BagColumn, *QuestLine, 12);
    PackQuickText = Label(FText::GetEmpty(), 15, Brass);
    PackQuickText->SetAutoWrapText(true);
    Row(*BagColumn, *PackQuickText, 12);

    auto* Portrait = Tree.ConstructWidget<UVerticalBox>();
    Column(*Columns, *Fit(Tree, *Portrait, 250, 0), 23);
    Row(*Portrait, *Label(LOCTEXT("Aelor", "Aelor"), 25, Ivory, true));
    auto* PortraitFrame = Tree.ConstructWidget<UOverlay>();
    PortraitFrame->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_MenuFrame"), true, FVector2D(250, 258)));
    HeroImage = Tree.ConstructWidget<UImage>();
    auto* HeroPlace = PortraitFrame->AddChildToOverlay(HeroImage);
    HeroPlace->SetPadding(FMargin(12));
    Row(*Portrait, *Fit(Tree, *PortraitFrame, 250, 258), 6);
    MeleeButton = NewButton(TEXT("PackMeleeSlot"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::ShowSlot, EAelorEquipmentSlot::Melee));
    MeleeText = Label(FText::GetEmpty(), 17);
    PutLabel(*MeleeButton, *MeleeText);
    Row(*Portrait, *Fit(Tree, *MeleeButton, 250, 49), 9);
    RangedButton = NewButton(TEXT("PackRangedSlot"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::ShowSlot, EAelorEquipmentSlot::Ranged));
    RangedText = Label(FText::GetEmpty(), 17);
    PutLabel(*RangedButton, *RangedText);
    Row(*Portrait, *Fit(Tree, *RangedButton, 250, 49), 5);
    ArmorButton = NewButton(TEXT("PackArmorSlot"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::ShowSlot, EAelorEquipmentSlot::Armor));
    ArmorText = Label(FText::GetEmpty(), 17);
    PutLabel(*ArmorButton, *ArmorText);
    Row(*Portrait, *Fit(Tree, *ArmorButton, 250, 49), 5);


    auto* Details = Tree.ConstructWidget<UVerticalBox>();
    Column(*Columns, *Fit(Tree, *Details, 295, 0), 28);
    Row(*Details, *Label(LOCTEXT("Details", "Selected item"), 20, Brass, true));
    NameText = Label(FText::GetEmpty(), 30, Ivory, true);
    NameText->SetAutoWrapText(true);
    Row(*Details, *NameText, 12);
    StateText = Label(FText::GetEmpty(), 17, Brass);
    StateText->SetAutoWrapText(true);
    Row(*Details, *StateText, 6);
    DetailText = Label(FText::GetEmpty(), 19);
    DetailText->SetAutoWrapText(true);
    Row(*Details, *DetailText, 8);
    SwordAction = NewButton(TEXT("PackEquip"), FSimpleDelegate::CreateUObject(this, &ThisClass::ChangeEquipment));
    SwordActionText = Label(FText::GetEmpty(), 18);
    PutLabel(*SwordAction, *SwordActionText);
    Row(*Details, *Fit(Tree, *SwordAction, 262, 54), 14);
    QuickAction = NewButton(TEXT("PackQuickSlot"), FSimpleDelegate::CreateUObject(this, &ThisClass::ChangeQuickItem));
    QuickActionText = Label(FText::GetEmpty(), 17);
    PutLabel(*QuickAction, *QuickActionText);
    Row(*Details, *Fit(Tree, *QuickAction, 262, 48), 14);
    StackActions = Tree.ConstructWidget<UHorizontalBox>();
    SplitAction = ButtonWithLabel(TEXT("PackSplit"), LOCTEXT("Split", "Split stack"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::BeginQuantity, false));
    DiscardAction = ButtonWithLabel(TEXT("PackDiscard"), LOCTEXT("Discard", "Discard"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::BeginQuantity, true));
    Column(*StackActions, *Fit(Tree, *SplitAction, 128, 54));
    Column(*StackActions, *Fit(Tree, *DiscardAction, 128, 54), 6);
    Row(*Details, *StackActions, 10);

    QuantityControls = Tree.ConstructWidget<UVerticalBox>();
    auto* AmountRow = Tree.ConstructWidget<UHorizontalBox>();
    LessQuantity = ButtonWithLabel(TEXT("PackLess"), LOCTEXT("Less", "−"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::AdjustQuantity, -1));
    MoreQuantity = ButtonWithLabel(TEXT("PackMore"), LOCTEXT("More", "+"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::AdjustQuantity, 1));
    QuantityText = Label(FText::GetEmpty(), 19, Brass);
    Column(*AmountRow, *Fit(Tree, *LessQuantity, 54, 52));
    QuantityText->SetJustification(ETextJustify::Center);
    AmountRow->AddChildToHorizontalBox(Fit(Tree, *QuantityText, 154, 52))->SetVerticalAlignment(VAlign_Center);
    Column(*AmountRow, *Fit(Tree, *MoreQuantity, 54, 52));
    Row(*QuantityControls, *AmountRow, 10);
    auto* DecisionRow = Tree.ConstructWidget<UHorizontalBox>();
    ConfirmStackAction = NewButton(TEXT("PackStackConfirm"), FSimpleDelegate::CreateUObject(this, &ThisClass::ConfirmQuantity));
    ConfirmStackText = Label(FText::GetEmpty(), 18);
    PutLabel(*ConfirmStackAction, *ConfirmStackText);
    auto* CancelStack = ButtonWithLabel(TEXT("PackStackCancel"), LOCTEXT("CancelStack", "Cancel"),
        FSimpleDelegate::CreateUObject(this, &ThisClass::CancelQuantity));
    Column(*DecisionRow, *Fit(Tree, *ConfirmStackAction, 166, 54));
    Column(*DecisionRow, *Fit(Tree, *CancelStack, 90, 54), 6);
    Row(*QuantityControls, *DecisionRow, 6);
    Row(*Details, *QuantityControls, 2);
    // Pack-wide feedback has its own inset lane, independent of the selected
    // item's description and stack controls in the right column.
    StatusText = Label(FText::GetEmpty(), 17, Brass);
    StatusText->SetWrapTextAt(630.f);
    StatusText->SetVisibility(ESlateVisibility::HitTestInvisible);
    UOverlaySlot* FeedbackPlace = Surface->AddChildToOverlay(Fit(Tree, *StatusText, 645, 42));
    FeedbackPlace->SetHorizontalAlignment(HAlign_Left);
    FeedbackPlace->SetVerticalAlignment(VAlign_Bottom);
    FeedbackPlace->SetPadding(FMargin(46, 0, 0, 16));

    auto Widget = Super::RebuildWidget();
    Refresh();
    return Widget;
}

bool UAelorInventoryPanel::Matches(FName Id) const
{
    const auto* Item = FAelorInventory::Find(Id);
    return Item && (Filter == EFilter::All ||
        (Filter == EFilter::Equipment && Item->Group == EAelorItemGroup::Equipment) ||
        (Filter == EFilter::Consumables && Item->Group == EAelorItemGroup::Consumables) ||
        (Filter == EFilter::Quest && Item->Group == EAelorItemGroup::Quest));
}

void UAelorInventoryPanel::Refresh()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !CapacityText) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    FName Selected;
    int32 Count = 0;
    VisibleBagIndices.Reset();
    for (int32 Index = 0; Index < Record.Bag.Num(); ++Index)
        if (Matches(Record.Bag[Index].Id)) VisibleBagIndices.Add(Index);
    for (int32 Index = 0; Index < Cells.Num(); ++Index)
    {
        const int32 BagIndex = VisibleBagIndices.IsValidIndex(Index) ? VisibleBagIndices[Index] : INDEX_NONE;
        const auto* Stack = Record.Bag.IsValidIndex(BagIndex) ? &Record.Bag[BagIndex] : nullptr;
        Cells[Index]->SetIsEnabled(Stack != nullptr);
        Style(*Cells[Index], true, Stack && Selection == BagIndex);
        Cells[Index]->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Escape);
        const auto* Definition = Stack ? FAelorInventory::Find(Stack->Id) : nullptr;
        SetIcon(*Icons[Index], Definition);
        Cells[Index]->SetToolTipText(Definition ? Definition->Name : FText::GetEmpty());
        Quantities[Index]->SetText(Stack && Stack->Quantity > 1
            ? FText::Format(LOCTEXT("StackCount", "×{0}"), FText::AsNumber(Stack->Quantity)) : FText::GetEmpty());
        if (Stack && Selection == BagIndex) { Selected = Stack->Id; Count = Stack->Quantity; }
    }
    const auto* QuestStack = !Record.Quest.IsEmpty() && Matches(Record.Quest[0].Id) ? &Record.Quest[0] : nullptr;
    QuestCell->SetIsEnabled(QuestStack != nullptr);
    Style(*QuestCell, true, QuestStack && Selection == QuestIndex);
    const auto* QuestDefinition = QuestStack ? FAelorInventory::Find(QuestStack->Id) : nullptr;
    SetIcon(*QuestIcon, QuestDefinition);
    QuestCell->SetToolTipText(QuestDefinition ? QuestDefinition->Name : FText::GetEmpty());
    if (QuestStack && Selection == QuestIndex) { Selected = QuestStack->Id; Count = QuestStack->Quantity; }
    UWidget* FirstItem = nullptr;
    for (const auto& Cell : Cells)
        if (Cell->GetIsEnabled()) { FirstItem = Cell.Get(); break; }
    if (!FirstItem && QuestStack) FirstItem = QuestCell;
    for (int32 Index = 0; Index < Tabs.Num(); ++Index)
    {
        Style(*Tabs[Index], false, static_cast<int32>(Filter) == Index);
        if (FirstItem) Tabs[Index]->SetNavigationRuleExplicit(EUINavigation::Down, FirstItem);
        else Tabs[Index]->SetNavigationRuleBase(EUINavigation::Down, EUINavigationRule::Stop);
    }
    CapacityText->SetText(FText::Format(LOCTEXT("Capacity", "Pack space    {0} / {1}"),
        FText::AsNumber(Record.Bag.Num()), FText::AsNumber(FAelorInventory::Capacity)));
    const auto* EquippedSword = Record.EquippedSword();
    MeleeText->SetText(EquippedSword
        ? (EquippedSword->Id == FAelorInventory::RidgeSword
            ? LOCTEXT("MeleeRidgewarden", "Melee   Ridgewarden")
            : FText::Format(LOCTEXT("MeleeWithSword", "Melee   {0}"), EquippedSword->Name))
        : LOCTEXT("MeleeEmpty", "Melee   Empty"));
    MeleeButton->SetToolTipText(EquippedSword ? EquippedSword->Name : FText::GetEmpty());
    MeleeButton->SetIsEnabled(true);
    const auto* EquippedBow = Record.EquippedBow();
    RangedText->SetText(EquippedBow ? FText::Format(LOCTEXT("RangedWithBow", "Ranged   {0}"), EquippedBow->Name)
        : LOCTEXT("RangedEmpty", "Ranged   Empty"));
    RangedButton->SetToolTipText(EquippedBow ? EquippedBow->Name : FText::GetEmpty());
    RangedButton->SetIsEnabled(true);
    const auto* EquippedArmor = FAelorInventory::Find(Record.InSlot(EAelorEquipmentSlot::Armor));
    ArmorText->SetText(EquippedArmor ? FText::Format(LOCTEXT("ArmorWithWard", "Armor   {0}"), EquippedArmor->Name)
        : LOCTEXT("ArmorEmpty", "Armor   Empty"));
    ArmorButton->SetIsEnabled(true);
    const auto* Item = FAelorInventory::Find(Selected);
    const bool bDraught = Selected == FAelorInventory::HealingDraught;
    const bool bBound = Record.QuickItem == FAelorInventory::HealingDraught;
    const FText Key = PC->QuickUseGlyph();
    PackQuickText->SetText(FText::Format(bBound ? LOCTEXT("PackQuickBound", "{0}   Healing Draught") :
        LOCTEXT("PackQuickEmpty", "{0}   Quickslot empty"), Key));
    QuickAction->SetVisibility(bDraught && Quantity == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    QuickActionText->SetText(FText::Format(bBound ? LOCTEXT("QuickClear", "Clear quickslot [{0}]") :
        LOCTEXT("QuickAssign", "Assign to quickslot [{0}]"), Key));
    const int32 SelectedCell = VisibleBagIndices.IndexOfByKey(Selection);
    if (bDraught && Cells.IsValidIndex(SelectedCell))
        Cells[SelectedCell]->SetNavigationRuleExplicit(EUINavigation::Right, QuickAction);
    NameText->SetText(Item ? Item->Name : LOCTEXT("NoSelection", "No item selected"));
    DetailText->SetText(Item ? Item->Description : LOCTEXT("SelectHelp", "Choose an item to see what you are carrying."));
    const bool bSword = Item && Item->Slot == EAelorEquipmentSlot::Melee;
    const bool bBow = Item && Item->Slot == EAelorEquipmentSlot::Ranged;
    const bool bArmor = Item && Item->Slot == EAelorEquipmentSlot::Armor;
    const bool bEquipment = bSword || bBow || bArmor;
    const bool bEquipped = bEquipment && Record.InSlot(Item->Slot) == Selected;
    FText Info;
    if (Item && Item->bProtected)
        Info = bEquipped ? LOCTEXT("EquippedProtected", "Equipped · Cannot be discarded") : LOCTEXT("Protected", "Cannot be discarded");
    else if (Item) Info = FText::Format(LOCTEXT("Quantity", "Quantity   {0}"), FText::AsNumber(Count));
    if (bSword)
    {
        const int32 Rate = FMath::RoundToInt(Item->SwordSwingRate * 100.f);
        Info = FText::Format(LOCTEXT("SwordStats", "Light strikes   {0} / {0} / {1}\nSwing speed   {2}%"),
            Item->SwordDamageBonus + FAelorItemDefinition::LightStrikeDamage, Item->SwordDamageBonus + FAelorItemDefinition::FinisherDamage, Rate);
        if (EquippedSword && !bEquipped)
            Info = FText::Format(LOCTEXT("SwordComparison", "{0}\nEquipped   {1} / {1} / {2}   ·   {3}%"),
                Info, EquippedSword->SwordDamageBonus + FAelorItemDefinition::LightStrikeDamage, EquippedSword->SwordDamageBonus + FAelorItemDefinition::FinisherDamage,
                FMath::RoundToInt(EquippedSword->SwordSwingRate * 100.f));
    }
    if (bBow)
    {
        FNumberFormattingOptions Seconds;
        Seconds.SetMinimumFractionalDigits(2);
        Seconds.SetMaximumFractionalDigits(2);
        Info = FText::Format(LOCTEXT("BowStats", "Full draw   {0} s\nFull-draw damage   {1}"),
            FText::AsNumber(Item->BowDrawSeconds, &Seconds), 48 + Item->BowDamageBonus);
        if (EquippedBow && !bEquipped)
            Info = FText::Format(LOCTEXT("BowComparison", "{0}\nEquipped   {1} s   ·   {2} damage"),
                Info, FText::AsNumber(EquippedBow->BowDrawSeconds, &Seconds), 48 + EquippedBow->BowDamageBonus);
    }
    if (bArmor)
    {
        Info = FText::Format(LOCTEXT("ArmorStats", "Incoming damage reduced by {0}%"), Item->ArmorReductionPercent);
        if (!bEquipped)
            Info = FText::Format(LOCTEXT("ArmorComparison", "{0}\nEquipped damage reduction   {1}%"),
                Info, EquippedArmor ? EquippedArmor->ArmorReductionPercent : 0);
    }
    if (bEquipment && Item->bProtected)
        Info = FText::Format(LOCTEXT("ProtectedStats", "{0}\nCannot be discarded"), Info);
    else if (bEquipped)
        Info = FText::Format(LOCTEXT("EquippedStats", "{0}\nUnequip before discarding"), Info);
    StateText->SetText(Info);
    SwordAction->SetVisibility(bEquipment && Quantity == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    SwordActionText->SetText(bBow
        ? (bEquipped ? LOCTEXT("UnequipBow", "Unequip bow") : LOCTEXT("EquipBow", "Equip in ranged slot"))
        : bArmor ? (bEquipped ? LOCTEXT("UnequipArmor", "Unequip armor") : LOCTEXT("EquipArmor", "Equip in armor slot"))
            : (bEquipped ? LOCTEXT("Unequip", "Unequip sword") : LOCTEXT("Equip", "Equip in melee slot")));
    if (bEquipment && Cells.IsValidIndex(SelectedCell))
        Cells[SelectedCell]->SetNavigationRuleExplicit(EUINavigation::Right, SwordAction);
    const bool bCanSplit = Item && Item->StackLimit > 1 && Count > 1;
    const bool bCanDiscard = Record.CanDiscard(Selected);
    StackActions->SetVisibility(Quantity == 0 && (bCanSplit || bCanDiscard)
        ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    SplitAction->SetVisibility(bCanSplit ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    DiscardAction->SetVisibility(bCanDiscard ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    QuantityControls->SetVisibility(Quantity > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    RefreshQuantity();
}

void UAelorInventoryPanel::ChangeFilter(EFilter Next)
{
    Quantity = 0;
    Filter = Next;
    Selection = INDEX_NONE;
    if (const auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        const auto& Record = PC->GetOpeningState().Inventory;
        if (Next == EFilter::Quest && !Record.Quest.IsEmpty())
            Selection = QuestIndex;
        else
            Selection = Record.Bag.IndexOfByPredicate([this](const auto& Stack) { return Matches(Stack.Id); });
    }
    StatusText->SetText(FText::GetEmpty());
    Refresh();
}

void UAelorInventoryPanel::SelectCell(int32 Index)
{
    if (Index == QuestIndex) Select(QuestIndex);
    else if (VisibleBagIndices.IsValidIndex(Index)) Select(VisibleBagIndices[Index]);
}

void UAelorInventoryPanel::Select(int32 Index)
{
    Quantity = 0;
    Selection = Index;
    StatusText->SetText(FText::GetEmpty());
    Refresh();
}

void UAelorInventoryPanel::ShowSlot(EAelorEquipmentSlot EquipmentSlot)
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    const FName ItemId = Record.InSlot(EquipmentSlot);
    const int32 Index = Record.Bag.IndexOfByPredicate([ItemId](const auto& Stack) { return Stack.Id == ItemId; });
    if (Index == INDEX_NONE) return;
    Filter = EFilter::All;
    Select(Index);
    Cells[Index]->SetKeyboardFocus();
}

void UAelorInventoryPanel::ChangeQuickItem()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    if (!Record.Bag.IsValidIndex(Selection) || Record.Bag[Selection].Id != FAelorInventory::HealingDraught) return;
    if (PC->SetQuickItem(Record.QuickItem.IsNone() ? FAelorInventory::HealingDraught : NAME_None))
        Refresh();
    StatusText->SetText(PC->FeedbackText());
}

void UAelorInventoryPanel::ChangeEquipment()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !Cells.IsValidIndex(Selection)) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    if (!Record.Bag.IsValidIndex(Selection)) return;
    const FName Id = Record.Bag[Selection].Id;
    const auto* Item = FAelorInventory::Find(Id);
    if (!Item || Item->Group != EAelorItemGroup::Equipment || Item->Slot == EAelorEquipmentSlot::None) return;
    ApplyEquipment(Id, Item->Slot, Record.InSlot(Item->Slot) != Id);
}

void UAelorInventoryPanel::ApplyEquipment(FName Id, EAelorEquipmentSlot TargetSlot, bool bEquip)
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || bClosing) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    const auto* Item = FAelorInventory::Find(Id);
    if (!Item || Item->Group != EAelorItemGroup::Equipment || Record.Count(Id) != 1 || Item->Slot != TargetSlot)
    {
        StatusText->SetText(LOCTEXT("WrongPackSlot", "That item does not fit this equipment slot."));
        return;
    }
    if (bEquip && Record.InSlot(TargetSlot) == Id)
    {
        StatusText->SetText(LOCTEXT("AlreadyEquipped", "That item is already equipped."));
        return;
    }
    if (PC->SetInventoryEquipment(Id, TargetSlot, bEquip))
    {
        if (Item->Slot == EAelorEquipmentSlot::Melee)
            if (auto* Hero = PC->GetPawn<AAelorOpeningPawn>())
                // The paused pawn has no animation tick to publish the new sword bone visibility.
                Hero->GetMesh()->RefreshBoneTransforms();
        Refresh();
        CaptureHero();
        StatusText->SetText(PC->FeedbackText());
    }
    else StatusText->SetText(PC->IsBowPreparing() && Item->Slot == EAelorEquipmentSlot::Ranged
        ? LOCTEXT("BowPreparing", "Preparing the bow. Try again in a moment.")
        : LOCTEXT("NotChanged", "Equipment cannot be changed during an encounter."));
}

void UAelorInventoryPanel::SortPack()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || bClosing) return;
    const auto& Bag = PC->GetOpeningState().Inventory.Bag;
    Quantity = 0;
    FName Selected;
    int32 Occurrence = 0;
    if (Bag.IsValidIndex(Selection))
    {
        Selected = Bag[Selection].Id;
        for (int32 Index = 0; Index < Selection; ++Index)
            if (Bag[Index].Id == Selected) ++Occurrence;
    }
    if (PC->SortInventory())
    {
        if (!Selected.IsNone())
            Selection = Bag.IndexOfByPredicate([&](const auto& Stack)
                { return Stack.Id == Selected && Occurrence-- == 0; });
    }
    Refresh();
    StatusText->SetText(PC->FeedbackText());
}

void UAelorInventoryPanel::BeginQuantity(bool bDiscard)
{
    const auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || bClosing || Quantity > 0) return;
    const auto& Record = PC->GetOpeningState().Inventory;
    if (!Record.Bag.IsValidIndex(Selection)) return;
    const auto& Stack = Record.Bag[Selection];
    const auto* Item = FAelorInventory::Find(Stack.Id);
    if (!Item || (bDiscard ? !Record.CanDiscard(Stack.Id) : (Item->StackLimit < 2 || Stack.Quantity < 2))) return;
    if (!bDiscard && Record.Bag.Num() >= FAelorInventory::Capacity)
    {
        StatusText->SetText(LOCTEXT("NeedSlot", "Free a pack slot to split this stack."));
        return;
    }
    StackIdAtPrompt = Stack.Id;
    StackCountAtPrompt = Stack.Quantity;
    bDiscardQuantity = bDiscard;
    Quantity = 1;
    StatusText->SetText(FText::GetEmpty());
    Refresh();
    ConfirmStackAction->SetKeyboardFocus();
}

void UAelorInventoryPanel::RefreshQuantity()
{
    if (Quantity <= 0) return;
    const int32 Maximum = StackCountAtPrompt - (bDiscardQuantity ? 0 : 1);
    QuantityText->SetText(FText::Format(LOCTEXT("Amount", "{0} of {1}"), Quantity, Maximum));
    LessQuantity->SetIsEnabled(Quantity > 1);
    MoreQuantity->SetIsEnabled(Quantity < Maximum);
    ConfirmStackText->SetText(bDiscardQuantity ? LOCTEXT("ConfirmDrop", "Confirm discard") :
        LOCTEXT("ConfirmSplit", "Confirm split"));
}

void UAelorInventoryPanel::AdjustQuantity(int32 Delta)
{
    if (Quantity > 0)
    {
        Quantity = FMath::Clamp(Quantity + Delta, 1, StackCountAtPrompt - (bDiscardQuantity ? 0 : 1));
        RefreshQuantity();
        if ((Delta < 0 && !LessQuantity->GetIsEnabled()) || (Delta > 0 && !MoreQuantity->GetIsEnabled()))
            ConfirmStackAction->SetKeyboardFocus();
    }
}

void UAelorInventoryPanel::ConfirmQuantity()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || bClosing || Quantity <= 0) return;
    const int32 ConfirmedAmount = Quantity;
    Quantity = 0;
    const bool bChanged = PC->ChangePackStack(Selection, StackIdAtPrompt, StackCountAtPrompt,
        ConfirmedAmount, bDiscardQuantity);
    if (bChanged && bDiscardQuantity && ConfirmedAmount == StackCountAtPrompt) Selection = INDEX_NONE;
    Refresh();
    StatusText->SetText(PC->FeedbackText());
    const int32 Cell = VisibleBagIndices.IndexOfByKey(Selection);
    if (Selection != INDEX_NONE && Cells.IsValidIndex(Cell)) Cells[Cell]->SetKeyboardFocus();
    else if (Tabs.IsValidIndex(static_cast<int32>(Filter))) Tabs[static_cast<int32>(Filter)]->SetKeyboardFocus();
}

void UAelorInventoryPanel::CancelQuantity()
{
    if (Quantity <= 0) return;
    Quantity = 0;
    Refresh();
    (bDiscardQuantity ? DiscardAction : SplitAction)->SetKeyboardFocus();
}

FReply UAelorInventoryPanel::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (!bClosing && Event.GetEffectingButton() == EKeys::LeftMouseButton)
        if (const auto* PC = GetOwningPlayer<AAelorOpeningController>())
        {
            const auto& Bag = PC->GetOpeningState().Inventory.Bag;
            for (int32 Cell = 0; Cell < VisibleBagIndices.Num(); ++Cell)
            {
                const int32 Index = VisibleBagIndices[Cell];
                if (!Bag.IsValidIndex(Index) || !Cells[Cell]->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
                    continue;
                const auto* Item = FAelorInventory::Find(Bag[Index].Id);
                if (!Item || Item->Group != EAelorItemGroup::Equipment) break;
                PressedCell = Cell;
                return FReply::Handled().CaptureMouse(TakeWidget()).DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
            }
        }
    return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

FReply UAelorInventoryPanel::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (PressedCell != INDEX_NONE && Event.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        const int32 Cell = PressedCell;
        PressedCell = INDEX_NONE;
        if (!bClosing && Cells.IsValidIndex(Cell) &&
            Cells[Cell]->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
        {
            SelectCell(Cell);
            Cells[Cell]->SetKeyboardFocus();
        }
        return FReply::Handled().ReleaseMouseCapture();
    }
    return Super::NativeOnMouseButtonUp(Geometry, Event);
}

void UAelorInventoryPanel::NativeOnDragDetected(const FGeometry& Geometry, const FPointerEvent& Event, UDragDropOperation*& Operation)
{
    const int32 Cell = PressedCell;
    PressedCell = INDEX_NONE;
    if (bClosing || !VisibleBagIndices.IsValidIndex(Cell)) return;
    const auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC) return;
    const auto& Bag = PC->GetOpeningState().Inventory.Bag;
    const int32 Index = VisibleBagIndices[Cell];
    if (!Bag.IsValidIndex(Index)) return;
    const auto* Item = FAelorInventory::Find(Bag[Index].Id);
    if (!Item || Item->Group != EAelorItemGroup::Equipment) return;
    Select(Index);
    Cells[Cell]->SetKeyboardFocus();
    Operation = NewObject<UDragDropOperation>(this);
    Operation->Payload = this;
    Operation->Tag = Item->Id.ToString();
    auto* Icon = NewObject<UImage>(Operation);
    SetIcon(*Icon, Item);
    Icon->SetDesiredSizeOverride(FVector2D(48, 48));
    Operation->DefaultDragVisual = Icon;
    Operation->Pivot = EDragPivot::CenterCenter;
}

bool UAelorInventoryPanel::NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
    if (bClosing || !Operation || Operation->Payload != this) return false;
    const auto At = Event.GetScreenSpacePosition();
    const auto TargetSlot = MeleeButton->GetCachedGeometry().IsUnderLocation(At) ? EAelorEquipmentSlot::Melee
        : RangedButton->GetCachedGeometry().IsUnderLocation(At) ? EAelorEquipmentSlot::Ranged
        : ArmorButton->GetCachedGeometry().IsUnderLocation(At) ? EAelorEquipmentSlot::Armor
        : EAelorEquipmentSlot::None;
    if (TargetSlot == EAelorEquipmentSlot::None) return false;
    ApplyEquipment(FName(*Operation->Tag), TargetSlot, true);
    return true;
}

void UAelorInventoryPanel::Close()
{
    if (bClosing) return;
    bClosing = true;
    PressedCell = INDEX_NONE;
    if (const auto* Drag = UWidgetBlueprintLibrary::GetDragDroppingContent(); Drag && Drag->Payload == this)
        UWidgetBlueprintLibrary::CancelDragDrop();
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->CloseInventory();
}

void UAelorInventoryPanel::CaptureHero()
{
    FTSTicker::GetCoreTicker().RemoveTicker(PortraitTicker);
    if (!HeroImage) return;
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    APawn* Pawn = PC ? PC->GetPawn().Get() : nullptr;
    if (!Pawn) return;
    TInlineComponentArray<UMeshComponent*> Meshes(Pawn);
    for (UMeshComponent* Mesh : Meshes)
        if (Mesh->IsVisible()) Mesh->PrestreamTextures(2.f, true);
    HeroImage->SetRenderOpacity(0.f);
    // The game world is paused. Let the core ticker advance render commands for
    // a newly equipped mesh and refresh the first capture after resources settle.
    PortraitTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
        [this, Frame = 0](float) mutable
        {
            ++Frame;
            if (Frame == 2 || Frame == 5 || Frame == 9) RenderHeroPortrait();
            if (Frame == 6 && CaptureActor.IsValid() && HeroImage) HeroImage->SetRenderOpacity(1.f);
            return Frame < 9;
        }));
}

void UAelorInventoryPanel::RenderHeroPortrait()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    APawn* Pawn = PC ? PC->GetPawn().Get() : nullptr;
    if (!Pawn || !HeroImage || !GetWorld()) return;
    auto* Camera = CaptureActor.Get();
    if (!Camera)
    {
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transient;
        Camera = GetWorld()->SpawnActor<ASceneCapture2D>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        if (!Camera) return;
        CaptureActor = Camera;
        HeroTexture = NewObject<UTextureRenderTarget2D>(this);
        HeroTexture->RenderTargetFormat = RTF_RGBA8;
        HeroTexture->ClearColor = FLinearColor(.022f, .018f, .013f, 1.f);
        HeroTexture->InitAutoFormat(384, 512);
        HeroTexture->UpdateResourceImmediate(true);
        auto* Scene = Camera->GetCaptureComponent2D();
        Scene->TextureTarget = HeroTexture;
        Scene->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        Scene->bCaptureEveryFrame = false;
        Scene->bCaptureOnMovement = false;
        Scene->CaptureSource = SCS_FinalColorLDR;
        // Keep portrait lights out of the player's view and chapter lights out of the portrait.
        Scene->ViewLightingChannels.bViewChannel0 = false;
        Scene->ViewLightingChannels.bViewChannel1 = true;
        Scene->ShowFlags.SetAtmosphere(false);
        Scene->ShowFlags.SetFog(false);
        Scene->ShowFlags.SetVolumetricFog(false);
        Scene->ShowFlags.SetEyeAdaptation(false);
        Scene->ShowFlags.SetMotionBlur(false);
        Scene->ShowFlags.SetBloom(false);
        Scene->ShowFlags.SetDynamicShadows(false);
        Scene->ShowFlags.SetSkyLighting(false);
        Scene->ShowFlags.SetGlobalIllumination(false);
        Scene->ShowFlags.SetVignette(false);
        const auto AddPortraitLight = [&](const FVector& Position, const FLinearColor& Color, float Lumens)
        {
            auto* Light = NewObject<UPointLightComponent>(Camera, NAME_None, RF_Transient);
            Camera->AddInstanceComponent(Light);
            Light->SetupAttachment(Scene);
            Light->SetRelativeLocation(Position);
            Light->SetMobility(EComponentMobility::Movable);
            Light->ViewLightingChannels.bViewChannel0 = false;
            Light->ViewLightingChannels.bViewChannel1 = true;
            Light->SetIntensityUnits(ELightUnits::Lumens);
            Light->SetIntensity(Lumens);
            Light->SetAttenuationRadius(550.f);
            Light->SetLightColor(Color);
            Light->SetCastShadows(false);
            Light->RegisterComponent();
        };
        AddPortraitLight(FVector(124, -95, 98), FLinearColor(1.f, .88f, .75f), 620.f);
        AddPortraitLight(FVector(133, 110, 18), FLinearColor(.77f, .87f, 1.f), 260.f);
        FSlateBrush Portrait;
        Portrait.SetResourceObject(HeroTexture);
        Portrait.DrawAs = ESlateBrushDrawType::Image;
        Portrait.ImageSize = FVector2D(226, 290);
        HeroImage->SetBrush(Portrait);
        HeroImage->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
    const FVector Centre = Pawn->GetActorLocation() + FVector(0, 0, 3);
    const auto* Hero = Cast<AAelorOpeningPawn>(Pawn);
    const double Side = Hero && Hero->IsBowActive() ? -154. : 154.;
    const FVector At = Centre + Pawn->GetActorForwardVector() * 265. +
        Pawn->GetActorRightVector() * Side + FVector(0, 0, 16);
    auto* Scene = Camera->GetCaptureComponent2D();
    FVector Focus = Centre;
    const auto* Blade = Pawn->FindComponentByClass<UAelorPatrolBladeComponent>();
    const bool bBladeInHand = Blade && Blade->IsVisible() && Blade->DoesSocketExist(UAelorPatrolBladeComponent::BladeTip);
    Scene->FOVAngle = bBladeInHand ? 41.f : 37.f;
    if (bBladeInHand)
    {
        const FVector ViewRight = FRotationMatrix((Centre - At).Rotation()).GetUnitAxis(EAxis::Y);
        const FVector BladeTip = Blade->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip);
        const double BladeWidth = FVector::DotProduct(BladeTip - Centre, ViewRight);
        Focus += ViewRight * FMath::Clamp(BladeWidth * .35, -54., 54.);
    }
    Camera->SetActorLocationAndRotation(At, (Focus - At).Rotation());
    Scene->ClearShowOnlyComponents();
    TInlineComponentArray<UMeshComponent*> Meshes(Pawn);
    for (UMeshComponent* Mesh : Meshes)
        if (Mesh->IsVisible()) Scene->ShowOnlyComponent(Mesh);
    Scene->CaptureScene();
}

void UAelorInventoryPanel::ReleaseHero()
{
    FTSTicker::GetCoreTicker().RemoveTicker(PortraitTicker);
    PortraitTicker.Reset();
    if (auto* Camera = CaptureActor.Get()) Camera->Destroy();
    CaptureActor.Reset();
    if (HeroImage) HeroImage->SetBrush(FSlateBrush());
    HeroTexture = nullptr;
}

#undef LOCTEXT_NAMESPACE
