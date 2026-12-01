#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CommonActivatableWidget.h"
#include "AelorOpeningUI.generated.h"

class UButton;
class UCanvasPanelSlot;
class UHorizontalBox;
class UProgressBar;
class UTextBlock;

UCLASS()
class UAelorOpeningMenu : public UCommonActivatableWidget
{
    GENERATED_BODY()
public:
    void SetMode(bool bIsPause, bool bIsLoading) { bPause = bIsPause; bLoading = bIsLoading; }
    TSharedPtr<SWidget> GetKeyboardTarget();

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeOnInitialized() override;
    virtual UWidget* NativeGetDesiredFocusTarget() const override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
    UFUNCTION() void OnStart();
    UFUNCTION() void OnContinue();
    UFUNCTION() void OnResume();
    UFUNCTION() void OnTitle();
    UFUNCTION() void OnQuit();
    UPROPERTY() TObjectPtr<UButton> Initial;
    bool bPause = false;
    bool bLoading = false;
};

UCLASS()
class UAelorOpeningHUD : public UUserWidget
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
private:
    void RefreshState();
    UPROPERTY() TObjectPtr<UTextBlock> Objective;
    UPROPERTY() TObjectPtr<UTextBlock> Compass;
    UPROPERTY() TObjectPtr<UTextBlock> Marker;
    UPROPERTY() TObjectPtr<UTextBlock> Prompt;
    UPROPERTY() TObjectPtr<UTextBlock> Message;
    UPROPERTY() TObjectPtr<UTextBlock> Vitals;
    UPROPERTY() TObjectPtr<UProgressBar> Health;
    UPROPERTY() TObjectPtr<UProgressBar> DamageTrail;
    UPROPERTY() TObjectPtr<UHorizontalBox> Weapon;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> MarkerSlot;
    FDelegateHandle StateSubscription;
    float ActualFraction = 1.f;
    float DamageHold = 0.f;
};
