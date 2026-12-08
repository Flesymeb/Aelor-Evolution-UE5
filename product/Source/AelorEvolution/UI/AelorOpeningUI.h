#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CommonActivatableWidget.h"
#include "Components/WidgetComponent.h"
#include "AelorOpeningUI.generated.h"

class UButton;
class UComboBoxString;
class USlider;
class UCanvasPanelSlot;
class UHorizontalBox;
class UVerticalBox;
class UImage;
class UProgressBar;
class UOverlay;
class UTextBlock;
class UTexture2D;
class AAelorMeadowGuard;

UCLASS()
class UAelorOpeningMenu : public UCommonActivatableWidget
{
    GENERATED_BODY()
public:
    void SetMode(bool bIsPause, bool bIsLoading, bool bIsEnding)
    { bPause = bIsPause; bLoading = bIsLoading; bEnding = bIsEnding; }
    bool FocusInitialButton();
    TSharedPtr<SWidget> GetKeyboardTarget();
    static void RestoreAudioPreference(UWorld& World);

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeOnInitialized() override;
    virtual UWidget* NativeGetDesiredFocusTarget() const override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
    UFUNCTION() void OnStart();
    UFUNCTION() void ConfirmEndingRestart();
    UFUNCTION() void CancelEndingRestart();
    UFUNCTION() void OnContinue();
    UFUNCTION() void OnResume();
    UFUNCTION() void OnTitle();
    UFUNCTION() void OnEpilogue();
    UFUNCTION() void OnQuit();
    UFUNCTION() void OnOptions();
    UFUNCTION() void OnOptionsCancel();
    UFUNCTION() void OnOptionsApply();
    UFUNCTION() void OnControls();
    UFUNCTION() void OnControlsDone();
    UFUNCTION() void OnBindControl();
    UFUNCTION() void OnResetControls();
    UFUNCTION() void OnControlSelected(FString Option, ESelectInfo::Type SelectionType);
    void CaptureControl(const FKey& Key);
    void RefreshControlLabel();
    UFUNCTION() void OnWindowModeChanged(FString Option, ESelectInfo::Type SelectionType);
    UFUNCTION() void OnVolumeChanged(float Volume);
    UFUNCTION() UWidget* MakeOptionLabel(FString Option);
    bool BindDonorScreen();
    void BuildOptions();
    void AddManualCheckpointEntry(UVerticalBox& Column);
    void RefreshManualCheckpoint(FText Status = FText::GetEmpty());
    UFUNCTION() void OpenManualCheckpoint();
    UFUNCTION() void CloseManualCheckpoint();
    UFUNCTION() void RequestManualSave();
    UFUNCTION() void ConfirmManualSave();
    UFUNCTION() void CancelManualSave();
    UFUNCTION() void RequestManualLoad();
    UPROPERTY() TObjectPtr<UButton> ManualEntry;
    UPROPERTY() TObjectPtr<UWidget> ManualPanel;
    UPROPERTY() TObjectPtr<UWidget> ManualActions;
    UPROPERTY() TObjectPtr<UWidget> ManualConfirmation;
    UPROPERTY() TObjectPtr<UTextBlock> ManualDetails;
    UPROPERTY() TObjectPtr<UTextBlock> ManualStatus;
    UPROPERTY() TObjectPtr<UButton> ManualSave;
    UPROPERTY() TObjectPtr<UButton> ManualLoad;
    UPROPERTY() TObjectPtr<UButton> ManualBack;
    UPROPERTY() TObjectPtr<UButton> ManualCancel;
    int64 PresentedManualGeneration = 0;
    bool bConfirmingManualSave = false;
    void RefreshResolutions(FIntPoint Preferred);
    UPROPERTY() TObjectPtr<UWidget> Initial;
    UPROPERTY() TObjectPtr<UWidget> OptionsButton;
    UPROPERTY() TObjectPtr<UWidget> PrimaryMenu;
    UPROPERTY() TObjectPtr<UButton> EndingRestartButton;
    UPROPERTY() TObjectPtr<UWidget> EndingRestartConfirmation;
    UPROPERTY() TObjectPtr<UButton> EndingRestartCancel;
    UPROPERTY() TObjectPtr<UWidget> OptionsMenu;
    UPROPERTY() TObjectPtr<UComboBoxString> DisplayMode;
    UPROPERTY() TObjectPtr<UComboBoxString> Resolution;
    UPROPERTY() TObjectPtr<USlider> MasterVolume;
    UPROPERTY() TObjectPtr<UVerticalBox> SettingsColumn;
    UPROPERTY() TObjectPtr<UVerticalBox> ControlsColumn;
    UPROPERTY() TObjectPtr<UComboBoxString> ControlAction;
    UPROPERTY() TObjectPtr<UButton> ControlsButton;
    UPROPERTY() TObjectPtr<UButton> BindButton;
    UPROPERTY() TObjectPtr<UTextBlock> ControlStatus;
    TArray<FKey> DraftControls;
    bool bControlsOpen = false;
    bool bCapturingControl = false;
    UPROPERTY() TObjectPtr<UTextBlock> VolumeValue;
    TArray<FIntPoint> Resolutions;
    FIntPoint DraftResolution = FIntPoint::ZeroValue;
    bool bOptionsOpen = false;
    bool bPause = false;
    bool bLoading = false;
    bool bEnding = false;
};

class SAelorSkillCooldown;

