#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "Core/AelorSwordFeedback.h"
#include "Core/AelorSwordNotify.h"
#include "Core/AelorSkillEffects.h"
#include "Core/ChapterArrivalAssets.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Components/CapsuleComponent.h"
#include "Particles/ParticleSystem.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Particles/ParticleSystemComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"

namespace
{
const FName SwordSlot(TEXT("DefaultSlot"));
constexpr float Reach = 170.f;
constexpr float ParryWindow = .18f;
constexpr float HurtTime = .31f;
constexpr TCHAR GuardClip[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Deflect_InPlace.Deflect_InPlace");

constexpr TCHAR WhirlwindClip[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Ability_E.Ability_E");
constexpr TCHAR CleaveClip[] = TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Attack_A_Slow.Attack_A_Slow");
// The first sweep of Greystone's spin clip passes through the close Hound's
// capsule at 9–19% of the source clip. End the montage before the next turn.
constexpr float RidgeSweepFraction = .24f;
constexpr float RidgeSweepContactStart = .095f;
constexpr float RidgeSweepContactEnd = .185f;
// The blade crosses Aelor's forward arc late in the truncated spin. Bring the
// same contact frames into the punish window and spend the saved time settling.
constexpr float RidgeSweepAttackRate = 1.65f;
constexpr float RidgeSweepEnd = RidgeSweepContactEnd / RidgeSweepFraction;
constexpr float RidgeSweepRecoveryRate = (1.f - RidgeSweepEnd) / (1.f - RidgeSweepEnd / RidgeSweepAttackRate);
constexpr float CleaveDuration = 1.25f;
constexpr float CleaveWindupDuration = .525f;
// The measured blade crosses the forward arc at about 21% of the montage.
constexpr float CleaveContactStart = .185f;
constexpr float CleaveContactEnd = .264f;
constexpr float CleaveWindupRate = CleaveDuration * CleaveContactStart / CleaveWindupDuration;
constexpr float CleaveFollowThroughRate = CleaveDuration * (1.f - CleaveContactStart) /
    (CleaveDuration - CleaveWindupDuration);

struct FLightAttack
{
    const TCHAR* Clip;
    float Duration;
    float ContactStart;
    float ContactEnd;
    float ComboEnd;
    int32 Damage;
};

constexpr FLightAttack Attacks[] = {
    {TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Animations/Attack_A_Fast.Attack_A_Fast"), .77f, .23f, .39f, .63f, FAelorItemDefinition::LightStrikeDamage},
    {TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Attack_B_Fast.Attack_B_Fast"), .71f, .21f, .37f, .58f, FAelorItemDefinition::LightStrikeDamage},
    {TEXT("/Game/Aelor/Chapters/CH01/SwordRoad/Animation/Attack_C_Fast.Attack_C_Fast"), .86f, .29f, .46f, .70f, FAelorItemDefinition::FinisherDamage},
};

UAnimMontage* MakeActionMontage(USkeletalMeshComponent& Mesh, const TCHAR* ClipPath, float Duration,
    float ClipFraction = 1.f)
{
    auto* Clip = AelorArrivalAssets::FindLoaded<UAnimSequence>(ClipPath);
    const USkeletalMesh* Rig = Mesh.GetSkeletalMeshAsset();
    if (!Clip || !Rig || Clip->GetSkeleton() != Rig->GetSkeleton() || !Mesh.GetAnimInstance()) return nullptr;
    // Dynamic montage creation does not apply its play-rate argument in UE 5.8.
    auto* Montage = UAnimMontage::CreateSlotAnimationAsDynamicMontage_WithFractionalLoops(
        Clip, SwordSlot, .06f, .10f, ClipFraction);
    if (Montage) Montage->RateScale = Montage->GetPlayLength() / Duration;
    return Montage;
}

void AddCue(UAnimMontage& Montage, EAelorSwordCue Cue, FName Name, float Fraction)
{
    FAnimNotifyEvent& Event = Montage.Notifies.AddDefaulted_GetRef();
    Event.NotifyName = Name;
    auto* Notify = NewObject<UAelorSwordNotify>(&Montage);
    Notify->Cue = Cue;
    Event.Notify = Notify;
    Event.Link(&Montage, Montage.GetPlayLength() * Fraction);
}
}

const FName UAelorPatrolBladeComponent::BladeHeel(TEXT("BladeHeel"));
const FName UAelorPatrolBladeComponent::BladeTip(TEXT("BladeTip"));
const FName UAelorPatrolBladeComponent::NativeBladeHeel(TEXT("sword_bottom"));
const FName UAelorPatrolBladeComponent::NativeBladeTip(TEXT("sword_top"));

bool UAelorPatrolBladeComponent::DoesSocketExist(FName SocketName) const
{
    return SocketName == BladeHeel || SocketName == BladeTip || Super::DoesSocketExist(SocketName);
}

FTransform UAelorPatrolBladeComponent::GetSocketTransform(FName SocketName, ERelativeTransformSpace Space) const
{
    if (bNativeBlade && (SocketName == BladeHeel || SocketName == BladeTip) && GetAttachParent())
    {
        const FTransform World = GetAttachParent()->GetSocketTransform(
            SocketName == BladeHeel ? NativeBladeHeel : NativeBladeTip, RTS_World);
        if (Space == RTS_Component || Space == RTS_ParentBoneSpace)
            return World.GetRelativeTransform(GetComponentTransform());
        if (Space == RTS_Actor && GetOwner()) return World.GetRelativeTransform(GetOwner()->GetActorTransform());
        return World;
    }

    const UStaticMesh* Mesh = GetStaticMesh();
    if (!Mesh || (SocketName != BladeHeel && SocketName != BladeTip))
        return Super::GetSocketTransform(SocketName, Space);

    if (Mesh->FindSocket(SocketName)) return Super::GetSocketTransform(SocketName, Space);
    const FBox BladeBounds = Mesh->GetBoundingBox();
    const FTransform Local(FVector(0, 0, SocketName == BladeHeel ? -30. : BladeBounds.Max.Z));
    if (Space == RTS_Component || Space == RTS_ParentBoneSpace) return Local;
    const FTransform World = Local * GetComponentTransform();
    if (Space == RTS_Actor && GetOwner())
        return World.GetRelativeTransform(GetOwner()->GetActorTransform());
    return World;
}

bool AAelorOpeningPawn::PlayFirstSwordDraw()
{
    auto* Anim = GetMesh()->GetAnimInstance();
    auto* Montage = MakeActionMontage(*GetMesh(), AelorArrivalAssets::FirstSwordDraw, 2.7f);
    if (!Anim || !Montage || Anim->Montage_Play(Montage) <= 0.f) return false;
    FirstSwordDrawMontage = Montage;
    return true;
}

void AAelorOpeningPawn::StopFirstSwordDraw()
{
    if (FirstSwordDrawMontage)
        if (auto* Anim = GetMesh()->GetAnimInstance()) Anim->Montage_Stop(.10f, FirstSwordDrawMontage);
    FirstSwordDrawMontage = nullptr;
}

void AAelorOpeningPawn::StartSwordTrail()
{
    EndSwordTrail(false);
    auto* Trail = AelorArrivalAssets::FindLoaded<UParticleSystem>(AelorSwordAssets::Trail);
    if (!Trail || !Sword->IsVisible()) return;
    auto* Emitter = UGameplayStatics::SpawnEmitterAttached(Trail, Sword, NAME_None,
        FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
        true, EPSCPoolMethod::None, false);
    if (!Emitter) return;
    SwordTrail = Emitter;
    SwordTrailTails.RemoveAll([](const auto& Effect) { return !Effect.IsValid(); });
    if (auto* Material = AelorArrivalAssets::FindLoaded<UMaterialInterface>(AelorSwordAssets::TrailMaterial))
        Emitter->SetMaterial(0, Material);
    Emitter->BeginTrails(UAelorPatrolBladeComponent::BladeHeel, UAelorPatrolBladeComponent::BladeTip,
        ETrailWidthMode_FromSecond, .78f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword trail started segment=%d"), SwordSegment + 1);
}

void AAelorOpeningPawn::EndSwordTrail(bool bImmediate)
{
    if (auto* Emitter = SwordTrail.Get())
    {
        if (bImmediate) Emitter->DestroyComponent();
        else
        {
            Emitter->EndTrails();
            SwordTrailTails.Add(Emitter);
        }
    }
    SwordTrail.Reset();
    if (bImmediate)
    {
        for (const auto& Tail : SwordTrailTails)
            if (auto* Emitter = Tail.Get()) Emitter->DestroyComponent();
        SwordTrailTails.Reset();
    }
}

void UAelorSwordNotify::Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(Mesh, Animation, EventReference);
    if (auto* Hero = Mesh ? Cast<AAelorOpeningPawn>(Mesh->GetOwner()) : nullptr)
        Hero->OnSwordNotify(Cast<UAnimMontage>(Animation), Cue);
}

void AAelorOpeningPawn::PrimeSwordAssets()
{
    if (SwordAssets) return;
    TArray<FSoftObjectPath> Paths;
    for (const FLightAttack& Attack : Attacks) Paths.Emplace(Attack.Clip);
    for (const TCHAR* Path : {GuardClip, AelorArrivalAssets::HeroHurt, AelorSwordAssets::Trail, AelorSwordAssets::TrailMaterial, AelorSwordAssets::Whoosh,
        AelorSwordAssets::FleshSound, AelorSwordAssets::MetalSound, AelorSwordAssets::StoneSound,
        AelorSwordAssets::Flesh, AelorSwordAssets::Metal, AelorSwordAssets::Stone, AelorSwordAssets::Timber,
        AelorSwordAssets::TimberSound, AelorSwordAssets::LegacyImpact})
        Paths.Emplace(Path);
    for (const TCHAR* Path : {CleaveClip, WhirlwindClip, AelorSkillEffects::FireReleaseAudio,
        AelorSkillEffects::FireImpactAudio, AelorSkillEffects::FireBurnAudio}) Paths.Emplace(Path);
    for (const TCHAR* Path : AelorSkillEffects::Systems) Paths.Emplace(Path);
    SwordAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths),
        FStreamableDelegate::CreateWeakLambda(this, []
        {
            for (const TCHAR* Path : {AelorSwordAssets::Flesh, AelorSwordAssets::Metal, AelorSwordAssets::Stone})
            {
                auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(Path);
                if (!System) continue;
#if WITH_EDITORONLY_DATA
                if (System->NeedsRequestCompile()) System->RequestCompile(false);
#endif
                System->PrecacheAssetPSOs();
            }
            for (const TCHAR* Path : AelorSkillEffects::Systems)
            {
                auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(Path);
                if (!System) continue;
#if WITH_EDITORONLY_DATA
                if (System->NeedsRequestCompile()) System->RequestCompile(false);
#endif
                System->PrecacheAssetPSOs();
            }
        }));
}

bool AAelorOpeningPawn::CanUseSword() const
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    return PC && PC->IsCombatEnabled() && !bBowActive && !bDrinking && !bDodging && !HurtMontage &&
        FPlatformTime::Seconds() >= GameplayInputResumedAt && GetCharacterMovement()->IsMovingOnGround();
}

void AAelorOpeningPawn::Strike()
{
    if (!CanUseSword() || GuardMontage) return;
    if (bStriking)
    {
        if (ActiveTechnique != EAelorSkill::Count) return;
        if (bComboWindow && !bComboBuffered && SwordSegment + 1 < UE_ARRAY_COUNT(Attacks))
        {
            bComboBuffered = true;
            UE_LOG(LogTemp, Display, TEXT("Aelor: Patrol Sword buffered segment=%d"), SwordSegment + 2);
        }
        return;
    }
    PrimeSwordAssets();
    StartSwordSegment(0);
}

void AAelorOpeningPawn::StartSwordSegment(int32 Segment)
{
    const FLightAttack& Attack = Attacks[Segment];
    const auto* PC = CastChecked<AAelorOpeningController>(Controller);
    const auto* Weapon = PC->GetOpeningState().Inventory.EquippedSword();
    if (!Weapon) return;
    const float Duration = Attack.Duration / Weapon->SwordSwingRate;
    const bool bLowSweep = Segment == 0 && Weapon->Id == FAelorInventory::RidgeSword;
    const TCHAR* Clip = bLowSweep ? WhirlwindClip : Attack.Clip;
    auto* Montage = MakeActionMontage(*GetMesh(), Clip, Duration, bLowSweep ? RidgeSweepFraction : 1.f);
    auto* Anim = GetMesh()->GetAnimInstance();
    if (!Montage || !Anim) return;
    const float ContactStart = bLowSweep ? RidgeSweepContactStart / RidgeSweepFraction : Attack.ContactStart / Attack.Duration;
    const float ContactEnd = bLowSweep ? RidgeSweepEnd : Attack.ContactEnd / Attack.Duration;
    AddCue(*Montage, EAelorSwordCue::ContactOpen, TEXT("SwordContactOpen"), ContactStart);
    AddCue(*Montage, EAelorSwordCue::ComboOpen, TEXT("SwordComboOpen"), ContactStart + .06f / Attack.Duration);
    AddCue(*Montage, bLowSweep ? EAelorSwordCue::RidgeSweepClose : EAelorSwordCue::ContactClose,
        TEXT("SwordContactClose"), ContactEnd);
    const float NormalComboEnd = Attack.ComboEnd / Attack.Duration;
    // Keep the original input deadline after moving the Ridgewarden contact earlier.
    const float ComboEnd = bLowSweep
        ? RidgeSweepEnd + (NormalComboEnd - RidgeSweepEnd / RidgeSweepAttackRate) * RidgeSweepRecoveryRate
        : NormalComboEnd;
    AddCue(*Montage, EAelorSwordCue::ComboClose, TEXT("SwordComboClose"), ComboEnd);
    Montage->SortNotifies();
    if (Anim->Montage_Play(Montage, bLowSweep ? RidgeSweepAttackRate : 1.f) <= 0.f) return;

    SwordActionOwner = Anim;
    SwordMontage = Montage;
    SwordSegment = Segment;
    bStriking = true;
    bSolidContact = false;
    bStrikeWindow = false;
    bStrikeSamplePending = false;
    bComboWindow = false;
    bComboBuffered = false;
    StrikeHitActors.Reset();
    FOnMontageEnded End;
    End.BindUObject(this, &AAelorOpeningPawn::OnSwordMontageEnded);
    Anim->Montage_SetEndDelegate(End, Montage);
    GetCharacterMovement()->StopMovementImmediately();
    ConsumeMovementInputVector();
    SetActorRotation(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    UAISense_Hearing::ReportNoiseEvent(this, GetActorLocation(), .9f, this, 850.f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword=%s started segment=%d duration=%.3f clip=%s anim=%s"),
        *Weapon->Id.ToString(), Segment + 1, Duration, Clip, *GetNameSafe(Anim->GetClass()));
}

void AAelorOpeningPawn::StartLearnedSkill(EAelorSkill Skill)
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0) return;
    const FAelorSkill& Definition = AelorSkill(Skill);
    if (!PC->GetOpeningState().Knows(Skill))
    {
        PC->NotifyLockedSkill(FText::Format(
            NSLOCTEXT("AelorSkills", "Unlearned", "Learn {0} in Skills [{1}]."),
            Definition.Name, SkillPanelKey().GetDisplayName(false)));
        return;
    }
    if (SkillCooldown(Skill) > 0.f) return;
    if (!CanUseSkill(Skill)) return;
    if (Skill == EAelorSkill::Lightning && !FindLightningTarget())
    {
        PC->NotifyBow(
            NSLOCTEXT("AelorSkills", "NoLightningTarget", "Aim at a visible foe in range."));
        return;
    }

