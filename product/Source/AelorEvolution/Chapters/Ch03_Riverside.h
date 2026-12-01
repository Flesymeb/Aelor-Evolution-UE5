#pragma once

#include "Chapters/Ch01_Village.h"
#include "Ch03_Riverside.generated.h"

// The authored stone lookout is scenery. This actor owns only route focus and the clue.
UCLASS()
class AELOREVOLUTION_API AAelorRiversideLookout : public AAelorOpeningLandmark
{
    GENERATED_BODY()
public:
    AAelorRiversideLookout();
};
