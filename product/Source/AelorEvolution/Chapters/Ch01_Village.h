#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SaveGame.h"
#include "GameFramework/SpringArmComponent.h"
#include "Core/AelorInventory.h"
#include "Core/AelorSkills.h"
#include "Ch01_Village.generated.h"

class UAudioComponent;
class UBoxComponent;
class UCameraComponent;
class AAelorMeadowWyvern;
class AAelorStoneBridgeCaptain;
class UNiagaraComponent;
class UCapsuleComponent;
class UInputAction;
struct FInputActionValue;
class UInputMappingContext;
class UAelorOpeningMenu;
class UAelorOpeningHUD;
class UAelorSlopeRekindleOverlay;
class ACameraActor;
class UAelorInventoryPanel;
class UAelorSkillPanel;
class UChapterDirectorSubsystem;
class APlayerStart;
class AAelorMeadowBeacon;
class AAelorRiversideRampage;
class AAelorMeadowNavBounds;
class AAelorMeadowGuard;
class AAelorOutpostLandmark;
class ATargetPoint;
class AAelorFieldArrow;
class USoundBase;
class UParticleSystemComponent;
class UAnimSequence;
class UAnimMontage;
struct FStreamableHandle;

UENUM()
enum class EOpeningStep : uint8 { FindIsha, OpenChest, ClaimSupplies, EquipSword, Checkpoint };

UENUM()
enum class EAelorEnding : uint8 { None, ReunionPending, Complete, CreditsPending };

USTRUCT()
struct FAelorPackDrop
{
    GENERATED_BODY()
    UPROPERTY() FGuid Guid;
    UPROPERTY() FName Chapter;
    UPROPERTY() FAelorItemStack Stack;
    UPROPERTY() FVector Location = FVector::ZeroVector;

    static constexpr int32 Limit = 64;
    static bool Validate(const TArray<FAelorPackDrop>& Drops);
};

USTRUCT()
struct FOpeningState
{
    GENERATED_BODY()
    UPROPERTY() EOpeningStep Step = EOpeningStep::FindIsha;
    UPROPERTY() int32 Level = 1;
    UPROPERTY() int32 XP = 0;
    UPROPERTY() int32 SkillPoints = 0;
    UPROPERTY() int32 ActiveSkills = 0;
    UPROPERTY() bool bLegacyOutpostAward = false;

    static constexpr int32 MaxLevel = 30;
    bool Knows(EAelorSkill Skill) const { return (ActiveSkills & AelorSkill(Skill).SaveBit) != 0; }
    bool KnowsPierce() const { return Knows(EAelorSkill::Pierce); }
    int32 SpentSkillPoints() const;
    static int32 XPForLevel(int32 TargetLevel);
    void RecalculateProgression();
    bool HasValidProgression() const;
    UPROPERTY() int32 CurrentHealth = 100;
    UPROPERTY() int32 MaxHealth = 100;
    UPROPERTY() FAelorInventory Inventory;
    UPROPERTY() TArray<FAelorPackDrop> PackDrops;
    UPROPERTY() TMap<FName, FVector> OutpostDefeats;
    UPROPERTY() bool bTwoGuardOutpost = false;
    UPROPERTY() TSet<FName> OutpostCollected;
    UPROPERTY() bool bBowChestOpened = false;
    UPROPERTY() bool bBowChestClaimed = false;
    UPROPERTY() int32 FieldArrowsSpent = 0;
    UPROPERTY() bool bRidgeGuardDefeated = false;
    UPROPERTY() bool bRidgeSwordClaimed = false;

    UPROPERTY() bool bVillagePortalRestored = false;
    UPROPERTY() EAelorEnding Ending = EAelorEnding::None;

    // Serialized names retained solely to read legacy v1/v2 tagged saves.
    UPROPERTY() int32 Medicine = 0;
    UPROPERTY() bool bOldLamp = false;
    UPROPERTY() bool bPatrolSword = false;
    UPROPERTY() bool bSwordEquipped = false;
};

UCLASS()
class UAelorOpeningSave : public USaveGame
{
    GENERATED_BODY()
public:
    static constexpr int32 CurrentVersion = 12;
    bool ResolveProgress(int32 LegacyVersion, FOpeningState& Out) const;
    void NormalizeLegacyBeaconHistory();
    UPROPERTY() int32 Version = 1;
    UPROPERTY() FOpeningState Progress;
    UPROPERTY() FName ChapterId;
    UPROPERTY() FName CheckpointId;
    UPROPERTY() TSet<FName> DefeatedIds;
    UPROPERTY() TSet<FName> LitBeaconIds;
    UPROPERTY() TSet<FName> MeadowRewardClaims;
    UPROPERTY() int64 CampaignGeneration = 0;
    UPROPERTY() FDateTime ManualSavedAt;
    UPROPERTY() bool bMeadowCampaignEligible = false;
    UPROPERTY() bool bRiversideLookoutSurveyed = false;
    UPROPERTY() bool bRiversideSupplyClaimed = false;
    UPROPERTY() bool bRiversideVictoryLootClaimed = false;
    UPROPERTY() bool bRiversideRampageDefeated = false;
    UPROPERTY() bool bRiversideOrenRescued = false;
};

UENUM()
enum class EOpeningLandmark : uint8 { Isha, SwordChest, MeadowBeacon, RiversideLookout, RiversideSupply, OutpostMarker, BowChest, OutpostDrop, RidgeMarker, MeadowPillar, MeadowReward, PackDrop };

UCLASS()
class AELOREVOLUTION_API AAelorOpeningLandmark : public AActor
{
    GENERATED_BODY()
public:
    AAelorOpeningLandmark();
    bool InRange(const APawn& Pawn) const;
    FVector GetMarkerPoint() const;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCapsuleComponent> Solid;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Interaction;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Person;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Prop;
    UPROPERTY(EditInstanceOnly) EOpeningLandmark Kind = EOpeningLandmark::Isha;
};

