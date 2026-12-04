#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "AelorSkills.generated.h"

UENUM()
enum class EAelorSkill : uint8 { Whirlwind, Cleave, Pierce, Fire, Lightning, Count };

struct FAelorSkill
{
    EAelorSkill Id;
    int32 SaveBit;
    int32 Level;
    int32 Cost;
    FKey DefaultKey;
    FName Icon;
    FText Name;
    FText Description;
    float Cooldown;
};

TConstArrayView<FAelorSkill> AelorSkills();
const FAelorSkill& AelorSkill(EAelorSkill Id);