    const bool bCleave = Skill == EAelorSkill::Cleave;
    const bool bWhirlwind = Skill == EAelorSkill::Whirlwind;
    const TCHAR* Clip = bCleave ? CleaveClip : bWhirlwind ? WhirlwindClip : GuardClip;
    const float Duration = bCleave ? CleaveDuration : bWhirlwind ? 1.10f : Skill == EAelorSkill::Fire ? .90f : .76f;
    PrimeSwordAssets();
    RestoreTravelPose();
    auto* Montage = MakeActionMontage(*GetMesh(), Clip, Duration);
    auto* Anim = GetMesh()->GetAnimInstance();
    if (!Montage || !Anim) return;
    if (bCleave)
    {
        AddCue(*Montage, EAelorSwordCue::ContactOpen, TEXT("CleaveContactOpen"), CleaveContactStart);
        AddCue(*Montage, EAelorSwordCue::ContactClose, TEXT("CleaveContactClose"), CleaveContactEnd);
        Montage->SortNotifies();
    }
    if (Anim->Montage_Play(Montage, bCleave ? CleaveWindupRate : 1.f) <= 0.f) return;

    ActiveTechnique = Skill;
    TechniqueBeat = 0;
    SwordActionOwner = Anim;
    SwordMontage = Montage;
    SwordSegment = bCleave ? 2 : 0;
    bStriking = true;
    bSolidContact = false;
    StrikeHitActors.Reset();
    FOnMontageEnded End;
    End.BindUObject(this, &AAelorOpeningPawn::OnSwordMontageEnded);
    Anim->Montage_SetEndDelegate(End, Montage);
    GetCharacterMovement()->StopMovementImmediately();
    ConsumeMovementInputVector();
    SetActorRotation(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    const bool bElement = !bCleave && !bWhirlwind;
    const TCHAR* Windup = bCleave ? AelorSkillEffects::CleaveWindup : bWhirlwind ? AelorSkillEffects::Whirlwind :
        Skill == EAelorSkill::Fire ? AelorSkillEffects::FireHit : AelorSkillEffects::LightningHit;
    const FVector CuePoint = bElement ? GetMesh()->GetSocketLocation(TEXT("hand_l")) :
        Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel);
    PlaySkillEffect(Windup, CuePoint, GetActorRotation(), .28f, .32f);
    PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSwordAssets::Whoosh),
        CuePoint, .45f, bCleave ? .68f : bWhirlwind ? 1.25f : Skill == EAelorSkill::Fire ? .88f : 1.48f);
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s windup duration=%.2f"), *Definition.Name.ToString(), Duration);
}