class UAnimInstance;
class UAudioComponent;
class UParticleSystemComponent;
class USoundAttenuation;
class UNiagaraComponent;
enum class EAelorSwordCue : uint8;
enum class EAelorSwordContact : uint8;

// The authored two-edge emitter samples these points on the visible blade.
UCLASS()
class UAelorPatrolBladeComponent : public UStaticMeshComponent
{
    GENERATED_BODY()
public:
    static const FName BladeHeel;
    static const FName BladeTip;
    static const FName NativeBladeHeel;
    static const FName NativeBladeTip;
    void UseNativeBlade(bool bEnabled) { bNativeBlade = bEnabled; }
    virtual FTransform GetSocketTransform(FName SocketName, ERelativeTransformSpace Space = RTS_World) const override;
    virtual bool DoesSocketExist(FName SocketName) const override;
private:
    bool bNativeBlade = false;
};

UCLASS()
class UAelorOpeningSpringArm : public USpringArmComponent
{
    GENERATED_BODY()
protected:
    virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;
    virtual FVector BlendLocations(const FVector& Desired, const FVector& Hit, bool bBlocked, float DeltaTime) override;
private:
    float ArmFraction = 1.f;
    float CloseOffset = 0.f;
    FVector CameraOffset = FVector::ZeroVector;
    float ClosePitchOffset = 0.f;
    float CloseYawOffset = 0.f;
};

UCLASS()
class AAelorOpeningPawn : public ACharacter
{
    GENERATED_BODY()
public:
    AAelorOpeningPawn();
    virtual void BeginPlay() override;
    virtual void SetupPlayerInputComponent(UInputComponent* Component) override;
    virtual void PawnClientRestart() override;
    virtual void UnPossessed() override;
    bool EquipSwordVisual(FName Id);
    bool SetArmorVisual(FName Id);
    void PrimeBowAssets();
    bool IsBowReady(FName ItemId = NAME_None) const;
    const FAelorItemDefinition& CurrentBow() const;
    bool IsBowActive() const { return bBowActive; }
    bool IsBowAiming() const { return bBowAiming; }
    bool IsBowDrawing() const { return bBowDrawing; }
    float BowCharge() const;
    FText WeaponSwapGlyph() const;
    FText PierceGlyph() const;
    FText SkillGlyph(EAelorSkill Skill) const;
    float SkillCooldown(EAelorSkill Skill) const;
    bool CanUseSkill(EAelorSkill Skill) const;
    FKey SkillPanelKey() const;
    float PierceCooldown() const;
    bool CanDrawPierce() const;
    void SetBowActive(bool bActive);
    void CancelBow();
    void ClearArrows();
    void HideSwordVisual() { SetSwordVisible(false); }
    bool IsBusyForInventory() const;
    void CancelStrike();
    bool PlayFirstSwordDraw();
    void StopFirstSwordDraw();
    void OnSwordNotify(const UAnimMontage* Montage, EAelorSwordCue Cue);
    bool DefendAgainst(AActor& Attacker, int32& Damage, bool bBlockable);
    void CancelDodge();
    bool IsDodgeInvulnerable() const;
    void RebuildGameplayMappings();
    const USkeletalMeshComponent* GetBowVisual() const { return Bow.Get(); }
    void StopSprint();
    void CancelDraught();
    void PrimeDraughtAssets();
    bool IsDraughtActionReady() const;
    bool AreDraughtAssetsReady() const;
    FText QuickUseGlyph() const;
    void CommitDraughtEffect(const UAnimMontage* Source);
    void PlayContact(const FVector& At, bool bSolid);
    void ReactToMeadowHit(const FVector& Origin);
    void SetMeadowCameraTreatment(bool bEnabled);
    bool BeginLampLift(bool bHideDrawnSword = false);
    void TickLampLift(float Elapsed);
    void EndLampLift();
    virtual void Tick(float DeltaSeconds) override;

private:
    friend class UAelorOpeningSpringArm;
    void Move(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);
    void StartSprint();
    void StopSprintMovement();
    void UpdateGait();
    void SwitchShoulder();
    void Interact();
    void RevealWithLamp();
    void Strike();
    void PressPrimary();
    void ReleasePrimary();
    void CancelPrimary();
    void StartPierce();
    void StartLearnedSkill(EAelorSkill Skill);
    void TickLearnedSkills(float Delta);
    void ResolveWhirlwind();
    void ReleaseElement(EAelorSkill Skill);
    void ClearSkillEffects();
    UNiagaraComponent* PlaySkillEffect(const TCHAR* Path, const FVector& Position, const FRotator& Rotation, float Scale, float Duration);
    bool ResolveElementContact(AActor* Target, int32 Damage, bool bStagger);
    AActor* FindLightningTarget() const;
    void ReleasePierce();
    void CancelPierce();
    void BeginBowDraw(bool bPierce);
    void ClearBowDrawPresentation();
    void ReleaseBowShot();
    void ToggleSkills();
    void StartBowAim();
    void StopBowAim();
    void SwitchWeapons();
    void TickBow(float Delta);
    void PlayBowPose(UAnimSequence* Clip, bool bLoop, float PlayRate = 1.f);
    void RestoreTravelPose();
    void FinishBowRelease();
    bool CanAimBow() const;
    void UseDraught();
    UAnimSequence* FindDraughtClip() const;
    void TickDraught();
    void EndDraught(bool bInterrupted);
    void PrimeSwordAssets();
    void StartWeaponDefense();
    void StopWeaponDefense();
    bool CanUseSword() const;
    void StartSwordSegment(int32 Segment);
    void OnSwordMontageEnded(UAnimMontage* Montage, bool bInterrupted);
    void StartSwordTrail();
    void EndSwordTrail(bool bImmediate);
    void ResolveStrike();
    void PlaySwordContact(EAelorSwordContact Outcome, AActor* Target, const FVector& Point, const FVector& Normal);
    void PlaySwordSound(USoundBase* Sound, const FVector& Point, float Volume, float Pitch = 1.f);
    void RestoreHitStop();
    void ClearSwordFeedback();
    void TickSwordFeedback();
    void Pause();
    void ToggleInventory();
    void SetSwordVisible(bool bVisible);
    void JumpPressed();
    void StartDodge();
    void TickDodge(float DeltaSeconds);
    void JumpReleased() { StopJumping(); }
    UPROPERTY(VisibleAnywhere) TObjectPtr<USpringArmComponent> Boom;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> View;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UAelorPatrolBladeComponent> Sword;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> CinematicLamp;
    UPROPERTY() TObjectPtr<USceneComponent> CinematicLampGrip;
    bool bRestoreLampLiftSword = false;
    bool bRestoreLampLiftBow = false;
    float LampLiftDuration = 0.f;
    UPROPERTY() TObjectPtr<UInputMappingContext> Mapping;
    UPROPERTY() TObjectPtr<UInputAction> MoveAction;
    UPROPERTY() TObjectPtr<UInputAction> LookAction;
    UPROPERTY() TObjectPtr<UInputAction> InteractAction;
    UPROPERTY() TObjectPtr<UInputAction> LampRevealAction;
    UPROPERTY() TObjectPtr<UInputAction> PauseAction;
    UPROPERTY() TObjectPtr<UInputAction> InventoryAction;
    UPROPERTY() TObjectPtr<UInputAction> SkillPanelAction;
    UPROPERTY() TObjectPtr<UInputAction> PierceAction;
    UPROPERTY() TMap<EAelorSkill, TObjectPtr<UInputAction>> LearnedSkillActions;
    EAelorSkill ActiveTechnique = EAelorSkill::Count;
    double SkillReadyAt[static_cast<uint8>(EAelorSkill::Count)]{};
    int32 TechniqueBeat = 0;
    struct FSkillEffect
    {
        TWeakObjectPtr<UNiagaraComponent> Component;
        double ExpiresAt = 0.;
    };
    TArray<FSkillEffect> SkillEffects;
    TWeakObjectPtr<UNiagaraComponent> FireFlightEffect;
    FVector FirePosition = FVector::ZeroVector;
    FVector FireVelocity = FVector::ZeroVector;
    float FireFlightLeft = 0.f;
    struct FBurn
    {
        TWeakObjectPtr<AActor> Target;
        double ExpiresAt = 0.;
        double NextTick = 0.;
    };
    TArray<FBurn> Burns;
    UPROPERTY() TObjectPtr<UInputAction> JumpAction;
    UPROPERTY() TObjectPtr<UInputAction> DodgeAction;
    UPROPERTY() TObjectPtr<UInputAction> SprintAction;
    UPROPERTY() TObjectPtr<UInputAction> ShoulderAction;
    bool bSprintHeld = false;
    bool bSprintForward = false;
    float ShoulderSign = 1.f;
    FVector DodgeDirection = FVector::ZeroVector;
    float DodgeElapsed = 0.f;
    bool bDodging = false;
    bool bDodgeBlocked = false;
    UPROPERTY() TObjectPtr<UInputAction> StrikeAction;
    UPROPERTY() TObjectPtr<UInputAction> AimBowAction;
    UPROPERTY() TObjectPtr<UInputAction> WeaponSwapAction;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Bow;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> BowNock;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> NockedArrow;
    UPROPERTY() TObjectPtr<UParticleSystemComponent> BowChargeEffect;
    TWeakObjectPtr<UAudioComponent> BowDrawAudio;
    UPROPERTY() TObjectPtr<UAnimSequence> CurrentBowPose;
    TSharedPtr<FStreamableHandle> BowAssets;
    TArray<TWeakObjectPtr<AAelorFieldArrow>> FlyingArrows;
    double BowDrawStarted = 0.;
    double BowReleaseEnds = 0.;
    double PierceReadyAt = 0.;
    bool bPierceDrawing = false;

