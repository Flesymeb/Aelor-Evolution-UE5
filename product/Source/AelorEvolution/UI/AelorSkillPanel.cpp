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
    auto* FrameArt = Frame->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_MenuFrame"), true, FVector2D(720, 495)));
    FrameArt->SetHorizontalAlignment(HAlign_Fill);
    FrameArt->SetVerticalAlignment(VAlign_Fill);
    auto* Body = Tree.ConstructWidget<UVerticalBox>();
    Frame->AddChildToOverlay(Body)->SetPadding(FMargin(36, 28));
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("Title", "Skills"), 30.f, FLinearColor(.95f, .78f, .48f), true), 0);
    Balance = AelorTheme::Text(Tree, FText::GetEmpty(), 18.f);
    Row(*Body, Balance, 6);
    auto* PierceRow = Tree.ConstructWidget<UHorizontalBox>();
    auto* Icon = Tree.ConstructWidget<USizeBox>();
    Icon->SetWidthOverride(56);
    Icon->SetHeightOverride(56);
    auto* IconArt = Tree.ConstructWidget<UOverlay>();
    Icon->AddChild(IconArt);
    IconArt->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_IconSlot"), true, FVector2D(56, 56)));
    IconArt->AddChildToOverlay(AelorTheme::Image(Tree, TEXT("T_ArrowIcon"), false, FVector2D(40, 40)))->SetPadding(FMargin(8));
    PierceRow->AddChildToHorizontalBox(Icon);
    auto* Description = Tree.ConstructWidget<UVerticalBox>();
    PierceRow->AddChildToHorizontalBox(Description)->SetPadding(FMargin(16, 0, 0, 0));
    Row(*Description, AelorTheme::Text(Tree, LOCTEXT("Pierce", "Precision Pierce"), 23.f), 0);
    auto* PierceDescription = AelorTheme::Text(Tree,
        LOCTEXT("PierceDescription", "One charged arrow pierces lined-up foes. Cover and shields stop it."), 16.f);
    PierceDescription->SetWrapTextAt(515.f);
    Row(*Description, PierceDescription, 4);
    Row(*Body, PierceRow, 19);
    if (const auto* Hero = Cast<AAelorOpeningPawn>(GetOwningPlayerPawn()))
        Row(*Body, AelorTheme::Text(Tree, FText::Format(
            LOCTEXT("PierceBinding", "While aiming, hold and release {0}"), Hero->PierceGlyph()), 16.f), 6);
    Learn = Tree.ConstructWidget<UButton>(UButton::StaticClass(), TEXT("LearnPrecisionPierce"));
    LearnLabel = ButtonLabel(Tree, *Learn, FText::GetEmpty());
    Learn->OnClicked.AddDynamic(this, &ThisClass::ConfirmPierce);
    auto* LearnSlot = Body->AddChildToVerticalBox(Learn);
    LearnSlot->SetHorizontalAlignment(HAlign_Left);
    LearnSlot->SetPadding(FMargin(0, 10, 0, 0));
    Notice = AelorTheme::Text(Tree, FText::GetEmpty(), 17.f);
    Notice->SetVisibility(ESlateVisibility::Collapsed);
    Row(*Body, Notice, 6);
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("OtherSkills", "Other techniques"), 20.f), 17);
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("PlannedSword", "Whirlwind Slash · Level 5 · 1 point     |     Heavy Cleave · Level 10 · 2 points"), 16.f), 5);
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("PlannedLamp", "Fire · Level 20 · 4 points     |     Lightning · Level 25 · 5 points"), 16.f), 3);
    Row(*Body, AelorTheme::Text(Tree, LOCTEXT("Planned", "These techniques are currently unavailable."), 16.f,
        FLinearColor(.75f, .68f, .57f)), 3);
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
    const bool bEligible = State.Level >= FOpeningState::PierceLevel;
    const bool bEnoughPoints = State.SkillPoints >= FOpeningState::PierceCost;
    Learn->SetIsEnabled(!State.KnowsPierce() && bEligible && bEnoughPoints);
    LearnLabel->SetText(State.KnowsPierce() ? LOCTEXT("Learned", "Learned") :
        !bEligible ? LOCTEXT("Locked", "Requires level 15 · 3 points") :
        !bEnoughPoints ? LOCTEXT("Short", "Requires 3 skill points") : LOCTEXT("Learn", "Learn · 3 points"));
}

void UAelorSkillPanel::ConfirmPierce()
{
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        const FText Result = PC->LearnPierce();
        Notice->SetText(Result);
        Notice->SetVisibility(Result.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    }
    Refresh();
    if (!Learn->GetIsEnabled()) SetKeyboardFocus();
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

FText AAelorOpeningController::LearnPierce()
{
    if (Mode != EMode::Skills || State.KnowsPierce() || State.Level < FOpeningState::PierceLevel ||
        State.SkillPoints < FOpeningState::PierceCost) return FText::GetEmpty();

    State.ActiveSkills |= FOpeningState::PrecisionPierce;
    State.SkillPoints -= FOpeningState::PierceCost;
    bool bSaved;
    if (IsMeadow())
        bSaved = WriteMeadowCheckpoint();
    else if (IsRiverside())
        bSaved = SaveRiversideProgress();
    else
        bSaved = SaveVillageProgress();
    if (!bSaved)
    {
        State.ActiveSkills &= ~FOpeningState::PrecisionPierce;
        State.SkillPoints += FOpeningState::PierceCost;
        return LOCTEXT("SaveFailed", "Checkpoint unavailable. Try learning again.");
    }
    if (IsMeadow()) bMeadowCheckpointWritten = true;
    else if (IsRiverside()) bRiversideSavePending = false;
    else bCheckpointWritten = true;
    OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: learned Precision Pierce at level %d points=%d"), State.Level, State.SkillPoints);
    return LOCTEXT("Saved", "Precision Pierce learned and saved.");
}
#undef LOCTEXT_NAMESPACE