void AAelorOpeningPawn::OnSwordNotify(const UAnimMontage* Montage, EAelorSwordCue Cue)
{
    if (!bStriking || Montage != SwordMontage) return;
    switch (Cue)
    {
        case EAelorSwordCue::ContactOpen: bStrikeWindow = bStrikeSamplePending = true; break;
        case EAelorSwordCue::RidgeSweepClose:
            if (auto* Anim = SwordActionOwner.Get()) Anim->Montage_SetPlayRate(SwordMontage, RidgeSweepRecoveryRate);
            [[fallthrough]];
        case EAelorSwordCue::ContactClose: bStrikeWindow = false; EndSwordTrail(false); break;
        case EAelorSwordCue::ComboOpen: bComboWindow = true; break;
        case EAelorSwordCue::ComboClose: bComboWindow = false; break;
    }
    if (Cue == EAelorSwordCue::ContactOpen)
    {
        if (ActiveTechnique == EAelorSkill::Cleave)
        {
            UE_LOG(LogTemp, Display, TEXT("Aelor: Heavy Cleave contact window opened"));
            if (auto* Anim = SwordActionOwner.Get()) Anim->Montage_SetPlayRate(SwordMontage, CleaveFollowThroughRate);
            SkillReadyAt[static_cast<uint8>(ActiveTechnique)] = GetWorld()->GetTimeSeconds() + AelorSkill(ActiveTechnique).Cooldown;
            PlaySkillEffect(AelorSkillEffects::Cleave, GetActorLocation() + GetActorForwardVector() * 140. -
                FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), GetActorRotation(), .52f, .42f);
        }
        PreviousBladeHeel = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel);
        PreviousBladeTip = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip);
        StartSwordTrail();
        PlaySwordSound(AelorArrivalAssets::FindLoaded<USoundBase>(AelorSwordAssets::Whoosh),
            GetActorLocation(), .6f, 1.f + SwordSegment * .07f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Patrol Sword contact opened segment=%d"), SwordSegment + 1);
    }
}

