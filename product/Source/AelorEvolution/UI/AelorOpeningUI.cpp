#include "Chapters/RiversideRampage.h"
#include "UI/AelorOpeningUI.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Chapters/MeadowWyvern.h"
#include "UI/AelorTheme.h"
#include "Chapters/Ch01_Village.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "AudioDevice.h"
#include "Core/AelorControls.h"
#include "CommonButtonBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/ComboBoxString.h"
#include "Components/Slider.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/World.h"
#include "Input/Events.h"
#include "Engine/Texture2D.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "AelorOpeningUI"
namespace AelorTheme
{
const FLinearColor Ivory(.94f, .88f, .72f);
const FLinearColor Gold(.92f, .72f, .43f);
const FLinearColor Muted(.74f, .68f, .56f);
const FName ButtonNames[] = {TEXT("NewGame"), TEXT("Continue"), TEXT("Quit"), TEXT("Resume"), TEXT("ReturnToTitle"), TEXT("Options")};

FSlateFontInfo Font(float Size, bool bDisplay = false)
{
    const FString Path = bDisplay ? TEXT("/Game/Aelor/Frontend/Fonts/F_AelorDisplay.F_AelorDisplay")
        : TEXT("/Game/Aelor/Frontend/Fonts/F_AelorBody.F_AelorBody");
    if (auto* Asset = LoadObject<UFont>(nullptr, *Path))
    {
        auto& Composite = Asset->GetMutableInternalCompositeFont();
        if (Composite.FallbackTypeface.Typeface.Fonts.IsEmpty())
        {
            if (const auto* CJK = LoadObject<UFontFace>(nullptr, TEXT("/Game/Evolution/UI/F_CJK.F_CJK")))
            {
                auto& Entry = Composite.FallbackTypeface.Typeface.Fonts.Emplace_GetRef(FName(TEXT("Regular")));
                Entry.Font = FFontData(CJK);
#if WITH_EDITORONLY_DATA
                Composite.MakeDirty();
#endif
            }
        }
        return FSlateFontInfo(Asset, Size);
    }
    return FCoreStyle::GetDefaultFontStyle(bDisplay ? TEXT("Bold") : TEXT("Regular"), Size);
}

FSlateBrush Art(const TCHAR* Key, bool bSlice, FVector2D Size)
{
    FSlateBrush Brush;
    Brush.ImageSize = Size;
    Brush.Margin = FMargin(.2f);
    const FString Path = FCString::Strcmp(Key, TEXT("T_TitleBackdrop")) == 0
        ? TEXT("/Game/Aelor/Frontend/Art/T_HomewardValley.T_HomewardValley")
        : FCString::Strncmp(Key, TEXT("/Game/"), 6) == 0
            ? FString::Printf(TEXT("%s.%s"), Key, *FPaths::GetCleanFilename(Key))
            : FString::Printf(TEXT("/Game/Evolution/UI/%s.%s"), Key, Key);
    if (auto* Texture = LoadObject<UTexture2D>(nullptr, *Path))
    {
        Brush.SetResourceObject(Texture);
        Brush.DrawAs = bSlice ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
    }
    else Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
    return Brush;
}

UTextBlock* Text(UWidgetTree& Tree, FText Value, float Size, FLinearColor Color, bool bDisplay)
{
    auto* Label = Tree.ConstructWidget<UTextBlock>();
    Label->SetText(Value);
    Label->SetFont(Font(Size, bDisplay));
    Label->SetColorAndOpacity(FSlateColor(Color));
    Label->SetShadowOffset(FVector2D(1.5, 2));
    Label->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, .9f));
    return Label;
}

UCanvasPanelSlot* At(UCanvasPanel& Panel, UWidget& Widget, FVector2D Anchor, FVector2D Alignment, FVector2D Offset)
{
    auto* Place = Panel.AddChildToCanvas(&Widget);
    Place->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
    Place->SetAlignment(Alignment);
    Place->SetAutoSize(true);
    Place->SetPosition(Offset);
    return Place;
}

UImage* Image(UWidgetTree& Tree, const TCHAR* Key, bool bSlice, FVector2D Size)
{
    auto* View = Tree.ConstructWidget<UImage>();
    View->SetBrush(Art(Key, bSlice, Size));
    View->SetVisibility(ESlateVisibility::HitTestInvisible);
    return View;
}

USizeBox* Fit(UWidgetTree& Tree, UWidget& Content, float Width, float Height)
{
    auto* Box = Tree.ConstructWidget<USizeBox>();
    if (Width > 0) Box->SetWidthOverride(Width);
    if (Height > 0) Box->SetHeightOverride(Height);
    Box->AddChild(&Content);
    return Box;
}

UProgressBar* AddHealthFill(UWidgetTree& Tree, UOverlay& Overlay, FVector2D Size, FLinearColor Tint)
{
    auto* Meter = Tree.ConstructWidget<UProgressBar>();
    FProgressBarStyle Style;
    FSlateBrush None;
    None.DrawAs = ESlateBrushDrawType::NoDrawType;
    Style.SetBackgroundImage(None);
    Style.SetFillImage(Art(TEXT("T_HealthFill"), false, Size));
    Meter->SetWidgetStyle(Style);
    Meter->SetFillColorAndOpacity(Tint);
    Meter->SetPercent(1.f);
    auto* MeterSlot = Overlay.AddChildToOverlay(Meter);
    MeterSlot->SetHorizontalAlignment(HAlign_Fill);
    MeterSlot->SetVerticalAlignment(VAlign_Fill);
    MeterSlot->SetPadding(FMargin(Size.X < 200. ? 5 : 10, 2));
    return Meter;
}

void AddLine(UVerticalBox& Box, UWidget& Child, float Gap, EHorizontalAlignment Align = HAlign_Left)
{
    auto* Row = Box.AddChildToVerticalBox(&Child);
    Row->SetPadding(FMargin(0, Gap, 0, 0));
    Row->SetHorizontalAlignment(Align);
}
}

using namespace AelorTheme;

namespace
{
class SAelorMenuFocusScope : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAelorMenuFocusScope) {}
        SLATE_ATTRIBUTE(bool, DrawDonorFocus)
        SLATE_DEFAULT_SLOT(FArguments, Content)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        DrawDonorFocus = Args._DrawDonorFocus;
        ChildSlot[Args._Content.Widget];
    }

    virtual TOptional<bool> OnQueryShowFocus(EFocusCause) const override
    {
        return DrawDonorFocus.Get(false) ? TOptional<bool>(false) : TOptional<bool>();
    }

private:
    TAttribute<bool> DrawDonorFocus;
};

constexpr TCHAR AudioSection[] = TEXT("Aelor.Audio");
constexpr TCHAR MasterVolumeKey[] = TEXT("MasterVolume");
constexpr EWindowMode::Type WindowModes[] = {EWindowMode::Windowed, EWindowMode::WindowedFullscreen, EWindowMode::Fullscreen};

float SavedMasterVolume()
{
    float Volume = 1.f;
    GConfig->GetFloat(AudioSection, MasterVolumeKey, Volume, GGameUserSettingsIni);
    return FMath::IsFinite(Volume) ? FMath::Clamp(Volume, 0.f, 1.f) : 1.f;
}

void StyleMenuButton(UWidgetTree& Tree, UButton& Button, const FText& Label, bool bEnabled = true,
    float LabelOffsetY = 0.f)
{
    FButtonStyle Style = Button.GetStyle();
    Style.SetNormal(Art(TEXT("T_Button"), true));
    Style.SetHovered(Art(TEXT("T_ButtonHover"), true));
    Style.SetPressed(Art(TEXT("T_ButtonPressed"), true));
    FSlateBrush Disabled = Art(TEXT("T_Button"), true);
    Disabled.TintColor = FSlateColor(FLinearColor(.5f, .5f, .5f, .7f));
    Style.SetDisabled(Disabled);
    Style.SetNormalPadding(FMargin(16, 10));
    Style.SetPressedPadding(FMargin(16, 11, 16, 9));
    Button.SetStyle(Style);
    Button.SetIsEnabled(bEnabled);
    auto* ButtonText = Text(Tree, Label, 23.f, bEnabled ? Ivory : Muted);
    ButtonText->SetJustification(ETextJustify::Center);
    if (LabelOffsetY != 0.f) ButtonText->SetRenderTranslation(FVector2D(0.f, LabelOffsetY));
    auto* LabelSlot = CastChecked<UButtonSlot>(Button.AddChild(ButtonText));
    LabelSlot->SetHorizontalAlignment(HAlign_Fill);
    LabelSlot->SetVerticalAlignment(VAlign_Center);
}

UButton* AddManualButton(UWidgetTree& Tree, UVerticalBox& Column, FName Name, const FText& Label)
{
    auto* Button = Tree.ConstructWidget<UButton>(UButton::StaticClass(), Name);
    // Center the visible serif glyphs between the brush's inset gold rules.
    // Moving the label does not change the shared style or the click target.
    StyleMenuButton(Tree, *Button, Label, true, -1.f);
    AddLine(Column, *Fit(Tree, *Button, 334, 92), 8, HAlign_Center);
    return Button;
}

void FillCanvas(UCanvasPanel& Canvas, UWidget& Child, int32 ZOrder = 0)
{
    auto* CanvasSlot = Canvas.AddChildToCanvas(&Child);
    CanvasSlot->SetAnchors(FAnchors(0, 0, 1, 1));
    CanvasSlot->SetOffsets(FMargin(0));
    CanvasSlot->SetZOrder(ZOrder);
}

UUserWidget* CreateDonor(APlayerController& PC, const TCHAR* Name)
{
    const FString Path = FString::Printf(TEXT("/Game/CommonUI/MainWidgets/%s.%s_C"), Name, Name);
    UClass* Class = LoadClass<UCommonActivatableWidget>(nullptr, *Path);
    return Class ? CreateWidget<UUserWidget>(&PC, Class) : nullptr;
}
}


void UAelorOpeningMenu::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    SetIsFocusable(true);
}