    bool bAimUsedControllerYaw = false;
    bool bAimUsedOrientToMovement = true;
    bool bSavedHeroMorphDisabled = false;
    bool bBowActive = false;
    bool bBowAiming = false;
    bool bBowDrawing = false;
    UPROPERTY() TObjectPtr<UInputAction> QuickUseAction;
    UPROPERTY() TObjectPtr<UAnimMontage> DraughtMontage;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> DraughtProp;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> WornArmor;
    bool bDrinking = false;
    bool bDraughtCommitted = false;
    double GameplayInputResumedAt = 0.;
    TSharedPtr<FStreamableHandle> DraughtAssets;
    UPROPERTY() TObjectPtr<USoundAttenuation> SwordAttenuation;
    TSharedPtr<FStreamableHandle> SwordAssets;
    TWeakObjectPtr<UAnimInstance> SwordActionOwner;
    UPROPERTY() TObjectPtr<UAnimMontage> SwordMontage;
    UPROPERTY() TObjectPtr<UAnimMontage> FirstSwordDrawMontage;
    TWeakObjectPtr<UParticleSystemComponent> SwordTrail;
    TArray<TWeakObjectPtr<UParticleSystemComponent>> SwordTrailTails;
    FVector PreviousBladeHeel = FVector::ZeroVector;
    FVector PreviousBladeTip = FVector::ZeroVector;
    UPROPERTY() TObjectPtr<UAnimMontage> GuardMontage;
    UPROPERTY() TObjectPtr<UAnimMontage> HurtMontage;
    FTimerHandle SwordHitStopTimer;
    TWeakObjectPtr<AActor> HitStopVictim;
    TArray<TWeakObjectPtr<UNiagaraComponent>> SwordParticles;
    TArray<TWeakObjectPtr<UAudioComponent>> SwordSounds;
    float HeroDilationBeforeHit = 1.f;
    float VictimDilationBeforeHit = 1.f;
    double CameraImpulseStartedAt = -1.;
    float CameraImpulseStrength = 0.f;
    double GuardPressedAt = 0.;
    bool bParrySpent = false;
    TSet<TWeakObjectPtr<AActor>> StrikeHitActors;
    int32 SwordSegment = 0;
    bool bStrikeWindow = false;
    bool bStrikeSamplePending = false;
    bool bComboWindow = false;
    bool bComboBuffered = false;
    bool bStriking = false;
    bool bSolidContact = false;
    TWeakObjectPtr<ULocalPlayer> MappingOwner;
    TArray<FKey> DefaultMappingKeys;
};

