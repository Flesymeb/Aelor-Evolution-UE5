#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AelorActions.generated.h"

class ACharacter;
class UAnimSequence;
class USkeletalMeshComponent;
class SWidget;
class UParticleSystemComponent;
class UInstancedStaticMeshComponent;
struct FStreamableHandle;

struct FAelorNPCState
{
    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<USkeletalMeshComponent> Mesh;
    TArray<FName> BlinkTargets;
    TWeakObjectPtr<AActor> Hair;
    TWeakObjectPtr<UAnimSequence> Idle;
    float HomeYaw=0.f;
    float BlinkAt=0.f;
    float BlinkTime=-1.f;
};
struct FAelorAirState
{
    int32 LastMove=-1;
    float InMove=0.f;
};

UCLASS()
class AELORPRESENTATION_API UAelorActionSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Tick(float Delta) override;
    virtual bool IsTickableWhenPaused() const override { return true; }
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
    FRotator LimitFacing(AActor* Actor,FRotator Desired);
    bool CastSkill(FName Skill);
    float Cooldown(FName Skill) const;
    bool Learned(FName Skill) const;
    bool SkillMenuActive() const;
    void Learn(FName Skill);
    bool GameplayVisible() const;
    bool IsActionDataReady() const;
    bool Sprinting() const { return bSprinting; }
    bool RushDamageActive() const { return RushDamageRemaining>0.f; }
    float RushContactScale() const { return RushDamageActive()?RushTimeScale:1.f; }
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") float GetActionCooldown(FName Skill) const { return Cooldown(Skill); }
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") bool HasActionHUD() const;
private:
    void Register(AActor* Actor);
    void EnsureHUD();
    void UpdateNPCs(float Delta);
    void UpdateAir(float Delta);
    void UpdatePlayer(float Delta);
    void RestoreDashPhysics();
    void GroundImpact();
    void UpdateSkillFX(ACharacter* Player,int32 State);
    void ClearSkillFX();
    bool CanAct(bool SwordRequired) const;
    TArray<TWeakObjectPtr<AActor>> Enemies;
    TSharedPtr<FStreamableHandle> ActionData;
    TArray<FAelorNPCState> NPCs;
    TMap<TWeakObjectPtr<AActor>,FAelorAirState> AirStates;
    TMap<FName,float> Cooldowns;
    TMap<TWeakObjectPtr<AActor>,float> FacingYaw;
    uint64 FacingFrame=MAX_uint64;
    TSharedPtr<SWidget> Overlay;
    FDelegateHandle SpawnHandle;
    TWeakObjectPtr<ACharacter> DashCharacter;
    float SavedFriction=2.f;
    float SavedBraking=2048.f;
    float DashRemaining=0.f;
    float RushDamageRemaining=0.f;
    float RushTimeScale=1.f;
    int32 SkillFXState=0;
    UPROPERTY(Transient) TObjectPtr<UParticleSystemComponent> RushTrail;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> SkillWind;
    float SkyfallTime=0.f;
    float BaseWalkSpeed=380.f;
    float BaseAnimRate=1.f;
    bool bSkyfall=false;
    bool bSprinting=false;
    UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequence>> NPCIdleAssets;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> DashClip;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> SkyfallClip;
};

UCLASS()
class AELORPRESENTATION_API UAelorActionLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure,Category="Aelor|AI") static bool IsCombatThreat(AActor* EnemyActor,AActor* PlayerActor,float Range=900.f);
    UFUNCTION(BlueprintCallable,Category="Aelor|AI") static bool SafeDirectApproach(AActor* EnemyActor,FVector Destination);
    UFUNCTION(BlueprintPure,Category="Aelor|AI") static FVector PatrolDestination(AActor* Actor,FVector Home);
    UFUNCTION(BlueprintPure,Category="Aelor|AI") static FRotator StableEnemyFacing(AActor* Actor,FRotator Desired);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static float DodgeEvadeThreshold(ACharacter* Player);
    UFUNCTION(BlueprintCallable,Category="Aelor|Actions") static void PrepareDodgeFacing(ACharacter* Player);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static FVector DirectionalDodgeVelocity(ACharacter* Player,float Speed=560.f);
    UFUNCTION(BlueprintCallable,Category="Aelor|Actions") static void PrepareMeleeMovement(ACharacter* Player);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static float MeleeWalkSpeed(ACharacter* Player);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static bool IsSkillArmored(ACharacter* Player);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static float MeleeContactTime(ACharacter* Player,float BaseTime);
    UFUNCTION(BlueprintPure,Category="Aelor|Actions") static float MeleeDamage(ACharacter* Player,float BaseDamage);
    UFUNCTION(BlueprintCallable,Category="Aelor|Actions",meta=(WorldContext="Context")) static bool CastRushStrike(UObject* Context);
    UFUNCTION(BlueprintCallable,Category="Aelor|Actions",meta=(WorldContext="Context")) static bool CastSkyfall(UObject* Context);
};
