#include "Core/AelorControls.h"
#include "Core/AelorDraughtNotify.h"
#include "Chapters/Ch01_Village.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "AelorDraught"
namespace
{
constexpr int32 Healing = 35;
// The source clip key for the swallow is at 0.55 s in a 1.1667 s clip.
constexpr float EffectFraction = .472f;
constexpr TCHAR DrinkClip[] = TEXT("/Game/Evolution/Animation/A_AelorDrinkDraught.A_AelorDrinkDraught");
constexpr TCHAR Bottle[] = TEXT("/Game/Items/Pickups/PotionPickups/Assets/SM_PotionBottle.SM_PotionBottle");
constexpr TCHAR DrinkSound[] = TEXT("/Game/Assets/Sounds/Character/A_Character_Potion_Cue.A_Character_Potion_Cue");
constexpr TCHAR HealEffect[] = TEXT("/Game/Effects/FX_Potions/Heal/P_Health_Potion.P_Health_Potion");
}

void UAelorDraughtNotify::Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(Mesh, Animation, EventReference);
    if (auto* Hero = Mesh ? Cast<AAelorOpeningPawn>(Mesh->GetOwner()) : nullptr)
        Hero->CommitDraughtEffect(Cast<UAnimMontage>(Animation));
}

FText AAelorOpeningPawn::QuickUseGlyph() const
{
    if (auto* Manager = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(MappingOwner.Get()))
    {
        const auto Keys = Manager->QueryKeysMappedToAction(QuickUseAction);
        if (!Keys.IsEmpty()) return Keys[0].GetDisplayName();
    }
    // The initial HUD is built before the first pending mappings rebuild.
    for (const auto& Binding : Mapping->GetMappings())
        if (Binding.Action == QuickUseAction) return Binding.Key.GetDisplayName();
    return FText::GetEmpty();
}

void AAelorOpeningPawn::RebuildGameplayMappings()
{
    StopSprint();
    StopSprintMovement();
    const auto Definitions = AelorControls::Definitions();
    const TArray<FKey> Settings = AelorControls::Load();
    const int32 Count = Mapping->GetMappings().Num();
    if (DefaultMappingKeys.IsEmpty())
        for (const FEnhancedActionKeyMapping& Entry : Mapping->GetMappings())
            DefaultMappingKeys.Add(Entry.Key);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const int32 Setting = Definitions.IndexOfByPredicate([&](const AelorControls::FBinding& Binding)
        {
            return Binding.DefaultKey == DefaultMappingKeys[Index];
        });
        if (Setting != INDEX_NONE) Mapping->GetMapping(Index).Key = Settings[Setting];
    }
    GameplayInputResumedAt = FPlatformTime::Seconds() + .12;
    if (auto* Manager = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(MappingOwner.Get()))
    {
        FModifyContextOptions Options;
        Options.bIgnoreAllPressedKeysUntilRelease = true;
        Options.bForceImmediately = true;
        Manager->RequestRebuildControlMappings(Options);
    }
}

void AAelorOpeningPawn::PrimeDraughtAssets()
{
    if (DraughtAssets) return;
    TArray<FSoftObjectPath> Paths;
    for (const TCHAR* Path : {DrinkClip, Bottle, DrinkSound, HealEffect}) Paths.Emplace(Path);
    DraughtAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
}

bool AAelorOpeningPawn::IsDraughtActionReady() const
{
    return FPlatformTime::Seconds() >= GameplayInputResumedAt && !IsBusyForInventory();
}

UAnimSequence* AAelorOpeningPawn::FindDraughtClip() const
{
    auto* Clip = AelorArrivalAssets::FindLoaded<UAnimSequence>(DrinkClip);
    const USkeletalMesh* HeroMesh = GetMesh()->GetSkeletalMeshAsset();
    return Clip && HeroMesh && Clip->GetSkeleton() == HeroMesh->GetSkeleton() ? Clip : nullptr;
}

bool AAelorOpeningPawn::AreDraughtAssetsReady() const
{
    return (!DraughtAssets || DraughtAssets->HasLoadCompleted()) && FindDraughtClip();
}

