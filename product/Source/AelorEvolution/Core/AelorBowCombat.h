#pragma once

#include "GameFramework/Actor.h"
#include "AelorBowCombat.generated.h"

class AAelorOpeningPawn;
class AAelorMeadowGuard;
class UParticleSystemComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class AAelorFieldArrow : public AActor
{
    GENERATED_BODY()
public:
    AAelorFieldArrow();
    void Launch(AAelorOpeningPawn& Shooter, UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage, bool bInPierce = false);
    void LaunchEnemy(AAelorMeadowGuard& Shooter, UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage);
    bool Impact(const FHitResult& Hit, bool bAllowPassThrough = false);
    virtual void Tick(float Delta) override;
private:
    void Settle();
    void InitializeFlight(UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage);
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ArrowMesh;
    UPROPERTY() TObjectPtr<UParticleSystemComponent> FlightTrail;
    TWeakObjectPtr<AAelorOpeningPawn> SourcePawn;
    TWeakObjectPtr<AAelorMeadowGuard> EnemySource;
    FVector FlightVelocity = FVector::ZeroVector;
    FVector LaunchLocation = FVector::ZeroVector;
    int32 Damage = 0;
    float RemainingFlight = 2.2f;
    TArray<TWeakObjectPtr<AActor>, TInlineAllocator<4>> PiercedTargets;
    bool bPierce = false;
    bool bPendingHornWake = false;
    bool bFinished = false;
};
