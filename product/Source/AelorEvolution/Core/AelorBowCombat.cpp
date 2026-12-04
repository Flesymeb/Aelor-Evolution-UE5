#include "Core/AelorBowCombat.h"
#include "Core/AelorSwordFeedback.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/ChapterDirectorSubsystem.h"
#include "Chapters/Ch01_Village.h"
#include "Chapters/Ch02_Meadow.h"
#include "Chapters/RiversideRampage.h"
#include "Animation/AnimInstance.h"
#include "AnimationRuntime.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Perception/AISense_Hearing.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "AelorBow"
#define BOW_PATH "/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/Weapons/Bow/"
#define BOW_PACK BOW_PATH "Acquired/Weapon/MedievalBows/"
#define BOW_ANIM BOW_PATH "Animation/GS_HumanBowRigRanged_Bow_"
namespace
{
constexpr TCHAR ArrowMeshPath[] = TEXT(BOW_PACK "StaticMeshes/Arrow_32_inch_Arrows_0.Arrow_32_inch_Arrows_0");
constexpr TCHAR Idle[] = TEXT(BOW_ANIM "Idle.GS_HumanBowRigRanged_Bow_Idle");
constexpr TCHAR Aim[] = TEXT(BOW_ANIM "Aiming_Idle.GS_HumanBowRigRanged_Bow_Aiming_Idle");
constexpr TCHAR Draw[] = TEXT(BOW_ANIM "Draw.GS_HumanBowRigRanged_Bow_Draw");
constexpr TCHAR Release[] = TEXT(BOW_ANIM "Release.GS_HumanBowRigRanged_Bow_Release");
constexpr TCHAR DrawEffect[] = TEXT("/Game/ParagonSparrow/FX/Particles/Sparrow/Abilities/DrawABead/FX/P_Sparrow_RMB.P_Sparrow_RMB");
constexpr TCHAR FlightEffect[] = TEXT("/Game/ParagonSparrow/FX/Particles/Sparrow/Abilities/Primary/FX/P_Sparrow_PrimaryAttack.P_Sparrow_PrimaryAttack");
constexpr TCHAR HornFlightEffect[] = TEXT("/Game/NiagaraExamples/FX_Weapons/Trails/NS_SimpleRibbonTrail.NS_SimpleRibbonTrail");
constexpr TCHAR FlightRibbonMaterial[] = TEXT("/Game/Evolution/FX/M_ArrowFlightRibbon.M_ArrowFlightRibbon");
constexpr TCHAR DrawSound[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/BowAudio/SW_PatrolBowDraw.SW_PatrolBowDraw");
constexpr TCHAR ReleaseSound[] = TEXT("/Game/Aelor/Chapters/CH01/Arrival/BowAudio/SW_PatrolBowRelease.SW_PatrolBowRelease");
constexpr float ReleaseTime = .32f;
constexpr float Gravity = 290.f;
constexpr float SweepRadius = 2.8f;
constexpr float PierceRecovery = 7.f;
constexpr float PierceMinimumCharge = .65f;
const FName LeftHand(TEXT("hand_l"));
const FName RightHand(TEXT("hand_r"));
const FName HornBowGrip(TEXT("Root_083"));

void SeatBowGrip(USkeletalMeshComponent& Bow, const FAelorItemDefinition& Weapon,
    const FVector& HandLocation, const FRotator& HandRotation)
{
    FVector Location = HandLocation;
    if (Weapon.Id == FAelorInventory::CaptainBow)
    {
        const USkeletalMesh* Mesh = Bow.GetSkeletalMeshAsset();
        const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
        const int32 GripIndex = Ref.FindBoneIndex(HornBowGrip);
        if (GripIndex != INDEX_NONE)
        {
            const FVector Grip = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, GripIndex).GetLocation();
            Location -= HandRotation.RotateVector(Grip * Bow.GetRelativeScale3D());
        }
    }
    Bow.SetRelativeLocationAndRotation(Location, HandRotation);
}

template<typename T> T* Loaded(const TCHAR* Path) { return AelorArrivalAssets::FindLoaded<T>(Path); }

FVector ArrowLocalAxis(const UStaticMesh& Mesh)
{
    const FVector Extent = Mesh.GetBounds().BoxExtent;
    return Extent.Z > Extent.X && Extent.Z > Extent.Y ? FVector::UpVector :
        Extent.Y > Extent.X ? FVector::RightVector : FVector::ForwardVector;
}

FQuat ArrowOrientation(const UStaticMesh& Mesh, const FVector& Direction)
{
    return FQuat::FindBetweenNormals(ArrowLocalAxis(Mesh), Direction.GetSafeNormal());
}

FVector ArrowEnd(const UStaticMesh& Mesh, double Side)
{
    const FBoxSphereBounds Bounds = Mesh.GetBounds();
    const FVector Axis = ArrowLocalAxis(Mesh);
    return Bounds.Origin + Axis * (Side * FVector::DotProduct(Bounds.BoxExtent, Axis));
}
}

