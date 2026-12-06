#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "BehaviorTree/BTTaskNode.h"
#include "Chapters/Ch01_Village.h"
#include "EnvironmentQuery/EnvQueryGenerator.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Perception/AIPerceptionTypes.h"
#include "Ch02_Meadow.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UAISenseConfig_Hearing;
class UBehaviorTree;
class UEnvQuery;
struct FEnvQueryResult;
class UAnimSequence;
class UPointLightComponent;
class UNiagaraComponent;
class UTargetPoint;
class UAelorRouteHealthComponent;

UCLASS()
class AAelorMeadowNavBounds : public ANavMeshBoundsVolume
{
    GENERATED_BODY()
public:
    AAelorMeadowNavBounds();
private:
    UPROPERTY() TObjectPtr<UBoxComponent> Extent;
};

UCLASS()
class AAelorMeadowBeacon : public AAelorOpeningLandmark
{
    GENERATED_BODY()
public:
    AAelorMeadowBeacon();
    virtual void BeginPlay() override;
    void SetLit(bool bLit, bool bPresent);
    void ConfigurePillar();
    void ConfigureReward(FName ItemId = NAME_None);
    void FlashRouteLight();
    void ResetRouteLight();
    void PrimePillar();
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GlowingCore;
    UPROPERTY() TObjectPtr<UPointLightComponent> BeaconLight;
    UPROPERTY() TObjectPtr<USoundBase> RekindleSound;
    UPROPERTY() TObjectPtr<UNiagaraComponent> PillarEffect;
    TSharedPtr<FStreamableHandle> PillarAssets;
    FTimerHandle RouteLightTimer;
    FVector FlameRestScale = FVector::OneVector;
};

UENUM()
enum class EMeadowTacticalRole : uint8 { Sentry, Hound, Shield, Archer };

UENUM()
enum class EMeadowGuardBranch : uint8 { Recover, Engage, Search, Patrol };

UCLASS()
class UAelorMeadowGuardTask : public UBTTaskNode
{
    GENERATED_BODY()
public:
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory) override;
    void SetBranch(EMeadowGuardBranch Branch);
private:
    // BehaviorTreeManager duplicates the task template through reflection.
    UPROPERTY() EMeadowGuardBranch Action = EMeadowGuardBranch::Patrol;
};

UCLASS()
class UAelorMeadowPositionGenerator : public UEnvQueryGenerator
{
    GENERATED_BODY()
public:
    UAelorMeadowPositionGenerator();
    virtual void GenerateItems(FEnvQueryInstance& Query) const override;
};

UCLASS()
class AAelorMeadowGuardBrain : public AAIController
{
    GENERATED_BODY()
public:
    AAelorMeadowGuardBrain();
    virtual void OnPossess(APawn* InPawn) override;
    virtual void OnUnPossess() override;
    bool RunBranch(EMeadowGuardBranch Action);
    void StopGuard();
    void ReceiveCampAlert(const FVector& KnownPosition);
private:
    UFUNCTION() void OnSensed(AActor* Actor, FAIStimulus Stimulus);
    void UpdateBlackboard();
    void RequestCombatPosition();
    void CancelCombatPosition();
    void OnCombatPosition(TSharedPtr<FEnvQueryResult> Result);
    void MoveOnNav(const FVector& Destination, float Radius, float Speed);
    UPROPERTY() TObjectPtr<UAIPerceptionComponent> Senses;
    UPROPERTY() TObjectPtr<UAISenseConfig_Sight> Sight;
    UPROPERTY() TObjectPtr<UAISenseConfig_Hearing> Hearing;
    UPROPERTY() TObjectPtr<UBehaviorTree> Tree;
    FTimerHandle SenseTimer;
    FVector Home = FVector::ZeroVector;
    FVector LastMove = FVector::ZeroVector;
    double SearchUntil = 0.;
    double HeardUntil = 0.;
    double CampAlertUntil = 0.;
    double NextPositionQuery = 0.;
    UPROPERTY() TObjectPtr<UEnvQuery> ArcherPositionQuery;
    int32 PositionQueryId = INDEX_NONE;
    bool bQueryFromSight = false;
    FVector QueryCenter;
    TOptional<FVector> SearchPosition;
    TOptional<EMeadowGuardBranch> LastBranch;
    void NoteBranch(EMeadowGuardBranch Branch);
    void PatrolBetween(AAelorMeadowGuard& Guard, const FVector& End);
    TOptional<FVector> SlopePatrolEnd;
    double NextPatrolMove = 0.;
    bool bPatrolFar = false;
};