void AAelorOpeningPawn::OnSwordMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
    if (Montage == HurtMontage)
    {
        HurtMontage = nullptr;
        return;
    }
    if (Montage == GuardMontage)
    {
        GuardMontage = nullptr;
        return;
    }
    if (Montage != SwordMontage) return;
    const int32 Next = SwordSegment + 1;
    const bool bContinue = !bInterrupted && bComboBuffered && Next < UE_ARRAY_COUNT(Attacks) && CanUseSword();
    SwordMontage = nullptr;
    ActiveTechnique = EAelorSkill::Count;
    bStriking = bStrikeWindow = bStrikeSamplePending = bComboWindow = bComboBuffered = false;
    StrikeHitActors.Reset();
    EndSwordTrail(bInterrupted);
    if (bInterrupted) ClearSwordFeedback();
    if (bContinue) StartSwordSegment(Next);
}

void AAelorOpeningPawn::StartWeaponDefense()
{
    if (bBowActive)
    {
        StartBowAim();
        return;
    }
    if (!CanUseSword() || bStriking || GuardMontage) return;
    auto* Montage = MakeActionMontage(*GetMesh(), GuardClip, .48f);
    auto* Anim = GetMesh()->GetAnimInstance();
    if (!Montage || !Anim || Anim->Montage_Play(Montage, 1.f) <= 0.f) return;
    SwordActionOwner = Anim;
    GuardMontage = Montage;
    GuardPressedAt = GetWorld()->GetTimeSeconds();
    bParrySpent = false;
    FOnMontageEnded End;
    End.BindUObject(this, &AAelorOpeningPawn::OnSwordMontageEnded);
    Anim->Montage_SetEndDelegate(End, Montage);
    GetCharacterMovement()->StopMovementImmediately();
    SetActorRotation(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    UE_LOG(LogTemp, Display, TEXT("Aelor: Patrol Sword guard raised"));
}

void AAelorOpeningPawn::StopWeaponDefense()
{
    if (bBowActive) StopBowAim();
    if (!GuardMontage) return;
    UAnimMontage* Previous = GuardMontage;
    GuardMontage = nullptr;
    if (auto* Anim = GetMesh()->GetAnimInstance()) Anim->Montage_Stop(.09f, Previous);
}

bool AAelorOpeningPawn::DefendAgainst(AActor& Attacker, int32& Damage, bool bBlockable)
{
    if (!GuardMontage || !CanUseSword() || !bBlockable) return false;
    const FVector Direction = (Attacker.GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
    if (FVector::DotProduct(GetActorForwardVector(), Direction) < .60f) return false;
    bool bParried = false;
    if (!bParrySpent && GetWorld()->GetTimeSeconds() - GuardPressedAt <= ParryWindow)
    {
        if (auto* Guard = Cast<AAelorMeadowGuard>(&Attacker))
            bParried = Guard->RecoilFromParry(*this);
        else if (auto* Rampage = Cast<AAelorRiversideRampage>(&Attacker))
            bParried = Rampage->RecoilFromParry(*this);
    }
    bParrySpent = true;
    const FVector Point = GetActorLocation() + Direction * 42. + FVector(0, 0, 22.);
    PlaySwordContact(bParried ? EAelorSwordContact::Parry : EAelorSwordContact::Block, &Attacker, Point, Direction);
    Damage = bParried ? 0 : FMath::Max(1, FMath::DivideAndRoundUp(Damage, 4));
    return true;
}

void AAelorOpeningPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateGait();
    TickDodge(DeltaSeconds);
    TickDraught();
    TickBow(DeltaSeconds);
    TickSwordFeedback();
    TickLearnedSkills(DeltaSeconds);
    if (!bStriking && !GuardMontage && !HurtMontage) return;

    auto* Anim = GetMesh()->GetAnimInstance();
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!Anim || Anim != SwordActionOwner.Get() || !PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0 ||
        ((bStriking || GuardMontage) && ActiveTechnique == EAelorSkill::Count && !CanUseSword()))
    {
        CancelStrike();
        return;
    }
    if (GuardMontage && Anim->Montage_GetPlayRate(GuardMontage) > 0.f &&
        Anim->Montage_GetPosition(GuardMontage) >= GuardMontage->GetPlayLength() * .36f)
    {
        Anim->Montage_SetPosition(GuardMontage, GuardMontage->GetPlayLength() * .36f);
        Anim->Montage_SetPlayRate(GuardMontage, 0.f);
    }
    if (bStriking && (bStrikeWindow || bStrikeSamplePending))
    {
        bStrikeSamplePending = false;
        ResolveStrike();
    }
}