AAelorFieldArrow::AAelorFieldArrow()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("FlightRoot")));
    ArrowMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlightMesh"));
    ArrowMesh->SetupAttachment(GetRootComponent());
    ArrowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ArrowMesh->SetCanEverAffectNavigation(false);
}

void AAelorFieldArrow::Launch(AAelorOpeningPawn& Shooter, UStaticMesh& Mesh,
    const FVector& InitialVelocity, int32 InDamage, bool bInPierce)
{
    SourcePawn = &Shooter;
    bPierce = bInPierce;
    // Keep the visible nocked pose at launch. The first flight step turns the
    // arrow onto its trajectory after camera convergence has supplied velocity.
    InitializeFlight(Mesh, InitialVelocity, InDamage);
    LaunchLocation = GetActorLocation();
    bPendingHornWake = !bPierce && Shooter.CurrentBow().Id == FAelorInventory::CaptainBow &&
        Loaded<UNiagaraSystem>(HornFlightEffect);
    if (bPendingHornWake) return;

    if (auto* Effect = Loaded<UParticleSystem>(FlightEffect))
    {
        const double TrailScale = bPierce ? 2.15 : 1.85;
        FlightTrail = UGameplayStatics::SpawnEmitterAttached(Effect, GetRootComponent(), NAME_None, FVector::ZeroVector,
            FRotator::ZeroRotator, FVector(TrailScale), EAttachLocation::KeepRelativeOffset, false);
        if (FlightTrail)
        {
            FlightTrail->SetAbsolute(false, true, false);
            FlightTrail->SetWorldRotation(InitialVelocity.Rotation());
            // Sparrow's primary effect also contains large launch flares and refraction.
            // The ribbon follows the swept projectile and inherits its lifetime.
            for (UParticleEmitter* Emitter : Effect->Emitters)
                if (Emitter && Emitter->GetEmitterName() != TEXT("RibbonTrail"))
                    FlightTrail->SetEmitterEnable(Emitter->GetEmitterName(), false);
            if (UMaterialInterface* Ribbon = Loaded<UMaterialInterface>(FlightRibbonMaterial))
            {
                // Retain the authored trail geometry. This material gives the
                // ribbon a darker edge against sky and a warm core against terrain.
                for (int32 Index = 0; Index < FlightTrail->GetNumMaterials(); ++Index)
                {
                    const UMaterialInterface* Existing = FlightTrail->GetMaterial(Index);
                    if (Existing && Existing->GetFName() == TEXT("M_SparrowPrimaryTrails"))
                        FlightTrail->SetMaterial(Index, Ribbon);
                }
            }
        }
    }
}

void AAelorFieldArrow::LaunchEnemy(AAelorMeadowGuard& Shooter, UStaticMesh& Mesh,
    const FVector& InitialVelocity, int32 InDamage)
{
    EnemySource = &Shooter;
    InitializeFlight(Mesh, InitialVelocity, InDamage);
    SetActorRotation(ArrowOrientation(Mesh, InitialVelocity));
}

void AAelorFieldArrow::InitializeFlight(UStaticMesh& Mesh, const FVector& InitialVelocity, int32 InDamage)
{
    ArrowMesh->SetStaticMesh(&Mesh);
    ArrowMesh->SetRelativeLocation(-ArrowEnd(Mesh, -1.));
    FlightVelocity = InitialVelocity;
    Damage = InDamage;
}