TSharedRef<SWidget> UAelorOpeningMenu::RebuildWidget()
{
    if (!WidgetTree->RootWidget)
    {
        auto* Panel = WidgetTree->ConstructWidget<UCanvasPanel>();
        WidgetTree->RootWidget = Panel;
        if (!bPause && !bEnding)
        {
            auto* Cover = Image(*WidgetTree, TEXT("T_TitleBackdrop"), false, FVector2D(1920, 1080));
            auto* CoverPlace = Panel->AddChildToCanvas(Cover);
            CoverPlace->SetAnchors(FAnchors(0, 0, 1, 1));
            CoverPlace->SetOffsets(FMargin(0));
        }
        if (!bLoading && !bEnding && BindDonorScreen())
        {
            const TWeakObjectPtr<UAelorOpeningMenu> Menu(this);
            return SNew(SAelorMenuFocusScope)
                .DrawDonorFocus_Lambda([Menu]
                {
                    return Menu.IsValid() && !Menu->bOptionsOpen && (!Menu->ManualPanel || !Menu->ManualPanel->IsVisible()) &&
                        (!Menu->ManualEntry || !Menu->ManualEntry->HasUserFocus(Menu->GetOwningPlayer()));
                })
                [Super::RebuildWidget()];
        }

        auto* Composition = WidgetTree->ConstructWidget<UOverlay>();
        PrimaryMenu = Composition;
        auto* FrameSlot = Composition->AddChildToOverlay(
            Image(*WidgetTree, TEXT("T_MenuFrame"), true, FVector2D(600, 420)));
        FrameSlot->SetHorizontalAlignment(HAlign_Fill);
        FrameSlot->SetVerticalAlignment(VAlign_Fill);
        auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
        auto* ContentSlot = Composition->AddChildToOverlay(Column);
        ContentSlot->SetPadding(FMargin(42, 42, 42, 45));
        ContentSlot->SetHorizontalAlignment(HAlign_Center);
        ContentSlot->SetVerticalAlignment(VAlign_Center);
        At(*Panel, *Composition, FVector2D(bPause || bEnding ? .5 : .29, .52), FVector2D(.5), FVector2D::ZeroVector);

        auto* Eyebrow = Text(*WidgetTree, LOCTEXT("AelorBrand", "AELOR'S ADVENTURE"), 18.f, Gold, true);
        AddLine(*Column, *Eyebrow, 0, HAlign_Center);
        auto* Title = Text(*WidgetTree,
            bPause ? LOCTEXT("PauseHeading", "Paused") : bEnding ? LOCTEXT("EndingHeading", "Homecoming")
                : LOCTEXT("Title", "The Returning Light"), bPause ? 38.f : 35.f, Ivory, true);
        AddLine(*Column, *Title, 4, HAlign_Center);

        auto AddButton = [&](int32 Id, FText Label, bool bEnabled = true)
        {
            auto* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), ButtonNames[Id]);
            StyleMenuButton(*WidgetTree, *Button, Label, bEnabled);
            AddLine(*Column, *Fit(*WidgetTree, *Button, 306, 64), Id == 0 || Id == 3 ? 22.f : 8.f, HAlign_Center);
            if (!Initial && bEnabled) Initial = Button;
            return Button;
        };

        auto* PC = GetOwningPlayer<AAelorOpeningController>();
        if (bLoading)
            AddLine(*Column, *Text(*WidgetTree, PC ? PC->LoadingText() : LOCTEXT("Loading", "Preparing the route…"), 23.f), 25, HAlign_Center);
        else if (bEnding)
        {
            AddButton(1, LOCTEXT("Continue", "Continue"))->OnClicked.AddDynamic(this, &ThisClass::OnEpilogue);
            AddButton(4, LOCTEXT("Return", "Return to Title"))->OnClicked.AddDynamic(this, &ThisClass::OnTitle);
            EndingRestartButton = AddButton(0, LOCTEXT("NewGame", "New Game"));
            EndingRestartButton->OnClicked.AddDynamic(this, &ThisClass::OnStart);
            AddButton(2, LOCTEXT("Quit", "Quit"))->OnClicked.AddDynamic(this, &ThisClass::OnQuit);

            auto* Confirmation = WidgetTree->ConstructWidget<UOverlay>();
            auto* ConfirmationFrame = Confirmation->AddChildToOverlay(
                Image(*WidgetTree, TEXT("T_MenuFrame"), true, FVector2D(470, 310)));
            ConfirmationFrame->SetHorizontalAlignment(HAlign_Fill);
            ConfirmationFrame->SetVerticalAlignment(VAlign_Fill);
            auto* Actions = WidgetTree->ConstructWidget<UVerticalBox>();
            auto* ActionSlot = Confirmation->AddChildToOverlay(Actions);
            ActionSlot->SetPadding(FMargin(42));
            ActionSlot->SetHorizontalAlignment(HAlign_Center);
            ActionSlot->SetVerticalAlignment(VAlign_Center);

            auto* Heading = Text(*WidgetTree, LOCTEXT("RestartHeading", "Start a new adventure?"), 26.f, Gold, true);
            Heading->SetJustification(ETextJustify::Center);
            AddLine(*Actions, *Heading, 0, HAlign_Center);
            auto* Note = Text(*WidgetTree,
                LOCTEXT("RestartCheckpoint", "A new checkpoint will replace your completed adventure."), 17.f, Ivory);
            Note->SetAutoWrapText(true);
            Note->SetJustification(ETextJustify::Center);
            AddLine(*Actions, *Fit(*WidgetTree, *Note, 306, 0), 10, HAlign_Center);

            EndingRestartCancel = WidgetTree->ConstructWidget<UButton>();
            StyleMenuButton(*WidgetTree, *EndingRestartCancel, LOCTEXT("RestartCancel", "Cancel"), true);
            EndingRestartCancel->OnClicked.AddDynamic(this, &ThisClass::CancelEndingRestart);
            AddLine(*Actions, *Fit(*WidgetTree, *EndingRestartCancel, 306, 64), 16, HAlign_Center);

            auto* Confirm = WidgetTree->ConstructWidget<UButton>();
            StyleMenuButton(*WidgetTree, *Confirm, LOCTEXT("RestartConfirm", "Start New Game"), true);
            Confirm->OnClicked.AddDynamic(this, &ThisClass::ConfirmEndingRestart);
            AddLine(*Actions, *Fit(*WidgetTree, *Confirm, 306, 64), 8, HAlign_Center);

            EndingRestartConfirmation = Confirmation;
            Confirmation->SetVisibility(ESlateVisibility::Collapsed);
            At(*Panel, *Confirmation, FVector2D(.5, .52), FVector2D(.5), FVector2D::ZeroVector);
        }
        else if (bPause)
        {
            AddButton(3, LOCTEXT("Resume", "Resume"))->OnClicked.AddDynamic(this, &ThisClass::OnResume);
            auto* Options = AddButton(5, LOCTEXT("Options", "Options"));
            Options->OnClicked.AddDynamic(this, &ThisClass::OnOptions);
            OptionsButton = Options;
            AddButton(4, LOCTEXT("Return", "Return to Title"))->OnClicked.AddDynamic(this, &ThisClass::OnTitle);
        }
        else
        {
            const bool bCanContinue = PC && PC->HasCheckpoint();
            AddButton(0, LOCTEXT("NewGame", "New Game"))->OnClicked.AddDynamic(this, &ThisClass::OnStart);
            AddButton(1, LOCTEXT("Continue", "Continue"), bCanContinue)->OnClicked.AddDynamic(this, &ThisClass::OnContinue);
            if (const FText Reason = PC ? PC->ContinueReason(bCanContinue) : FText::GetEmpty(); !Reason.IsEmpty())
            {
                auto* Notice = Text(*WidgetTree, Reason, 16.f, Muted);
                Notice->SetAutoWrapText(true);
                Notice->SetJustification(ETextJustify::Center);
                AddLine(*Column, *Fit(*WidgetTree, *Notice, 315, 0), 6, HAlign_Center);
            }
            auto* Options = AddButton(5, LOCTEXT("Options", "Options"));
            Options->OnClicked.AddDynamic(this, &ThisClass::OnOptions);
            OptionsButton = Options;
            AddButton(2, LOCTEXT("Quit", "Quit"))->OnClicked.AddDynamic(this, &ThisClass::OnQuit);
        }
        if (!bLoading && !bEnding) AddManualCheckpointEntry(*Column);
        if (!bLoading && PC && !PC->FeedbackText().IsEmpty())
        {
            auto* Notice = Text(*WidgetTree, PC->FeedbackText(), 17.f, Gold);
            Notice->SetAutoWrapText(true);
            Notice->SetJustification(ETextJustify::Center);
            AddLine(*Column, *Fit(*WidgetTree, *Notice, 315, 0), 11, HAlign_Center);
        }
    }
    return Super::RebuildWidget();
}

UWidget* UAelorOpeningMenu::NativeGetDesiredFocusTarget() const { return Initial; }
TSharedPtr<SWidget> UAelorOpeningMenu::GetKeyboardTarget() { return Initial ? Initial->TakeWidget() : TakeWidget(); }
bool UAelorOpeningMenu::FocusInitialButton()
{
    if (!Initial) return false;
    Initial->SetUserFocus(GetOwningPlayer());
    return true;
}

FReply UAelorOpeningMenu::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (ManualPanel && ManualPanel->IsVisible() &&
        (Event.GetKey() == EKeys::Escape || (bPause && Event.GetKey() == AelorControls::GetKey(EKeys::P))))
    {
        if (bConfirmingManualSave) CancelManualSave();
        else CloseManualCheckpoint();
        return FReply::Handled();
    }
    if (EndingRestartConfirmation && EndingRestartConfirmation->IsVisible() && Event.GetKey() == EKeys::Escape)
    {
        CancelEndingRestart();
        return FReply::Handled();
    }
    if (bCapturingControl)
    {
        if (!Event.IsRepeat()) CaptureControl(Event.GetKey());
        return FReply::Handled();
    }
    if (bControlsOpen && Event.GetKey() == EKeys::Escape && !ControlAction->IsOpen())
    {
        OnControlsDone();
        return FReply::Handled();
    }
    if (bOptionsOpen && !bControlsOpen && Event.GetKey() == EKeys::Escape && !DisplayMode->IsOpen() && !Resolution->IsOpen())
    {
        OnOptionsCancel();
        return FReply::Handled();
    }
    if (bPause && !bOptionsOpen && (Event.GetKey() == EKeys::Escape || Event.GetKey() == AelorControls::GetKey(EKeys::P)))
    {
        OnResume();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UAelorOpeningMenu::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (bCapturingControl)
    {
        CaptureControl(Event.GetEffectingButton());
        return FReply::Handled();
    }
    return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

void UAelorOpeningMenu::OnStart()
{
    if (bEnding)
    {
        PrimaryMenu->SetVisibility(ESlateVisibility::Collapsed);
        EndingRestartConfirmation->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        EndingRestartCancel->SetUserFocus(GetOwningPlayer());
        return;
    }
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->StartNewGame();
}

void UAelorOpeningMenu::ConfirmEndingRestart()
{
    if (!EndingRestartConfirmation || !EndingRestartConfirmation->IsVisible()) return;
    EndingRestartConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->StartNewGame();
}

void UAelorOpeningMenu::CancelEndingRestart()
{
    EndingRestartConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    PrimaryMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    EndingRestartButton->SetUserFocus(GetOwningPlayer());
}
void UAelorOpeningMenu::OnContinue()
{
    UE_LOG(LogTemp, Display, TEXT("Aelor: title Continue dispatched"));
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ContinueGame();
}
void UAelorOpeningMenu::OnResume() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ResumeGame(); }
void UAelorOpeningMenu::OnTitle() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ReturnToTitle(); }
void UAelorOpeningMenu::OnEpilogue() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ContinueEpilogue(); }
void UAelorOpeningMenu::OnQuit() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->QuitGame(); }

bool UAelorOpeningMenu::BindDonorScreen()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC) return false;
    // Install the same composite fallback before the donor text widgets build their Slate controls.
    Font(24.f, true);
    Font(24.f, false);
    auto* Screen = CreateDonor(*PC, bPause ? TEXT("UI_Pause") : TEXT("UI_MainMenu"));
    if (!Screen) return false;
    auto* First = Cast<UCommonButtonBase>(Screen->GetWidgetFromName(bPause ? TEXT("ResumeButton") : TEXT("NewGameButton")));
    auto* Secondary = Cast<UCommonButtonBase>(Screen->GetWidgetFromName(bPause ? TEXT("MainMenuButton") : TEXT("ContinueButton")));
    auto* Options = Cast<UCommonButtonBase>(Screen->GetWidgetFromName(TEXT("OptionsButton")));
    auto* Quit = Cast<UCommonButtonBase>(Screen->GetWidgetFromName(TEXT("QuitButton")));
    if (!First || !Secondary || !Options || !Quit) return false;
    const bool bCanContinue = !bPause && PC->HasCheckpoint();

    First->OnClicked().AddUObject(this, bPause ? &ThisClass::OnResume : &ThisClass::OnStart);
    Secondary->OnClicked().AddUObject(this, bPause ? &ThisClass::OnTitle : &ThisClass::OnContinue);
    Options->OnClicked().AddUObject(this, &ThisClass::OnOptions);
    Quit->OnClicked().AddUObject(this, &ThisClass::OnQuit);

    for (auto* Button : {First, Secondary, Options, Quit})
    {
        Button->SetIsFocusable(true);
        Button->OnFocusReceived().AddWeakLambda(this, [Button]
        {
            Button->SetColorAndOpacity(FLinearColor(1.f, .83f, .58f));
            Button->SetRenderScale(FVector2D(1.025f));
        });
        Button->OnFocusLost().AddWeakLambda(this, [Button]
        {
            Button->SetColorAndOpacity(FLinearColor::White);
            Button->SetRenderScale(FVector2D(1.f));
        });
    }

    if (auto* Column = Cast<UVerticalBox>(First->GetParent()))
    {
        if (bPause)
        {
            auto* Heading = Text(*WidgetTree, LOCTEXT("PauseHeading", "Paused"), 39.f, Gold, true);
            auto* HeadingSlot = Cast<UVerticalBoxSlot>(Column->InsertChildAt(0, Heading));
            HeadingSlot->SetHorizontalAlignment(HAlign_Center);
            HeadingSlot->SetPadding(FMargin(0, 0, 0, 16));
        }
        else if (const FText Reason = PC->ContinueReason(bCanContinue); !Reason.IsEmpty())
        {
            auto* Notice = Text(*WidgetTree, Reason, 17.f, Muted);
            Notice->SetAutoWrapText(true);
            Notice->SetJustification(ETextJustify::Center);
            AddLine(*Column, *Fit(*WidgetTree, *Notice, 360, 0), 10, HAlign_Center);
        }
        AddManualCheckpointEntry(*Column);
        if (!PC->FeedbackText().IsEmpty())
        {
            auto* Notice = Text(*WidgetTree, PC->FeedbackText(), 18.f, Gold);
            Notice->SetAutoWrapText(true);
            AddLine(*Column, *Fit(*WidgetTree, *Notice, 360, 0), 12, HAlign_Center);
        }
    }

    Initial = First;
    OptionsButton = Options;
    PrimaryMenu = Screen;
    FillCanvas(*CastChecked<UCanvasPanel>(WidgetTree->RootWidget), *Screen, 1);
    if (!bPause)
    {
        // Construct the donor before overriding its demo campaign interaction state.
        Screen->TakeWidget();
        UE_LOG(LogTemp, Display, TEXT("Aelor: title Continue eligible=%d donor_interaction=%d donor_locked=%d"),
            bCanContinue, Secondary->IsInteractionEnabled(), Secondary->GetLocked());
        Secondary->SetIsLocked(false);
        Secondary->SetIsEnabled(bCanContinue);
        Secondary->SetIsInteractionEnabled(bCanContinue);
    }
    return true;
}

