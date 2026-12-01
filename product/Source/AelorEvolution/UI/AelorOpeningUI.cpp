#include "UI/AelorOpeningUI.h"
#include "Chapters/Ch01_Village.h"
#include "Blueprint/WidgetLayoutLibrary.h"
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
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Input/Events.h"
#include "Engine/Texture2D.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "AelorOpeningUI"
namespace
{
const FLinearColor Ivory(.94f, .88f, .72f);
const FLinearColor Gold(.92f, .72f, .43f);
const FLinearColor Muted(.74f, .68f, .56f);
const FName ButtonNames[] = {TEXT("NewGame"), TEXT("Continue"), TEXT("Quit"), TEXT("Resume"), TEXT("ReturnToTitle")};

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
                Composite.MakeDirty();
            }
        }
        return FSlateFontInfo(Asset, Size);
    }
    return FCoreStyle::GetDefaultFontStyle(bDisplay ? TEXT("Bold") : TEXT("Regular"), Size);
}

FSlateBrush Art(const TCHAR* Key, bool bSlice, FVector2D Size = FVector2D(64, 64))
{
    FSlateBrush Brush;
    Brush.ImageSize = Size;
    Brush.Margin = FMargin(.2f);
    const FString Path = FCString::Strcmp(Key, TEXT("T_TitleBackdrop")) == 0
        ? TEXT("/Game/Aelor/Frontend/Art/T_HomewardValley.T_HomewardValley")
        : FString::Printf(TEXT("/Game/Evolution/UI/%s.%s"), Key, Key);
    if (auto* Texture = LoadObject<UTexture2D>(nullptr, *Path))
    {
        Brush.SetResourceObject(Texture);
        Brush.DrawAs = bSlice ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
    }
    else Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
    return Brush;
}

UTextBlock* Text(UWidgetTree& Tree, FText Value, float Size, FLinearColor Color = Ivory, bool bDisplay = false)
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

