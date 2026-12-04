#include "UI/AelorSkillPanel.h"
#include "UI/AelorTheme.h"
#include "UI/AelorOpeningUI.h"
#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Chapters/MeadowWyvern.h"
#include "Core/ChapterDirectorSubsystem.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Input/Events.h"
#include "InputMappingContext.h"

#define LOCTEXT_NAMESPACE "AelorSkills"
namespace
{
void Row(UVerticalBox& Box, UWidget* Widget, float Top)
{
    Box.AddChildToVerticalBox(Widget)->SetPadding(FMargin(0, Top, 0, 0));
}

UTextBlock* ButtonLabel(UWidgetTree& Tree, UButton& Button, const FText& Label)
{
    FButtonStyle Style = Button.GetStyle();
    Style.SetNormal(AelorTheme::Art(TEXT("T_Button"), true));
    Style.SetHovered(AelorTheme::Art(TEXT("T_ButtonHover"), true));
    Style.SetPressed(AelorTheme::Art(TEXT("T_ButtonPressed"), true));
    Style.SetDisabled(AelorTheme::Art(TEXT("T_Button"), true));
    Button.SetStyle(Style);
    auto* Text = AelorTheme::Text(Tree, Label, 18.f);
    auto* LabelSlot = CastChecked<UButtonSlot>(Button.AddChild(Text));
    LabelSlot->SetPadding(FMargin(22, 14));
    LabelSlot->SetHorizontalAlignment(HAlign_Center);
    LabelSlot->SetVerticalAlignment(VAlign_Center);
    return Text;
}
}

void UAelorSkillPanel::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    SetIsFocusable(true);
}

TSharedRef<SWidget> UAelorSkillPanel::RebuildWidget()
{
    if (WidgetTree->RootWidget) return Super::RebuildWidget();
    auto& Tree = *WidgetTree;
    auto* Root = Tree.ConstructWidget<UCanvasPanel>();
    Tree.RootWidget = Root;
    auto* Scale = Tree.ConstructWidget<UScaleBox>();
    Scale->SetStretch(EStretch::ScaleToFit);
    Scale->SetStretchDirection(EStretchDirection::DownOnly);
    auto* ScaleSlot = Root->AddChildToCanvas(Scale);
    ScaleSlot->SetAnchors(FAnchors(0, 0, 1, 1));
    ScaleSlot->SetOffsets(FMargin(30));
    auto* Frame = Tree.ConstructWidget<UOverlay>();
    Scale->AddChild(Frame);
    auto* FrameArt = Frame->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_MenuFrame"), true, FVector2D(940, 610)));
    FrameArt->SetHorizontalAlignment(HAlign_Fill);
    FrameArt->SetVerticalAlignment(VAlign_Fill);
    auto* Body = Tree.ConstructWidget<UVerticalBox>();
    Frame->AddChildToOverlay(Body)->SetPadding(FMargin(36, 28));
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("Title", "Skills"), 30.f, FLinearColor(.95f, .78f, .48f), true), 0);
    Balance = AelorTheme::Text(Tree, FText::GetEmpty(), 18.f);
    Row(*Body, Balance, 6);
    const auto* Hero = Cast<AAelorOpeningPawn>(GetOwningPlayerPawn());
    using FConfirm = void (UAelorSkillPanel::*)();
    const FConfirm ConfirmActions[] = {&ThisClass::ConfirmWhirlwind, &ThisClass::ConfirmCleave,
        &ThisClass::ConfirmPierce, &ThisClass::ConfirmFire, &ThisClass::ConfirmLightning};
    for (const FAelorSkill& Skill : AelorSkills())
    {
        auto* SkillRow = Tree.ConstructWidget<UHorizontalBox>();
        auto* IconArt = Tree.ConstructWidget<UOverlay>();
        IconArt->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_IconSlot"), true, FVector2D(52, 52)));
        IconArt->AddChildToOverlay(AelorTheme::Image(Tree, *Skill.Icon.ToString(), false, FVector2D(36, 36)))
            ->SetPadding(FMargin(8));
        SkillRow->AddChildToHorizontalBox(IconArt)->SetVerticalAlignment(VAlign_Center);
        auto* Description = Tree.ConstructWidget<UVerticalBox>();
        auto* DescriptionSlot = SkillRow->AddChildToHorizontalBox(Description);
        DescriptionSlot->SetPadding(FMargin(12, 0, 12, 0));
        DescriptionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Row(*Description, AelorTheme::Text(Tree, Hero ? FText::Format(
            LOCTEXT("SkillTitle", "{0}  [{1}]"), Skill.Name, Hero->SkillGlyph(Skill.Id)) : Skill.Name, 21.f), 0);
        auto* Detail = AelorTheme::Text(Tree, Skill.Description, 16.f);
        Detail->SetWrapTextAt(515.f);
        Row(*Description, Detail, 2);
        auto* Learn = Tree.ConstructWidget<UButton>();
        LearnButtons.Add(Learn);
        LearnLabels.Add(ButtonLabel(Tree, *Learn, FText::GetEmpty()));
        static const FName ConfirmNames[] = {GET_FUNCTION_NAME_CHECKED(ThisClass, ConfirmWhirlwind),
            GET_FUNCTION_NAME_CHECKED(ThisClass, ConfirmCleave), GET_FUNCTION_NAME_CHECKED(ThisClass, ConfirmPierce),
            GET_FUNCTION_NAME_CHECKED(ThisClass, ConfirmFire), GET_FUNCTION_NAME_CHECKED(ThisClass, ConfirmLightning)};
        const int32 Index = static_cast<int32>(Skill.Id);
        Learn->OnClicked.__Internal_AddDynamic(this, ConfirmActions[Index], ConfirmNames[Index]);
        auto* ButtonWidth = Tree.ConstructWidget<USizeBox>();
        ButtonWidth->SetWidthOverride(245);
        ButtonWidth->AddChild(Learn);
        SkillRow->AddChildToHorizontalBox(ButtonWidth)->SetVerticalAlignment(VAlign_Center);
        Row(*Body, SkillRow, 12);
    }
    Notice = AelorTheme::Text(Tree, FText::GetEmpty(), 17.f);
    Notice->SetVisibility(ESlateVisibility::Collapsed);
    Row(*Body, Notice, 8);
    auto* Back = Tree.ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CloseSkills"));
    ButtonLabel(Tree, *Back, LOCTEXT("Back", "Back"));
    Back->OnClicked.AddDynamic(this, &ThisClass::Close);
    auto* BackSlot = Body->AddChildToVerticalBox(Back);
    BackSlot->SetHorizontalAlignment(HAlign_Right);
    BackSlot->SetPadding(FMargin(0, 9, 0, 0));
    return Super::RebuildWidget();
}

