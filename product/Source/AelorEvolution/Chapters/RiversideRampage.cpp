#include "Chapters/RiversideRampage.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "Chapters/Ch01_Village.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/AelorSwordFeedback.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"

#define LOCTEXT_NAMESPACE "RiversideRampage"

namespace
{
#define RAMPAGE_PATH TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/ParagonRampage/")
#define RAMPAGE_HERO RAMPAGE_PATH TEXT("Characters/Heroes/Rampage/")
constexpr auto RampageMesh = RAMPAGE_HERO TEXT("Meshes/Rampage.Rampage");
constexpr auto Idle = RAMPAGE_HERO TEXT("Animations/Idle_Biped.Idle_Biped");
constexpr auto Run = RAMPAGE_HERO TEXT("Animations/Jog_Biped_Fwd.Jog_Biped_Fwd");
constexpr auto Claw = RAMPAGE_HERO TEXT("Animations/Attack_Biped_Melee_A.Attack_Biped_Melee_A");
constexpr auto Rip = RAMPAGE_HERO TEXT("Animations/Ability_RipNToss_Rip.Ability_RipNToss_Rip");
constexpr auto Effort = RAMPAGE_HERO TEXT("Sounds/SoundWaves/Rampage_Effort_Ability_E_01.Rampage_Effort_Ability_E_01");
constexpr auto Snarl = RAMPAGE_HERO TEXT("Sounds/SoundWaves/Rampage_Ability_LMB_Engage_010.Rampage_Ability_LMB_Engage_010");
constexpr auto RockMesh = RAMPAGE_PATH TEXT("FX/Meshes/Debris/SM_Rampage_Rock_FragA.SM_Rampage_Rock_FragA");
#define RAMPAGE_DONOR TEXT("/Game/ParagonRampage/Characters/Heroes/Rampage/")
constexpr auto PouncePose = RAMPAGE_DONOR TEXT("Animations/Jump_Start.Jump_Start");
constexpr auto PounceFlight = RAMPAGE_DONOR TEXT("Animations/Jump_Mid.Jump_Mid");
constexpr auto QuakeImpact = RAMPAGE_DONOR TEXT("Animations/Ability_GroundSmash_End.Ability_GroundSmash_End");
constexpr auto QuakePose = RAMPAGE_DONOR TEXT("Animations/Ability_GroundSmash_Start.Ability_GroundSmash_Start");
constexpr auto PounceTell = RAMPAGE_DONOR TEXT("Sounds/SoundWaves/Rampage_Effort_JumpHeavy_02.Rampage_Effort_JumpHeavy_02");
constexpr auto QuakeTell = RAMPAGE_DONOR TEXT("Sounds/SoundWaves/Rampage_Effort_Ability_RMB_01.Rampage_Effort_Ability_RMB_01");
constexpr auto TellAttenuation = TEXT("/Game/Aelor/Chapters/CH02/Air/SA_WingWarning.SA_WingWarning");
constexpr auto Enrage = RAMPAGE_DONOR TEXT("Animations/Ability_Enrage_Start.Ability_Enrage_Start");
constexpr auto Death = RAMPAGE_DONOR TEXT("Animations/Death_A.Death_A");
constexpr auto EnrageRoar = RAMPAGE_DONOR TEXT("Sounds/SoundWaves/Rampage_Effort_Ability_Ultimate_Grow_01.Rampage_Effort_Ability_Ultimate_Grow_01");
constexpr auto DeathVoice = RAMPAGE_DONOR TEXT("Sounds/SoundWaves/Rampage_Effort_Death_06.Rampage_Effort_Death_06");
#undef RAMPAGE_DONOR
constexpr float ClawReach = 306.f;
constexpr float ClawHeight = 205.f;
constexpr float PounceSpeed = 850.f;
constexpr float PounceSeconds = .54f;
constexpr float PounceStep = 35.f;
constexpr float PounceTravel = PounceSpeed * PounceSeconds;
constexpr float QuakeFirstRadius = 270.f;
constexpr float QuakeExpansion = 125.f;
constexpr int32 QuakeWaves = 3;
constexpr float QuakeReach = QuakeFirstRadius + (QuakeWaves - 1) * QuakeExpansion;
constexpr float RockMinRange = 830.f;
constexpr float QuakeRecovery = 1.38f;
constexpr float ParryRecovery = 1.45f;
constexpr auto QuakeGroundImpact = TEXT("/Game/Aelor/Chapters/CH01/Arrival/Dependencies/Aelor/CombatFeedback/SC_StrongImpact.SC_StrongImpact");
constexpr auto Telegraph = TEXT("/Game/Aelor/Chapters/CH03/M_RiverSlamWarning210.M_RiverSlamWarning210");
#undef RAMPAGE_HERO
#undef RAMPAGE_PATH

const FName TargetKey(TEXT("TargetActor")), LastKey(TEXT("LastKnownLocation")), SightKey(TEXT("HasLineOfSight")),
    HomeKey(TEXT("HomeLocation")), LeashKey(TEXT("LeashRadius")), PhaseKey(TEXT("Phase")),
    CooldownKey(TEXT("AttackCooldown")), HearingKey(TEXT("HearingAlert"));

bool HasClearLine(const AActor& From, const AActor& To)
{
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(RampageVisibility), false, &From);
    return !From.GetWorld()->LineTraceSingleByChannel(Hit, From.GetActorLocation() + FVector(0, 0, 65),
        To.GetActorLocation() + FVector(0, 0, 30), ECC_Visibility, Query) || Hit.GetActor() == &To;
}
}