void AAelorFieldArrow::Tick(float Delta)
{
    Super::Tick(Delta);
    if (bFinished) return;
    const APawn* Shooter = SourcePawn.Get();
    if (!Shooter) Shooter = EnemySource.Get();
    if (!Shooter || !Shooter->GetController()) { Destroy(); return; }
    float Interval = FMath::Min(Delta, RemainingFlight);
    RemainingFlight -= Interval;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorArrowFlight), false, Shooter);
    Query.AddIgnoredActor(this);
    for (const auto& Target : PiercedTargets)
        if (Target.IsValid()) Query.AddIgnoredActor(Target.Get());
    const FCollisionShape Shape = FCollisionShape::MakeSphere(SweepRadius);
    // Sweep every arc segment. A long frame must not teleport through cover.
    while (Interval > KINDA_SMALL_NUMBER)
    {
        const float Step = FMath::Min(Interval, 1.f / 60.f);
        const FVector Start = GetActorLocation();
        const FVector Acceleration(0, 0, bPierce ? 0.f : -Gravity);
        const FVector End = Start + FlightVelocity * Step + Acceleration * (.5f * Step * Step);
        FHitResult Contact;
        bool bContact = GetWorld()->SweepSingleByChannel(Contact, Start, End, FQuat::Identity, ECC_Visibility, Shape, Query);
        FHitResult PawnContact;
        // The player capsule uses the Pawn object channel but may ignore Visibility.
        if (EnemySource.IsValid() && GetWorld()->SweepSingleByObjectType(PawnContact, Start, End, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_Pawn), Shape, Query) && (!bContact || PawnContact.Time < Contact.Time))
        {
            Contact = PawnContact;
            bContact = true;
        }
        if (bContact)
        {
            if (!Impact(Contact, true)) return;
            Query.AddIgnoredActor(Contact.GetActor());
            // Sweep the same segment again, so any cover immediately behind
            // the target still participates in collision ordering.
            continue;
        }
        FlightVelocity += Acceleration * Step;
        SetActorLocationAndRotation(End, ArrowOrientation(*ArrowMesh->GetStaticMesh(), FlightVelocity));
        if (FlightTrail) FlightTrail->SetWorldRotation(FlightVelocity.Rotation());
        Interval -= Step;
    }
    // Start the distance-sampled wake beyond the first-person-sized release footprint.
    // The arrow root still follows the swept ballistic path and owns the emitter lifetime.
    if (bPendingHornWake && FVector::DistSquared(LaunchLocation, GetActorLocation()) >= FMath::Square(380.))
    {
        bPendingHornWake = false;
        if (UNiagaraSystem* Effect = Loaded<UNiagaraSystem>(HornFlightEffect))
        {
            UNiagaraComponent* Wake = NewObject<UNiagaraComponent>(this);
            Wake->SetupAttachment(GetRootComponent());
            Wake->SetAutoActivate(false);
            Wake->SetAsset(Effect);
            Wake->SetSystemFixedBounds(FBox(FVector(-3800.), FVector(3800.)));
            Wake->SetCustomTimeDilation(.65f);
            Wake->RegisterComponent();
            Wake->Activate();
        }
    }
    if (RemainingFlight <= 0.f)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: field arrow expired"));
        Settle();
    }
}

bool AAelorFieldArrow::Impact(const FHitResult& Contact, bool bAllowPassThrough)
{
    if (bFinished) return false;
    if (auto* Hero = SourcePawn.Get())
    {
        auto* Guard = Cast<AAelorMeadowGuard>(Contact.GetActor());
        auto* Boss = Cast<AAelorRiversideRampage>(Contact.GetActor());
        const bool bDamaged = Guard ? Guard->ReceiveStrike(*Hero, Damage) : Boss && Boss->ReceiveStrike(*Hero, Damage);
        const FVector Point = Contact.bStartPenetrating ? GetActorLocation() : FVector(Contact.ImpactPoint);
        if (!bPierce) Hero->PlayContact(Point, !bDamaged);
        else
        {
            const TCHAR* EffectPath = bDamaged || Guard || Boss ? AelorSwordAssets::Metal : AelorSwordAssets::Stone;
            if (auto* Effect = Loaded<UNiagaraSystem>(EffectPath))
                UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, Point, Contact.ImpactNormal.Rotation(),
                    FVector(.6), true, true, ENCPoolMethod::AutoRelease);
            if (auto* Sound = Loaded<USoundBase>(bDamaged ? AelorSwordAssets::FleshSound : AelorSwordAssets::MetalSound))
                UGameplayStatics::PlaySoundAtLocation(this, Sound, Point, .7f, 1.25f);
        }
        UE_LOG(LogTemp, Display, TEXT("Aelor: %s impact actor=%s damage=%d blocked=%d"),
            bPierce ? TEXT("Precision Pierce") : TEXT("field arrow"), *GetNameSafe(Contact.GetActor()),
            bDamaged ? Damage : 0, !bDamaged);
        if (bPierce && bAllowPassThrough && bDamaged)
        {
            PiercedTargets.Add(Contact.GetActor());
            return true;
        }
    }
    else if (auto* Guard = EnemySource.Get())
    {
        auto* Victim = Cast<AAelorOpeningPawn>(Contact.GetActor());
        auto* PC = Victim ? Cast<AAelorOpeningController>(Victim->GetController()) : nullptr;
        if (PC && PC->IsRouteGuardActive(*Guard) && PC->TakeRouteGuardHit(*Guard, Damage))
        {
            if (PC->GetOpeningState().CurrentHealth > 0) Victim->ReactToMeadowHit(Guard->GetActorLocation());
            Victim->PlayContact(Contact.ImpactPoint, false);
        }
    }
    Settle();
    return false;
}

void AAelorFieldArrow::Settle()
{
    bFinished = true;
    Destroy();
    if (const auto* Hero = SourcePawn.Get())
        if (auto* PC = Cast<AAelorOpeningController>(Hero->GetController())) PC->OnBowArrowSettled();
}