void AAelorOpeningPawn::ResolveStrike()
{
    const auto* PC = CastChecked<AAelorOpeningController>(Controller);
    const FVector Center = GetActorLocation() + FVector(0, 0, 14);
    const FVector Forward = GetActorForwardVector();
    const bool bWhirlwind = ActiveTechnique == EAelorSkill::Whirlwind;
    const FVector BladeHeel = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeHeel);
    const FVector BladeTip = Sword->GetSocketLocation(UAelorPatrolBladeComponent::BladeTip);
    const FVector LastHeel = PreviousBladeHeel;
    const FVector LastTip = PreviousBladeTip;
    PreviousBladeHeel = BladeHeel;
    PreviousBladeTip = BladeTip;
    const auto VisitBlade = [&](auto&& Visit)
    {
        // Subdivide by endpoint travel so fast swings and low frame rates
        // sample the area between two poses as well as the endpoints.
        const double Travel = FMath::Max(FVector::Distance(LastHeel, BladeHeel), FVector::Distance(LastTip, BladeTip));
        const int32 Samples = FMath::Clamp(FMath::CeilToInt(Travel / 16.), 1, 12);
        for (int32 Index = 0; Index <= Samples; ++Index)
        {
            const double Alpha = static_cast<double>(Index) / Samples;
            if (Visit(FMath::Lerp(LastHeel, BladeHeel, Alpha), FMath::Lerp(LastTip, BladeTip, Alpha))) return true;
        }
        return false;
    };
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorSwordHit), false, this);
    const auto* Weapon = PC->GetOpeningState().Inventory.EquippedSword();
    if (!Weapon) return;
    // Query the swept blade bounds. The hand offset and blade length differ
    // between equipment tiers, especially at the sides of the contact window.
    FBox BladeBounds(ForceInit);
    BladeBounds += LastHeel;
    BladeBounds += LastTip;
    BladeBounds += BladeHeel;
    BladeBounds += BladeTip;
    BladeBounds = BladeBounds.ExpandBy(12.);
    TArray<FOverlapResult> Potential;
    GetWorld()->OverlapMultiByObjectType(Potential, BladeBounds.GetCenter(), FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(BladeBounds.GetExtent()), Query);
    // Rampage's ordinary contact uses its visibility surface and boss-specific
    // reach rule. Include it as before when it is in the forward melee area.
    if (PC->IsRiverside() && !bWhirlwind)
    {
        TArray<FOverlapResult> BossCandidates;
        GetWorld()->OverlapMultiByObjectType(BossCandidates, Center + Forward * 84.f, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(110.f), Query);
        Potential.RemoveAll([](const FOverlapResult& Candidate)
            { return Cast<AAelorRiversideRampage>(Candidate.GetActor()) != nullptr; });
        for (const FOverlapResult& Candidate : BossCandidates)
            if (Cast<AAelorRiversideRampage>(Candidate.GetActor())) Potential.Add(Candidate);
    }

    UE_LOG(LogTemp, VeryVerbose,
        TEXT("Aelor: sword sample id=%s heel=%s tip=%s candidates=%d"),
        *Weapon->Id.ToString(), *BladeHeel.ToCompactString(), *BladeTip.ToCompactString(), Potential.Num());
    const bool bCleave = ActiveTechnique == EAelorSkill::Cleave;
    const int32 Damage = (bCleave ? 61 : bWhirlwind ? 16 : Attacks[SwordSegment].Damage) + Weapon->SwordDamageBonus;
    for (const FOverlapResult& Overlap : Potential)
    {
        AActor* Target = Overlap.GetActor();
        if (!IsValid(Target) || StrikeHitActors.Contains(Target)) continue;
        auto* Guard = Cast<AAelorMeadowGuard>(Target);
        auto* Boss = Cast<AAelorRiversideRampage>(Target);
        if ((!Guard && !Boss) || (Guard && !PC->IsRouteGuardActive(*Guard))) continue;

        const FVector Offset = Target->GetActorLocation() - Center;
        const FVector Direction = Offset.GetSafeNormal2D();
        if (!bWhirlwind && FVector::DotProduct(Forward, Direction) < (Boss ? .55f : .63f)) continue;
        if (Guard && (Offset.SizeSquared2D() > FMath::Square(Reach + 24.f) || FMath::Abs(Offset.Z) > 95.f)) continue;

        const FVector To = Boss ? FVector(Target->GetActorLocation().X, Target->GetActorLocation().Y, Center.Z) :
            Target->GetActorLocation() + FVector(0, 0, 16);
        FHitResult Hit;
        const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Center, To, ECC_Visibility, Query);
        if ((bHit && Hit.GetActor() != Target) || (Boss && (!bHit || Hit.Distance > Reach + 24.f))) continue;

        if (Guard || bWhirlwind)
        {
            const UCapsuleComponent* Capsule = Guard ? Guard->GetCapsuleComponent() : Boss->GetCapsuleComponent();
            const double Radius = Capsule->GetScaledCapsuleRadius() + 12.;
            const FVector Axis = Capsule->GetUpVector() *
                (Capsule->GetScaledCapsuleHalfHeight() - Capsule->GetScaledCapsuleRadius());
            const FVector Position = Capsule->GetComponentLocation();
            FVector BladeContact;
            FVector BodyContact;
            if (!VisitBlade([&](const FVector& Heel, const FVector& Tip)
            {
                FMath::SegmentDistToSegmentSafe(Heel, Tip, Position - Axis, Position + Axis, BladeContact, BodyContact);
                return FVector::DistSquared(BladeContact, BodyContact) <= FMath::Square(Radius);
            })) continue;
            Hit.ImpactPoint = BladeContact;
        }
        const bool bShield = Guard && Guard->BlocksStrikeFrom(GetActorLocation());
        UE_LOG(LogTemp, VeryVerbose, TEXT("Aelor: sword contact id=%s target=%s point=%s shield=%d damage=%d"),
            *Weapon->Id.ToString(), *Target->GetName(), *Hit.ImpactPoint.ToCompactString(), bShield, Damage);
        const bool bDamaged = Guard ? (bCleave ? Guard->ReceiveHeavyStrike(*this, Damage) :
            !bShield && Guard->ReceiveStrike(*this, Damage)) : Boss->ReceiveStrike(*this, Damage);
        if (!bDamaged && (!bShield || bCleave)) continue;
        const EAelorSwordContact Outcome = bDamaged
            ? (bShield ? EAelorSwordContact::GuardBreak : EAelorSwordContact::Flesh)
            : EAelorSwordContact::Shield;
        // Some reactions start a cinematic and release the montage inside ReceiveStrike.
        if (!bStriking) return;
        StrikeHitActors.Add(Target);
        PlaySwordContact(Outcome, Target,
            bHit || Guard || bWhirlwind ? FVector(Hit.ImpactPoint) : To - Direction * 28.f,
            bHit ? FVector(Hit.ImpactNormal) : -Direction);
    }

    FHitResult Wall;
    Query.bReturnPhysicalMaterial = true;
    if (!bSolidContact && VisitBlade([&](const FVector& Heel, const FVector& Tip)
    {
        return GetWorld()->SweepSingleByChannel(Wall, Heel, Tip, FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(9.f), Query) && !Cast<APawn>(Wall.GetActor());
    }))
    {
        bSolidContact = true;
        const auto* Component = Cast<UStaticMeshComponent>(Wall.GetComponent());
        const UStaticMesh* ImpactMesh = Component ? Component->GetStaticMesh() : nullptr;
        // The Viking Village fence predates physical-surface assignments.
        const bool bVillageFence = ImpactMesh && ImpactMesh->GetPathName().StartsWith(TEXT("/Game/Viking_Village_Pack/Meshes/SM_Fence_"));
        const bool bTimber = bVillageFence || GetNameSafe(Wall.PhysMaterial.Get()).Contains(TEXT("Wood")) ||
            (Wall.GetComponent() && Wall.GetComponent()->ComponentHasTag(TEXT("Timber")));
        PlaySwordContact(bTimber ? EAelorSwordContact::Timber : EAelorSwordContact::Wall,
            Wall.GetActor(), Wall.ImpactPoint, Wall.ImpactNormal);
    }
}