void UAelorRampageDecision::SetDecision(ERampageDecision InDecision)
{
    Decision = InDecision;
    const TCHAR* Names[] = {TEXT("Hold through reveal, windup and recovery"), TEXT("Engage visible target"),
        TEXT("Investigate last sensed location"), TEXT("Return to arena home")};
    NodeName = Names[static_cast<int32>(Decision)];
}

EBTNodeResult::Type UAelorRampageDecision::ExecuteTask(UBehaviorTreeComponent& Owner, uint8*)
{
    auto* Brain = Cast<AAelorRampageBrain>(Owner.GetAIOwner());
    return Brain && Brain->RunDecision(Decision) ? EBTNodeResult::Succeeded : EBTNodeResult::Failed;
}

AAelorRampageBrain::AAelorRampageBrain()
{
    Senses = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("ArenaPerception"));
    SetPerceptionComponent(*Senses);
    auto* Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("ArenaSight"));
    Sight->SightRadius = 2000.f;
    Sight->LoseSightRadius = 2300.f;
    Sight->PeripheralVisionAngleDegrees = 120.f;
    Sight->DetectionByAffiliation.bDetectNeutrals = true;
    Sight->SetMaxAge(3.f);
    auto* Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("ArenaHearing"));
    Hearing->HearingRange = 1700.f;
    Hearing->DetectionByAffiliation.bDetectNeutrals = true;
    Hearing->SetMaxAge(3.f);
    Senses->ConfigureSense(*Sight);
    Senses->ConfigureSense(*Hearing);
    Senses->SetDominantSense(Sight->GetSenseImplementation());
    Senses->OnTargetPerceptionUpdated.AddDynamic(this, &AAelorRampageBrain::OnSensed);
}

void AAelorRampageBrain::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    Home = InPawn->GetActorLocation();
    Tree = NewObject<UBehaviorTree>(this, TEXT("RampageBehavior"));
    Tree->BlackboardAsset = NewObject<UBlackboardData>(Tree, TEXT("RampageBlackboard"));
    const auto AddKey = [this](FName Key, UClass* Type)
    {
        auto& Entry = Tree->BlackboardAsset->Keys.AddDefaulted_GetRef();
        Entry.EntryName = Key;
        Entry.KeyType = NewObject<UBlackboardKeyType>(Tree->BlackboardAsset, Type);
        if (auto* Object = Cast<UBlackboardKeyType_Object>(Entry.KeyType)) Object->BaseClass = APawn::StaticClass();
    };
    AddKey(TargetKey, UBlackboardKeyType_Object::StaticClass());
    for (FName Key : {HomeKey, LastKey}) AddKey(Key, UBlackboardKeyType_Vector::StaticClass());
    for (FName Key : {SightKey, HearingKey}) AddKey(Key, UBlackboardKeyType_Bool::StaticClass());
    for (FName Key : {LeashKey, CooldownKey}) AddKey(Key, UBlackboardKeyType_Float::StaticClass());
    AddKey(PhaseKey, UBlackboardKeyType_Int::StaticClass());
    Tree->RootNode = NewObject<UBTComposite_Selector>(Tree, TEXT("RampagePriorities"));
    for (const auto Decision : {ERampageDecision::Hold, ERampageDecision::Fight,
        ERampageDecision::Investigate, ERampageDecision::Return})
    {
        auto* Sequence = NewObject<UBTComposite_Sequence>(Tree);
        Tree->RootNode->Children.AddDefaulted_GetRef().ChildComposite = Sequence;
        auto* Task = NewObject<UAelorRampageDecision>(Tree);
        Task->SetDecision(Decision);
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Task;
        auto* Wait = NewObject<UBTTask_Wait>(Tree);
        Wait->WaitTime = .25f;
        Wait->RandomDeviation = 0.f;
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Wait;
    }
    if (RunBehaviorTree(Tree))
    {
        GetBlackboardComponent()->SetValueAsVector(HomeKey, Home);
        GetBlackboardComponent()->SetValueAsFloat(LeashKey, AAelorRiversideRampage::Leash);
    }
}

