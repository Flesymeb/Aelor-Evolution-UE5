#pragma once

#include "Misc/ConfigCacheIni.h"

// Keep serialized asset types mounted without installing a second runtime owner.
inline bool IsAelorLegacyRuntimeEnabled()
{
    bool bEnabled = true;
    if (GConfig) GConfig->GetBool(TEXT("AelorPresentation"), TEXT("bEnableLegacyRuntime"), bEnabled, GGameIni);
    return bEnabled;
}