void AAelorOpeningPawn::UseDraught()
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->CanStartDraught(*this)) return;
    StopWeaponDefense();
    PrimeDraughtAssets();
    if (DraughtAssets && !DraughtAssets->HasLoadCompleted()) { PC->NotifyDraughtLoading(); return; }
    UAnimSequence* Clip = FindDraughtClip();
    if (!Clip)
    {
        PC->NotifyDraughtUnavailable();
        return;
    }
    // Each attempt owns a montage identity. A notify queued by an interrupted
    // attempt can never match the active montage of a new attempt.
    DraughtMontage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.f, 0.f);
    if (!DraughtMontage) { PC->NotifyDraughtUnavailable(); return; }
    FAnimNotifyEvent& Event = DraughtMontage->Notifies.AddDefaulted_GetRef();
    Event.NotifyName = TEXT("DraughtEffect");
    Event.Notify = NewObject<UAelorDraughtNotify>(DraughtMontage);
    Event.Link(DraughtMontage, DraughtMontage->GetPlayLength() * EffectFraction);
    DraughtMontage->SortNotifies();

    GetCharacterMovement()->StopMovementImmediately();
    ConsumeMovementInputVector();
    StopJumping();
    bDrinking = true;
    bDraughtCommitted = false;
    GetMesh()->PlayAnimation(DraughtMontage, false);
    GetMesh()->SetPlayRate(Clip->GetPlayLength() / 1.35f);
    if (!GetMesh()->GetAnimInstance() || !GetMesh()->GetAnimInstance()->Montage_IsPlaying(DraughtMontage))
    {
        EndDraught(true);
        PC->NotifyDraughtUnavailable();
        return;
    }
    // The reference clip keeps the sword arm down and raises the off hand.
    if (!DraughtProp->GetStaticMesh()) DraughtProp->SetStaticMesh(AelorArrivalAssets::FindLoaded<UStaticMesh>(Bottle));
    if (DraughtProp->GetStaticMesh() && GetMesh()->DoesSocketExist(TEXT("hand_l")))
    {
        DraughtProp->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("hand_l"));
        DraughtProp->SetRelativeLocationAndRotation(FVector(6, 0, 0), FRotator(0, 0, 90));
        DraughtProp->SetRelativeScale3D(FVector(.45));
        DraughtProp->SetVisibility(true);
    }
    PC->OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: draught started effect_game_s=%.3f"), 1.35f * EffectFraction);
}

void AAelorOpeningPawn::CommitDraughtEffect(const UAnimMontage* Source)
{
    if (!bDrinking || bDraughtCommitted || !Source || Source != DraughtMontage) return;
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC) return;
    bDraughtCommitted = true; // Latch before gameplay and its UI delegates run.
    if (!PC->ApplyDraught(*this)) return;
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(DrinkSound))
        UGameplayStatics::PlaySoundAtLocation(this, Sound, GetActorLocation(), .8f);
    if (auto* Effect = AelorArrivalAssets::FindLoaded<UParticleSystem>(HealEffect))
        UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Effect, GetActorLocation() - FVector(0, 0, 55),
            FRotator::ZeroRotator, FVector(.75), true, EPSCPoolMethod::AutoRelease);
}

void AAelorOpeningPawn::TickDraught()
{
    if (!bDrinking) return;
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || !GetCharacterMovement()->IsMovingOnGround())
    {
        CancelDraught();
        return;
    }
    const auto* Anim = GetMesh()->GetAnimInstance();
    if (!Anim || !Anim->Montage_IsPlaying(DraughtMontage)) EndDraught(!bDraughtCommitted);
}

void AAelorOpeningPawn::EndDraught(bool bInterrupted)
{
    if (!bDrinking) return;
    bDrinking = false;
    DraughtMontage = nullptr;
    DraughtProp->SetVisibility(false);
    if (auto* Travel = AelorArrivalAssets::FindLoaded<UClass>(AelorArrivalAssets::TravelAnim))
        GetMesh()->SetAnimInstanceClass(Travel);
    if (auto* PC = Cast<AAelorOpeningController>(Controller))
    {
        if (bInterrupted && !bDraughtCommitted) PC->NotifyDraughtInterrupted();
        else PC->OnStateChanged.Broadcast();
    }
}

void AAelorOpeningPawn::CancelDraught() { EndDraught(true); }

FText AAelorOpeningController::QuickUseGlyph() const
{
    if (const auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) return Hero->QuickUseGlyph();
    return FText::GetEmpty();
}

bool AAelorOpeningController::IsQuickUseAvailable() const
{
    const auto* Hero = GetPawn<AAelorOpeningPawn>();
    return IsPlaying() && Hero && !Director()->IsPending() &&
        State.CurrentHealth > 0 && State.CurrentHealth < State.MaxHealth &&
        State.Inventory.QuickItem == FAelorInventory::HealingDraught &&
        State.Inventory.Count(FAelorInventory::HealingDraught) > 0 &&
        Hero->IsDraughtActionReady() && Hero->AreDraughtAssetsReady();
}

bool AAelorOpeningController::CanStartDraught(const AAelorOpeningPawn& Hero)
{
    if (!IsPlaying() || GetPawn() != &Hero || State.CurrentHealth <= 0 || Director()->IsPending()) return false;
    if (State.Inventory.QuickItem != FAelorInventory::HealingDraught ||
        State.Inventory.Count(FAelorInventory::HealingDraught) <= 0)
    {
        SetFeedback(LOCTEXT("EmptyQuickSlot", "No healing draught assigned."), 2.f);
        return false;
    }
    if (State.CurrentHealth >= State.MaxHealth)
    {
        SetFeedback(LOCTEXT("FullHealth", "Already at full health."), 2.f);
        return false;
    }
    return Hero.IsDraughtActionReady();
}