void AddLine(UVerticalBox& Box, UWidget& Child, float Gap, EHorizontalAlignment Align = HAlign_Left)
{
    auto* Row = Box.AddChildToVerticalBox(&Child);
    Row->SetPadding(FMargin(0, Gap, 0, 0));
    Row->SetHorizontalAlignment(Align);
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
        if (!bPause)
        {
            auto* Cover = Image(*WidgetTree, TEXT("T_TitleBackdrop"), false, FVector2D(1920, 1080));
            auto* CoverPlace = Panel->AddChildToCanvas(Cover);
            CoverPlace->SetAnchors(FAnchors(0, 0, 1, 1));
            CoverPlace->SetOffsets(FMargin(0));
        }
        auto* Composition = WidgetTree->ConstructWidget<UOverlay>();
        auto* FrameSlot = Composition->AddChildToOverlay(
            Image(*WidgetTree, TEXT("T_MenuFrame"), true, FVector2D(600, 420)));
        FrameSlot->SetHorizontalAlignment(HAlign_Fill);
        FrameSlot->SetVerticalAlignment(VAlign_Fill);
        auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
        auto* ContentSlot = Composition->AddChildToOverlay(Column);
        ContentSlot->SetPadding(FMargin(42, 42, 42, 45));
        ContentSlot->SetHorizontalAlignment(HAlign_Center);
        ContentSlot->SetVerticalAlignment(VAlign_Center);
        At(*Panel, *Composition, FVector2D(bPause ? .5 : .29, .52), FVector2D(.5), FVector2D::ZeroVector);

        auto* Eyebrow = Text(*WidgetTree, LOCTEXT("AelorBrand", "AELOR'S ADVENTURE"), 18.f, Gold, true);
        AddLine(*Column, *Eyebrow, 0, HAlign_Center);
        auto* Title = Text(*WidgetTree,
            bPause ? LOCTEXT("PauseHeading", "Paused") : LOCTEXT("Title", "The Returning Light"), bPause ? 38.f : 35.f, Ivory, true);
        AddLine(*Column, *Title, 4, HAlign_Center);

        auto AddButton = [&](int32 Id, FText Label, bool bEnabled = true)
        {
            auto* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), ButtonNames[Id]);
            FButtonStyle Style = Button->GetStyle();
            Style.SetNormal(Art(TEXT("T_Button"), true));
            Style.SetHovered(Art(TEXT("T_ButtonHover"), true));
            Style.SetPressed(Art(TEXT("T_ButtonPressed"), true));
            auto Disabled = Art(TEXT("T_Button"), true);
            Disabled.TintColor = FSlateColor(FLinearColor(.5f, .5f, .5f, .7f));
            Style.SetDisabled(Disabled);
            Style.SetNormalPadding(FMargin(9));
            Style.SetPressedPadding(FMargin(9, 10, 9, 8));
            Button->SetStyle(Style);
            Button->SetIsEnabled(bEnabled);
            auto* ButtonText = Text(*WidgetTree, Label, 23.f, bEnabled ? Ivory : Muted);
            ButtonText->SetJustification(ETextJustify::Center);
            auto* LabelSlot = CastChecked<UButtonSlot>(Button->AddChild(ButtonText));
            LabelSlot->SetHorizontalAlignment(HAlign_Fill);
            LabelSlot->SetVerticalAlignment(VAlign_Center);
            AddLine(*Column, *Fit(*WidgetTree, *Button, 280, 49), Id == 0 || Id == 3 ? 22.f : 8.f, HAlign_Center);
            if (!Initial && bEnabled) Initial = Button;
            return Button;
        };

        auto* PC = GetOwningPlayer<AAelorOpeningController>();
        if (bLoading)
            AddLine(*Column, *Text(*WidgetTree, PC ? PC->LoadingText() : LOCTEXT("Loading", "Preparing the route…"), 23.f), 25, HAlign_Center);
        else if (bPause)
        {
            AddButton(3, LOCTEXT("Resume", "Resume"))->OnClicked.AddDynamic(this, &ThisClass::OnResume);
            AddButton(4, LOCTEXT("Return", "Return to Title"))->OnClicked.AddDynamic(this, &ThisClass::OnTitle);
        }
        else
        {
            const bool bCanContinue = PC && PC->HasCheckpoint();
            AddButton(0, LOCTEXT("NewGame", "New Game"))->OnClicked.AddDynamic(this, &ThisClass::OnStart);
            AddButton(1, LOCTEXT("Continue", "Continue"), bCanContinue)->OnClicked.AddDynamic(this, &ThisClass::OnContinue);
            if (!bCanContinue && PC)
                AddLine(*Column, *Text(*WidgetTree, PC->ContinueReason(), 16.f, Muted), 3, HAlign_Center);
            AddButton(2, LOCTEXT("Quit", "Quit"))->OnClicked.AddDynamic(this, &ThisClass::OnQuit);
        }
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
FReply UAelorOpeningMenu::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (bPause && (Event.GetKey() == EKeys::Escape || Event.GetKey() == EKeys::P))
    {
        OnResume();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UAelorOpeningMenu::OnStart() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->StartNewGame(); }
void UAelorOpeningMenu::OnContinue() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ContinueGame(); }
void UAelorOpeningMenu::OnResume() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ResumeGame(); }
void UAelorOpeningMenu::OnTitle() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->ReturnToTitle(); }
void UAelorOpeningMenu::OnQuit() { if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->QuitGame(); }