void UAelorOpeningMenu::AddManualCheckpointEntry(UVerticalBox& Column)
{
    ManualEntry = AddManualButton(*WidgetTree, Column, TEXT("ManualCheckpointEntry"),
        bPause ? LOCTEXT("ManualEntry", "Manual Checkpoint") : LOCTEXT("ManualTitleEntry", "Load Manual"));
    ManualEntry->OnClicked.AddDynamic(this, &ThisClass::OpenManualCheckpoint);
}

void UAelorOpeningMenu::OpenManualCheckpoint()
{
    if (bOptionsOpen || !PrimaryMenu || !PrimaryMenu->IsVisible()) return;
    if (!ManualPanel)
    {
        auto* Overlay = WidgetTree->ConstructWidget<UOverlay>();
        ManualPanel = Overlay;
        auto* Frame = Overlay->AddChildToOverlay(Image(*WidgetTree, TEXT("T_MenuFrame"), true, FVector2D(500, 375)));
        Frame->SetHorizontalAlignment(HAlign_Fill);
        Frame->SetVerticalAlignment(VAlign_Fill);
        auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
        auto* ContentSlot = Overlay->AddChildToOverlay(Column);
        ContentSlot->SetPadding(FMargin(36, 29));
        ContentSlot->SetHorizontalAlignment(HAlign_Center);
        ContentSlot->SetVerticalAlignment(VAlign_Center);
        AddLine(*Column, *Text(*WidgetTree, LOCTEXT("ManualHeading", "Manual Checkpoint"), 27.f, Gold, true), 0, HAlign_Center);

        auto AddText = [&](FLinearColor Tint, float Gap)
        {
            auto* Line = Text(*WidgetTree, FText::GetEmpty(), 18.f, Tint);
            Line->SetAutoWrapText(true);
            Line->SetJustification(ETextJustify::Center);
            AddLine(*Column, *Fit(*WidgetTree, *Line, 410, 0), Gap, HAlign_Center);
            return Line;
        };
        ManualDetails = AddText(Ivory, 10);
        ManualStatus = AddText(Gold, 8);

        auto* Actions = WidgetTree->ConstructWidget<UVerticalBox>();
        ManualActions = Actions;
        AddLine(*Column, *Actions, 10, HAlign_Center);
        if (bPause)
        {
            ManualSave = AddManualButton(*WidgetTree, *Actions, TEXT("SaveManual"), LOCTEXT("ManualSaveAction", "Save Manual"));
            ManualSave->OnClicked.AddDynamic(this, &ThisClass::RequestManualSave);
        }
        ManualLoad = AddManualButton(*WidgetTree, *Actions, TEXT("LoadManual"), LOCTEXT("ManualLoadAction", "Load Manual"));
        ManualLoad->OnClicked.AddDynamic(this, &ThisClass::RequestManualLoad);
        ManualBack = AddManualButton(*WidgetTree, *Actions, TEXT("BackFromManual"), LOCTEXT("ManualBack", "Back"));
        ManualBack->OnClicked.AddDynamic(this, &ThisClass::CloseManualCheckpoint);

        auto* Confirm = WidgetTree->ConstructWidget<UVerticalBox>();
        ManualConfirmation = Confirm;
        AddLine(*Column, *Confirm, 10, HAlign_Center);
        ManualCancel = AddManualButton(*WidgetTree, *Confirm, TEXT("CancelManualOverwrite"), LOCTEXT("ManualCancel", "Cancel"));
        ManualCancel->OnClicked.AddDynamic(this, &ThisClass::CancelManualSave);
        AddManualButton(*WidgetTree, *Confirm, TEXT("ConfirmManualOverwrite"), LOCTEXT("ManualReplace", "Replace Checkpoint"))
            ->OnClicked.AddDynamic(this, &ThisClass::ConfirmManualSave);

        At(*CastChecked<UCanvasPanel>(WidgetTree->RootWidget), *Overlay, FVector2D(.5), FVector2D(.5), FVector2D::ZeroVector)
            ->SetZOrder(3);
    }
    PrimaryMenu->SetVisibility(ESlateVisibility::Collapsed);
    ManualPanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    RefreshManualCheckpoint();
    UButton* Target = ManualSave && ManualSave->GetIsEnabled() ? ManualSave.Get()
        : ManualLoad->GetIsEnabled() ? ManualLoad.Get() : ManualBack.Get();
    Target->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::RefreshManualCheckpoint(FText Status)
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC) return;
    ManualDetails->SetText(PC->DescribeManualCheckpoint(PresentedManualGeneration));
    const FText Blocked = bPause ? PC->ManualSaveBlockReason() : FText::GetEmpty();
    if (ManualSave) ManualSave->SetIsEnabled(Blocked.IsEmpty());
    ManualLoad->SetIsEnabled(Blocked.IsEmpty() && PresentedManualGeneration > 0);
    if (Status.IsEmpty()) Status = Blocked;
    ManualStatus->SetText(Status);
    ManualStatus->SetVisibility(Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    ManualConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    ManualActions->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UAelorOpeningMenu::CloseManualCheckpoint()
{
    if (!ManualPanel || !ManualPanel->IsVisible()) return;
    bConfirmingManualSave = false;
    ManualPanel->SetVisibility(ESlateVisibility::Collapsed);
    PrimaryMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    ManualEntry->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::RequestManualSave()
{
    if (!ManualPanel || !ManualPanel->IsVisible() || bConfirmingManualSave || !ManualSave->GetIsEnabled()) return;
    if (PresentedManualGeneration == 0)
    {
        if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
            RefreshManualCheckpoint(PC->SaveManualCheckpoint(0));
        return;
    }
    bConfirmingManualSave = true;
    ManualStatus->SetText(LOCTEXT("ManualOverwrite", "Replace the manual checkpoint? Your autosave stays separate."));
    ManualStatus->SetVisibility(ESlateVisibility::HitTestInvisible);
    ManualActions->SetVisibility(ESlateVisibility::Collapsed);
    ManualConfirmation->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    ManualCancel->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::ConfirmManualSave()
{
    if (!bConfirmingManualSave || !ManualPanel->IsVisible()) return;
    bConfirmingManualSave = false;
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
        RefreshManualCheckpoint(PC->SaveManualCheckpoint(PresentedManualGeneration));
    (ManualSave->GetIsEnabled() ? ManualSave.Get() : ManualBack.Get())->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::CancelManualSave()
{
    if (!bConfirmingManualSave) return;
    bConfirmingManualSave = false;
    RefreshManualCheckpoint();
    (ManualSave->GetIsEnabled() ? ManualSave.Get() : ManualBack.Get())->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::RequestManualLoad()
{
    if (!ManualPanel || !ManualPanel->IsVisible() || bConfirmingManualSave || !ManualLoad->GetIsEnabled()) return;
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        const FText Failure = PC->LoadManualCheckpoint(PresentedManualGeneration);
        if (!Failure.IsEmpty())
        {
            RefreshManualCheckpoint(Failure);
            (ManualLoad->GetIsEnabled() ? ManualLoad.Get() : ManualBack.Get())->SetUserFocus(PC);
        }
    }
}

void UAelorOpeningMenu::RestoreAudioPreference(UWorld& World)
{
    if (FAudioDeviceHandle Audio = World.GetAudioDevice(); Audio.IsValid())
        Audio->SetTransientPrimaryVolume(SavedMasterVolume());
}

void UAelorOpeningMenu::BuildOptions()
{
    auto* Canvas = CastChecked<UCanvasPanel>(WidgetTree->RootWidget);
    auto* Donor = CreateDonor(*GetOwningPlayer(), TEXT("UI_Options"));
    auto* Bounds = Donor ? Cast<USizeBox>(Donor->GetWidgetFromName(TEXT("AelorOptionsBounds"))) : nullptr;
    auto* Frame = WidgetTree->ConstructWidget<UOverlay>();
    if (Bounds)
    {
        Bounds->ClearChildren();
        Bounds->AddChild(Frame);
        OptionsMenu = Donor;
        FillCanvas(*Canvas, *Donor, 2);
    }
    else
    {
        OptionsMenu = Fit(*WidgetTree, *Frame, 650, 0);
        At(*Canvas, *OptionsMenu, FVector2D(.5), FVector2D(.5), FVector2D::ZeroVector)->SetZOrder(2);
    }
    auto* Backplate = Image(*WidgetTree, TEXT("T_MenuFrame"), true, FVector2D(650, 420));
    Backplate->SetOpacity(.9f);
    auto* BackplateSlot = Frame->AddChildToOverlay(Backplate);
    BackplateSlot->SetHorizontalAlignment(HAlign_Fill);
    BackplateSlot->SetVerticalAlignment(VAlign_Fill);
    auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
    SettingsColumn = Column;
    auto* ColumnSlot = Frame->AddChildToOverlay(Column);
    ColumnSlot->SetPadding(FMargin(46, 36));
    ColumnSlot->SetHorizontalAlignment(HAlign_Fill);
    ColumnSlot->SetVerticalAlignment(VAlign_Fill);
    AddLine(*Column, *Text(*WidgetTree, LOCTEXT("OptionsHeading", "Settings"), 37.f, Ivory, true), 0);
    AddLine(*Column, *Text(*WidgetTree, LOCTEXT("OptionsAudio", "Audio"), 21.f, Gold, true), 18);

    auto AddSetting = [&](const FText& Label, UWidget& Field, UWidget* Value = nullptr)
    {
        auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* LabelSlot = Row->AddChildToHorizontalBox(Fit(*WidgetTree, *Text(*WidgetTree, Label, 22.f), 212, 0));
        LabelSlot->SetVerticalAlignment(VAlign_Center);
        auto* FieldSlot = Row->AddChildToHorizontalBox(Fit(*WidgetTree, Field, Value ? 224 : 338, 60));
        FieldSlot->SetVerticalAlignment(VAlign_Center);
        if (Value)
        {
            auto* ValueSlot = Row->AddChildToHorizontalBox(Value);
            ValueSlot->SetPadding(FMargin(12, 0, 0, 0));
            ValueSlot->SetVerticalAlignment(VAlign_Center);
        }
        AddLine(*Column, *Row, 6);
    };

    MasterVolume = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("MasterVolume"));
    MasterVolume->SetSliderBarColor(FLinearColor(.46f, .35f, .19f));
    MasterVolume->SetSliderHandleColor(Gold);
    MasterVolume->SetStepSize(.05f);
    MasterVolume->OnValueChanged.AddDynamic(this, &ThisClass::OnVolumeChanged);
    VolumeValue = Text(*WidgetTree, FText::GetEmpty(), 21.f);
    AddSetting(LOCTEXT("MasterVolume", "Master volume"), *MasterVolume, VolumeValue);

    AddLine(*Column, *Text(*WidgetTree, LOCTEXT("OptionsDisplay", "Display"), 21.f, Gold, true), 13);
    auto MakeCombo = [&](FName Name)
    {
        auto* Combo = WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), Name);
        FComboBoxStyle Style = Combo->GetWidgetStyle();
        FButtonStyle Button = Style.ComboButtonStyle.ButtonStyle;
        Button.SetNormal(Art(TEXT("T_Button"), true));
        Button.SetHovered(Art(TEXT("T_ButtonHover"), true));
        Button.SetPressed(Art(TEXT("T_ButtonPressed"), true));
        Style.ComboButtonStyle.SetButtonStyle(Button);
        Combo->SetWidgetStyle(Style);
        Combo->SetContentPadding(FMargin(18, 10));
        Combo->SetMaxListHeight(220.f);
        Combo->OnGenerateWidgetEvent.BindDynamic(this, &ThisClass::MakeOptionLabel);
        return Combo;
    };
    DisplayMode = MakeCombo(TEXT("DisplayMode"));
    DisplayMode->AddOption(LOCTEXT("Windowed", "Windowed").ToString());
    DisplayMode->AddOption(LOCTEXT("Borderless", "Borderless Fullscreen").ToString());
    DisplayMode->AddOption(LOCTEXT("Fullscreen", "Fullscreen").ToString());
    DisplayMode->OnSelectionChanged.AddDynamic(this, &ThisClass::OnWindowModeChanged);
    AddSetting(LOCTEXT("DisplayMode", "Display mode"), *DisplayMode);
    Resolution = MakeCombo(TEXT("Resolution"));
    AddSetting(LOCTEXT("Resolution", "Resolution"), *Resolution);

    auto* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
    auto* Apply = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ApplyOptions"));
    auto* Cancel = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CancelOptions"));
    StyleMenuButton(*WidgetTree, *Apply, LOCTEXT("ApplyOptions", "Apply"));
    StyleMenuButton(*WidgetTree, *Cancel, LOCTEXT("CancelOptions", "Cancel"));
    Apply->OnClicked.AddDynamic(this, &ThisClass::OnOptionsApply);
    Cancel->OnClicked.AddDynamic(this, &ThisClass::OnOptionsCancel);
    Actions->AddChildToHorizontalBox(Fit(*WidgetTree, *Cancel, 152, 70))->SetPadding(FMargin(0, 0, 12, 0));
    Actions->AddChildToHorizontalBox(Fit(*WidgetTree, *Apply, 152, 70));
    ControlsButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Controls"));
    StyleMenuButton(*WidgetTree, *ControlsButton, LOCTEXT("Controls", "Controls"));
    ControlsButton->OnClicked.AddDynamic(this, &ThisClass::OnControls);
    Actions->InsertChildAt(0, Fit(*WidgetTree, *ControlsButton, 152, 70));
    CastChecked<UHorizontalBoxSlot>(Actions->GetChildAt(0)->Slot)->SetPadding(FMargin(0, 0, 32, 0));
    AddLine(*Column, *Actions, 20, HAlign_Right);

    ControlsColumn = WidgetTree->ConstructWidget<UVerticalBox>();
    auto* ControlsSlot = Frame->AddChildToOverlay(ControlsColumn);
    ControlsSlot->SetPadding(FMargin(46, 36));
    ControlsColumn->SetVisibility(ESlateVisibility::Collapsed);
    AddLine(*ControlsColumn, *Text(*WidgetTree, LOCTEXT("Controls", "Controls"), 37.f, Ivory, true), 0);
    ControlAction = MakeCombo(TEXT("ControlAction"));
    for (const auto& Binding : AelorControls::Definitions())
        ControlAction->AddOption(Binding.Label.ToString());
    ControlAction->SetSelectedIndex(0);
    ControlAction->OnSelectionChanged.AddDynamic(this, &ThisClass::OnControlSelected);
    ControlsColumn->AddChildToVerticalBox(Fit(*WidgetTree, *ControlAction, 0, 60))->SetPadding(FMargin(0, 20, 0, 0));

    ControlStatus = Text(*WidgetTree, FText::GetEmpty(), 19.f, Gold);
    ControlStatus->SetAutoWrapText(true);
    ControlsColumn->AddChildToVerticalBox(Fit(*WidgetTree, *ControlStatus, 0, 72))->SetPadding(FMargin(0, 14, 0, 0));
    auto* ControlButtons = WidgetTree->ConstructWidget<UHorizontalBox>();
    auto AddControlButton = [&](FName Name, const FText& Label, float Width)
    {
        auto* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
        StyleMenuButton(*WidgetTree, *Button, Label);
        ControlButtons->AddChildToHorizontalBox(Fit(*WidgetTree, *Button, Width, 82))->SetPadding(FMargin(0, 0, 10, 0));
        return Button;
    };
    BindButton = AddControlButton(TEXT("BindControl"), LOCTEXT("BindControl", "Rebind"), 164);
    BindButton->OnClicked.AddDynamic(this, &ThisClass::OnBindControl);
    AddControlButton(TEXT("ResetControls"), LOCTEXT("ResetControls", "Defaults"), 164)
        ->OnClicked.AddDynamic(this, &ThisClass::OnResetControls);
    AddControlButton(TEXT("DoneControls"), LOCTEXT("DoneControls", "Done"), 164)
        ->OnClicked.AddDynamic(this, &ThisClass::OnControlsDone);
    AddLine(*ControlsColumn, *ControlButtons, 14, HAlign_Right);
}

void UAelorOpeningMenu::OnControls()
{
    bControlsOpen = true;
    SettingsColumn->SetVisibility(ESlateVisibility::Collapsed);
    ControlsColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    RefreshControlLabel();
    ControlAction->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::OnControlsDone()
{
    if (ControlAction->IsOpen()) return;
    bControlsOpen = false;
    ControlsColumn->SetVisibility(ESlateVisibility::Collapsed);
    SettingsColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    ControlsButton->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::OnBindControl()
{
    bCapturingControl = true;
    SetUserFocus(GetOwningPlayer());
    ControlStatus->SetText(LOCTEXT("CaptureControl", "Press a key or mouse button. Escape cancels."));
}

void UAelorOpeningMenu::OnResetControls()
{
    DraftControls = AelorControls::Defaults();
    RefreshControlLabel();
}

void UAelorOpeningMenu::OnControlSelected(FString, ESelectInfo::Type)
{
    RefreshControlLabel();
}

void UAelorOpeningMenu::RefreshControlLabel()
{
    const int32 Index = ControlAction->GetSelectedIndex();
    if (DraftControls.IsValidIndex(Index))
        ControlStatus->SetText(FText::Format(LOCTEXT("CurrentControl", "Current binding  ·  {0}"),
            DraftControls[Index].GetDisplayName()));
}

void UAelorOpeningMenu::CaptureControl(const FKey& Key)
{
    bCapturingControl = false;
    BindButton->SetUserFocus(GetOwningPlayer());
    const int32 Index = ControlAction->GetSelectedIndex();
    if (Key == EKeys::Escape || !DraftControls.IsValidIndex(Index))
    {
        RefreshControlLabel();
        return;
    }
    const auto Bindings = AelorControls::Definitions();
    if (!AelorControls::IsBindableKey(Bindings[Index], Key))
    {
        ControlStatus->SetText(LOCTEXT("UnavailableKey", "That input cannot be assigned to this action."));
        return;
    }
    const int32 Other = DraftControls.IndexOfByKey(Key);
    if (Other != INDEX_NONE && Other != Index)
    {
        ControlStatus->SetText(FText::Format(LOCTEXT("ControlConflict", "{0} is assigned to {1}."),
            Key.GetDisplayName(), Bindings[Other].Label));
        return;
    }
    DraftControls[Index] = Key;
    RefreshControlLabel();
}

UWidget* UAelorOpeningMenu::MakeOptionLabel(FString Option)
{
    return Text(*WidgetTree, FText::FromString(Option), 20.f);
}

void UAelorOpeningMenu::OnVolumeChanged(float Volume)
{
    VolumeValue->SetText(FText::AsPercent(FMath::RoundToFloat(Volume * 100.f) / 100.f));
}

void UAelorOpeningMenu::OnOptions()
{
    auto* Settings = UGameUserSettings::GetGameUserSettings();
    if (!Settings || bOptionsOpen) return;
    if (!OptionsMenu) BuildOptions();
    DraftControls = AelorControls::Load();
    MasterVolume->SetValue(SavedMasterVolume());
    OnVolumeChanged(MasterVolume->GetValue());
    DraftResolution = Settings->GetScreenResolution();
    int32 Mode = 0;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(WindowModes); ++Index)
        if (WindowModes[Index] == Settings->GetFullscreenMode()) Mode = Index;
    DisplayMode->SetSelectedIndex(Mode);
    RefreshResolutions(DraftResolution);
    PrimaryMenu->SetVisibility(ESlateVisibility::Collapsed);
    OptionsMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    bOptionsOpen = true;
    MasterVolume->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::OnWindowModeChanged(FString, ESelectInfo::Type)
{
    if (!bOptionsOpen) return;
    const int32 Selected = Resolution->GetSelectedIndex();
    if (Resolution->GetIsEnabled() && Resolutions.IsValidIndex(Selected)) DraftResolution = Resolutions[Selected];
    RefreshResolutions(DraftResolution);
}

void UAelorOpeningMenu::RefreshResolutions(FIntPoint Preferred)
{
    Resolutions.Reset();
    const bool bDesktop = DisplayMode->GetSelectedIndex() == 1;
    const FIntPoint Desktop = UGameUserSettings::GetGameUserSettings()->GetDesktopResolution();
    if (bDesktop)
        Resolutions.Add(Desktop);
    else if (DisplayMode->GetSelectedIndex() == 2)
        UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
    else
    {
        UKismetSystemLibrary::GetConvenientWindowedResolutions(Resolutions);
        for (const FIntPoint Standard : {FIntPoint(1280, 720), FIntPoint(1920, 1080)})
            if (Standard.X <= Desktop.X && Standard.Y <= Desktop.Y) Resolutions.AddUnique(Standard);
        if (Preferred.X > 0 && Preferred.Y > 0 && Preferred.X <= Desktop.X && Preferred.Y <= Desktop.Y)
            Resolutions.AddUnique(Preferred);
    }
    Resolutions.RemoveAll([](FIntPoint Size) { return Size.X < 960 || Size.Y < 540; });
    if (Resolutions.IsEmpty())
        Resolutions.Add(Desktop.X > 0 && Desktop.Y > 0 ? Desktop : FIntPoint(1280, 720));
    Resolutions.Sort([](FIntPoint A, FIntPoint B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });

    Resolution->ClearOptions();
    for (const FIntPoint Size : Resolutions)
        Resolution->AddOption(FString::Printf(TEXT("%d × %d"), Size.X, Size.Y));
    const int32 Exact = Resolutions.IndexOfByKey(Preferred);
    Resolution->SetSelectedIndex(Exact != INDEX_NONE ? Exact : Resolutions.Num() - 1);
    Resolution->SetIsEnabled(!bDesktop);
}

void UAelorOpeningMenu::OnOptionsCancel()
{
    if (!bOptionsOpen) return;
    bOptionsOpen = false;
    OptionsMenu->SetVisibility(ESlateVisibility::Collapsed);
    PrimaryMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    OptionsButton->SetUserFocus(GetOwningPlayer());
}

void UAelorOpeningMenu::OnOptionsApply()
{
    if (!bOptionsOpen) return;
    auto* Settings = UGameUserSettings::GetGameUserSettings();
    const int32 Mode = DisplayMode->GetSelectedIndex();
    const int32 Size = Resolution->GetSelectedIndex();
    if (!Settings || Mode < 0 || Mode >= UE_ARRAY_COUNT(WindowModes) || !Resolutions.IsValidIndex(Size)) return;
    AelorControls::Save(DraftControls);
    GConfig->SetFloat(AudioSection, MasterVolumeKey, MasterVolume->GetValue(), GGameUserSettingsIni);
    RestoreAudioPreference(*GetWorld());
    Settings->SetFullscreenMode(WindowModes[Mode]);
    Settings->SetScreenResolution(Resolutions[Size]);
    Settings->ApplySettings(false);
    Settings->ConfirmVideoMode();
    Settings->SaveSettings();
    UE_LOG(LogTemp, Display, TEXT("Aelor: options applied volume=%.2f mode=%d resolution=%dx%d"),
        MasterVolume->GetValue(), Settings->GetFullscreenMode(), Settings->GetScreenResolution().X,
        Settings->GetScreenResolution().Y);
    OnOptionsCancel();
}

TSharedRef<SWidget> UAelorOpeningHUD::RebuildWidget()
{
    if (!WidgetTree->RootWidget)
    {
        auto* Panel = WidgetTree->ConstructWidget<UCanvasPanel>();
        Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
        WidgetTree->RootWidget = Panel;

        // Six anchors with reserved space for the minimap and active skills.
        auto* Minimap = WidgetTree->ConstructWidget<UVerticalBox>();
        Minimap->SetVisibility(ESlateVisibility::Collapsed);
        At(*Panel, *Minimap, FVector2D(0, 0), FVector2D(0, 0), FVector2D(36, 36));
        auto* Direction = WidgetTree->ConstructWidget<UVerticalBox>();
        Compass = Text(*WidgetTree, FText::GetEmpty(), 18.f, Gold, true);
        AddLine(*Direction, *Compass, 0, HAlign_Center);
        BossRow = WidgetTree->ConstructWidget<UVerticalBox>();
        BossName = Text(*WidgetTree, FText::GetEmpty(), 18.f, Gold, true);
        AddLine(*BossRow, *BossName, 0, HAlign_Center);
        auto* BossMeter = WidgetTree->ConstructWidget<UOverlay>();
        const FVector2D BossSize(524, 19);
        BossMeter->AddChildToOverlay(Image(*WidgetTree, TEXT("T_HealthFrame"), true, BossSize));
        BossTrail = AddHealthFill(*WidgetTree, *BossMeter, BossSize, FLinearColor(1.f, .68f, .34f));
        BossHealth = AddHealthFill(*WidgetTree, *BossMeter, BossSize, FLinearColor::White);
        AddLine(*BossRow, *Fit(*WidgetTree, *BossMeter, BossSize.X, BossSize.Y), 3, HAlign_Center);
        BossRow->SetVisibility(ESlateVisibility::Collapsed);
        AddLine(*Direction, *BossRow, 7, HAlign_Center);
        At(*Panel, *Direction, FVector2D(.5, 0), FVector2D(.5, 0), FVector2D(0, 36));

        auto* ObjectiveRow = WidgetTree->ConstructWidget<UHorizontalBox>();
        ObjectiveRow->AddChildToHorizontalBox(Image(*WidgetTree, TEXT("T_Objective"), false, FVector2D(27, 27)))->SetPadding(FMargin(0, 0, 9, 0));
        Objective = Text(*WidgetTree, FText::GetEmpty(), 21.f);
        ObjectiveRow->AddChildToHorizontalBox(Objective);
        ObjectiveGroup = WidgetTree->ConstructWidget<UVerticalBox>();
        AddLine(*ObjectiveGroup, *ObjectiveRow, 0, HAlign_Right);
        CheckpointNotice = Text(*WidgetTree, FText::GetEmpty(), 18.f, Gold);
        CheckpointNotice->SetVisibility(ESlateVisibility::Collapsed);
        AddLine(*ObjectiveGroup, *CheckpointNotice, 8, HAlign_Right);
        MeadowNotice = Text(*WidgetTree, FText::GetEmpty(), 19.f);
        MeadowNotice->SetWrapTextAt(345.f);
        MeadowNotice->SetJustification(ETextJustify::Right);
        MeadowNotice->SetVisibility(ESlateVisibility::Collapsed);
        AddLine(*ObjectiveGroup, *MeadowNotice, 8, HAlign_Right);
        Prompt = Text(*WidgetTree, FText::GetEmpty(), 22.f, Gold);
        Prompt->SetWrapTextAt(345.f);
        Prompt->SetJustification(ETextJustify::Right);
        AddLine(*ObjectiveGroup, *Prompt, 8, HAlign_Right);
        At(*Panel, *ObjectiveGroup, FVector2D(1, 0), FVector2D(1, 0), FVector2D(-37, 88));

        auto* Left = WidgetTree->ConstructWidget<UVerticalBox>();
        Vitals = Text(*WidgetTree, LOCTEXT("Vitals", "100 / 100"), 18.f);
        AddLine(*Left, *Vitals, 0);
        auto* Bar = WidgetTree->ConstructWidget<UOverlay>();
        DamageTrail = AddHealthFill(*WidgetTree, *Bar, FVector2D(238, 18), FLinearColor(1.f, .68f, .34f));
        Health = AddHealthFill(*WidgetTree, *Bar, FVector2D(238, 18), FLinearColor::White);
        Bar->AddChildToOverlay(Image(*WidgetTree, TEXT("T_HealthFrame"), true, FVector2D(258, 22)));
        AddLine(*Left, *Fit(*WidgetTree, *Bar, 258, 22), 3);
        Weapon = WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* WeaponArt = WidgetTree->ConstructWidget<UOverlay>();
        WeaponArt->AddChildToOverlay(Image(*WidgetTree, TEXT("T_IconSlot"), true, FVector2D(64, 64)));
        WeaponIcon = Image(*WidgetTree, TEXT("T_SwordIcon"), false, FVector2D(48, 48));
        SwordIconArt = Cast<UTexture2D>(WeaponIcon->GetBrush().GetResourceObject());
        WeaponArt->AddChildToOverlay(WeaponIcon)->SetPadding(FMargin(8));
        Weapon->AddChildToHorizontalBox(Fit(*WidgetTree, *WeaponArt, 64, 64));
        WeaponKey = Text(*WidgetTree, FText::GetEmpty(), 16.f, Gold);
        auto* WeaponBadge = Weapon->AddChildToHorizontalBox(WeaponKey);
        WeaponBadge->SetVerticalAlignment(VAlign_Center);
        WeaponBadge->SetPadding(FMargin(8, 0, 2, 0));
        Ammo = WidgetTree->ConstructWidget<UHorizontalBox>();
        Ammo->AddChildToHorizontalBox(Fit(*WidgetTree,
            *Image(*WidgetTree, TEXT("T_ArrowIcon"), false, FVector2D(24, 24)), 24, 24));
        AmmoCount = Text(*WidgetTree, FText::GetEmpty(), 18.f);
        auto* CountSlot = Ammo->AddChildToHorizontalBox(AmmoCount);
        CountSlot->SetVerticalAlignment(VAlign_Center);
        CountSlot->SetPadding(FMargin(4, 0, 0, 0));
        auto* AmmoSlot = Weapon->AddChildToHorizontalBox(Ammo);
        AmmoSlot->SetVerticalAlignment(VAlign_Center);
        AmmoSlot->SetPadding(FMargin(10, 0, 0, 0));

        BowSight = WidgetTree->ConstructWidget<UVerticalBox>();
        auto* Reticle = Text(*WidgetTree, LOCTEXT("AimCenter", "+"), 22.f, Gold);
        AddLine(*BowSight, *Reticle, 0, HAlign_Center);
        DrawMeter = WidgetTree->ConstructWidget<UProgressBar>();
        FProgressBarStyle DrawStyle;
        FSlateBrush HiddenDraw; HiddenDraw.DrawAs = ESlateBrushDrawType::NoDrawType;
        DrawStyle.SetBackgroundImage(HiddenDraw);
        DrawStyle.SetFillImage(Art(TEXT("T_HealthFill"), false, FVector2D(52, 3)));
        DrawMeter->SetWidgetStyle(DrawStyle);
        DrawMeter->SetFillColorAndOpacity(Gold);
        AddLine(*BowSight, *Fit(*WidgetTree, *DrawMeter, 52, 3), 4, HAlign_Center);
        BowSight->SetVisibility(ESlateVisibility::Collapsed);
        At(*Panel, *BowSight, FVector2D(.5, .5), FVector2D(.5, 0), FVector2D(0, -14));
        AddLine(*Left, *Weapon, 9);
        PlayerVitalsGroup = Left;
        At(*Panel, *Left, FVector2D(0, 1), FVector2D(0, 1), FVector2D(37, -38));

        auto* Growth = WidgetTree->ConstructWidget<UVerticalBox>();
        SkillRow = WidgetTree->ConstructWidget<UHorizontalBox>();
        for (const FAelorSkill& Skill : AelorSkills())
        {
            const FName Name = Skill.Id == EAelorSkill::Pierce ? TEXT("PrecisionPierceSlot") :
                FName(*FString::Printf(TEXT("LearnedSkillSlot%d"), static_cast<int32>(Skill.Id)));
            auto* Frame = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), Name);
            SkillSlots.Add(Frame);
            Frame->SetVisibility(ESlateVisibility::Collapsed);
            Frame->SetToolTipText(Skill.Name);
            Frame->AddChildToOverlay(Image(*WidgetTree, TEXT("T_IconSlot"), true, FVector2D(58, 58)));
            auto* Icon = Image(*WidgetTree, *Skill.Icon.ToString(), false, FVector2D(35, 35));
            SkillIcons.Add(Icon);
            Frame->AddChildToOverlay(Icon)->SetPadding(FMargin(11, 9, 12, 14));
            auto* CooldownArc = WidgetTree->ConstructWidget<UAelorSkillCooldown>();
            CooldownArc->SetVisibility(ESlateVisibility::HitTestInvisible);
            SkillArcs.Add(CooldownArc);
            auto* ArcSlot = Frame->AddChildToOverlay(CooldownArc);
            ArcSlot->SetHorizontalAlignment(HAlign_Fill);
            ArcSlot->SetVerticalAlignment(VAlign_Fill);
            auto* KeyLabel = Text(*WidgetTree, FText::GetEmpty(), 13.f, Gold);
            SkillKeys.Add(KeyLabel);
            auto* Badge = Frame->AddChildToOverlay(KeyLabel);
            Badge->SetHorizontalAlignment(HAlign_Right);
            Badge->SetVerticalAlignment(VAlign_Bottom);
            Badge->SetPadding(FMargin(0, 0, 6, 4));
            auto* Time = Text(*WidgetTree, FText::GetEmpty(), 16.f);
            SkillTimes.Add(Time);
            auto* TimeLabel = Frame->AddChildToOverlay(Time);
            TimeLabel->SetHorizontalAlignment(HAlign_Center);
            TimeLabel->SetVerticalAlignment(VAlign_Center);
            SkillRow->AddChildToHorizontalBox(Frame)->SetPadding(FMargin(3, 0, 0, 0));
        }
        AddLine(*Growth, *SkillRow, 0, HAlign_Right);
        SkillStatus = Text(*WidgetTree, FText::GetEmpty(), 16.f, Gold);
        AddLine(*Growth, *SkillStatus, 0, HAlign_Right);
        ProgressionReward = Text(*WidgetTree, FText::GetEmpty(), 20.f, Gold);
        AddLine(*Growth, *ProgressionReward, 0, HAlign_Right);
        Progression = Text(*WidgetTree, FText::GetEmpty(), 17.f);
        AddLine(*Growth, *Progression, 6, HAlign_Right);
        auto* ExperienceMeter = WidgetTree->ConstructWidget<UOverlay>();
        const FVector2D ExperienceSize(238, 13);
        Experience = AddHealthFill(*WidgetTree, *ExperienceMeter, ExperienceSize, Gold);
        ExperienceMeter->AddChildToOverlay(Image(*WidgetTree, TEXT("T_HealthFrame"), true, ExperienceSize));
        AddLine(*Growth, *Fit(*WidgetTree, *ExperienceMeter, ExperienceSize.X, ExperienceSize.Y), 4, HAlign_Right);
        At(*Panel, *Growth, FVector2D(1, 1), FVector2D(1, 1), FVector2D(-37, -38));
        auto* QuickUse = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("HealingQuickSlot"));
        QuickUse->AddChildToOverlay(Image(*WidgetTree, TEXT("T_IconSlot"), true, FVector2D(64, 64)));
        QuickIcon = WidgetTree->ConstructWidget<UImage>();
        if (const auto* Draught = FAelorInventory::Find(FAelorInventory::HealingDraught))
            QuickIcon->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr, Draught->IconPath));
        QuickUse->AddChildToOverlay(QuickIcon)->SetPadding(FMargin(12, 8, 12, 16));
        QuickCount = Text(*WidgetTree, FText::GetEmpty(), 14.f);
        auto* QuantityBadge = QuickUse->AddChildToOverlay(QuickCount);
        QuantityBadge->SetHorizontalAlignment(HAlign_Right);
        QuantityBadge->SetVerticalAlignment(VAlign_Top);
        QuantityBadge->SetPadding(FMargin(0, 5, 6, 0));
        QuickKey = Text(*WidgetTree, FText::GetEmpty(), 15.f, Gold);
        auto* KeyBadge = QuickUse->AddChildToOverlay(QuickKey);
        KeyBadge->SetHorizontalAlignment(HAlign_Right);
        KeyBadge->SetVerticalAlignment(VAlign_Bottom);
        KeyBadge->SetPadding(FMargin(0, 0, 7, 5));
        QuickSlotPosition = At(*Panel, *Fit(*WidgetTree, *QuickUse, 64, 64), FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -36));
        Message = Text(*WidgetTree, FText::GetEmpty(), 21.f);
        Message->SetJustification(ETextJustify::Center);
        Message->SetAutoWrapText(true);
        At(*Panel, *Fit(*WidgetTree, *Message, 590, 0), FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -116));
        Marker = Text(*WidgetTree, FText::GetEmpty(), 20.f, Gold);
        Marker->SetJustification(ETextJustify::Center);
        MarkerSlot = At(*Panel, *Marker, FVector2D(0), FVector2D(.5), FVector2D::ZeroVector);
    }
    return Super::RebuildWidget();
}