UCLASS()
class UAelorSkillCooldown : public UWidget
{
    GENERATED_BODY()
public:
    void SetFraction(float InFraction);
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;

private:
    TSharedPtr<SAelorSkillCooldown> Arc;
    float Fraction = 0.f;
};

UCLASS()
class UAelorOpeningHUD : public UUserWidget
{
    GENERATED_BODY()
public:
    TOptional<FBox2D> ObjectiveBounds(const FVector2D& ViewportSize) const;
    TOptional<FBox2D> HealingSlotBounds(const FVector2D& ViewportSize) const;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
private:
    void RefreshState();
    void RefreshBoss(float Delta);
    void ShowProgressionAward(int32 Experience, int32 Levels);
    UPROPERTY() TObjectPtr<UVerticalBox> BossRow;
    UPROPERTY() TObjectPtr<UTextBlock> BossName;
    UPROPERTY() TObjectPtr<UProgressBar> BossHealth;
    UPROPERTY() TObjectPtr<UProgressBar> BossTrail;
    TWeakObjectPtr<AActor> PreviousBoss;
    float BossTrailDelay = 0.f;
    UPROPERTY() TObjectPtr<UTextBlock> Objective;
    UPROPERTY() TObjectPtr<UVerticalBox> ObjectiveGroup;
    UPROPERTY() TObjectPtr<UTextBlock> CheckpointNotice;
    UPROPERTY() TObjectPtr<UTextBlock> MeadowNotice;
    UPROPERTY() TObjectPtr<UTextBlock> Compass;
    UPROPERTY() TObjectPtr<UTextBlock> Marker;
    UPROPERTY() TObjectPtr<UTextBlock> Prompt;
    UPROPERTY() TObjectPtr<UTextBlock> Message;
    UPROPERTY() TObjectPtr<UTextBlock> Vitals;
    UPROPERTY() TObjectPtr<UTextBlock> Progression;
    UPROPERTY() TObjectPtr<UTextBlock> ProgressionReward;
    UPROPERTY() TObjectPtr<UTextBlock> SkillStatus;
    UPROPERTY() TObjectPtr<UHorizontalBox> SkillRow;
    UPROPERTY() TArray<TObjectPtr<UOverlay>> SkillSlots;
    UPROPERTY() TArray<TObjectPtr<UImage>> SkillIcons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SkillKeys;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SkillTimes;
    UPROPERTY() TArray<TObjectPtr<UAelorSkillCooldown>> SkillArcs;
    int32 DisplayedSkillSeconds[5]{};
    bool bObjectiveLayoutDirty = true;
    UPROPERTY() TObjectPtr<UProgressBar> Experience;
    FDelegateHandle ProgressionSubscription;
    float ProgressionRewardRemaining = 0.f;
    int32 DisplayedXP = 0;
    int32 RecentXP = 0;
    int32 RecentLevels = 0;
    UPROPERTY() TObjectPtr<UVerticalBox> PlayerVitalsGroup;
    UPROPERTY() TObjectPtr<UProgressBar> Health;
    UPROPERTY() TObjectPtr<UProgressBar> DamageTrail;
    UPROPERTY() TObjectPtr<UHorizontalBox> Weapon;
    UPROPERTY() TObjectPtr<UImage> WeaponIcon;
    UPROPERTY() TObjectPtr<UTexture2D> SwordIconArt;
    UPROPERTY() TObjectPtr<UTexture2D> RidgeSwordIconArt;
    UPROPERTY() TObjectPtr<UTexture2D> BowIconArt;
    FName BowIconItem = NAME_None;
    UPROPERTY() TObjectPtr<UTextBlock> WeaponKey;
    UPROPERTY() TObjectPtr<UHorizontalBox> Ammo;
    UPROPERTY() TObjectPtr<UTextBlock> AmmoCount;
    UPROPERTY() TObjectPtr<UVerticalBox> BowSight;
    UPROPERTY() TObjectPtr<UProgressBar> DrawMeter;
    UPROPERTY() TObjectPtr<UImage> QuickIcon;
    UPROPERTY() TObjectPtr<UTextBlock> QuickKey;
    UPROPERTY() TObjectPtr<UTextBlock> QuickCount;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> MarkerSlot;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> QuickSlotPosition;
    FDelegateHandle StateSubscription;
    float ActualFraction = 1.f;
    float DamageHold = 0.f;
};


UCLASS()
class UAelorSlopeRekindleOverlay : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetCaption(const FText& Text);
    void RefreshControlHints();
    void ShowCredits();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY() TObjectPtr<UTextBlock> Caption;
    UPROPERTY() TObjectPtr<UTextBlock> ControlHints;
    UPROPERTY() TObjectPtr<UVerticalBox> Credits;
};

UCLASS()
class UAelorRouteHealthComponent : public UWidgetComponent
{
    GENERATED_BODY()
public:
    static constexpr double ViewportInset = 22.;
    static const FVector2D PlateSize;
    FVector2D ScreenOffset = FVector2D::ZeroVector;

    virtual FVector2D ModifyProjectedLocalPosition(const FGeometry& ViewportGeometry,
        const FVector2D& LocalPosition) override;
};

UCLASS()
class UAelorRouteHealthWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetStatus(const FText& EnemyName, float Fraction);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY() TObjectPtr<UProgressBar> Fill;
    UPROPERTY() TObjectPtr<UTextBlock> Name;
    FText DisplayName;
    float DisplayFraction = 1.f;
};