UCLASS()
class AAelorMeadowGuard : public ACharacter
{
    GENERATED_BODY()
public:
    AAelorMeadowGuard();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual bool ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage);
    virtual bool ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage);
    virtual bool ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger);
    virtual bool TryWindup(APawn& Target);
    void Retire();
    virtual bool IsRecovering() const;
    virtual bool BlocksStrikeFrom(const FVector& Origin) const;
    bool RecoilFromParry(const AAelorOpeningPawn& Defender);
    void ApplySwordDisplacement(const FVector& Origin, float Distance);
    virtual void LoseAttackTarget();
    virtual bool IsBridgeCaptain() const { return false; }
    float HealthFraction() const { return float(Health) / StartingHealth; }
    virtual FText EncounterLabel() const;
    FName MeadowId = NAME_None;
    EMeadowTacticalRole Role = EMeadowTacticalRole::Sentry;
    float AdditionalAttackInterval = 0.f;
    float AdditionalAttackRecovery = 0.f;
    float AttackReach() const;
    float WindupReach() const;
    int32 CurrentHealth() const { return Health; }
    bool IsDefeated() const { return Health <= 0; }
    double CooldownUntil() const { return AttackAfter; }
    int32 StaggerCount() const { return Staggers; }
    FName OutpostId = NAME_None;
    FVector OutpostPatrolEnd = FVector::ZeroVector;
    bool IsOutpostGuard() const { return !OutpostId.IsNone(); }
    const TOptional<FBox2D>& HealthScreenBounds() const { return HealthScreenBox; }
protected:
    bool ApplyStrikeDamage(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger);
    double ElementStaggerReadyAt = 0.;
    void SetStartingHealth(int32 Amount) { Health = StartingHealth = Amount; }
    bool CanShowHealth(const AAelorOpeningController& PC, const APawn& Player) const;
    friend class UAelorOpeningHUD;
    void UpdateHealthWidget();
    void EquipMeasuredShield(const FQuat& GripRotationInMesh, float Scale,
        const FVector& GripOffsetInShield = FVector::ZeroVector);
    virtual void UpdateLocomotionPose(float Speed);
    UPROPERTY() TObjectPtr<UStaticMeshComponent> HeldShield;
    void HitWindow();
    void StepCommittedAttack(float DeltaSeconds);
    void FinishCommittedAttack(const TCHAR* Result);
    bool ApplyAttackContact(APawn& Target, int32 Damage, bool bBlockable = false);
    void ReleaseAttackToken();
    void SetTelegraph(bool bVisible);
    void PlayClip(UAnimSequence* Clip, bool bLoop);
    bool bRetired = false;
    int32 StartingHealth = 100;
    double ShowHealthUntil = 0.;
    UPROPERTY() TObjectPtr<UAelorRouteHealthComponent> EnemyHealthWidget;
    TOptional<FBox2D> HealthScreenBox;
    double HealthWidgetHeight = 130.;
    UPROPERTY(VisibleInstanceOnly) int32 Health = 100;
    UPROPERTY(VisibleInstanceOnly) int32 Staggers = 0;
    UPROPERTY() TObjectPtr<UPointLightComponent> AttackTell;
    UPROPERTY() TObjectPtr<UAnimSequence> Idle;
    UPROPERTY() TObjectPtr<UAnimSequence> Jog;
    UPROPERTY() TObjectPtr<UAnimSequence> Walk;
    UPROPERTY() TObjectPtr<UAnimSequence> Attack;
    UPROPERTY() TObjectPtr<UAnimSequence> ChargeWindup;
    UPROPERTY() TObjectPtr<UAnimSequence> Flinch;
    UPROPERTY() TObjectPtr<UAnimSequence> Death;
    UPROPERTY() TObjectPtr<UAnimSequence> PlayingClip;
    UPROPERTY() TObjectPtr<USoundBase> TellSfx;
    TWeakObjectPtr<APawn> AttackTarget;
    FTimerHandle HitTimer;
    double AttackAfter = 0.;
    double RecoveryEnd = 0.;
    double CommittedAttackEnd = 0.;
    double CommittedDistance = 0.;
    bool bCommittedWindup = false;
};