class SAelorSkillCooldown : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SAelorSkillCooldown) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&) {}

    void SetFraction(float InFraction)
    {
        if (Fraction == InFraction) return;
        Fraction = InFraction;
        Invalidate(EInvalidateWidgetReason::Paint);
    }

    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

    virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& DrawElements, int32 Layer, const FWidgetStyle& Style, bool) const override
    {
        const FVector2D Size = Geometry.GetLocalSize();
        if (Fraction <= 0.f || FMath::Min(Size.X, Size.Y) <= 0.) return Layer;

        const FVector2D Center = Size * .5;
        const double Radius = FMath::Min(Size.X, Size.Y) * .38;
        const int32 Segments = FMath::Max(1, FMath::CeilToInt(48.f * Fraction));
        TArray<FVector2D> Points;
        Points.Reserve(Segments + 1);
        for (int32 Segment = 0; Segment <= Segments; ++Segment)
        {
            const double Angle = UE_TWO_PI * Fraction * Segment / Segments;
            Points.Add(Center + Radius * FVector2D(FMath::Sin(Angle), -FMath::Cos(Angle)));
        }
        FSlateDrawElement::MakeLines(DrawElements, Layer, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, AelorTheme::Gold * Style.GetColorAndOpacityTint(), true, 2.5f);
        return Layer;
    }