UCLASS()
class AELOREVOLUTION_API AAelorOpeningController : public APlayerController
{
    GENERATED_BODY()
    friend class UAelorOpeningSave;
    friend class AAelorMeadowGuard;
    friend class UAelorOpeningHUD;
public:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void PlayerTick(float DeltaTime) override;

    void StartNewGame();
    void ContinueGame();
    void ResumeGame();
    FText ManualSaveBlockReason() const;
    FText DescribeManualCheckpoint(int64& Generation) const;
    FText SaveManualCheckpoint(int64 ExpectedGeneration);
    FText LoadManualCheckpoint(int64 ExpectedGeneration);
    void ReturnToTitle();
    void ContinueEpilogue();
    void QuitGame();
    void TogglePause();
    void ToggleInventory();
    void OpenSkills();
    void CloseSkills();
    FText LearnSkill(EAelorSkill Skill);
    void CloseInventory();
    bool SortInventory();
    bool ChangePackStack(int32 Index, FName Expected, int32 OriginalCount, int32 Quantity, bool bDiscard);
    bool SetInventoryEquipment(FName Id, EAelorEquipmentSlot Slot, bool bEquip);
    bool SetQuickItem(FName Id);
    bool CanUseBow(const AAelorOpeningPawn& Hero) const;
    bool IsBowPreparing() const;
    bool CommitBowArrow(const AAelorOpeningPawn& Hero);
    void OnBowArrowSettled();
    void NotifyLockedSkill(FText Text) { SetFeedback(MoveTemp(Text), 2.5f, EFeedbackLane::Skill); }
    void NotifyBow(FText Text) { SetFeedback(MoveTemp(Text), 2.5f); }
    FText QuickUseGlyph() const;
    bool IsQuickUseAvailable() const;
    bool CanStartDraught(const AAelorOpeningPawn& Hero);
    bool ApplyDraught(const AAelorOpeningPawn& Hero);
    void NotifyDraughtInterrupted();
    void NotifyDraughtUnavailable();
    void NotifyDraughtLoading();
#if WITH_EDITOR
    void SeedMeadowDraughtForPIE();
#endif
    void NoteArrivalMoveInput();
    void UseFocusedTarget();

    void BeginArrival(FName ChapterId, double RequestTime, bool bDiagnostic);
    bool CanBeginArrival() const { return Mode == EMode::Title || IsPlaying(); }
    FText LoadingText() const;
    bool NeedsSwordForVillageArrival() const
        { return (bContinueRequested || bReturnToVillage) && ArrivalProgress.Inventory.HasSwordEquipped(); }
    bool NeedsRidgeSwordForMeadowArrival() const
    {
        return (bContinueRequested ? ArrivalProgress : State).Inventory.InSlot(EAelorEquipmentSlot::Melee)
            == FAelorInventory::RidgeSword;
    }
    bool NeedsVillageReunionAssets() const { return ArrivalProgress.Ending != EAelorEnding::None; }
    enum class EArrivalResult { Waiting, Rejected, Ready };
    EArrivalResult PrepareChapter(FName ChapterId, ULevel* Level, const APlayerStart& Start);
    void ReloadMeadowCheckpoint();
    void OnMeadowGuardDefeated(AAelorMeadowGuard& Defeated);
    bool IsMeadowGuardActive(const AAelorMeadowGuard& Candidate) const;
    bool IsRouteGuardActive(const AAelorMeadowGuard& Candidate) const;
    void OnRouteGuardDefeated(AAelorMeadowGuard& GuardActor);
    bool TakeRouteGuardHit(AAelorMeadowGuard& GuardActor, int32 Amount, bool bBlockable = false, bool* bDefended = nullptr);
    bool ReserveMeadowAttack(AAelorMeadowGuard& Guard);
    void ReleaseMeadowAttack(AAelorMeadowGuard& Guard);
    bool HoldsMeadowAttack(const AAelorMeadowGuard& Guard) const;
    bool MeadowAttackBudgetAvailable() const;
    bool CanBeginMeadowGuardAttack(const AAelorMeadowGuard& Guard) const;
    void AlertMeadowCamp(const AAelorMeadowGuard& Source, const FVector& KnownPosition);
    bool HasOutpostFocus() const;
    FName GetActiveChapter() const { return ActiveChapter; }
    bool IsMeadow() const;
    AAelorMeadowGuard* ActiveMeadowBoss() const;
    bool IsRiverside() const;
    AAelorRiversideRampage* ActiveRiversideBoss() const;
    bool CanFightRiverside(const AAelorRiversideRampage& Boss) const;
    bool TakeRiversideHit(AAelorRiversideRampage& Boss, int32 Damage, bool bBlockable = false);
    void OnRiversideRampageDefeated(AAelorRiversideRampage& Boss);
    void BeginRiversideBossScene(AAelorRiversideRampage& Boss, bool bPhaseTwo);
    bool IsCombatEnabled() const { return IsPlaying() && State.CurrentHealth > 0 && State.Inventory.HasSwordEquipped(); }
    void CompleteArrival(bool bDirect);
    void RestoreHomewardUnregistrationBudget();
    void ShowArrivalFailure();