void UAelorSkillPanel::Refresh()
{
    const auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !Balance) return;
    const auto& State = PC->GetOpeningState();
    Balance->SetText(FText::Format(LOCTEXT("Balance", "Level {0}  ·  {1} skill {1}|plural(one=point,other=points)"),
        State.Level, State.SkillPoints));
    for (const FAelorSkill& Skill : AelorSkills())
    {
        const int32 Index = static_cast<int32>(Skill.Id);
        const bool bKnown = State.Knows(Skill.Id);
        const bool bEligible = State.Level >= Skill.Level;
        const bool bEnoughPoints = State.SkillPoints >= Skill.Cost;
        LearnButtons[Index]->SetIsEnabled(!bKnown && bEligible && bEnoughPoints);
        LearnLabels[Index]->SetText(bKnown ? LOCTEXT("Learned", "Learned") : !bEligible ?
            FText::Format(LOCTEXT("Locked", "Level {0} · {1} {1}|plural(one=point,other=points)"), Skill.Level, Skill.Cost) :
            !bEnoughPoints ? FText::Format(LOCTEXT("Short", "Requires {0} {0}|plural(one=point,other=points)"), Skill.Cost) :
            FText::Format(LOCTEXT("Learn", "Learn · {0} {0}|plural(one=point,other=points)"), Skill.Cost));
    }
}

void UAelorSkillPanel::Confirm(EAelorSkill Skill)
{
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        const FText Result = PC->LearnSkill(Skill);
        Notice->SetText(Result);
        Notice->SetVisibility(Result.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    }
    Refresh();
    if (!LearnButtons[static_cast<int32>(Skill)]->GetIsEnabled()) SetKeyboardFocus();
}

void UAelorSkillPanel::Close()
{
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->CloseSkills();
}

