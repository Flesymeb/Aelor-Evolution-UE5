#pragma once

#include "GameFramework/Actor.h"
#include "AelorBowCombat.generated.h"

class AAelorOpeningPawn;
class AAelorMeadowGuard;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class AAelorFieldArrow : public AActor
{
    GENERATED_BODY()
public:
    AAelorFieldArrow();
    void Launch(AAelorOpeningPawn& Shooter, UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage);
    void LaunchEnemy(AAelorMeadowGuard& Shooter, UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage);
    void Impact(const FHitResult& Hit);
    virtual void Tick(float Delta) override;
private:
    void Settle();
    void InitializeFlight(UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage);
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ArrowMesh;
    TWeakObjectPtr<AAelorOpeningPawn> SourcePawn;
    TWeakObjectPtr<AAelorMeadowGuard> EnemySource;
    FVector FlightVelocity = FVector::ZeroVector;
    int32 Damage = 0;
    float RemainingFlight = 2.2f;
    bool bFinished = false;
};