    bool HasCheckpoint() const;
    FText ContinueReason(bool bCanContinue) const;
    const FOpeningState& GetOpeningState() const { return State; }
    AActor* ObjectiveTarget() const;
    FVector ObjectivePoint() const;
    FText ObjectiveName() const;
    FText ObjectiveText() const;
    FText FocusText() const;
    const AActor* VillageCameraThreat() const;
    static FText WithInteractKey(const FText& Pattern);
    FText FeedbackText() const { return Feedback; }
    bool IsSlopeCheckpointFeedback() const { return FeedbackLane == EFeedbackLane::SlopeCheckpoint; }
    bool IsSkillFeedback() const { return FeedbackLane == EFeedbackLane::Skill; }
    bool IsDialogueFeedback() const { return FeedbackLane == EFeedbackLane::Dialogue; }
    bool IsPlaying() const { return Mode == EMode::Playing && !bMeadowCinematic; }
    FSimpleMulticastDelegate OnStateChanged;
    DECLARE_MULTICAST_DELEGATE_TwoParams(FProgressionAward, int32, int32);
    FProgressionAward OnProgressionAward;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FAelorLegacyBeaconSaveTest;
#endif
    enum class EMode { Title, Loading, Playing, Paused, Inventory, Ending, Skills };
    bool ReadCheckpoint(FOpeningState& Out, FName& Chapter, bool* bRejectedJournal = nullptr, const UAelorOpeningSave** Snapshot = nullptr) const;
    static UAelorOpeningSave* ReadOpeningSaveSlot(const FString& Slot);
    static bool DecodeCampaignCheckpoint(const UAelorOpeningSave& Save, FOpeningState& Out, FName* RecoveryAnchor = nullptr);
    const UAelorOpeningSave* ReadCampaignJournal(int32& Slot, FOpeningState& Out, bool* bRejectedJournal = nullptr) const;
    bool WriteCampaignJournal(UAelorOpeningSave& Save);
    const UAelorOpeningSave* ReadManualJournal(int32& Slot, FOpeningState& Out, bool& bRejected, FName* RecoveryAnchor = nullptr) const;
    const UAelorOpeningSave* PendingCampaignArrival(FOpeningState& Out) const;
    void BeginManualResume(const UAelorOpeningSave& Save, FOpeningState Progress);
    UPROPERTY(Transient) TObjectPtr<const UAelorOpeningSave> ArrivalCheckpoint;
    UPROPERTY(Transient) TObjectPtr<const UAelorOpeningSave> RunCheckpoint;
    void EnterVillage(bool bContinue);
    void OpenMenu();
    enum class EFeedbackLane { Status, SlopeCheckpoint, Dialogue, Skill, ForestClue };
    void SetFeedback(FText Text, float Seconds, EFeedbackLane Lane = EFeedbackLane::Status);
    void AwardExperience(int32 Amount);
    void BindGameInput(bool bRebuildMappings = true);
    void SetVillageRaidPaused(bool bPaused);
    void UpdateFocus();
    bool CanUse(const AAelorOpeningLandmark& Target) const;
    void WriteCheckpoint(bool bEquipmentChange = true);
    bool bFirstEquipPending = false;
    bool PrepareVillage(ULevel* Level, const APlayerStart& Start);
    EArrivalResult PrepareMeadow(ULevel* Level, const APlayerStart& Start);
    EArrivalResult PrepareRiverside(ULevel* Level, const APlayerStart& Start);
    void InspectRiversideLookout();
    void TickRiverside();
    void TickRiversideEntrance(float PreviousElapsed);
    void RetryRiversideFight();
    void RetireRiversideBoss();
    void ArmRiversideBoss();
    bool StartRiversideRescue();
    void FinishRiversideRescue();
    void BuildRiversideRescueProps(ULevel& Level);
    void CommitRiversideState();
    void ClaimRiversideSupply();
    void ClaimRiversideVictoryLoot();
    void PresentRiversideVictoryLoot();
    void UpdateRiversideSupply();
    AActor* RiversideObjective() const;
    FText RiversideObjectiveName() const;
    FText RiversideObjectiveText() const;
    void LockOldRiverside();
    void PresentRiversideArrival(bool bDirect);
    bool SaveRiversideProgress();
    bool PresentChapterGateEffect(AAelorOpeningLandmark& Marker, double Width, double Height);
    void PresentRiversideReturn();
    void UseRiversideReturn();
    bool CommitVillageReturn(const FOpeningState& Progress);
    void PresentVillageEpilogue();
    void PresentFirstSwordDraw();
    void PresentVillageRaid();
    void TickVillageRaid(float PreviousElapsed);
    void FinishVillageRaid();
    void AddressIsha(bool bCommission);
    void TickVillageCommission(float PreviousElapsed);
    void FinishVillageCommission();
    bool bVillageCommissionShot = false;
    bool bVillageCommissionLamp = false;
    AActor* VillageApproachWaypoint() const;
    void BindVillageApproach(const ULevel& Level);
    TArray<TWeakObjectPtr<AActor>> VillageApproach;
    mutable TOptional<FVector> VillageMarketDetour;
    mutable FVector VillageDetourOrigin = FVector::ZeroVector;
    mutable double VillageDetourCheckedAt = -1.;
    TOptional<FVector> FindVillageMarketDetour() const;
    bool bVillageRaidShot = false;
    UPROPERTY() TObjectPtr<UAudioComponent> VillageRaidBed;
    double VillageRaidLastTickTime = 0.;
    UPROPERTY() TObjectPtr<UAudioComponent> VillageRaidImpact;
    FTransform VillageRaidHandbackView;
    bool bVillageRaidExteriorFrame = false;
    TWeakObjectPtr<AAelorOpeningLandmark> RaidCaptor;
    TWeakObjectPtr<AAelorOpeningLandmark> RaidOren;
    FVector RaidOrenStart = FVector::ZeroVector;
    FVector RaidCaptorStart = FVector::ZeroVector;
    FVector RaidExitDelta = FVector::ZeroVector;
    bool bRaidWideEscortFrame = false;
    void SetVillageRaidReaction(const AActor* Threat);
    void BindVillageSwordChest();
    void TickFirstSwordDraw();
    bool bFirstSwordDrawQueued = false;
    bool bFirstSwordDrawShot = false;
    TWeakObjectPtr<AAelorOutpostLandmark> SwordChestPresentation;
    FVector FirstSwordDrawAim = FVector::ZeroVector;
    void TickVillageReunion(float PreviousElapsed);
    void TickVillageWelcome();
    void StageVillageWelcome(AAelorOpeningLandmark& Host, const APawn& Hero, AActor* Oren, bool bOpening = false);
    bool bVillageSkyRefreshPending = false;
    void GreetVillageResident(int32 Index, const AActor& Visitor);
    void RestoreVillageReunionPoses();
    void FinishVillageEpilogue();
    void PresentVillageCredits();
    bool SaveVillageEpilogue(const FOpeningState& Progress);
    bool bReturnToVillage = false;
    TWeakObjectPtr<ULevel> HomewardRetiringLevel;
    double HomewardRetirementDeadline = 0.;
    TOptional<float> PreviousHomewardUnregistrationBudgetMs;
    bool bVillageReunionShot = false;
    bool bVillageCreditsShown = false;
    TOptional<FTransform> VillageHomecomingGateView;
    TWeakObjectPtr<AAelorOpeningLandmark> RiversideReturn;
    TWeakObjectPtr<AAelorOpeningLandmark> VillageOren;
    TArray<TWeakObjectPtr<AAelorOpeningLandmark>> VillageResidents;
    TSet<int32> VillageGreetingsHeard;
    static bool HasRiversideBeaconHistory(const TSet<FName>& Lit);
    bool SpawnAt(const AActor& Arrival, const FOpeningState& Progress,
        const AActor* IgnoreFirst, const AActor* IgnoreSecond, TFunctionRef<bool()> Commit = [] { return true; },
        const FTransform* OverrideAnchor = nullptr);
    friend class AAelorOpeningPawn;
    void UseMeadowTarget(AAelorOpeningLandmark& Target);
    AActor* MeadowObjective() const;
    FText MeadowObjectiveName() const;
    FText MeadowObjectiveText() const;
    FText MeadowPrompt() const;
    void PresentMeadowArrivalRest();
    bool CanRestAtMeadowArrival() const;
    AAelorOpeningLandmark* FindMeadowFocus() const;
    int32 MeadowRouteIndex() const;
    bool MeadowObjectiveIsCombat() const;
    bool MeadowCombatNearby(const APawn& Hero) const;
    void TickMeadow();
    bool StartMeadowBossReveal(AAelorStoneBridgeCaptain& Boss);
    bool StartFinalRekindle();
    bool FrameRekindle(AAelorMeadowBeacon& Beacon);
    TOptional<FTransform> FinalLampGripView;
    void StartPillarCrossing(AAelorOpeningLandmark& Target);
    void ShowFinalLightStage(int32 Stage);
    void TickRuinsApproach();
    void ResetRuinsEncounter();
    AActor* RuinsApproach() const;
    int32 RuinsPatrolRemaining() const;
    bool NeedsRuinsAmbush() const;
    void RetryRuinsPatrolCheckpoint();
    void PlayForestWarning(const FVector& Position);
    void TryRevealRuins();
    bool StartSlopeRekindle(AAelorMeadowBeacon& Beacon);
    bool StartBridgeReveal(AAelorMeadowWyvern& Wyvern);
    bool FrameChapterSubject(const FVector& Aim, const FVector& TowardCamera, double Distance,
        double Height, FCollisionQueryParams Query, TConstArrayView<FVector> CastFocus = {},
        TConstArrayView<FBox> VisibleObstructions = {}, bool bHeroInFrame = false, double MinimumFacingDot = -1.);
    void StartMeadowArrivalReveal();
    void UpdateMeadowScore();
    void StopMeadowScore();
    enum class EMeadowScore : uint8 { Silent, Exploration, Captain, Guardian, RiversideExploration, Rampage };
    EMeadowScore MeadowScore = EMeadowScore::Silent;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> MeadowMusic;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> FadingMeadowMusic;
    double MeadowScoreFadeDeadline = 0.;
    double RiversideScoreRetreatSince = -1.;
    void PresentMeadowArrivalObjective();
    bool StartRiversideArrivalReveal();
    void TravelFromPillar(bool bReveal);
    bool ResumeFreshPillarWorld();
    void RecoverFreshPillarMeadow();
    void NoteRiversideTravelControl();
    bool BeginMeadowCinematic(ULevel& Level, float FieldOfView);
    void TickMeadowCinematic(float DeltaTime);
    void FinishMeadowCinematic(bool bRestoreControl);
    TWeakObjectPtr<ACameraActor> MeadowCamera;
    FVector MeadowCameraStart = FVector::ZeroVector;
    FVector MeadowCameraEnd = FVector::ZeroVector;
    FVector MeadowCameraAim = FVector::ZeroVector;
    FVector MeadowCameraEndAim = FVector::ZeroVector;
    float MeadowShotElapsed = 0.f;
    TWeakObjectPtr<AAelorMeadowWyvern> MeadowRevealSubject;
    TWeakObjectPtr<AAelorStoneBridgeCaptain> MeadowBossRevealSubject;
    TWeakObjectPtr<UNiagaraComponent> MeadowRevealDebris;
    TSet<FName> MeadowBossRevealsSeen;
    struct FChapterArrivalView
    {
        FVector Start, End, Aim;
        FText Caption;
    };
    TArray<FChapterArrivalView, TInlineAllocator<3>> MeadowArrivalViews;
    int32 MeadowArrivalViewIndex = INDEX_NONE;
    bool bMeadowArrivalShot = false;
    bool bPillarCrossingShot = false;
    double PillarCrossingSettledAt = 0.;
    bool bFinalLampShot = false;
    bool bFinalRekindlePending = false;
    int32 FinalLightStage = 0;
    TArray<FTransform> CascadeViews;
    bool bSlopeLampShot = false;
    bool bMeadowCinematic = false;
    bool bSlopeRekindlePending = false;
    UPROPERTY() TObjectPtr<UAelorSlopeRekindleOverlay> MeadowCinematicOverlay;
    void LockOldMeadow();
    bool BindOutpost(ULevel& Level);
    void ClearOutpostRuntime(bool bClearSites);
    void PrimeOutpost();
    static bool HasClearedOutpost(const FOpeningState& Progress);
    static bool CanUseVillagePortal(const FOpeningState& Progress);
    void UseVillagePortal();
    void PresentVillageGate();
    void BindRidge(ULevel& Level);
    void TickRidge();
    void RestoreRidgeSwordDrop();
    void ClearRidge(bool bClearSites);
    bool IsActiveRidgeGuard(const AAelorMeadowGuard& Candidate) const;
    void FinishRidge(AAelorMeadowGuard& Candidate);
    void TickOutpost();
    void RestoreOutpostActors();
    void RestoreOutpostCheckpoint();
    bool SaveVillageProgress();
    UAelorOpeningSave* MakeVillageCheckpoint() const;
    UAelorOpeningSave* MakeMeadowCheckpoint() const;
    UAelorOpeningSave* MakeRiversideCheckpoint() const;
    bool VillageCombatUncommitted() const;
    AActor* OutpostObjective() const;
    AActor* RidgeApproachObjective() const;
    AAelorOpeningLandmark* FindOutpostFocus() const;
    FText OutpostObjectiveText() const;
    FText OutpostPrompt(const AAelorOpeningLandmark& Target) const;
    void UseOutpostTarget(AAelorOpeningLandmark& Target);
    static bool ValidateOutpostProgress(const FOpeningState& Progress);
    TWeakObjectPtr<AAelorOutpostLandmark> BowChest;
    TWeakObjectPtr<AAelorOpeningLandmark> OutpostMarker;
    TWeakObjectPtr<APlayerStart> OutpostCheckpoint;
    TWeakObjectPtr<APlayerStart> VillageSwordCheckpoint;
    TMap<FName, TWeakObjectPtr<ATargetPoint>> OutpostSites;
    TMap<FName, TWeakObjectPtr<ATargetPoint>> OutpostPatrol;
    TMap<FName, TWeakObjectPtr<AAelorMeadowGuard>> OutpostGuards;
    TMap<FName, TWeakObjectPtr<AAelorOutpostLandmark>> OutpostDrops;
    TSharedPtr<FStreamableHandle> OutpostAssets;
    TWeakObjectPtr<AAelorOpeningLandmark> RidgeMarker;
    TSharedPtr<FStreamableHandle> VillageGateAssets;
    TWeakObjectPtr<ATargetPoint> RidgeApproach;
    TWeakObjectPtr<ATargetPoint> RidgeOpening;
    TWeakObjectPtr<ATargetPoint> RidgeSite;
    TWeakObjectPtr<ATargetPoint> RidgePatrol;
    TWeakObjectPtr<AAelorMeadowGuard> RidgeGuard;
    double NextRidgeAttempt = 0.;
    bool bRidgeEngaged = false;
    double OutpostRequestedAt = 0.;
    double SwordEquippedAt = 0.;
    bool bReportedOutpostAssets = false;
    bool bReportedOutpostNav = false;
    bool bOutpostEngaged = false;
    bool bOutpostActorsRestored = false;
    double NextOutpostAttempt = 0.;
    bool WriteMeadowCheckpoint(bool bAllowEntry = false);
    bool CanChangePackStacks(bool bAllowPause = false) const;
    bool CommitPackStackChange();
    bool FindPackDropPlacement(FVector& Location) const;
    AAelorOpeningLandmark* SpawnPackDrop(const FAelorPackDrop& Drop);
    void RebuildPackDrops();
    void ClaimPackDrop(AAelorOpeningLandmark& Actor);
    FText PackDropPrompt(const AAelorOpeningLandmark& Actor) const;
    AAelorOpeningLandmark* FindPackDropFocus() const;
    TMap<FGuid, TWeakObjectPtr<AAelorOpeningLandmark>> PackDropActors;
    static bool DecodeMeadowHistory(const UAelorOpeningSave& Save, int32 RouteCount, FName* RecoveryAnchor = nullptr);
    bool ReadMeadowCheckpoint(FOpeningState& Out, TSet<FName>& Defeated, TSet<FName>& Lit,
        TSet<FName>& Claimed, FName& Anchor) const;
    bool RestoreMeadow(const FOpeningState& Progress, const AActor& Start,
        const TSet<FName>& Defeated, const TSet<FName>& Lit, const TSet<FName>& Claimed);
    void UpdateMeadowPillar();
    void SpawnMeadowReward(int32 Index);
    bool NeedsBridgeWyvern() const;
    AActor* BridgeApproach() const;
    void TickBridgeApproach();
    void ResetBridgeEncounter(bool bResetSeen);
    TWeakObjectPtr<AAelorMeadowWyvern> BridgeWyvern;
    TWeakObjectPtr<AActor> BridgeWindGap;
    TSharedPtr<FStreamableHandle> BridgeAirAssets;
    double NextBridgeAttempt = 0.;
    bool bBridgeRevealSeen = false;
    bool bBridgeVictoryPending = false;
    TSharedPtr<FStreamableHandle> RuinsDebrisAssets;
    double RuinsAmbushStarts = 0.;
    double NextRuinsCheckpointAttempt = 0.;
    bool bRuinsVictoryPending = false;
    bool bRuinsAmbushShot = false;
    bool bRuinsAmbushSeen = false;
    double RuinsAttackAfter = 0.;
    double NextRuinsSpawnAttempt = 0.;
    bool bRuinsSquadActive = false;
    bool bRuinsClueSeen = false;
    bool bRuinsLampScouted = false;
    int32 SlopeRemaining() const;
    bool IsMeadowEncounterCleared(int32 Index) const;
    bool SpawnMeadowSquad(const AActor& Site, bool bRuins, const TSet<FName>& Defeated,
        TArray<TWeakObjectPtr<AAelorMeadowGuard>>& Squad);
    AAelorMeadowGuard* SpawnMeadowEnemy(const AActor& Site, int32 Index);
    UChapterDirectorSubsystem* Director() const;