void AAelorOpeningPawn::PrimeBowAssets()
{
    if (BowAssets) return;
    TArray<FSoftObjectPath> Paths;
    for (const FName Id : {FAelorInventory::PatrolBow, FAelorInventory::CaptainBow})
        Paths.Emplace(FAelorInventory::Find(Id)->BowMeshPath);
    for (const TCHAR* Path : {ArrowMeshPath, Idle, Aim, Draw, Release, DrawEffect, FlightEffect, HornFlightEffect, FlightRibbonMaterial, DrawSound, ReleaseSound,
        AelorSwordAssets::Metal, AelorSwordAssets::Stone, AelorSwordAssets::Whoosh,
        AelorSwordAssets::MetalSound, AelorSwordAssets::FleshSound}) Paths.Emplace(Path);
    BowAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
}

const FAelorItemDefinition& AAelorOpeningPawn::CurrentBow() const
{
    if (const auto* PC = Cast<AAelorOpeningController>(Controller))
        if (const auto* Weapon = PC->GetOpeningState().Inventory.EquippedBow()) return *Weapon;
    return *FAelorInventory::Find(FAelorInventory::PatrolBow);
}

bool AAelorOpeningPawn::IsBowReady(FName ItemId) const
{
    const auto* Weapon = ItemId.IsNone() ? &CurrentBow() : FAelorInventory::Find(ItemId);
    if (!Weapon || !Weapon->BowMeshPath) return false;
    const auto* Hero = GetMesh()->GetSkeletalMeshAsset();
    if (!Hero || !GetMesh()->DoesSocketExist(LeftHand) || !GetMesh()->DoesSocketExist(RightHand) ||
        !Loaded<USkeletalMesh>(Weapon->BowMeshPath) || !Loaded<UStaticMesh>(ArrowMeshPath)) return false;
    for (const TCHAR* Path : {Idle, Aim, Draw, Release})
    {
        const auto* Clip = Loaded<UAnimSequence>(Path);
        if (!Clip || Clip->GetSkeleton() != Hero->GetSkeleton()) return false;
    }
    return true;
}

FText AAelorOpeningPawn::WeaponSwapGlyph() const
{
    for (const auto& Entry : Mapping->GetMappings())
        if (Entry.Action == WeaponSwapAction) return Entry.Key.GetDisplayName(false);
    return FText::GetEmpty();
}

void AAelorOpeningPawn::SetBowActive(bool bActive)
{
    if (bActive && !IsBowReady()) return;
    if (bActive != bBowActive)
    {
        // UE 5.8's GPU morph history can assert when the imported single-node
        // bow poses first publish morph deltas. The bow uses bone poses only.
        // Keep the workaround on this held-weapon state, not global rendering.
        if (bActive)
        {
            bSavedHeroMorphDisabled = GetMesh()->bDisableMorphTarget;
            GetMesh()->ClearMorphTargets();
            GetMesh()->bDisableMorphTarget = true;
        }
        else GetMesh()->bDisableMorphTarget = bSavedHeroMorphDisabled;
    }
    StopWeaponDefense();
    bBowActive = bActive;
    auto* PC = Cast<AAelorOpeningController>(Controller);
    const auto& Weapon = CurrentBow();
    if (bActive)
    {
        Bow->SetSkeletalMesh(Loaded<USkeletalMesh>(Weapon.BowMeshPath));
        Bow->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, LeftHand);
        SeatBowGrip(*Bow, Weapon, FVector(1, 0, 0), FRotator(0, 0, 90));
        Bow->SetVisibility(true);
        UStaticMesh* ArrowAsset = Loaded<UStaticMesh>(ArrowMeshPath);
        NockedArrow->SetStaticMesh(ArrowAsset);
        // The imported Patrol Arrow mesh has a baked-in longitudinal pivot
        // offset. Keep the rendered tail at the gameplay nock.
        NockedArrow->SetRelativeLocation(-ArrowEnd(*ArrowAsset, -1.));
        HideSwordVisual();
    }
    else
    {
        const bool bStow = PC && PC->GetOpeningState().Inventory.HasBowEquipped() && IsBowReady();
        if (bStow)
        {
            Bow->SetSkeletalMesh(Loaded<USkeletalMesh>(Weapon.BowMeshPath));
            Bow->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("spine_03"));
            SeatBowGrip(*Bow, Weapon, FVector(-14.f, 0.f, 0.f), FRotator(15.f, 0.f, 120.f));
        }
        Bow->SetVisibility(bStow);
        if (PC && PC->GetOpeningState().Inventory.HasSwordEquipped())
            EquipSwordVisual(PC->GetOpeningState().Inventory.InSlot(EAelorEquipmentSlot::Melee));
    }
}

