#pragma once

#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "Core/AelorSkills.h"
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
    UFUNCTION() void ConfirmWhirlwind() { Confirm(EAelorSkill::Whirlwind); }
    UFUNCTION() void ConfirmCleave() { Confirm(EAelorSkill::Cleave); }
    UFUNCTION() void ConfirmPierce() { Confirm(EAelorSkill::Pierce); }
    UFUNCTION() void ConfirmFire() { Confirm(EAelorSkill::Fire); }
    UFUNCTION() void ConfirmLightning() { Confirm(EAelorSkill::Lightning); }
    void Confirm(EAelorSkill Skill);
    UFUNCTION() void Close();
    UPROPERTY() TArray<TObjectPtr<UButton>> LearnButtons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> LearnLabels;
    UPROPERTY() TObjectPtr<UTextBlock> Balance;
    UPROPERTY() TObjectPtr<UTextBlock> Notice;
    FKey PendingClose;
};