    UPROPERTY(VisibleInstanceOnly) FOpeningState State;
    UPROPERTY() TObjectPtr<UAelorOpeningMenu> Menu;
    UPROPERTY() TObjectPtr<UAelorOpeningHUD> HUD;
    UPROPERTY() TObjectPtr<UAelorInventoryPanel> InventoryPanel;
    UPROPERTY() TObjectPtr<UAelorSkillPanel> SkillPanel;
    double ArrivalRequestTime = 0.;
    bool bArrivalMoveRequested = false;
    FVector ArrivalInputOrigin = FVector::ZeroVector;
    TWeakObjectPtr<AAelorOpeningLandmark> Isha;
    TWeakObjectPtr<AAelorOpeningLandmark> Chest;
    TWeakObjectPtr<AAelorOpeningLandmark> Focus;
    FOpeningState ArrivalProgress;
    TOptional<FOpeningState> VillageRetryProgress;
    bool bVillageRetrySaved = false;
    struct FMeadowEncounter
    {
        TWeakObjectPtr<AActor> GuardSite;
        TWeakObjectPtr<AAelorMeadowGuard> Enemy;
        TArray<TWeakObjectPtr<AAelorMeadowGuard>> Squad;
        TWeakObjectPtr<AAelorMeadowBeacon> Lamp;
        TWeakObjectPtr<AAelorOpeningLandmark> Reward;
    };
    TArray<FMeadowEncounter> MeadowEncounters;
    TSet<FName> MeadowDefeated;
    TSet<TWeakObjectPtr<AAelorMeadowGuard>> MeadowAttackOwners;
    double MeadowPlayerRecoveryUntil = 0.;
    TSet<FName> MeadowLit;
    TSet<FName> MeadowClaimed;
    TWeakObjectPtr<AAelorOpeningLandmark> MeadowPillar;
    FOpeningState MeadowEntryProgress;
    bool bArrivalDiagnostic = false;
    bool bMeadowEntrySeeded = true;
    bool bMeadowRiversideTravel = false;
    bool bFreshPillarArrival = false;
    bool bFreshPillarRollback = false;
    bool bShowRiversideArrivalReveal = false;
    bool bRiversideArrivalShot = false;
    TArray<FChapterArrivalView, TInlineAllocator<3>> RiversideArrivalViews;
    int32 RiversideArrivalViewIndex = 0;
    bool bMeadowPillarUnlocked = false;
    TWeakObjectPtr<ULevel> MeadowLevel;
    TWeakObjectPtr<APlayerStart> MeadowArrival;
    TWeakObjectPtr<AAelorMeadowBeacon> MeadowArrivalRest;
    TWeakObjectPtr<AAelorOpeningLandmark> RiversideLookout;
    TWeakObjectPtr<AAelorOpeningLandmark> RiversideSupply;
    TWeakObjectPtr<AAelorOpeningLandmark> RiversideVictoryLoot;
    TWeakObjectPtr<AAelorRiversideRampage> RiversideBoss;
    TWeakObjectPtr<APlayerStart> RiversideArrival;
    TWeakObjectPtr<AActor> RiversideArenaMarker;
    TWeakObjectPtr<AAelorMeadowNavBounds> RiversideNavBounds;
    TSharedPtr<FStreamableHandle> RiversideBossAssets;
    FOpeningState RiversideRecoveryState;
    FVector RiversideArenaCenter = FVector::ZeroVector;
    double RiversideHitRecoveryUntil = 0.;
    double RiversideSpawnAttemptAt = 0.;
    double RiversideBossRenderDeadline = 0.;
    double RiversideRescueAfter = 0.;
    bool bRiversideArenaReady = false;
    bool bRiversidePackChanged = false;
    bool bRiversideScene = false;
    bool bRiversideEntranceFade = false;
    bool bRiversideRescueScene = false;
    FTransform RiversideReleaseView;
    bool bRiversideOrenRescued = false;
    bool bRiversideRescueLamp = false;
    bool bRiversideRescueRevealed = false;
    TWeakObjectPtr<AActor> RiversideCore;
    TWeakObjectPtr<AActor> RiversideOren;
    TWeakObjectPtr<AActor> RiversideBindings;
    TWeakObjectPtr<UStaticMeshComponent> RiversideOrenChains;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> RiversideCoreFlames;
    TSharedPtr<FStreamableHandle> RiversideRescueAssets;
    void PresentOrenRescue(bool bAnimate);
    void TickRiversidePurification(float Elapsed);
    bool bRiversideBossRevealed = false;
    bool bRiversideRampageDefeated = false;
    bool bLookoutInspected = false;
    bool bRiversideSupplyClaimed = false;
    bool bRiversideVictoryLootClaimed = false;
    bool bRiversideCampaign = false;
    bool bRiversideSavePending = false;
    TSet<FName> RiversideMeadowDefeated;
    TSet<FName> RiversideMeadowLit;
    TSet<FName> RiversideMeadowClaimed;
    FName ActiveChapter;
    FName ArrivalChapter;
#if WITH_EDITOR
    bool bMeadowDraughtSeeded = false;
#endif
    bool bMeadowCheckpointWritten = false;
    bool bMeadowRunHasCheckpoint = false;
    EMode Mode = EMode::Title;
    EMode ModeBeforeArrival = EMode::Title;
    FText Feedback;
    EFeedbackLane FeedbackLane = EFeedbackLane::Status;
    double FeedbackExpires = 0;
    bool bCheckpointWritten = false;
    bool bContinueRequested = false;
};

UCLASS()
class AAelorOpeningGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AAelorOpeningGameMode();
};