void AAelorRampageBrain::OnSensed(AActor* Subject, FAIStimulus Stimulus)
{
    if (!Cast<AAelorOpeningPawn>(Subject) || !Stimulus.WasSuccessfullySensed() ||
        Stimulus.Type != UAISense::GetSenseID<UAISense_Hearing>() ||
        FVector::DistSquared2D(Home, Stimulus.StimulusLocation) > FMath::Square(AAelorRiversideRampage::Leash)) return;
    HeardUntil = GetWorld()->GetTimeSeconds() + 2.2;
    if (const auto* BB = GetBlackboardComponent(); BB && !BB->GetValueAsBool(SightKey))
    {
        LastKnown = Stimulus.StimulusLocation;
        InvestigateUntil = HeardUntil + 1.8;
    }
}

bool AAelorRampageBrain::Sees(const APawn& Target) const
{
    if (!GetPawn() || FVector::DistSquared2D(Home, Target.GetActorLocation()) >
        FMath::Square(AAelorRiversideRampage::Leash) || !HasClearLine(*GetPawn(), Target)) return false;
    TArray<AActor*> Visible;
    Senses->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Visible);
    return Visible.Contains(&Target);
}

bool AAelorRampageBrain::RunDecision(ERampageDecision Decision)
{
    auto* Boss = Cast<AAelorRiversideRampage>(GetPawn());
    auto* BB = GetBlackboardComponent();
    if (!Boss || !BB) return Decision == ERampageDecision::Hold;
    const double Now = GetWorld()->GetTimeSeconds();
    auto* PC = Cast<AAelorOpeningController>(GetWorld()->GetFirstPlayerController());
    auto* Target = PC ? PC->GetPawn<AAelorOpeningPawn>() : nullptr;
    const bool bVisible = Boss->CanAct() && Target && Sees(*Target);
    if (Decision == ERampageDecision::Hold)
    {
        if (bVisible)
        {
            LastKnown = Target->GetActorLocation();
            InvestigateUntil = Now + 4.;
            Boss->MarkEngaged();
        }
        BB->SetValueAsObject(TargetKey, bVisible ? Target : nullptr);
        BB->SetValueAsVector(LastKey, LastKnown);
        BB->SetValueAsBool(SightKey, bVisible);
        BB->SetValueAsBool(HearingKey, Now < HeardUntil);
        BB->SetValueAsInt(PhaseKey, Boss->Phase());
        BB->SetValueAsFloat(CooldownKey, FMath::Max(0., Boss->ReadyAt() - Now));
        return !Boss->CanAct() || Boss->IsBusy();
    }
    if (Decision == ERampageDecision::Fight)
    {
        if (!bVisible) return false;
        if (Boss->TryBeginAttack(*Target)) StopMovement();
        else
        {
            Boss->GetCharacterMovement()->MaxWalkSpeed = 375.f;
            MoveToActor(Target, 255.f, false, true, false, nullptr, false);
        }
        return true;
    }
    if (Decision == ERampageDecision::Investigate && Now >= InvestigateUntil) return false;
    Boss->GetCharacterMovement()->MaxWalkSpeed = 260.f;
    const FVector Destination = Decision == ERampageDecision::Investigate ? LastKnown : Home;
    MoveToLocation(Destination, 100.f, true, true, true, false, nullptr, false);
    return true;
}

TArray<FSoftObjectPath> AAelorRiversideRampage::AssetPaths()
{
    return {FSoftObjectPath(RampageMesh), FSoftObjectPath(Idle), FSoftObjectPath(Run), FSoftObjectPath(Claw),
        FSoftObjectPath(Rip), FSoftObjectPath(Effort), FSoftObjectPath(Snarl),
        FSoftObjectPath(AelorSwordAssets::Flesh), FSoftObjectPath(AelorSwordAssets::Stone),
        FSoftObjectPath(Telegraph), FSoftObjectPath(RockMesh), FSoftObjectPath(Enrage),
        FSoftObjectPath(EnrageRoar), FSoftObjectPath(Death), FSoftObjectPath(DeathVoice),
        FSoftObjectPath(PouncePose), FSoftObjectPath(QuakePose), FSoftObjectPath(PounceTell),
        FSoftObjectPath(QuakeTell), FSoftObjectPath(TellAttenuation),
        FSoftObjectPath(PounceFlight), FSoftObjectPath(QuakeImpact), FSoftObjectPath(QuakeGroundImpact)};
}