FReply UAelorSkillPanel::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    const auto* Hero = Cast<AAelorOpeningPawn>(GetOwningPlayerPawn());
    if (Event.GetKey() == EKeys::Escape || (Hero && Event.GetKey() == Hero->SkillPanelKey()))
    {
        if (!Event.IsRepeat()) PendingClose = Event.GetKey();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UAelorSkillPanel::NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (PendingClose.IsValid() && Event.GetKey() == PendingClose)
    {
        PendingClose = FKey();
        Close();
        return FReply::Handled();
    }
    return Super::NativeOnKeyUp(Geometry, Event);
}

FKey AAelorOpeningPawn::SkillPanelKey() const
{
    for (const auto& Entry : Mapping->GetMappings())
        if (Entry.Action == SkillPanelAction) return Entry.Key;
    return FKey();
}

void AAelorOpeningPawn::ToggleSkills()
{
    if (auto* PC = Cast<AAelorOpeningController>(Controller)) PC->OpenSkills();
}

void AAelorOpeningController::OpenSkills()
{
    if (!IsPlaying() || State.CurrentHealth <= 0 || Director()->IsPending()) return;
    auto* Hero = Cast<AAelorOpeningPawn>(GetPawn());
    if (!Hero || Hero->IsBusyForInventory()) return;
    const auto* MeadowTarget = IsMeadow() ? Cast<AAelorMeadowGuard>(MeadowObjective()) : nullptr;
    const bool bMeadowThreat = (BridgeWyvern.IsValid() && !BridgeWyvern->IsDefeated()) ||
        (MeadowTarget && FVector::DistSquared2D(Hero->GetActorLocation(), MeadowTarget->GetActorLocation()) <
            FMath::Square(1800.)) || !MeadowAttackOwners.IsEmpty();
    if (bMeadowThreat || VillageCombatUncommitted() || ActiveRiversideBoss())
    {
        SetFeedback(LOCTEXT("CombatLock", "Move to safety to learn skills."), 2.5f);
        return;
    }
    auto* Panel = CreateWidget<UAelorSkillPanel>(this, UAelorSkillPanel::StaticClass());
    if (!Panel || !SetPause(true)) return;
    Mode = EMode::Skills;
    Hero->CancelStrike();
    Hero->CancelBow();
    Hero->StopJumping();
    Hero->ConsumeMovementInputVector();
    Hero->GetCharacterMovement()->StopMovementImmediately();
    if (HUD) HUD->SetVisibility(ESlateVisibility::Collapsed);
    SkillPanel = Panel;
    Panel->AddToViewport(10);
    Panel->Refresh();
    Hero->StopSprint();
    FlushPressedKeys();
    bShowMouseCursor = true;
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Panel->TakeWidget());
    Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input);
}

void AAelorOpeningController::CloseSkills()
{
    if (Mode != EMode::Skills) return;
    SkillPanel->RemoveFromParent();
    SkillPanel = nullptr;
    Mode = EMode::Playing;
    SetPause(false);
    if (HUD) HUD->SetVisibility(ESlateVisibility::HitTestInvisible);
    BindGameInput();
}

FText AAelorOpeningController::LearnSkill(EAelorSkill Id)
{
    const FAelorSkill& Skill = AelorSkill(Id);
    if (Mode != EMode::Skills || State.Knows(Id) || State.Level < Skill.Level ||
        State.SkillPoints < Skill.Cost) return FText::GetEmpty();

    State.ActiveSkills |= Skill.SaveBit;
    State.SkillPoints -= Skill.Cost;
    bool bSaved;
    if (IsMeadow())
        bSaved = WriteMeadowCheckpoint();
    else if (IsRiverside())
        bSaved = SaveRiversideProgress();
    else
        bSaved = SaveVillageProgress();
    if (!bSaved)
    {
        State.ActiveSkills &= ~Skill.SaveBit;
        State.SkillPoints += Skill.Cost;
        return LOCTEXT("SaveFailed", "Checkpoint unavailable. Try learning again.");
    }
    if (IsMeadow()) bMeadowCheckpointWritten = true;
    else if (IsRiverside()) bRiversideSavePending = false;
    else bCheckpointWritten = true;
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: learned %s at level %d points=%d"), *Skill.Name.ToString(), State.Level, State.SkillPoints);
    return FText::Format(LOCTEXT("Saved", "{0} learned and saved."), Skill.Name);
}
#undef LOCTEXT_NAMESPACE
