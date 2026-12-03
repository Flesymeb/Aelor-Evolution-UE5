#pragma once

#include "Chapters/Ch02_Meadow.h"
#include "Ch01_Outpost.generated.h"

class UPointLightComponent;

UCLASS()
class AAelorOutpostGuard : public AAelorMeadowGuard
{
    GENERATED_BODY()
public:
    AAelorOutpostGuard();
};

UCLASS()
class AAelorOutpostLandmark : public AAelorOpeningLandmark
{
    GENERATED_BODY()
public:
    AAelorOutpostLandmark();
    bool CopyChestPresentation(const AAelorOutpostLandmark& Source);
    void PresentChest(bool bLocked, bool bOpen, bool bClaimed, bool bPlayCue);
    void PresentDrop(FName Id, UStaticMesh* Mesh);
    FName DropId;

private:
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> LidHinge;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lid;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Supplies;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> LatchLight;
};