bool AAelorRiversideRampage::AssetsReady()
{
    const auto* Mesh = AelorArrivalAssets::FindLoaded<USkeletalMesh>(RampageMesh);
    if (!Mesh) return false;
#if WITH_EDITOR
    // Keep the first reveal off screen while the imported slot shaders compile.
    for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
        if (Slot.MaterialInterface && Slot.MaterialInterface->IsCompiling()) return false;
#endif
    return AelorArrivalAssets::FindLoaded<UAnimSequence>(Idle)
        && AelorArrivalAssets::FindLoaded<UAnimSequence>(Run) && AelorArrivalAssets::FindLoaded<UAnimSequence>(Claw)
        && AelorArrivalAssets::FindLoaded<UAnimSequence>(Rip) && AelorArrivalAssets::FindLoaded<UStaticMesh>(RockMesh)
        && AelorArrivalAssets::FindLoaded<UMaterialInterface>(Telegraph);
}

AAelorRiversideRampage::AAelorRiversideRampage()
{
    PrimaryActorTick.bCanEverTick = true;
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    AIControllerClass = AAelorRampageBrain::StaticClass();
    GetCapsuleComponent()->InitCapsuleSize(Radius, HalfHeight);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    // The imported mesh can read an unwritten GPU morph-motion buffer at the CG07 camera cut.
    // This boss uses skeletal poses. Keep morph processing disabled on this component only.
    GetMesh()->bDisableMorphTarget = true;
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -HalfHeight));
    GetMesh()->SetRelativeRotation(FRotator(0, -90, 0));
    GetMesh()->SetRelativeScale3D(FVector(1.25));
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0, 350, 0);
    bUseControllerRotationYaw = false;
}

void AAelorRiversideRampage::BeginPlay()
{
    Super::BeginPlay();
    Home = GetActorLocation();
    auto* BossMesh = GetMesh();
    auto* Asset = AelorArrivalAssets::FindLoaded<USkeletalMesh>(RampageMesh);
    BossMesh->SetSkeletalMesh(Asset);
    PlayPose(Idle, 0.f, true);
    if (!Asset) return;
    TArray<UClothingAssetBase*> Clothing;
    Asset->GetClothingAssetsInUse(Clothing);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Rampage staging asset=%s registered=%d render_state=%d anim=%s morph_targets=%d morph_disabled=%d clothing=%d deformer=%d"),
        *Asset->GetPathName(), BossMesh->IsRegistered(), BossMesh->IsRenderStateCreated(), *GetNameSafe(BossMesh->GetAnimInstance()),
        Asset->GetMorphTargets().Num(), BossMesh->bDisableMorphTarget, Clothing.Num(), BossMesh->HasMeshDeformer());
    if (const FSkeletalMeshRenderData* RenderData = BossMesh->GetSkeletalMeshRenderData())
    {
        for (int32 Index = 0; Index < RenderData->LODRenderData.Num(); ++Index)
        {
            const auto& LOD = RenderData->LODRenderData[Index];
            const auto* Weights = BossMesh->GetSkinWeightBuffer(Index);
            UE_LOG(LogTemp, Display, TEXT("Aelor: Rampage LOD=%d sections=%d vertices=%u weight_vertices=%u max_influences=%u skin_cache_allowed=%d"),
                Index, LOD.RenderSections.Num(), LOD.GetNumVertices(), Weights ? Weights->GetNumVertices() : 0u,
                Weights ? Weights->GetMaxBoneInfluences() : 0u, BossMesh->IsSkinCacheAllowed(Index));
        }
    }
}

void AAelorRiversideRampage::EndPlay(EEndPlayReason::Type Reason)
{
    CancelAttack();
    for (const auto& Entry : ImpactEffects)
        if (auto* Effect = Entry.Get()) Effect->DestroyComponent();
    ImpactEffects.Reset();
    Super::EndPlay(Reason);
}

AAelorOpeningController* AAelorRiversideRampage::Opening() const
{
    return Cast<AAelorOpeningController>(GetWorld()->GetFirstPlayerController());
}

bool AAelorRiversideRampage::CanAct() const
{
    const auto* PC = Opening();
    return Health > 0 && PC && PC->CanFightRiverside(*this);
}

bool AAelorRiversideRampage::IsBusy() const { return Attack != EAttack::None || GetWorld()->GetTimeSeconds() < RecoverUntil; }
bool AAelorRiversideRampage::IsEngaged() const
{
    const auto* PC = Opening();
    const APawn* Hero = PC ? PC->GetPawn() : nullptr;
    return CanAct() && Hero && FVector::DistSquared2D(Home, Hero->GetActorLocation()) <= FMath::Square(Leash)
        && GetWorld()->GetTimeSeconds() < EngagedUntil;
}
float AAelorRiversideRampage::HealthFraction() const { return Health / 510.f; }
FText AAelorRiversideRampage::EncounterName() const { return LOCTEXT("Rampage", "The Rift Rampage"); }