private:
    float Fraction = 0.f;
};

TSharedRef<SWidget> UAelorSkillCooldown::RebuildWidget()
{
    SAssignNew(Arc, SAelorSkillCooldown);
    Arc->SetFraction(Fraction);
    return Arc.ToSharedRef();
}

void UAelorSkillCooldown::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    Arc.Reset();
}

void UAelorSkillCooldown::SetFraction(float InFraction)
{
    Fraction = InFraction;
    if (Arc) Arc->SetFraction(Fraction);
}

void UAelorOpeningHUD::NativeConstruct()
{
    Super::NativeConstruct();
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        StateSubscription = PC->OnStateChanged.AddUObject(this, &ThisClass::RefreshState);
        ProgressionSubscription = PC->OnProgressionAward.AddUObject(this, &ThisClass::ShowProgressionAward);
    }
    RefreshState();
}
void UAelorOpeningHUD::NativeDestruct()
{
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
    {
        PC->OnStateChanged.Remove(StateSubscription);
        PC->OnProgressionAward.Remove(ProgressionSubscription);
    }
    Super::NativeDestruct();
}
void UAelorOpeningHUD::RefreshState()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !Objective) return;
    bObjectiveLayoutDirty = true;
    Objective->SetText(PC->ObjectiveText());
    if (auto* Position = Cast<UCanvasPanelSlot>(ObjectiveGroup->Slot))
        Position->SetPosition(FVector2D(-37, PC->IsMeadow() ? 118 : 88));
    Prompt->SetText(PC->FocusText());
    const bool bSlopeCheckpoint = PC->IsMeadow() && PC->IsSlopeCheckpointFeedback() && !PC->FeedbackText().IsEmpty();
    CheckpointNotice->SetVisibility(bSlopeCheckpoint ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    CheckpointNotice->SetText(bSlopeCheckpoint ? PC->FeedbackText() : FText::GetEmpty());
    const bool bDialogue = PC->IsDialogueFeedback() && !PC->FeedbackText().IsEmpty();
    const bool bMeadowNotice = PC->IsMeadow() && !bSlopeCheckpoint && !bDialogue &&
        !PC->IsSkillFeedback() && !PC->FeedbackText().IsEmpty();
    MeadowNotice->SetText(bMeadowNotice ? PC->FeedbackText() : FText::GetEmpty());
    MeadowNotice->SetVisibility(bMeadowNotice ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    Message->SetText(bSlopeCheckpoint || bMeadowNotice ? FText::GetEmpty() : PC->FeedbackText());
    QuickSlotPosition->SetPosition(FVector2D(0, bDialogue ? -14 : -36));
    if (auto* MessageFrame = Cast<USizeBox>(Message->GetParent()))
        if (auto* MessageSlot = Cast<UCanvasPanelSlot>(MessageFrame->Slot))
        {
            const bool bRiverside = PC->IsRiverside();
            const bool bSkillMessage = PC->IsSkillFeedback();
            const bool bSideMessage = !bDialogue && (bRiverside || bSkillMessage);
            Message->SetWrapTextAt(bDialogue ? 1180.f : 0.f);
            MessageFrame->SetWidthOverride(bSideMessage ? 320.f : bDialogue ? 1180.f : 590.f);
            Message->SetJustification(bSideMessage ? ETextJustify::Right : ETextJustify::Center);
            MessageSlot->SetAnchors(bSideMessage ? FAnchors(1.f, 0.f) : FAnchors(.5f, 1.f));
            MessageSlot->SetAlignment(bSideMessage ? FVector2D(1, 0) : FVector2D(.5, 1));
            MessageSlot->SetPosition(bSideMessage ? FVector2D(-37, 192) : FVector2D(0, bDialogue ? -86 : -116));
        }
    const auto& State = PC->GetOpeningState();
    if (State.XP < DisplayedXP)
    {
        ProgressionRewardRemaining = 0.f;
        ProgressionReward->SetText(FText::GetEmpty());
    }
    DisplayedXP = State.XP;
    const bool bMaxLevel = State.Level == FOpeningState::MaxLevel;
    const int32 FloorXP = FOpeningState::XPForLevel(State.Level);
    const int32 NextXP = FOpeningState::XPForLevel(State.Level + 1);
    Progression->SetText(bMaxLevel
        ? FText::Format(LOCTEXT("MaxProgression", "Level {0}  ·  Max level  ·  {1} skill points"),
            FText::AsNumber(State.Level), FText::AsNumber(State.SkillPoints))
        : FText::Format(LOCTEXT("Progression", "Level {0}  ·  {1}/{2} XP  ·  {3} skill {3}|plural(one=point,other=points)"),
            FText::AsNumber(State.Level), FText::AsNumber(State.XP - FloorXP),
            FText::AsNumber(NextXP - FloorXP), FText::AsNumber(State.SkillPoints)));
    Experience->SetPercent(bMaxLevel ? 1.f : float(State.XP - FloorXP) / (NextXP - FloorXP));
    const auto* Hero = Cast<AAelorOpeningPawn>(PC->GetPawn());
    const bool bBow = Hero && Hero->IsBowActive();
    Weapon->SetVisibility(bBow || State.Inventory.HasSwordEquipped() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (bBow)
        if (const auto* Item = State.Inventory.EquippedBow(); Item && Item->Id != BowIconItem)
        {
            BowIconArt = LoadObject<UTexture2D>(nullptr, Item->IconPath);
            BowIconItem = Item->Id;
        }
    const auto* EquippedSword = State.Inventory.EquippedSword();
    const bool bRidgeSword = EquippedSword && EquippedSword->Id == FAelorInventory::RidgeSword;
    if (bRidgeSword && !RidgeSwordIconArt)
        RidgeSwordIconArt = LoadObject<UTexture2D>(nullptr, EquippedSword->IconPath);
    UTexture2D* MeleeArt = bRidgeSword && RidgeSwordIconArt ? RidgeSwordIconArt.Get() : SwordIconArt.Get();
    WeaponIcon->SetBrushFromTexture(bBow ? BowIconArt.Get() : MeleeArt);
    const FText SwapKey = Hero && State.Inventory.HasBowEquipped() ? Hero->WeaponSwapGlyph() : FText::GetEmpty();
    WeaponKey->SetText(SwapKey);
    WeaponKey->SetVisibility(SwapKey.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    Ammo->SetVisibility(bBow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    AmmoCount->SetText(FText::AsNumber(State.Inventory.Count(FAelorInventory::FieldArrow)));
    const FName Bound = State.Inventory.QuickItem;
    const int32 QuickStock = State.Inventory.Count(Bound);
    QuickKey->SetText(PC->QuickUseGlyph());
    QuickIcon->SetVisibility(QuickStock > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
    QuickIcon->SetRenderOpacity(PC->IsQuickUseAvailable() ? 1.f : .55f);
    QuickCount->SetText(QuickStock > 0 ? FText::Format(LOCTEXT("QuickStock", "×{0}"), FText::AsNumber(QuickStock))
        : LOCTEXT("QuickVacant", "–"));
    Vitals->SetText(FText::Format(LOCTEXT("VitalsReadout", "{0} / {1}"), State.CurrentHealth, State.MaxHealth));
    const float Fraction = FMath::Clamp(float(State.CurrentHealth) / FMath::Max(1, State.MaxHealth), 0.f, 1.f);
    if (Fraction < ActualFraction) DamageHold = .35f;
    if (Fraction > ActualFraction) DamageTrail->SetPercent(Fraction);
    ActualFraction = Fraction;
    Health->SetPercent(ActualFraction);
}
void UAelorOpeningHUD::ShowProgressionAward(int32 ExperienceGained, int32 Levels)
{
    if (ProgressionRewardRemaining <= 0.f)
        RecentXP = RecentLevels = 0;
    RecentXP += ExperienceGained;
    RecentLevels += Levels;
    ProgressionRewardRemaining = 5.f;
    const int32 Level = GetOwningPlayer<AAelorOpeningController>()->GetOpeningState().Level;
    ProgressionReward->SetText(RecentLevels
        ? FText::Format(LOCTEXT("LevelGain", "Level {0}  ·  +{1} XP  ·  +{2} skill {2}|plural(one=point,other=points)"),
            FText::AsNumber(Level), FText::AsNumber(RecentXP), FText::AsNumber(RecentLevels))
        : FText::Format(LOCTEXT("ExperienceGain", "+{0} XP"), FText::AsNumber(RecentXP)));
    ProgressionReward->SetRenderOpacity(1.f);
}

void UAelorOpeningHUD::RefreshBoss(float Delta)
{
    const auto* PC = GetOwningPlayer<AAelorOpeningController>();
    auto* MeadowBoss = Cast<AAelorStoneBridgeCaptain>(PC ? PC->ActiveMeadowBoss() : nullptr);
    auto* RiversideBoss = PC ? PC->ActiveRiversideBoss() : nullptr;
    AActor* Boss = MeadowBoss ? static_cast<AActor*>(MeadowBoss) : RiversideBoss;
    BossRow->SetVisibility(Boss ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (!Boss)
    {
        PreviousBoss.Reset();
        return;
    }
    const float Fraction = MeadowBoss ? MeadowBoss->HealthFraction() : RiversideBoss->HealthFraction();
    if (PreviousBoss.Get() != Boss)
    {
        PreviousBoss = Boss;
        BossName->SetText(MeadowBoss ? MeadowBoss->EncounterName() : RiversideBoss->EncounterName());
        BossTrail->SetPercent(Fraction);
        BossTrailDelay = 0.f;
    }
    else if (Fraction > BossHealth->GetPercent())
    {
        BossTrail->SetPercent(Fraction);
        BossTrailDelay = 0.f;
    }
    else if (Fraction < BossHealth->GetPercent())
        BossTrailDelay = .35f;
    BossHealth->SetPercent(Fraction);
    BossTrailDelay = FMath::Max(0.f, BossTrailDelay - Delta);
    if (BossTrailDelay == 0.f)
        BossTrail->SetPercent(FMath::FInterpTo(BossTrail->GetPercent(), Fraction, Delta, 7.f));
}

TSharedRef<SWidget> UAelorSlopeRekindleOverlay::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto* Panel = WidgetTree->ConstructWidget<UCanvasPanel>();
        WidgetTree->RootWidget = Panel;
        Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
        ControlHints = AelorTheme::Text(*WidgetTree, FText::GetEmpty(), 20, AelorTheme::Ivory, false);
        RefreshControlHints();
        AelorTheme::At(*Panel, *ControlHints, FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -42));
        Caption = Text(*WidgetTree, FText::GetEmpty(), 25.f, Ivory);
        AelorTheme::At(*Panel, *Caption, FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -94));
        Credits = WidgetTree->ConstructWidget<UVerticalBox>();
        AddLine(*Credits, *Text(*WidgetTree, LOCTEXT("CreditTitle", "Aelor's Adventure: The Returning Light"), 44.f, Gold, true), 0, HAlign_Center);
        AddLine(*Credits, *Text(*WidgetTree, LOCTEXT("CreditThanks", "Thank you for playing"), 27.f, Ivory), 20, HAlign_Center);
        AddLine(*Credits, *Text(*WidgetTree, LOCTEXT("CreditAssets", "Built with Unreal Engine and Epic Games’ Paragon assets"), 18.f, Ivory), 12, HAlign_Center);
        AelorTheme::At(*Panel, *Credits, FVector2D(.5, .39), FVector2D(.5), FVector2D::ZeroVector);
        Credits->SetVisibility(ESlateVisibility::Collapsed);
    }
    return Super::RebuildWidget();
}

void UAelorSlopeRekindleOverlay::RefreshControlHints()
{
    if (!ControlHints) return;
    ControlHints->SetText(FText::Format(LOCTEXT("SlopeRekindleControls", "{0}  Pause    ·    {1}  Skip"),
        AelorControls::GetKey(EKeys::P).GetDisplayName(), AelorControls::GetKey(EKeys::E).GetDisplayName()));
}

void UAelorSlopeRekindleOverlay::SetCaption(const FText& InText)
{
    if (Caption) Caption->SetText(InText);
}

void UAelorSlopeRekindleOverlay::ShowCredits()
{
    if (Caption) Caption->SetVisibility(ESlateVisibility::Collapsed);
    if (Credits) Credits->SetVisibility(ESlateVisibility::HitTestInvisible);
}

const FVector2D UAelorRouteHealthComponent::PlateSize(190, 42);

FVector2D UAelorRouteHealthComponent::ModifyProjectedLocalPosition(const FGeometry& ViewportGeometry,
    const FVector2D&)
{
    // Use the same placed position the objective marker reserves during game tick.
    // The widget component's fresh projection still controls depth and visibility.
    const FVector2D Size(GetDrawSize());
    const FVector2D PivotOffset = Size * GetPivot();
    const FVector2D Minimum = PivotOffset + FVector2D(ViewportInset);
    const FVector2D PlayerSize = UWidgetLayoutLibrary::GetPlayerScreenWidgetGeometry(
        GetWorld()->GetFirstPlayerController()).GetLocalSize();
    const FVector2D Extent = PlayerSize.IsNearlyZero()
        ? ViewportGeometry.GetLocalSize() : PlayerSize;
    const FVector2D Maximum = Extent - Size + PivotOffset - FVector2D(ViewportInset);
    const FVector2D Desired = Extent * .5 + ScreenOffset;
    const FVector2D Clamped(FMath::Clamp(Desired.X, Minimum.X, FMath::Max(Minimum.X, Maximum.X)),
        FMath::Clamp(Desired.Y, Minimum.Y, FMath::Max(Minimum.Y, Maximum.Y)));
    const FVector2D TopLeft = Clamped - PivotOffset;
    if (const auto* Content = GetUserWidgetObject(); Content && Content->IsVisible())
        UE_LOG(LogTemp, VeryVerbose, TEXT("AelorNameplate frame=%llu actor=%s min=(%.2f,%.2f) max=(%.2f,%.2f) screen=(%.2f,%.2f)"),
            static_cast<unsigned long long>(GFrameCounter), *GetNameSafe(GetOwner()), TopLeft.X, TopLeft.Y,
            TopLeft.X + Size.X, TopLeft.Y + Size.Y, Extent.X, Extent.Y);
    return Clamped;
}

TSharedRef<SWidget> UAelorRouteHealthWidget::RebuildWidget()
{
    if (!WidgetTree->RootWidget)
    {
        auto* Meter = WidgetTree->ConstructWidget<UOverlay>();
        const FVector2D Size(116, 12);
        Meter->AddChildToOverlay(Image(*WidgetTree, TEXT("T_HealthFrame"), true, Size));
        Fill = AddHealthFill(*WidgetTree, *Meter, Size, FLinearColor::White);
        Fill->SetPercent(DisplayFraction);
        auto* Status = WidgetTree->ConstructWidget<UVerticalBox>();
        Name = Text(*WidgetTree, DisplayName, 14.f, Gold, true);
        AddLine(*Status, *Name, 0, HAlign_Center);
        AddLine(*Status, *Fit(*WidgetTree, *Meter, Size.X, Size.Y), 2, HAlign_Center);
        auto* Plate = Fit(*WidgetTree, *Status, UAelorRouteHealthComponent::PlateSize.X,
            UAelorRouteHealthComponent::PlateSize.Y);
        Plate->SetClipping(EWidgetClipping::ClipToBounds);
        WidgetTree->RootWidget = Plate;
    }
    return Super::RebuildWidget();
}

void UAelorRouteHealthWidget::SetStatus(const FText& EnemyName, float Fraction)
{
    if (!DisplayName.EqualTo(EnemyName))
    {
        DisplayName = EnemyName;
        if (Name) Name->SetText(DisplayName);
    }
    DisplayFraction = Fraction;
    if (Fill) Fill->SetPercent(Fraction);
}

TOptional<FBox2D> UAelorOpeningHUD::ObjectiveBounds(const FVector2D& ViewportSize) const
{
    if (!ObjectiveGroup || !ObjectiveGroup->IsVisible()) return {};
    const auto* ObjectiveSlot = Cast<UCanvasPanelSlot>(ObjectiveGroup->Slot);
    if (!ObjectiveSlot) return {};
    const FVector2D Size = ObjectiveGroup->GetDesiredSize();
    const FVector2D TopLeft = ViewportSize * ObjectiveSlot->GetAnchors().Minimum +
        ObjectiveSlot->GetPosition() - Size * ObjectiveSlot->GetAlignment();
    return FBox2D(TopLeft, TopLeft + Size);
}

TOptional<FBox2D> UAelorOpeningHUD::HealingSlotBounds(const FVector2D& ViewportSize) const
{
    if (!IsVisible() || !QuickSlotPosition) return {};
    const UWidget* SlotWidget = QuickSlotPosition->Content.Get();
    if (!SlotWidget || !SlotWidget->IsVisible()) return {};

    const FVector2D Size = SlotWidget->GetDesiredSize();
    if (Size.IsNearlyZero()) return {};
    const FVector2D TopLeft = ViewportSize * QuickSlotPosition->GetAnchors().Minimum +
        QuickSlotPosition->GetPosition() - Size * QuickSlotPosition->GetAlignment();
    return FBox2D(TopLeft, TopLeft + Size);
}

void UAelorOpeningHUD::NativeTick(const FGeometry& Geometry, float Delta)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorOpeningHUDTick);
    Super::NativeTick(Geometry, Delta);
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !PC->IsPlaying() || !Marker || !PC->GetPawn()) return;
    if (QuickIcon->IsVisible())
    {
        const float Opacity = PC->IsQuickUseAvailable() ? 1.f : .55f;
        if (QuickIcon->GetRenderOpacity() != Opacity) QuickIcon->SetRenderOpacity(Opacity);
    }
    const auto* Hero = PC->GetPawn<AAelorOpeningPawn>();
    const bool bAiming = Hero && Hero->IsBowAiming();
    const ESlateVisibility PromptVisibility = bAiming || Prompt->GetText().IsEmpty()
        ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
    if (Prompt->GetVisibility() != PromptVisibility)
    {
        Prompt->SetVisibility(PromptVisibility);
        bObjectiveLayoutDirty = true;
    }
    if (PC->IsRiverside())
    {
        const FText CurrentObjective = PC->ObjectiveText();
        if (!Objective->GetText().EqualTo(CurrentObjective))
        {
            Objective->SetText(CurrentObjective);
            bObjectiveLayoutDirty = true;
        }
    }
    // Nameplates and markers use the objective's new desired size this frame.
    if (bObjectiveLayoutDirty)
    {
        ObjectiveGroup->ForceLayoutPrepass();
        bObjectiveLayoutDirty = false;
    }
    // Lay out the whole squad after its movement and committed attacks have ticked.
    // Every reservation sees the same poses used by the screen-space widgets.
    const auto UpdatePlate = [](AAelorMeadowGuard* Guard)
    {
        if (Guard && !Guard->IsBridgeCaptain()) Guard->UpdateHealthWidget();
    };
    if (PC->IsMeadow())
    {
        UpdatePlate(PC->BridgeWyvern.Get());
        for (const auto& Encounter : PC->MeadowEncounters)
        {
            UpdatePlate(Encounter.Enemy.Get());
            for (const auto& Member : Encounter.Squad) UpdatePlate(Member.Get());
        }
    }
    else if (!PC->IsRiverside())
    {
        UpdatePlate(PC->RidgeGuard.Get());
        for (const auto& Pair : PC->OutpostGuards) UpdatePlate(Pair.Value.Get());
    }
    RefreshBoss(Delta);
    ProgressionRewardRemaining = FMath::Max(0.f, ProgressionRewardRemaining - Delta);
    ProgressionReward->SetRenderOpacity(FMath::Min(ProgressionRewardRemaining, 1.f));
    const float Yaw = FRotator::ClampAxis(PC->GetControlRotation().Yaw);
    static const FText Directions[] = {
        INVTEXT("N"), INVTEXT("NE"), INVTEXT("E"), INVTEXT("SE"),
        INVTEXT("S"), INVTEXT("SW"), INVTEXT("W"), INVTEXT("NW")
    };
    const FText& Direction = Directions[FMath::RoundToInt(Yaw / 45.f) % UE_ARRAY_COUNT(Directions)];
    if (!Compass->GetText().IdenticalTo(Direction)) Compass->SetText(Direction);
    if (DamageHold > 0.f) DamageHold -= Delta;
    else if (!FMath::IsNearlyEqual(DamageTrail->GetPercent(), ActualFraction))
        DamageTrail->SetPercent(FMath::FInterpTo(DamageTrail->GetPercent(), ActualFraction, Delta, 7.f));

    SkillStatus->SetVisibility(Hero ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (Hero)
        SkillStatus->SetText(FText::Format(LOCTEXT("OpenSkillsHint", "Skills [{0}]"),
            Hero->SkillPanelKey().GetDisplayName(false)));
    bool bHasSkill = false;
    for (const FAelorSkill& Skill : AelorSkills())
    {
        const int32 Index = static_cast<int32>(Skill.Id);
        const bool bKnown = Hero && PC->GetOpeningState().Knows(Skill.Id);
        SkillSlots[Index]->SetVisibility(bKnown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        bHasSkill |= bKnown;
        const float Remaining = bKnown ? Hero->SkillCooldown(Skill.Id) : 0.f;
        const float Fraction = FMath::Clamp(Remaining / Skill.Cooldown, 0.f, 1.f);
        SkillArcs[Index]->SetFraction(Fraction);
        if (!bKnown) continue;
        SkillKeys[Index]->SetText(Hero->SkillGlyph(Skill.Id));
        const int32 VisibleSeconds = FMath::CeilToInt(Remaining);
        if (DisplayedSkillSeconds[Index] != VisibleSeconds)
        {
            DisplayedSkillSeconds[Index] = VisibleSeconds;
            SkillTimes[Index]->SetText(VisibleSeconds > 0 ?
                FText::Format(LOCTEXT("SkillSeconds", "{0}"), VisibleSeconds) : FText::GetEmpty());
        }
        SkillIcons[Index]->SetRenderOpacity(Remaining == 0.f && Hero->CanUseSkill(Skill.Id) ? 1.f : .48f);
    }
    SkillRow->SetVisibility(bHasSkill ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    BowSight->SetVisibility(bAiming ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    DrawMeter->SetPercent(bAiming ? Hero->BowCharge() : 0.f);
    const auto* Target = PC->ObjectiveTarget();
    const bool bShowMarker = Target && !bAiming && Target != PreviousBoss.Get();
    const bool bPlaceSubtitle = PC->IsDialogueFeedback() && !Message->GetText().IsEmpty();
    Marker->SetVisibility(bShowMarker ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    // Boss combat usually shows neither an objective marker nor dialogue.
    if (!bShowMarker && !bPlaceSubtitle) return;

    const FVector2D Size = Geometry.GetLocalSize();
    const FVector2D Center = Size * .5;
    const FVector Origin = PC->GetPawn()->GetActorLocation();
    FBox2D BodyBounds(Center + FVector2D(-Size.X * .11, -Size.Y * .06),
        Center + FVector2D(Size.X * .11, Size.Y * .24));
    const FVector Right = FRotationMatrix(PC->GetControlRotation()).GetUnitAxis(EAxis::Y);
    for (const double Height : {-108., 115.})
        for (const double Side : {-55., 55.})
        {
            FVector2D Point;
            if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                PC, Origin + FVector(0, 0, Height) + Right * Side, Point, false)) BodyBounds += Point;
        }

    if (bPlaceSubtitle)
        if (auto* Frame = Cast<USizeBox>(Message->GetParent()))
            if (auto* SubtitleSlot = Cast<UCanvasPanelSlot>(Frame->Slot))
            {
                const double Bottom = Size.Y - 86.;
                const double CenterWidth = FMath::Min(1180., Size.X - 74.);
                // Move the subtitle beside the player if a low or close camera fills its bottom lane.
                const bool bBesideHero = BodyBounds.Max.Y + 45. > Bottom;
                const bool bLeft = BodyBounds.Min.X >= Size.X - BodyBounds.Max.X;
                const double SideWidth = bLeft ? BodyBounds.Min.X : Size.X - BodyBounds.Max.X;
                const float Width = bBesideHero ? FMath::Clamp(SideWidth - 60., 160., 395.) : CenterWidth;
                if (Frame->GetWidthOverride() != Width)
                {
                    Frame->SetWidthOverride(Width);
                    Message->SetWrapTextAt(Width);
                }
                const double Anchor = bBesideHero ? (bLeft ? 0. : 1.) : .5;
                SubtitleSlot->SetAnchors(FAnchors(Anchor, bBesideHero ? .67 : 1.));
                SubtitleSlot->SetAlignment(FVector2D(Anchor, 1.));
                SubtitleSlot->SetPosition(bBesideHero ? FVector2D(bLeft ? 37. : -37., 0.) : FVector2D(0., -86.));
                Message->SetJustification(!bBesideHero ? ETextJustify::Center :
                    (bLeft ? ETextJustify::Left : ETextJustify::Right));
            }

    if (!bShowMarker) return;
    // On both Riverside approaches, the stowed blade can extend well above the torso.
    if ((Target == PC->RiversideLookout.Get() || Target == PC->RiversideReturn.Get()) &&
        PC->GetOpeningState().Inventory.HasSwordEquipped())
        BodyBounds.Min.Y = FMath::Min(BodyBounds.Min.Y, Size.Y * .20);
    const FVector Position = PC->ObjectivePoint();
    FVector2D Screen;
    const int32 Meters = FMath::RoundToInt(FVector::Dist(PC->GetPawn()->GetActorLocation(), Target->GetActorLocation()) / 100.f);
    const auto SetLabel = [&](const FText& Arrow)
    {
        Marker->SetText(FText::Format(LOCTEXT("MarkerFormat", "{0}  {1}  {2} m"), Arrow,
            PC->ObjectiveName(), FText::AsNumber(Meters)));
        Marker->ForceLayoutPrepass();
    };
    SetLabel(LOCTEXT("TargetMark", "◇"));
    const FVector2D LabelHalf = Marker->GetDesiredSize() * .5;
    const FVector2D Half(FMath::Max(1., Center.X - LabelHalf.X - 32), FMath::Max(1., Center.Y - 116));
    const bool bProjected = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Position, Screen, false);
    const bool bInside = bProjected && FMath::Abs(Screen.X - Center.X) < Half.X &&
        FMath::Abs(Screen.Y - Center.Y) < Half.Y;
    if (!bInside)
    {
        FVector2D Axis;
        if (bProjected && !Screen.Equals(Center, 1.f)) Axis = (Screen - Center).GetSafeNormal();
        else
        {
            FVector Eye;
            FRotator Look;
            PC->GetPlayerViewPoint(Eye, Look);
            const FVector ToTarget = (Position - Eye).GetSafeNormal();
            const FRotationMatrix Basis(Look);
            const double Side = FVector::DotProduct(Basis.GetUnitAxis(EAxis::Y), ToTarget);
            Axis = FVector2D(Side, FMath::Abs(Side) < .28 ? 1. : .24);
        }
        const double Edge = 1. / FMath::Max(FMath::Abs(Axis.X) / Half.X, FMath::Abs(Axis.Y) / Half.Y);
        Screen = Center + Axis * Edge;
        SetLabel(FText::FromString(FMath::Abs(Axis.X) > FMath::Abs(Axis.Y)
            ? (Axis.X < 0 ? TEXT("←") : TEXT("→")) : (Axis.Y < 0 ? TEXT("↑") : TEXT("↓"))));
    }
    const FVector2D MarkerPadding = Marker->GetDesiredSize() * .5 + FVector2D(12, 10);
    TArray<FBox2D, TInlineAllocator<8>> Reserved;
    Reserved.Emplace(BodyBounds.Min - MarkerPadding, BodyBounds.Max + MarkerPadding);
    if (const auto* Blade = Hero ? Hero->FindComponentByClass<UAelorPatrolBladeComponent>() : nullptr;
        Blade && Blade->IsVisible())
    {
        FVector2D Heel;
        FVector2D Tip;
        if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC,
                Blade->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel), Heel, false) &&
            UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC,
                Blade->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip), Tip, false))
        {
            FBox2D BladeBounds(Heel, Heel);
            BladeBounds += Tip;
            const FVector2D Clearance = MarkerPadding + FVector2D(12.);
            Reserved.Emplace(BladeBounds.Min - Clearance, BladeBounds.Max + Clearance);
        }
    }

    // The stowed bow's upper limb can protrude beyond the hero and sword bounds.
    const USkeletalMeshComponent* BowVisual = Hero ? Hero->GetBowVisual() : nullptr;
    if (PC->IsRiverside() && BowVisual && BowVisual->IsVisible())
    {
        const FBox BowBounds = BowVisual->Bounds.GetBox();
        FBox2D ProjectedBow(ForceInit);
        for (const double X : {BowBounds.Min.X, BowBounds.Max.X})
            for (const double Y : {BowBounds.Min.Y, BowBounds.Max.Y})
                for (const double Z : {BowBounds.Min.Z, BowBounds.Max.Z})
                {
                    FVector2D Point;
                    if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, FVector(X, Y, Z), Point, false))
                        ProjectedBow += Point;
                }
        if (ProjectedBow.bIsValid)
        {
            const FVector2D Clearance = MarkerPadding + FVector2D(12.);
            Reserved.Emplace(ProjectedBow.Min - Clearance, ProjectedBow.Max + Clearance);
        }
    }

    const auto ReserveWidget = [&](const UWidget& Widget)
    {
        const FGeometry& Layout = Widget.GetCachedGeometry();
        if (Layout.GetLocalSize().IsNearlyZero()) return;
        const FVector2D TopLeft = Geometry.AbsoluteToLocal(Layout.GetAbsolutePosition());
        const FVector2D BottomRight = Geometry.AbsoluteToLocal(Layout.LocalToAbsolute(Layout.GetLocalSize()));
        Reserved.Emplace(TopLeft - MarkerPadding, BottomRight + MarkerPadding);
    };
    if (const auto Bounds = ObjectiveBounds(Size))
    {
        const FVector2D Clearance = MarkerPadding + FVector2D(8.);
        Reserved.Emplace(Bounds->Min - Clearance, Bounds->Max + Clearance);
    }
    for (const UTextBlock* Label : {Message.Get(), ProgressionReward.Get(),
        Progression.Get(), SkillStatus.Get()})
        if (!Label->GetText().IsEmpty() && Label->GetRenderOpacity() > 0.f && Label->IsVisible())
            ReserveWidget(*Label);
    if (SkillRow->IsVisible()) ReserveWidget(*SkillRow);
    if (const TOptional<FBox2D> HealingBounds = HealingSlotBounds(Size))
        Reserved.Emplace(HealingBounds->Min - MarkerPadding, HealingBounds->Max + MarkerPadding);
    if (PlayerVitalsGroup && PlayerVitalsGroup->IsVisible()) ReserveWidget(*PlayerVitalsGroup);

    // Avoid the placed health boxes, including guards other than the current objective target.
    const auto ReserveGuard = [&](const AAelorMeadowGuard* Guard)
    {
        if (Guard && !Guard->IsDefeated())
            if (const auto& Box = Guard->HealthScreenBounds(); Box.IsSet())
                Reserved.Emplace(Box->Min - MarkerPadding, Box->Max + MarkerPadding);
    };
    for (const auto& Entry : PC->OutpostGuards) ReserveGuard(Entry.Value.Get());
    for (const auto& Encounter : PC->MeadowEncounters)
    {
        ReserveGuard(Encounter.Enemy.Get());
        for (const auto& Guard : Encounter.Squad) ReserveGuard(Guard.Get());
    }
    ReserveGuard(PC->BridgeWyvern.Get());

    const FVector2D MarkerHalf = Marker->GetDesiredSize() * .5;
    const FVector2D Min(FMath::Min(Center.X, MarkerHalf.X + 30), 110);
    const FVector2D Max(FMath::Max(Center.X, Size.X - MarkerHalf.X - 30), FMath::Max(110., Size.Y - 100));
    Screen = FVector2D(FMath::Clamp(Screen.X, Min.X, Max.X), FMath::Clamp(Screen.Y, Min.Y, Max.Y));
    if (Reserved.ContainsByPredicate([&](const FBox2D& Box) { return Box.IsInside(Screen); }))
    {
        TArray<double, TInlineAllocator<20>> Columns{Screen.X, Min.X, Max.X};
        TArray<double, TInlineAllocator<20>> Rows{Screen.Y, Min.Y, Max.Y};
        for (const FBox2D& Box : Reserved)
        {
            Columns.Add(Box.Min.X - 1.);
            Columns.Add(Box.Max.X + 1.);
            Rows.Add(Box.Min.Y - 1.);
            Rows.Add(Box.Max.Y + 1.);
        }
        double Nearest = TNumericLimits<double>::Max();
        FVector2D Best = Screen;
        for (double X : Columns)
            for (double Y : Rows)
            {
                const FVector2D Candidate(X, Y);
                const double Distance = (Candidate - Screen).SizeSquared();
                if (X < Min.X || X > Max.X || Y < Min.Y || Y > Max.Y || Distance >= Nearest ||
                    Reserved.ContainsByPredicate([&](const FBox2D& Box) { return Box.IsInside(Candidate); })) continue;
                Best = Candidate;
                Nearest = Distance;
            }
        if (Nearest == TNumericLimits<double>::Max())
        {
            Marker->SetVisibility(ESlateVisibility::Collapsed);
            return;
        }
        Screen = Best;
    }
    MarkerSlot->SetPosition(Screen);
}
#undef LOCTEXT_NAMESPACE