bool AAelorOpeningController::ApplyDraught(const AAelorOpeningPawn& Hero)
{
    // Commit runs inside the active drink montage, when starting another drink is locked.
    if (!IsPlaying() || GetPawn() != &Hero || Director()->IsPending() ||
        State.CurrentHealth <= 0 || State.CurrentHealth >= State.MaxHealth ||
        !State.Inventory.TryConsumeQuickItem(FAelorInventory::HealingDraught)) return false;
    const int32 Before = State.CurrentHealth;
    State.CurrentHealth = FMath::Min(State.MaxHealth, State.CurrentHealth + Healing);
    if (ActiveChapter == UChapterDirectorSubsystem::VillageId && !VillageCombatUncommitted())
    {
        bCheckpointWritten = false;
        if (State.Step == EOpeningStep::Checkpoint) WriteCheckpoint(false);
    }
    else if (IsMeadow() && !MeadowLit.IsEmpty() && !MeadowObjectiveIsCombat())
        bMeadowCheckpointWritten = WriteMeadowCheckpoint();
    const auto Notice = FText::Format(LOCTEXT("Healed", "Healing draught restored {0} health."), State.CurrentHealth - Before);
    if ((IsMeadow() && !MeadowLit.IsEmpty() && !MeadowObjectiveIsCombat() && !bMeadowCheckpointWritten) ||
        (ActiveChapter == UChapterDirectorSubsystem::VillageId && State.Step == EOpeningStep::Checkpoint && !bCheckpointWritten))
        SetFeedback(FText::Format(LOCTEXT("HealedNotSaved", "{0} Checkpoint not saved."), Notice), 4.f);
    else SetFeedback(Notice, 3.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: draught effect health_before=%d health_after=%d stock=%d bound=%d"),
        Before, State.CurrentHealth, State.Inventory.Count(FAelorInventory::HealingDraught),
        State.Inventory.QuickItem != NAME_None);
    return true;
}

void AAelorOpeningController::NotifyDraughtLoading()
{
    SetFeedback(LOCTEXT("DrinkLoading", "Preparing the draught. Try again in a moment."), 2.f);
}

void AAelorOpeningController::NotifyDraughtUnavailable()
{
    SetFeedback(LOCTEXT("DrinkUnavailable", "Could not use the draught. None was spent."), 3.f);
}

void AAelorOpeningController::NotifyDraughtInterrupted()
{
    SetFeedback(LOCTEXT("DrinkInterrupted", "Drink interrupted. No draught spent."), 2.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: draught interrupted before effect stock=%d"),
        State.Inventory.Count(FAelorInventory::HealingDraught));
}

bool AAelorOpeningController::SetQuickItem(FName Id)
{
    const bool bMeadow = IsMeadow();
    auto* Hero = GetPawn<AAelorOpeningPawn>();
    if (Mode != EMode::Inventory || (ActiveChapter != UChapterDirectorSubsystem::VillageId && !bMeadow && !IsRiverside()) ||
        State.CurrentHealth <= 0 || Director()->IsPending() || !Hero || Hero->IsBusyForInventory() ||
        VillageCombatUncommitted() || MeadowCombatNearby(*Hero))
    {
        SetFeedback(LOCTEXT("QuickUnsafe", "Move to safety to change your quickslot."), 3.f);
        return false;
    }
    if (bMeadow && (bSlopeRekindlePending || bFinalRekindlePending || bBridgeVictoryPending || bRuinsVictoryPending))
    {
        SetFeedback(LOCTEXT("QuickCheckpointPending", "Secure the nearby checkpoint before changing your quickslot."), 4.f);
        return false;
    }
    const FName Previous = State.Inventory.QuickItem;
    if (!State.Inventory.TryBindQuickItem(Id))
    {
        SetFeedback(LOCTEXT("QuickUnavailable", "No healing draught available to assign."), 3.f);
        return false;
    }
    if (bMeadow)
    {
        // Diagnostic entry can use an in-session binding until it has a checkpoint.
        const bool bCanSave = bMeadowRunHasCheckpoint || !MeadowDefeated.IsEmpty();
        if (bCanSave && !WriteMeadowCheckpoint())
        {
            State.Inventory.QuickItem = Previous;
            SetFeedback(LOCTEXT("QuickSaveFailed", "Checkpoint unavailable. Quickslot unchanged."), 4.f);
            return false;
        }
        if (bCanSave) bMeadowCheckpointWritten = true;
        else MeadowEntryProgress.Inventory.QuickItem = State.Inventory.QuickItem;
    }
    if (!Id.IsNone()) Hero->PrimeDraughtAssets();
    if (IsRiverside()) bRiversidePackChanged = true;
    else if (!bMeadow && State.Step == EOpeningStep::Checkpoint)
    {
        bCheckpointWritten = false;
        WriteCheckpoint(false);
        if (!bCheckpointWritten) return true;
    }
    SetFeedback(Id.IsNone() ? LOCTEXT("QuickCleared", "Quickslot cleared.") :
        LOCTEXT("QuickAssigned", "Healing draught assigned."), 3.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: pack quickslot id=%s meadow=%d"), *Id.ToString(), bMeadow);
    return true;
}

#undef LOCTEXT_NAMESPACE

FText AAelorOpeningController::WithInteractKey(const FText& Pattern)
{
    return FText::Format(Pattern, AelorControls::GetKey(EKeys::E).GetDisplayName());
}