void AAelorRiversideRampage::MarkEngaged() { EngagedUntil = GetWorld()->GetTimeSeconds() + 4.; }

bool AAelorRiversideRampage::ReceiveStrike(APawn& Source, int32 Damage)
{
    auto* PC = Opening();
    if (!CanAct() || !PC || PC->GetPawn() != &Source || Damage <= 0 ||
        FVector::DistSquared2D(Home, Source.GetActorLocation()) > FMath::Square(Leash)) return false;
    const int32 Previous = Health;
    Health = FMath::Max(0, Health - Damage);
    MarkEngaged();
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage hit hp=%d previous=%d phase=%d"), Health, Previous, Phase());
    if (Health == 0)
    {
        PlayDefeat();
        GetCharacterMovement()->DisableMovement();
        GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        PC->OnRiversideRampageDefeated(*this);
    }
    else if (!bEnraged && Health <= 255)
    {
        bEnraged = true;
        PC->BeginRiversideBossScene(*this, true);
    }
    return true;
}

void AAelorRiversideRampage::PlayPose(const TCHAR* Path, float Duration, bool bLoop)
{
    const FName Pose(Path);
    if (CurrentPose == Pose && bLoop) return;
    if (auto* Anim = AelorArrivalAssets::FindLoaded<UAnimSequence>(Path))
    {
        const auto* SkeletalAsset = GetMesh()->GetSkeletalMeshAsset();
        if (!SkeletalAsset || !Anim->GetSkeleton() ||
            (Anim->GetSkeleton() != SkeletalAsset->GetSkeleton() &&
                !Anim->GetSkeleton()->IsCompatibleMesh(SkeletalAsset))) return;
        CurrentPose = Pose;
        GetMesh()->PlayAnimation(Anim, bLoop);
        if (Duration > 0.f) GetMesh()->SetPlayRate(Anim->GetPlayLength() / Duration);
    }
}

void AAelorRiversideRampage::StopCombatMotion()
{
    CancelAttack();
    if (auto* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    if (SceneVoice) SceneVoice->Stop();
    SceneVoice = nullptr;
}

void AAelorRiversideRampage::HoldForScene(bool bPhaseTwo)
{
    StopCombatMotion();
    PlayPose(bPhaseTwo ? Enrage : Rip, bPhaseTwo ? 4.6f : 2.3f);
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(bPhaseTwo ? EnrageRoar : Effort))
        SceneVoice = UGameplayStatics::SpawnSoundAttached(Sound, GetMesh());
    if (bPhaseTwo && !EnrageLight)
    {
        EnrageLight = NewObject<UPointLightComponent>(this);
        EnrageLight->SetupAttachment(GetRootComponent());
        EnrageLight->SetRelativeLocation(FVector(0, 0, 90));
        EnrageLight->SetLightColor(FLinearColor(1.f, .20f, .055f));
        EnrageLight->SetIntensity(4300.f);
        EnrageLight->SetAttenuationRadius(880.f);
        EnrageLight->SetCastShadows(false);
        EnrageLight->RegisterComponent();
        PlayImpact(GetActorLocation() - FVector(0, 0, HalfHeight - 15.f), FVector::UpVector,
            AelorSwordAssets::Stone, .8f);
    }
}

void AAelorRiversideRampage::PlayDefeat()
{
    StopCombatMotion();
    if (EnrageLight) { EnrageLight->DestroyComponent(); EnrageLight = nullptr; }
    PlayPose(Death, 0.f);
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(DeathVoice))
        UGameplayStatics::SpawnSoundAttached(Sound, GetMesh());
}

void AAelorRiversideRampage::ArmAfterScene()
{
    if (SceneVoice) SceneVoice->Stop();
    SceneVoice = nullptr;
    RecoverUntil = GetWorld()->GetTimeSeconds() + 1.25;
    MarkEngaged();
}