TSharedRef<SWidget> UAelorOpeningHUD::RebuildWidget()
{
    if (!WidgetTree->RootWidget)
    {
        auto* Panel = WidgetTree->ConstructWidget<UCanvasPanel>();
        Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
        WidgetTree->RootWidget = Panel;

        // Six anchors; minimap, active skills, and quick-use remain intentionally empty.
        auto* Minimap = WidgetTree->ConstructWidget<UVerticalBox>();
        Minimap->SetVisibility(ESlateVisibility::Collapsed);
        At(*Panel, *Minimap, FVector2D(0, 0), FVector2D(0, 0), FVector2D(36, 36));
        auto* Direction = WidgetTree->ConstructWidget<UVerticalBox>();
        Compass = Text(*WidgetTree, FText::GetEmpty(), 18.f, Gold, true);
        AddLine(*Direction, *Compass, 0, HAlign_Center);
        auto* Boss = WidgetTree->ConstructWidget<USizeBox>();
        Boss->SetVisibility(ESlateVisibility::Collapsed);
        AddLine(*Direction, *Boss, 10, HAlign_Center);
        At(*Panel, *Direction, FVector2D(.5, 0), FVector2D(.5, 0), FVector2D(0, 36));

        auto* ObjectiveRow = WidgetTree->ConstructWidget<UHorizontalBox>();
        ObjectiveRow->AddChildToHorizontalBox(Image(*WidgetTree, TEXT("T_Objective"), false, FVector2D(27, 27)))->SetPadding(FMargin(0, 0, 9, 0));
        Objective = Text(*WidgetTree, FText::GetEmpty(), 21.f);
        ObjectiveRow->AddChildToHorizontalBox(Objective);
        At(*Panel, *ObjectiveRow, FVector2D(1, 0), FVector2D(1, 0), FVector2D(-37, 88));

        auto* Left = WidgetTree->ConstructWidget<UVerticalBox>();
        Vitals = Text(*WidgetTree, LOCTEXT("Vitals", "100 / 100"), 18.f);
        AddLine(*Left, *Vitals, 0);
        auto* Bar = WidgetTree->ConstructWidget<UOverlay>();
        auto AddMeter = [&](FLinearColor Tint)
        {
            auto* Meter = WidgetTree->ConstructWidget<UProgressBar>();
            FProgressBarStyle Style;
            FSlateBrush None; None.DrawAs = ESlateBrushDrawType::NoDrawType;
            Style.SetBackgroundImage(None);
            Style.SetFillImage(Art(TEXT("T_HealthFill"), false, FVector2D(238, 18)));
            Meter->SetWidgetStyle(Style);
            Meter->SetFillColorAndOpacity(Tint);
            Meter->SetPercent(1.f);
            auto* MeterSlot = Bar->AddChildToOverlay(Meter);
            MeterSlot->SetHorizontalAlignment(HAlign_Fill);
            MeterSlot->SetVerticalAlignment(VAlign_Fill);
            MeterSlot->SetPadding(FMargin(10, 2));
            return Meter;
        };
        DamageTrail = AddMeter(FLinearColor(1.f, .68f, .34f));
        Health = AddMeter(FLinearColor::White);
        Bar->AddChildToOverlay(Image(*WidgetTree, TEXT("T_HealthFrame"), true, FVector2D(258, 22)));
        AddLine(*Left, *Fit(*WidgetTree, *Bar, 258, 22), 3);
        Weapon = WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* WeaponArt = WidgetTree->ConstructWidget<UOverlay>();
        WeaponArt->AddChildToOverlay(Image(*WidgetTree, TEXT("T_IconSlot"), true, FVector2D(64, 64)));
        auto* Icon = WeaponArt->AddChildToOverlay(Image(*WidgetTree, TEXT("T_SwordIcon"), false, FVector2D(48, 48)));
        Icon->SetPadding(FMargin(8));
        Weapon->AddChildToHorizontalBox(Fit(*WidgetTree, *WeaponArt, 64, 64));
        AddLine(*Left, *Weapon, 9);
        At(*Panel, *Left, FVector2D(0, 1), FVector2D(0, 1), FVector2D(37, -38));

        auto* Skills = WidgetTree->ConstructWidget<UVerticalBox>();
        Skills->SetVisibility(ESlateVisibility::Collapsed);
        At(*Panel, *Skills, FVector2D(1, 1), FVector2D(1, 1), FVector2D(-37, -38));
        auto* QuickUse = WidgetTree->ConstructWidget<UHorizontalBox>();
        QuickUse->SetVisibility(ESlateVisibility::Collapsed);
        At(*Panel, *QuickUse, FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -38));
        Prompt = Text(*WidgetTree, FText::GetEmpty(), 22.f, Gold);
        At(*Panel, *Prompt, FVector2D(.5, .76), FVector2D(.5, .5), FVector2D::ZeroVector);
        Message = Text(*WidgetTree, FText::GetEmpty(), 21.f);
        Message->SetJustification(ETextJustify::Center);
        Message->SetAutoWrapText(true);
        At(*Panel, *Fit(*WidgetTree, *Message, 590, 0), FVector2D(.5, 1), FVector2D(.5, 1), FVector2D(0, -98));
        Marker = Text(*WidgetTree, FText::GetEmpty(), 20.f, Gold);
        Marker->SetJustification(ETextJustify::Center);
        MarkerSlot = At(*Panel, *Marker, FVector2D(0), FVector2D(.5), FVector2D::ZeroVector);
    }
    return Super::RebuildWidget();
}

