#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

namespace AelorControls
{
struct FBinding
{
    const TCHAR* ConfigName;
    FText Label;
    FKey DefaultKey;
    bool bAllowsMouse = true;
};

TConstArrayView<FBinding> Definitions();
bool IsBindableKey(const FBinding& Binding, const FKey& Key);
TArray<FKey> Defaults();
TArray<FKey> Load();
void Save(const TArray<FKey>& Keys);
FKey GetKey(const FKey& DefaultKey);
}