bool AAelorRiversideRampage::TryBeginAttack(APawn& Target)
{
    if (IsBusy() || !CanAct() || !HasClearLine(*this, Target)) return false;
    const FVector Offset = Target.GetActorLocation() - GetActorLocation();
    const double Distance = Offset.Size2D();
    if (Distance > 1500. || FVector::DistSquared2D(Home, Target.GetActorLocation()) > FMath::Square(Leash))
        return false;
    const FVector Direction = Offset.GetSafeNormal2D();
    const bool bAtContactHeight = FMath::Abs(Offset.Z) < ClawHeight;
    if (bEnraged && bAtContactHeight && Distance <= QuakeReach && (AttackCount + 1) % 3 == 0)
        Attack = EAttack::Quake;
    else if (bAtContactHeight && Distance <= ClawReach)
        Attack = bEnraged ? EAttack::Rake : EAttack::Claw;
    else if (Distance >= RockMinRange)
        Attack = EAttack::Rock;
    else if (!Direction.IsNearlyZero() && CanPounceAt(Target, Direction))
        Attack = EAttack::Pounce;
    else
        return false;

    ++AttackCount;
    Aim = Target.GetActorLocation();
    AttackTarget = &Target;
    AttackDirection = Direction;
    SetActorRotation(AttackDirection.Rotation());
    GetCharacterMovement()->StopMovementImmediately();
    Elapsed = 0.f;
    HitsResolved = 0;
    bRockReleased = false;
    PounceDistance = 0.f;
    Windup = Attack == EAttack::Rock || Attack == EAttack::Quake ? .95f : .62f;
    const TCHAR* Pose = Claw;
    const TCHAR* Tell = Snarl;
    float PoseDuration = Windup + .45f;
    switch (Attack)
    {
        case EAttack::Pounce: Pose = PouncePose; Tell = PounceTell; PoseDuration = Windup; break;
        case EAttack::Quake: Pose = QuakePose; Tell = QuakeTell; PoseDuration = Windup; break;
        case EAttack::Rock: Pose = Rip; Tell = Effort; break;
        default: break;
    }
    PlayPose(Pose, PoseDuration);
    if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(Tell))
        AttackVoice = UGameplayStatics::SpawnSoundAttached(Sound, GetRootComponent(), NAME_None,
            FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, true,
            .85f, 1.f, 0.f, AelorArrivalAssets::FindLoaded<USoundAttenuation>(TellAttenuation));

    if (Attack == EAttack::Rock || Attack == EAttack::Quake)
    {
        const FVector At = Attack == EAttack::Rock ? Aim : GetActorLocation();
        const float Size = Attack == EAttack::Rock ? 125.f : QuakeFirstRadius;
        Warning = UGameplayStatics::SpawnDecalAtLocation(this,
            AelorArrivalAssets::FindLoaded<UMaterialInterface>(Telegraph), FVector(185.f, Size, Size),
            At, FRotator(-90, 0, 0), 0.f);
    }
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage windup phase=%d attack=%d range=%.0f pose=%s cue=%s audio_playing=%d world_time=%.3f"),
        Phase(), static_cast<int32>(Attack), Distance, *CurrentPose.ToString(), Tell,
        AttackVoice && AttackVoice->IsPlaying(), GetWorld()->GetTimeSeconds());
    return true;
}

void AAelorRiversideRampage::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (Attack == EAttack::None)
    {
        if (CanAct() && !IsBusy()) PlayPose(GetVelocity().SizeSquared2D() > 100. ? Run : Idle, 0.f, true);
        return;
    }
    auto* Target = AttackTarget.Get();
    if (!CanAct() || !Target ||
        FVector::DistSquared2D(Home, Target->GetActorLocation()) > FMath::Square(Leash))
    {
        CancelAttack();
        return;
    }
    Elapsed += DeltaSeconds;
    if (Elapsed < Windup) return;
    ResolveAttack(*Target, DeltaSeconds);
}

void AAelorRiversideRampage::ResolveAttack(APawn& Target, float DeltaSeconds)
{
    if (Attack == EAttack::Rock)
    {
        ResolveRock(Target, DeltaSeconds);
        return;
    }
    if (Attack == EAttack::Pounce)
    {
        if (PounceDistance == 0.f) PlayPose(PounceFlight, PounceSeconds);
        if (StepPounce(Target)) return;
    }
    else
    {
        const int32 MaxHits = Attack == EAttack::Claw ? 1 : Attack == EAttack::Rake ? 2 : QuakeWaves;
        if (Elapsed < Windup + HitsResolved * .58f) return;
        const bool bWave = Attack == EAttack::Quake;
        const float Reach = bWave ? QuakeFirstRadius + QuakeExpansion * HitsResolved : ClawReach;
        if (bWave)
        {
            if (HitsResolved == 0) PlayPose(QuakeImpact, 1.16f);
            const FVector Ground = GetActorLocation() - FVector(0, 0, HalfHeight - 15.f);
            if (auto* Sound = AelorArrivalAssets::FindLoaded<USoundBase>(QuakeGroundImpact))
                UGameplayStatics::PlaySoundAtLocation(this, Sound, Ground, GetActorRotation(),
                    .78f, 1.f - .08f * HitsResolved, 0.f,
                    AelorArrivalAssets::FindLoaded<USoundAttenuation>(TellAttenuation));
            UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage quake wave=%d radius_cm=%.0f"),
                HitsResolved + 1, Reach);
        }
        const FVector Offset = Target.GetActorLocation() - GetActorLocation();
        const bool bInArc = bWave || FVector::DotProduct(Offset.GetSafeNormal2D(), AttackDirection) >= .30;
        if (bInArc && Offset.SizeSquared2D() <= FMath::Square(Reach) && FMath::Abs(Offset.Z) < ClawHeight &&
            HasClearLine(*this, Target))
        {
            if (auto* PC = Opening(); PC && PC->TakeRiversideHit(*this, bWave ? 18 : 22, !bWave))
                PlayImpact(Target.GetActorLocation(), -Offset.GetSafeNormal2D(), AelorSwordAssets::Flesh, .8f);
        }
        // The defender can cancel a committed claw or rake from the contact callback.
        if (Attack == EAttack::None) return;
        if (++HitsResolved < MaxHits)
        {
            if (!bWave) PlayPose(Claw, .58f);
            else if (Warning)
                Warning->DecalSize = FVector(185, Reach + QuakeExpansion, Reach + QuakeExpansion);
            return;
        }
    }
    CancelAttack();
}

