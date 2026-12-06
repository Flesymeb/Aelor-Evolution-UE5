#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "AelorSwordNotify.generated.h"

enum class EAelorSwordCue : uint8 { ContactOpen, ContactClose, RidgeSweepClose, ComboOpen, ComboClose };

UCLASS()
class UAelorSwordNotify : public UAnimNotify
{
    GENERATED_BODY()

public:
    virtual void Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;

    EAelorSwordCue Cue = EAelorSwordCue::ContactOpen;
};