void AAelorOpeningPawn::SwitchWeapons()
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying() || PC->GetOpeningState().CurrentHealth <= 0 ||
        FPlatformTime::Seconds() < GameplayInputResumedAt) return;
    if (IsBusyForInventory())
    {
        PC->NotifyBow(LOCTEXT("SwapBusy", "Finish the current action to switch weapons."));
        return;
    }
    const auto& Kit = PC->GetOpeningState().Inventory;
    if (bBowActive && !Kit.HasSwordEquipped())
    {
        PC->NotifyBow(LOCTEXT("SwordMissing", "No melee weapon equipped."));
        return;
    }
    if (!bBowActive && !Kit.HasBowEquipped())
    {
        PC->NotifyBow(LOCTEXT("BowMissing", "Equip the patrol bow in your pack."));
        return;
    }
    if (!bBowActive && !IsBowReady())
    {
        PrimeBowAssets();
        PC->NotifyBow(LOCTEXT("BowLoading", "The patrol bow is not ready yet."));
        return;
    }
    SetBowActive(!bBowActive);
    PC->OnStateChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Aelor: active weapon bow=%d"), bBowActive);
}

bool AAelorOpeningPawn::CanAimBow() const
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    return PC && PC->CanUseBow(*this) && bBowActive && !bStriking && !bDrinking && !bDodging &&
        GetCharacterMovement()->IsMovingOnGround() && FPlatformTime::Seconds() >= GameplayInputResumedAt;
}

void AAelorOpeningPawn::StartBowAim()
{
    if (!bBowActive || bBowAiming) return;
    if (!CanAimBow())
    {
        if (auto* PC = Cast<AAelorOpeningController>(Controller); PC && PC->IsPlaying())
            PC->NotifyBow(LOCTEXT("AimBusy", "Finish the current action to aim."));
        return;
    }
    bBowAiming = true;
    UpdateGait();
    bAimUsedOrientToMovement = GetCharacterMovement()->bOrientRotationToMovement;
    bAimUsedControllerYaw = bUseControllerRotationYaw;
    GetCharacterMovement()->bOrientRotationToMovement = false;
    bUseControllerRotationYaw = true;
    SetActorRotation(FRotator(0, Controller->GetControlRotation().Yaw, 0));
    PlayBowPose(Loaded<UAnimSequence>(Aim), true);
    UE_LOG(LogTemp, Display, TEXT("Aelor: bow aim pressed time=%.3f"), GetWorld()->GetTimeSeconds());
}

void AAelorOpeningPawn::StopBowAim()
{
    if (bBowAiming)
        UE_LOG(LogTemp, Display, TEXT("Aelor: bow aim released time=%.3f"), GetWorld()->GetTimeSeconds());
    CancelBow();
}

void AAelorOpeningPawn::PressPrimary()
{
    if (!bBowActive) { Strike(); return; }
    BeginBowDraw(false);
}

FText AAelorOpeningPawn::PierceGlyph() const
{
    for (const auto& Entry : Mapping->GetMappings())
        if (Entry.Action == PierceAction) return Entry.Key.GetDisplayName(false);
    return FText::GetEmpty();
}

float AAelorOpeningPawn::PierceCooldown() const
{
    return GetWorld() ? FMath::Max(0.f, float(PierceReadyAt - GetWorld()->GetTimeSeconds())) : 0.f;
}

bool AAelorOpeningPawn::CanDrawPierce() const
{
    const auto* PC = Cast<AAelorOpeningController>(Controller);
    return PC && CanAimBow() && bBowAiming && !bBowDrawing && BowReleaseEnds <= 0. && !HurtMontage &&
        PC->GetOpeningState().Inventory.Count(FAelorInventory::FieldArrow) > 0;
}

void AAelorOpeningPawn::StartPierce()
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying()) return;
    if (!PC->GetOpeningState().KnowsPierce())
    {
        PC->NotifyLockedSkill(FText::Format(LOCTEXT("PierceUnlearned", "Learn Precision Pierce in Skills [{0}]."),
            SkillPanelKey().GetDisplayName(false)));
        return;
    }
    if (PierceCooldown() > 0.f)
    {
        PC->NotifyBow(LOCTEXT("PierceCooling", "Precision Pierce is recovering."));
        return;
    }
    BeginBowDraw(true);
}