bool AAelorRiversideRampage::FindPounceStep(const FVector& From, const FVector& Direction,
    float Step, const APawn& Target, FVector& Landing) const
{
    const FVector Next = From + Direction * Step;
    if (FVector::DistSquared2D(Next, Home) > FMath::Square(Leash)) return false;

    FCollisionQueryParams Query(SCENE_QUERY_STAT(RampagePounceFloor), false, this);
    Query.AddIgnoredActor(&Target);
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Next, Next - FVector(0, 0, HalfHeight + 43.f),
        ECC_Visibility, Query) || !Floor.GetActor() || Floor.GetActor()->GetLevel() != GetLevel() ||
        Floor.ImpactNormal.Z < .65) return false;

    Landing = FVector(Next.X, Next.Y, Floor.ImpactPoint.Z + HalfHeight + 2.f);
    return true;
}

bool AAelorRiversideRampage::CanPounceAt(const APawn& Target, const FVector& Direction) const
{
    const auto* Body = GetCapsuleComponent();
    const auto* TargetBody = Cast<UPrimitiveComponent>(Target.GetRootComponent());
    if (!TargetBody || FVector::Dist2D(GetActorLocation(), Target.GetActorLocation()) >
        PounceTravel + Body->GetScaledCapsuleRadius() + TargetBody->Bounds.SphereRadius)
        return false;

    FVector From = GetActorLocation();
    const FCollisionShape Shape = Body->GetCollisionShape();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(RampagePouncePreview), false, this);
    const FCollisionResponseParams Response(Body->GetCollisionResponseToChannels());
    for (float Remaining = PounceTravel; Remaining > KINDA_SMALL_NUMBER;)
    {
        const float Step = FMath::Min(Remaining, PounceStep);
        FVector Landing;
        if (!FindPounceStep(From, Direction, Step, Target, Landing)) return false;
        FHitResult Hit;
        if (GetWorld()->SweepSingleByChannel(Hit, From, Landing, Body->GetComponentQuat(),
            Body->GetCollisionObjectType(), Shape, Query, Response))
            return !Hit.bStartPenetrating && Hit.GetActor() == &Target;
        From = Landing;
        Remaining -= Step;
    }
    return false;
}

bool AAelorRiversideRampage::StepPounce(APawn& Target)
{
    const float TravelNow = FMath::Min(PounceTravel, (Elapsed - Windup) * PounceSpeed);
    while (TravelNow - PounceDistance > KINDA_SMALL_NUMBER)
    {
        const float Step = FMath::Min(PounceStep, TravelNow - PounceDistance);
        FVector Landing;
        if (!FindPounceStep(GetActorLocation(), AttackDirection, Step, Target, Landing)) return false;
        FHitResult Contact;
        SetActorLocation(Landing, true, &Contact);
        if (Contact.bBlockingHit)
        {
            const bool bReachedTarget = Contact.GetActor() == &Target && HasClearLine(*this, Target);
            auto* PC = Opening();
            const bool bDamaged = bReachedTarget && PC && PC->TakeRiversideHit(*this, 27);
            if (bDamaged)
                PlayImpact(Contact.ImpactPoint, Contact.ImpactNormal, AelorSwordAssets::Flesh, 1.f);
            UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage pounce blocked target_contact=%d damaged=%d"),
                bReachedTarget, bDamaged);
            return false;
        }
        PounceDistance += Step;
    }
    return TravelNow < PounceTravel;
}

