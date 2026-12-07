#pragma once

#include "Chapters/Ch01_Village.h"
#include "Ch03_Riverside.generated.h"

// The authored lookout anchors the route and the Riverside render budget.
UCLASS()
class AELOREVOLUTION_API AAelorRiversideLookout : public AAelorOpeningLandmark
{
    GENERATED_BODY()
public:
    AAelorRiversideLookout();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    TOptional<int32> PreviousLumenAtlasSize;
};