void UAelorOpeningHUD::NativeConstruct()
{
    Super::NativeConstruct();
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>())
        StateSubscription = PC->OnStateChanged.AddUObject(this, &ThisClass::RefreshState);
    RefreshState();
}
void UAelorOpeningHUD::NativeDestruct()
{
    if (auto* PC = GetOwningPlayer<AAelorOpeningController>()) PC->OnStateChanged.Remove(StateSubscription);
    Super::NativeDestruct();
}
void UAelorOpeningHUD::RefreshState()
{
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !Objective) return;
    Objective->SetText(PC->ObjectiveText());
    Prompt->SetText(PC->FocusText());
    Message->SetText(PC->FeedbackText());
    Weapon->SetVisibility(PC->GetOpeningState().bSwordEquipped ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    const auto& State = PC->GetOpeningState();
    Vitals->SetText(FText::Format(LOCTEXT("VitalsReadout", "{0} / {1}"), State.CurrentHealth, State.MaxHealth));
    const float Fraction = FMath::Clamp(float(State.CurrentHealth) / FMath::Max(1, State.MaxHealth), 0.f, 1.f);
    if (Fraction < ActualFraction) DamageHold = .35f;
    if (Fraction > ActualFraction) DamageTrail->SetPercent(Fraction);
    ActualFraction = Fraction;
    Health->SetPercent(ActualFraction);
}
void UAelorOpeningHUD::NativeTick(const FGeometry& Geometry, float Delta)
{
    Super::NativeTick(Geometry, Delta);
    auto* PC = GetOwningPlayer<AAelorOpeningController>();
    if (!PC || !PC->IsPlaying() || !Marker || !PC->GetPawn()) return;
    const float Yaw = FRotator::ClampAxis(PC->GetControlRotation().Yaw);
    const TCHAR* Directions[] = {TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW")};
    Compass->SetText(FText::FromString(Directions[FMath::RoundToInt(Yaw / 45.f) % 8]));
    if (DamageHold > 0.f) DamageHold -= Delta;
    else if (!FMath::IsNearlyEqual(DamageTrail->GetPercent(), ActualFraction))
        DamageTrail->SetPercent(FMath::FInterpTo(DamageTrail->GetPercent(), ActualFraction, Delta, 7.f));

    const auto* Target = PC->ObjectiveTarget();
    if (!Target)
    {
        Marker->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }
    Marker->SetVisibility(ESlateVisibility::HitTestInvisible);
    const FVector Position = PC->ObjectivePoint();
    FVector2D Screen;
    const FVector2D Size = Geometry.GetLocalSize();
    const FVector2D Center = Size * .5;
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
            ? (Axis.X < 0 ? TEXT("‹") : TEXT("›")) : (Axis.Y < 0 ? TEXT("⌃") : TEXT("⌄"))));
    }
    else
    {
        // Reserve both the projected body and the combat center. Move the label,
        // not the objective itself, and keep the offset as small as the viewport allows.
        const FVector Origin = PC->GetPawn()->GetActorLocation();
        FBox2D KeepClear(Center + FVector2D(-Size.X * .11, -Size.Y * .06),
            Center + FVector2D(Size.X * .11, Size.Y * .24));
        const FVector Right = FRotationMatrix(PC->GetControlRotation()).GetUnitAxis(EAxis::Y);
        for (const double Height : {-94., 115.})
            for (const double Side : {-50., 50.})
            {
                FVector2D Body;
                if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                    PC, Origin + FVector(0, 0, Height) + Right * Side, Body, false)) KeepClear += Body;
            }
        const FBox2D Unsafe(KeepClear.Min - LabelHalf - FVector2D(15, 12),
            KeepClear.Max + LabelHalf + FVector2D(15, 12));
        if (Unsafe.IsInside(Screen))
        {
            const FVector2D Candidate[] = {
                {Unsafe.Min.X, Screen.Y}, {Unsafe.Max.X, Screen.Y}, {Screen.X, Unsafe.Min.Y}
            };
            double BestDist = TNumericLimits<double>::Max();
            FVector2D Best(Screen.X, Center.Y - Half.Y);
            for (const FVector2D& Point : Candidate)
            {
                if (FMath::Abs(Point.X - Center.X) > Half.X || FMath::Abs(Point.Y - Center.Y) > Half.Y) continue;
                const double Dist = (Point - Screen).SizeSquared();
                if (Dist < BestDist) { Best = Point; BestDist = Dist; }
            }
            Screen = Best;
        }
    }
    MarkerSlot->SetPosition(Screen);
}
#undef LOCTEXT_NAMESPACE
