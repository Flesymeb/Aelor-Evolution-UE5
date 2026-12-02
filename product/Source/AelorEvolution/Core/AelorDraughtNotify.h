#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "AelorDraughtNotify.generated.h"

UCLASS()
class UAelorDraughtNotify : public UAnimNotify
{
    GENERATED_BODY()
    void Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;
};
