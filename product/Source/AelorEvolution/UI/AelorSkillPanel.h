#pragma once

#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "AelorSkillPanel.generated.h"

class UButton;
class UTextBlock;

UCLASS()
class UAelorSkillPanel : public UUserWidget
{
    GENERATED_BODY()
public:
    void Refresh();
protected:
    void NativeOnInitialized() override;
    TSharedRef<SWidget> RebuildWidget() override;
    FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    FReply NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
    UFUNCTION() void ConfirmPierce();
    UFUNCTION() void Close();
    UPROPERTY() TObjectPtr<UButton> Learn;
    UPROPERTY() TObjectPtr<UTextBlock> LearnLabel;
    UPROPERTY() TObjectPtr<UTextBlock> Balance;
    UPROPERTY() TObjectPtr<UTextBlock> Notice;
    FKey PendingClose;
};