void AAelorOpeningPawn::BeginBowDraw(bool bPierce)
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (!PC || !PC->IsPlaying()) return;
    if (!CanAimBow() || BowReleaseEnds > 0. || HurtMontage)
    {
        PC->NotifyBow(LOCTEXT("DrawBusy", "The bow cannot be drawn during this action."));
        return;
    }
    if (!bBowAiming)
    {
        PC->NotifyBow(LOCTEXT("DrawNeedsAim", "Hold aim to draw the bow."));
        return;
    }
    if (bBowDrawing) return;
    if (PC->GetOpeningState().Inventory.Count(FAelorInventory::FieldArrow) == 0)
    {
        PC->NotifyBow(LOCTEXT("NoArrows", "No field arrows remaining."));
        return;
    }
    bBowDrawing = true;
    bPierceDrawing = bPierce;
    BowDrawStarted = GetWorld()->GetTimeSeconds();
    if (auto* Clip = Loaded<UAnimSequence>(Draw)) PlayBowPose(Clip, false, Clip->GetPlayLength() / CurrentBow().BowDrawSeconds);
    NockedArrow->SetVisibility(true);
    if (const UStaticMesh* NockedMeshAsset = NockedArrow->GetStaticMesh())
        if (auto* Effect = Loaded<UParticleSystem>(DrawEffect))
            BowChargeEffect = UGameplayStatics::SpawnEmitterAttached(Effect, NockedArrow, NAME_None,
                ArrowEnd(*NockedMeshAsset, 1.), FRotator::ZeroRotator, FVector(.06), EAttachLocation::KeepRelativeOffset, false);
    if (auto* Sound = Loaded<USoundBase>(DrawSound))
    {
        if (!SwordAttenuation)
        {
            SwordAttenuation = NewObject<USoundAttenuation>(this);
            SwordAttenuation->Attenuation.AttenuationShapeExtents = FVector(120.f, 0.f, 0.f);
            SwordAttenuation->Attenuation.FalloffDistance = 850.f;
        }
        BowDrawAudio = UGameplayStatics::SpawnSoundAttached(Sound, Bow, NAME_None, FVector::ZeroVector,
            EAttachLocation::KeepRelativeOffset, true, .84f, 1.f, 0.f, SwordAttenuation);
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: bow draw started pierce=%d time=%.3f"), bPierce, BowDrawStarted);
}

float AAelorOpeningPawn::BowCharge() const
{
    return bBowDrawing && GetWorld() ?
        FMath::Clamp(static_cast<float>((GetWorld()->GetTimeSeconds() - BowDrawStarted) / CurrentBow().BowDrawSeconds), 0.f, 1.f) : 0.f;
}

void AAelorOpeningPawn::ReleasePrimary()
{
    if (bBowDrawing && !bPierceDrawing) ReleaseBowShot();
}

void AAelorOpeningPawn::CancelPrimary()
{
    if (!bPierceDrawing) CancelBow();
}

void AAelorOpeningPawn::ReleasePierce()
{
    if (bBowDrawing && bPierceDrawing) ReleaseBowShot();
}

void AAelorOpeningPawn::CancelPierce()
{
    if (bPierceDrawing) CancelBow();
}