void AAelorRiversideRampage::ResolveRock(APawn& Target, float DeltaSeconds)
{
    const FVector Gravity(0, 0, -690);
    if (!bRockReleased)
    {
        if (Warning) { Warning->DestroyComponent(); Warning = nullptr; }
        if (!HasClearLine(*this, Target)) { CancelAttack(); return; }
        bRockReleased = true;
        RockPosition = GetActorLocation() + AttackDirection * 115 + FVector(0, 0, 92);
        constexpr float Flight = .85f;
        RockVelocity = (Aim - RockPosition - Gravity * (.5f * Flight * Flight)) / Flight;
        if (auto* Visual = NewObject<UStaticMeshComponent>(this))
        {
            auto* Model = AelorArrivalAssets::FindLoaded<UStaticMesh>(RockMesh);
            Visual->SetStaticMesh(Model);
            Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Visual->SetMobility(EComponentMobility::Movable);
            Visual->SetWorldLocation(RockPosition);
            Visual->SetWorldScale3D(FVector(36. / FMath::Max(1., static_cast<double>(Model->GetBounds().SphereRadius))));
            Visual->RegisterComponent();
            RockVisual = Visual;
        }
        return;
    }

    FCollisionQueryParams Query(SCENE_QUERY_STAT(RampageRockSweep), false, this);
    const auto Shape = FCollisionShape::MakeSphere(36.f);
    for (float Remaining = FMath::Min(DeltaSeconds, 1.5f); Remaining > KINDA_SMALL_NUMBER;)
    {
        const float Step = FMath::Min(Remaining, 1.f / 60.f);
        Remaining -= Step;
        const FVector Next = RockPosition + RockVelocity * Step + Gravity * (.5f * Step * Step);
        FHitResult Hit, PawnHit;
        bool bHit = GetWorld()->SweepSingleByChannel(Hit, RockPosition, Next, FQuat::Identity,
            ECC_Visibility, Shape, Query);
        if (GetWorld()->SweepSingleByObjectType(PawnHit, RockPosition, Next, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_Pawn), Shape, Query) && (!bHit || PawnHit.Time < Hit.Time))
        {
            Hit = PawnHit;
            bHit = true;
        }
        if (bHit)
        {
            if (Hit.GetActor() == &Target)
            {
                if (auto* PC = Opening(); PC && PC->TakeRiversideHit(*this, 30))
                    PlayImpact(Hit.ImpactPoint, Hit.ImpactNormal, AelorSwordAssets::Flesh, 1.f);
            }
            else
            {
                PlayImpact(Hit.ImpactPoint, Hit.ImpactNormal, AelorSwordAssets::Stone, .8f);
            }
            CancelAttack();
            return;
        }
        RockPosition = Next;
        RockVelocity += Gravity * Step;
    }
    if (RockVisual) RockVisual->SetWorldLocation(RockPosition);
    if (Elapsed > Windup + 1.65f) CancelAttack();
}

void AAelorRiversideRampage::PlayImpact(const FVector& At, const FVector& Normal,
    const TCHAR* EffectPath, float Scale)
{
    auto* System = AelorArrivalAssets::FindLoaded<UNiagaraSystem>(EffectPath);
    if (!System) return;

    ImpactEffects.RemoveAll([](const auto& Entry) { return !Entry.IsValid(); });
    if (auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, At, Normal.Rotation(),
        FVector(Scale), true, false, ENCPoolMethod::None))
    {
        Effect->SetSystemFixedBounds(FBox(FVector(-350.f), FVector(350.f)));
        Effect->Activate();
        ImpactEffects.Add(Effect);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage impact phase=%d attack=%d effect=%s"),
            Phase(), static_cast<int32>(Attack), *System->GetName());
    }
}

bool AAelorRiversideRampage::RecoilFromParry(const APawn& Defender)
{
    if ((Attack != EAttack::Claw && Attack != EAttack::Rake) ||
        AttackTarget.Get() != &Defender || Elapsed < Windup || !CanAct()) return false;

    StopCombatMotion();
    RecoverUntil = GetWorld()->GetTimeSeconds() + ParryRecovery;
    PlayPose(Idle, 0.f, true);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside Rampage claw parried phase=%d recovery_s=%.2f time=%.3f"),
        Phase(), ParryRecovery, GetWorld()->GetTimeSeconds());
    return true;
}

void AAelorRiversideRampage::CancelAttack()
{
    const EAttack PreviousAttack = Attack;
    Attack = EAttack::None;
    AttackTarget.Reset();
    if (IsValid(AttackVoice)) AttackVoice->Stop();
    AttackVoice = nullptr;
    if (Warning) { Warning->DestroyComponent(); Warning = nullptr; }
    if (RockVisual) { RockVisual->DestroyComponent(); RockVisual = nullptr; }
    if (PreviousAttack != EAttack::None)
    {
        const double Recovery = PreviousAttack == EAttack::Quake ? QuakeRecovery :
            PreviousAttack == EAttack::Pounce ? 1.28 : bEnraged ? .72 : 1.10;
        RecoverUntil = GetWorld()->GetTimeSeconds() + Recovery;
    }
}

#undef LOCTEXT_NAMESPACE