void AAelorOpeningPawn::ReactToMeadowHit(const FVector& Origin)
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying()) return;
    if (auto* Montage = MakeActionMontage(*GetMesh(), AelorArrivalAssets::HeroHurt, HurtTime))
    {
        auto* Anim = GetMesh()->GetAnimInstance();
        if (Anim->Montage_Play(Montage, 1.f) > 0.f)
        {
            SwordActionOwner = Anim;
            HurtMontage = Montage;
            FOnMontageEnded End;
            End.BindUObject(this, &AAelorOpeningPawn::OnSwordMontageEnded);
            Anim->Montage_SetEndDelegate(End, Montage);
        }
    }
    GameplayInputResumedAt = FMath::Max(GameplayInputResumedAt, FPlatformTime::Seconds() + HurtTime);
    GetCharacterMovement()->AddImpulse((GetActorLocation() - Origin).GetSafeNormal2D() * 155.f, true);
}

void AAelorOpeningPawn::CancelStrike()
{
    EndSwordTrail(true);
    UAnimMontage* StrikeToStop = SwordMontage;
    UAnimMontage* HurtToStop = HurtMontage;
    SwordMontage = HurtMontage = nullptr;
    ActiveTechnique = EAelorSkill::Count;
    SwordActionOwner.Reset();
    bStriking = bStrikeWindow = bStrikeSamplePending = bComboWindow = bComboBuffered = false;
    StrikeHitActors.Reset();
    if (auto* Anim = GetMesh()->GetAnimInstance())
    {
        if (StrikeToStop) Anim->Montage_Stop(.08f, StrikeToStop);
        if (HurtToStop) Anim->Montage_Stop(.08f, HurtToStop);
    }
    if (GuardMontage) StopWeaponDefense();
    ClearSwordFeedback();
}