void AAelorOpeningPawn::ReleaseBowShot()
{
    // Both buttons can come up in one input frame. Check the current aim
    // binding so cancellation wins regardless of action callback order.
    const auto* Player = Cast<APlayerController>(Controller);
    const auto* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(MappingOwner.Get());
    if (Player && InputSubsystem)
    {
        const auto AimKeys = InputSubsystem->QueryKeysMappedToAction(AimBowAction);
        const bool bAimHeld = AimKeys.ContainsByPredicate([Player](const FKey& Key) { return Player->IsInputKeyDown(Key); });
        UE_LOG(LogTemp, Display, TEXT("Aelor: bow draw released aim_held=%d time=%.3f"),
            bAimHeld, GetWorld()->GetTimeSeconds());
        if (!AimKeys.IsEmpty() && !bAimHeld)
        {
            CancelBow();
            return;
        }
    }
    const bool bPierce = bPierceDrawing;
    const float Charge = BowCharge();
    const FTransform Nock = BowNock->GetComponentTransform();
    bBowDrawing = bPierceDrawing = false;
    ClearBowDrawPresentation();
    auto* PC = Cast<AAelorOpeningController>(Controller);
    UStaticMesh* ArrowAsset = NockedArrow->GetStaticMesh();
    if (!PC || !ArrowAsset || !bBowAiming || !CanAimBow() || HurtMontage) { CancelBow(); return; }
    if (bPierce && Charge < PierceMinimumCharge)
    {
        PlayBowPose(Loaded<UAnimSequence>(Aim), true);
        PC->NotifyBow(LOCTEXT("PierceCharge", "Hold longer to charge Precision Pierce."));
        return;
    }

    const FVector Forward = View->GetForwardVector();
    const FVector Muzzle = Nock.GetLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AelorArrowAim), false, this);
    FHitResult AimedAt;
    const FVector SightEnd = View->GetComponentLocation() + Forward * 6600.f;
    const bool bSightHit = GetWorld()->LineTraceSingleByChannel(AimedAt, View->GetComponentLocation(), SightEnd,
        ECC_Visibility, Query);
    FVector Direction = ((bSightHit ? FVector(AimedAt.ImpactPoint) : SightEnd) - Muzzle).GetSafeNormal();
    if (FVector::DotProduct(Direction, Forward) < .16f) Direction = Forward;

    FActorSpawnParameters Spawn;
    Spawn.Owner = this;
    Spawn.Instigator = this;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Arrow = GetWorld()->SpawnActor<AAelorFieldArrow>(AAelorFieldArrow::StaticClass(), Nock, Spawn);
    if (!Arrow || !PC->CommitBowArrow(*this))
    {
        if (Arrow) Arrow->Destroy();
        CancelBow();
        return;
    }
    FlyingArrows.RemoveAll([](const auto& Entry) { return !Entry.IsValid(); });
    FlyingArrows.Add(Arrow);
    const int32 Damage = FMath::RoundToInt(bPierce ? FMath::Lerp(42.f, 74.f, Charge) : FMath::Lerp(20.f, 48.f, Charge)) +
        FMath::RoundToInt(Charge * CurrentBow().BowDamageBonus);
    const float Speed = bPierce ? 6900.f : FMath::Lerp(1450.f, 5900.f, Charge);
    Arrow->Launch(*this, *ArrowAsset, Direction * Speed, Damage, bPierce);
    PlaySwordSound(Loaded<USoundBase>(ReleaseSound), Muzzle, .92f, FMath::Lerp(.93f, 1.06f, Charge));
    if (bPierce)
    {
        PierceReadyAt = GetWorld()->GetTimeSeconds() + PierceRecovery;
        if (auto* Effect = Loaded<UNiagaraSystem>(AelorSwordAssets::Metal))
            UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, Muzzle, Direction.Rotation(),
                FVector(.45), true, true, ENCPoolMethod::AutoRelease);
        if (auto* Sound = Loaded<USoundBase>(AelorSwordAssets::Whoosh))
            UGameplayStatics::PlaySoundAtLocation(this, Sound, Muzzle, .65f, 1.35f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Precision Pierce released cooldown=%.1f"), PierceRecovery);
    }
    BowReleaseEnds = GetWorld()->GetTimeSeconds() + ReleaseTime;
    if (auto* Clip = Loaded<UAnimSequence>(Release)) PlayBowPose(Clip, false, Clip->GetPlayLength() / ReleaseTime);
    CSV_EVENT_GLOBAL(TEXT("AelorBowShot"));
    UE_LOG(LogTemp, Display,
        TEXT("Aelor: field arrow launched arrows=%d charge=%.2f damage=%d muzzle=%s nock_rotation=%s flight_start=%s"),
        PC->GetOpeningState().Inventory.Count(FAelorInventory::FieldArrow), Charge, Damage,
        *Muzzle.ToCompactString(), *Nock.GetRotation().Rotator().ToCompactString(), *Arrow->GetActorLocation().ToCompactString());
    UAISense_Hearing::ReportNoiseEvent(this, Muzzle, .55f, this, 550.f);

    // An over-shoulder view can see past a corner even while the hand is still
    // behind it. Sweep from the shooter to the nock and over the exposed
    // shaft so neither the spawn point nor the visible arrow can skip cover.
    FHitResult Block;
    const FVector Body = GetActorLocation() + FVector(0, 0, 35);
    const FVector Tip = NockedArrow->GetComponentTransform().TransformPosition(ArrowEnd(*ArrowAsset, 1.));
    const FCollisionShape Shape = FCollisionShape::MakeSphere(SweepRadius);
    if (GetWorld()->SweepSingleByChannel(Block, Body, Muzzle, FQuat::Identity, ECC_Visibility, Shape, Query) ||
        GetWorld()->SweepSingleByChannel(Block, Muzzle, Tip, FQuat::Identity, ECC_Visibility, Shape, Query))
        Arrow->Impact(Block);
}

void AAelorOpeningPawn::ClearArrows()
{
    for (const auto& Entry : FlyingArrows)
        if (auto* Arrow = Entry.Get()) Arrow->Destroy();
    FlyingArrows.Reset();
    ClearSkillEffects();
}

void AAelorOpeningPawn::ClearBowDrawPresentation()
{
    NockedArrow->SetVisibility(false);
    if (auto* Audio = BowDrawAudio.Get()) Audio->Stop();
    BowDrawAudio.Reset();
    if (BowChargeEffect)
    {
        BowChargeEffect->DestroyComponent();
        BowChargeEffect = nullptr;
    }
}

void AAelorOpeningPawn::CancelBow()
{
    if (bBowDrawing) UE_LOG(LogTemp, Display, TEXT("Aelor: bow draw canceled"));
    bBowDrawing = bPierceDrawing = false;
    BowReleaseEnds = 0.;
    ClearBowDrawPresentation();
    if (bBowAiming)
    {
        bBowAiming = false;
        UpdateGait();
        GetCharacterMovement()->bOrientRotationToMovement = bAimUsedOrientToMovement;
        bUseControllerRotationYaw = bAimUsedControllerYaw;
    }
    RestoreTravelPose();
}

void AAelorOpeningPawn::PlayBowPose(UAnimSequence* Clip, bool bLoop, float Rate)
{
    if (!Clip || CurrentBowPose == Clip) return;
    CurrentBowPose = Clip;
    GetMesh()->PlayAnimation(Clip, bLoop);
    GetMesh()->SetPlayRate(Rate);
}

void AAelorOpeningPawn::RestoreTravelPose()
{
    if (!CurrentBowPose || HurtMontage) return;
    CurrentBowPose = nullptr;
    if (auto* Anim = Loaded<UClass>(AelorArrivalAssets::TravelAnim)) GetMesh()->SetAnimInstanceClass(Anim);
}

void AAelorOpeningPawn::FinishBowRelease()
{
    BowReleaseEnds = 0.;
    PlayBowPose(Loaded<UAnimSequence>(Aim), true);
}

void AAelorOpeningPawn::TickBow(float Delta)
{
    auto* PC = Cast<AAelorOpeningController>(Controller);
    if (PC && PC->IsPlaying() && !bBowActive && !bStriking && !bDrinking && !bDodging && !Bow->IsVisible() &&
        PC->GetOpeningState().Inventory.HasBowEquipped() && IsBowReady())
    {
        SetBowActive(!PC->GetOpeningState().Inventory.HasSwordEquipped());
        PC->OnStateChanged.Broadcast();
    }
    if (bBowAiming && !CanAimBow()) CancelBow();
    if (!HurtMontage && !bBowAiming && bBowActive && PC && PC->IsPlaying() && !bStriking && !bDrinking &&
        GetCharacterMovement()->IsMovingOnGround() && GetVelocity().SizeSquared2D() < 18.f * 18.f)
        PlayBowPose(Loaded<UAnimSequence>(Idle), true);
    else if (!bBowAiming && !bStriking && !bDrinking) RestoreTravelPose();

    const bool bCloseVillageFight = !bBowAiming && PC && PC->VillageCameraThreat();
    const float MeleeWide = bCloseVillageFight ? 1.f - FMath::SmoothStep(210.f, 400.f,
        static_cast<float>(FVector::Distance(View->GetComponentLocation(), GetActorLocation()))) : 0.f;
    View->PostProcessSettings.bOverride_MotionBlurAmount = bCloseVillageFight || bBowAiming;
    View->PostProcessSettings.MotionBlurAmount = bBowAiming ? .02f : .045f;
    const float FieldOfView = bBowAiming ? 64.f : FMath::Lerp(82.f, 96.f, MeleeWide);
    View->SetFieldOfView(FMath::FInterpTo(View->FieldOfView, FieldOfView, Delta, 10.f));
    Boom->TargetArmLength = FMath::FInterpTo(Boom->TargetArmLength, bBowAiming ? 250.f : 355.f, Delta, 12.f);
    Boom->SocketOffset.Y = FMath::FInterpTo(Boom->SocketOffset.Y, 46.f * ShoulderSign, Delta, 12.f);
    if (bBowDrawing && NockedArrow->GetStaticMesh())
    {
        const FVector Grip = CurrentBow().Id == FAelorInventory::CaptainBow
            ? Bow->GetSocketLocation(HornBowGrip) : Bow->GetComponentLocation();
        const FVector ToBow = Grip - BowNock->GetComponentLocation();
        BowNock->SetWorldRotation(ArrowOrientation(*NockedArrow->GetStaticMesh(),
            ToBow.SizeSquared() > 9. ? ToBow : View->GetForwardVector()));
        if (BowChargeEffect)
        {
            const float Charge = BowCharge();
            BowChargeEffect->SetRelativeScale3D(FVector(FMath::Lerp(.06f, .38f, Charge * Charge)));
        }
    }
    if (BowReleaseEnds > 0. && GetWorld()->GetTimeSeconds() >= BowReleaseEnds) FinishBowRelease();
}

bool AAelorOpeningController::IsBowPreparing() const
{
    if (auto* Hero = Cast<AAelorOpeningPawn>(GetPawn())) return !Hero->IsBowReady();
    return false;
}

bool AAelorOpeningController::CanUseBow(const AAelorOpeningPawn& Hero) const
{
    return IsPlaying() && GetPawn() == &Hero && State.CurrentHealth > 0 &&
        (ActiveChapter == UChapterDirectorSubsystem::VillageId || IsMeadow() || IsRiverside()) && !Director()->IsPending() &&
        State.bBowChestClaimed && State.Inventory.HasBowEquipped();
}

bool AAelorOpeningController::CommitBowArrow(const AAelorOpeningPawn& Hero)
{
    if (!CanUseBow(Hero) || !State.Inventory.TrySpendFieldArrow()) return false;
    ++State.FieldArrowsSpent;
    if (RidgeGuard.IsValid() && !State.bRidgeGuardDefeated &&
        FVector::DistSquared2D(RidgeGuard->GetActorLocation(), Hero.GetActorLocation()) < FMath::Square(1450.f))
        bRidgeEngaged = true;
    bCheckpointWritten = false;
    OnStateChanged.Broadcast();
    return true;
}

void AAelorOpeningController::OnBowArrowSettled()
{
    if (IsMeadow() || State.CurrentHealth <= 0 || VillageCombatUncommitted() || Director()->IsPending()) return;
    if (!bCheckpointWritten) bCheckpointWritten = SaveVillageProgress();
}

#undef BOW_ANIM
#undef BOW_PACK
#undef BOW_PATH
#undef LOCTEXT_NAMESPACE
