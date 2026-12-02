#include "Chapters/Ch02_Meadow.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Components/WidgetComponent.h"
#include "UI/AelorOpeningUI.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/AelorBowCombat.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "Engine/StaticMesh.h"
#include "NavigationSystem.h"

#include "Animation/AnimSequence.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "Perception/AISense_Sight.h"
#include "AISystem.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
const FName TargetKey(TEXT("TargetActor")), LastKey(TEXT("LastKnownLocation")), SightKey(TEXT("HasLineOfSight")),
    HeardKey(TEXT("HearingAlert")), HomeKey(TEXT("HomeLocation")), RangeKey(TEXT("LeashRadius")),
    RoleKey(TEXT("TacticalRole")), CooldownKey(TEXT("AttackCooldown")), StaggerKey(TEXT("StaggerCount")),
    SearchKey(TEXT("Investigating")), CampKey(TEXT("GroupAlert")), TokenKey(TEXT("HasAttackToken"));
constexpr float Leash = 1180.f;
constexpr float HitReach = 161.f;
float LeashFor(const AAelorMeadowGuard& Guard)
{
    if (const auto* Boss = Cast<AAelorStoneBridgeCaptain>(&Guard)) return Boss->IsGuardian() ? 1140.f : 980.f;
    return Guard.MeadowId.IsNone() ? Leash : 1810.f;
}

AAelorOpeningController* LocalController(const AActor& Actor)
{
    const auto* World = Actor.GetWorld();
    return World ? Cast<AAelorOpeningController>(World->GetFirstPlayerController()) : nullptr;
}

bool ClearSight(const AActor& From, const AActor& To)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeadowSight), false, &From);
    FHitResult Hit;
    const FVector Eyes(0, 0, 48);
    return !From.GetWorld()->LineTraceSingleByChannel(Hit, From.GetActorLocation() + Eyes,
        To.GetActorLocation() + FVector(0, 0, 28), ECC_Visibility, Query) || Hit.GetActor() == &To;
}
}

void UAelorMeadowGuardTask::SetBranch(EMeadowGuardBranch Branch)
{
    Action = Branch;
    const TCHAR* Names[] = {TEXT("Hold during windup or recovery"), TEXT("Pursue visible target / wind up"),
        TEXT("Investigate last known position"), TEXT("Return and patrol at home")};
    NodeName = Names[static_cast<int32>(Branch)];
}

EBTNodeResult::Type UAelorMeadowGuardTask::ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory)
{
    auto* Brain = Cast<AAelorMeadowGuardBrain>(Owner.GetAIOwner());
    return Brain && Brain->RunBranch(Action) ? EBTNodeResult::Succeeded : EBTNodeResult::Failed;
}

AAelorMeadowGuardBrain::AAelorMeadowGuardBrain()
{
    Senses = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("CampPerception"));
    SetPerceptionComponent(*Senses);
    Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
    Sight->SightRadius = 890.f;
    Sight->LoseSightRadius = 1070.f;
    Sight->PeripheralVisionAngleDegrees = 83.f;
    Sight->DetectionByAffiliation.bDetectEnemies = true;
    Sight->DetectionByAffiliation.bDetectFriendlies = true;
    Sight->DetectionByAffiliation.bDetectNeutrals = true;
    Sight->SetMaxAge(2.f);
    Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("Hearing"));
    Hearing->HearingRange = 900.f;
    Hearing->DetectionByAffiliation.bDetectEnemies = true;
    Hearing->DetectionByAffiliation.bDetectFriendlies = true;
    Hearing->DetectionByAffiliation.bDetectNeutrals = true;
    Hearing->SetMaxAge(3.f);
    Senses->ConfigureSense(*Sight);
    Senses->ConfigureSense(*Hearing);
    Senses->SetDominantSense(Sight->GetSenseImplementation());
    Senses->OnTargetPerceptionUpdated.AddDynamic(this, &AAelorMeadowGuardBrain::OnSensed);
}

void AAelorMeadowGuardBrain::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    Home = InPawn->GetActorLocation();
    const auto* Guard = CastChecked<AAelorMeadowGuard>(InPawn);
    const bool bCaptain = Guard->IsBridgeCaptain();
    if (Guard->Role == EMeadowTacticalRole::Archer)
    {
        Sight->SightRadius = 1500.f;
        Sight->LoseSightRadius = 1710.f;
        Senses->ConfigureSense(*Sight);
    }
    const auto* Boss = Cast<AAelorStoneBridgeCaptain>(Guard);
    const bool bGuardian = Boss && Boss->IsGuardian();
    Tree = NewObject<UBehaviorTree>(this, bGuardian ? TEXT("CorruptedGuardianTree") :
        bCaptain ? TEXT("StoneBridgeCaptainTree") : TEXT("SlopeSentryTree"));
    Tree->BlackboardAsset = NewObject<UBlackboardData>(Tree, bCaptain ? TEXT("StoneBridgeBlackboard") : TEXT("SlopeSentryBlackboard"));
    auto AddKey = [&](FName Key, UClass* Type)
    {
        auto& Entry = Tree->BlackboardAsset->Keys.AddDefaulted_GetRef();
        Entry.EntryName = Key;
        Entry.KeyType = NewObject<UBlackboardKeyType>(Tree->BlackboardAsset, Type);
        if (auto* ObjectType = Cast<UBlackboardKeyType_Object>(Entry.KeyType)) ObjectType->BaseClass = APawn::StaticClass();
    };
    AddKey(TargetKey, UBlackboardKeyType_Object::StaticClass());
    for (const FName Key : {LastKey, HomeKey}) AddKey(Key, UBlackboardKeyType_Vector::StaticClass());
    for (const FName Key : {SightKey, HeardKey, SearchKey, CampKey, TokenKey}) AddKey(Key, UBlackboardKeyType_Bool::StaticClass());
    for (const FName Key : {RangeKey, CooldownKey}) AddKey(Key, UBlackboardKeyType_Float::StaticClass());
    for (const FName Key : {RoleKey, StaggerKey}) AddKey(Key, UBlackboardKeyType_Int::StaticClass());
    Tree->RootNode = NewObject<UBTComposite_Selector>(Tree, TEXT("SentryPriorities"));
    for (const auto Branch : {EMeadowGuardBranch::Recover, EMeadowGuardBranch::Engage,
        EMeadowGuardBranch::Search, EMeadowGuardBranch::Patrol})
    {
        // Each priority branch ends in a latent wait so path updates are bounded.
        auto* SequenceClass = UBTComposite_Sequence::StaticClass();
        auto* Sequence = NewObject<UBTCompositeNode>(Tree, SequenceClass);
        Tree->RootNode->Children.AddDefaulted_GetRef().ChildComposite = Sequence;
        auto* Task = NewObject<UAelorMeadowGuardTask>(Tree);
        Task->SetBranch(Branch);
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Task;
        auto* Wait = NewObject<UBTTask_Wait>(Tree);
        Wait->WaitTime = .24f;
        Wait->RandomDeviation = 0.f;
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Wait;
    }
    if (RunBehaviorTree(Tree))
    {
        GetBlackboardComponent()->SetValueAsVector(HomeKey, Home);
        GetBlackboardComponent()->SetValueAsFloat(RangeKey, LeashFor(*Guard));
        GetBlackboardComponent()->SetValueAsInt(RoleKey, bGuardian ? 6 : bCaptain ? 5 : static_cast<int32>(Guard->Role));
        GetWorldTimerManager().SetTimer(SenseTimer, this, &AAelorMeadowGuardBrain::UpdateBlackboard, .22f, true);
    }
}

void AAelorMeadowGuardBrain::OnUnPossess()
{
    StopGuard();
    Super::OnUnPossess();
}

void AAelorMeadowGuardBrain::StopGuard()
{
    if (auto* Guard = Cast<AAelorMeadowGuard>(GetPawn())) Guard->LoseAttackTarget();
    GetWorldTimerManager().ClearTimer(SenseTimer);
    StopMovement();
    if (auto* Brain = GetBrainComponent()) Brain->StopLogic(TEXT("Sentry inactive"));
}

void AAelorMeadowGuardBrain::OnSensed(AActor* Actor, FAIStimulus Stimulus)
{
    auto* G = Cast<AAelorMeadowGuard>(GetPawn());
    auto* PC = LocalController(*this);
    auto* BB = GetBlackboardComponent();
    if (!G || !PC || !BB || Actor != PC->GetPawn() || !PC->IsRouteGuardActive(*G) ||
        !Stimulus.WasSuccessfullySensed() || FVector::DistSquared2D(Home, Stimulus.StimulusLocation) > FMath::Square(LeashFor(*G)))
        return;
    if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>())
    {
        HeardUntil = GetWorld()->GetTimeSeconds() + 2.8;
        if (!BB->GetValueAsBool(SightKey))
            BB->SetValueAsVector(LastKey, Stimulus.StimulusLocation);
        SearchUntil = FMath::Max(SearchUntil, HeardUntil + 1.4);
    }
}

void AAelorMeadowGuardBrain::ReceiveCampAlert(const FVector& KnownPosition)
{
    auto* BB = GetBlackboardComponent();
    const auto* Guard = Cast<AAelorMeadowGuard>(GetPawn());
    if (!BB || !Guard || BB->GetValueAsBool(SightKey) ||
        FVector::DistSquared2D(Home, KnownPosition) > FMath::Square(LeashFor(*Guard))) return;
    CampAlertUntil = GetWorld()->GetTimeSeconds() + 4.3;
    SearchUntil = FMath::Max(SearchUntil, CampAlertUntil);
    BB->SetValueAsVector(LastKey, KnownPosition);
    BB->SetValueAsBool(CampKey, true);
    BB->SetValueAsBool(SearchKey, true);
}

void AAelorMeadowGuardBrain::UpdateBlackboard()
{
    auto* BB = GetBlackboardComponent();
    auto* G = Cast<AAelorMeadowGuard>(GetPawn());
    auto* PC = LocalController(*this);
    if (!BB || !G || !PC) return;
    APawn* Target = PC->GetPawn();
    const double Now = GetWorld()->GetTimeSeconds();
    TArray<AActor*> Seen;
    Senses->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Seen);
    const bool bVisible = PC->IsRouteGuardActive(*G) && IsValid(Target) && Seen.Contains(Target) &&
        FVector::DistSquared2D(Home, Target->GetActorLocation()) < FMath::Square(LeashFor(*G)) &&
        FVector::DistSquared2D(Home, G->GetActorLocation()) < FMath::Square(LeashFor(*G) + 90.f) && ClearSight(*G, *Target);
    const bool bPreviouslyVisible = BB->GetValueAsBool(SightKey);
    BB->SetValueAsBool(SightKey, bVisible);
    BB->SetValueAsBool(CampKey, Now < CampAlertUntil);
    BB->SetValueAsBool(TokenKey, PC->HoldsMeadowAttack(*G));
    BB->SetValueAsBool(HeardKey, Now < HeardUntil);
    BB->SetValueAsFloat(CooldownKey, FMath::Max(0., G->CooldownUntil() - Now));
    BB->SetValueAsInt(StaggerKey, G->StaggerCount());
    if (bVisible)
    {
        BB->SetValueAsObject(TargetKey, Target);
        BB->SetValueAsVector(LastKey, Target->GetActorLocation());
        SearchUntil = Now + 4.3;
        if (!bPreviouslyVisible) PC->AlertSlopeCamp(*G, Target->GetActorLocation());
    }
    else
    {
        if (bPreviouslyVisible || PC->HoldsMeadowAttack(*G)) G->LoseAttackTarget();
        BB->ClearValue(TargetKey);
        ClearFocus(EAIFocusPriority::Gameplay);
    }
    BB->SetValueAsBool(SearchKey, !bVisible && Now < SearchUntil);
}

void AAelorMeadowGuardBrain::MoveOnNav(const FVector& Destination, float Radius, float Speed)
{
    auto* G = CastChecked<ACharacter>(GetPawn());
    G->GetCharacterMovement()->MaxWalkSpeed = Speed;
    if (GetMoveStatus() != EPathFollowingStatus::Moving || FVector::DistSquared2D(Destination, LastMove) > FMath::Square(80.f))
    {
        LastMove = Destination;
        MoveToLocation(Destination, Radius, false, true, true, false, nullptr, false);
    }
}

void AAelorMeadowGuardBrain::RequestCombatPosition()
{
    auto* Guard = Cast<AAelorMeadowGuard>(GetPawn());
    const auto* Query = AelorArrivalAssets::FindLoaded<UEnvQuery>(AelorArrivalAssets::FlankQuery);
    const double Now = GetWorld()->GetTimeSeconds();
    const auto* BB = GetBlackboardComponent();
    if (!Guard || !BB || !BB->GetValueAsBool(SightKey) || bCombatPositionPending || Now < NextPositionQuery) return;
    NextPositionQuery = Now + .55;
    if (!Query) return;
    FEnvQueryRequest Request(Query, Guard);
    const bool bArcher = Guard->Role == EMeadowTacticalRole::Archer;
    Request.SetFloatParam(TEXT("Min Flank Distance"), bArcher ? 680.f : 300.f);
    Request.SetFloatParam(TEXT("Max Flank Distance"), bArcher ? 1160.f : 500.f);
    bCombatPositionPending = Request.Execute(EEnvQueryRunMode::AllMatching, this,
        &AAelorMeadowGuardBrain::OnCombatPosition) != INDEX_NONE;
}

void AAelorMeadowGuardBrain::OnCombatPosition(TSharedPtr<FEnvQueryResult> Result)
{
    bCombatPositionPending = false;
    const auto* Guard = Cast<AAelorMeadowGuard>(GetPawn());
    const auto* PC = LocalController(*this);
    const APawn* Target = PC ? PC->GetPawn<APawn>() : nullptr;
    if (!Result || !Result->IsSuccessful() || !Guard || !Target || !PC->IsRouteGuardActive(*Guard) ||
        Guard->IsRecovering() || !GetBlackboardComponent()->GetValueAsBool(SightKey) || !ClearSight(*Guard, *Target)) return;
    const bool bArcher = Guard->Role == EMeadowTacticalRole::Archer;
    if (!bArcher && PC->MeadowAttackBudgetAvailable()) return;
    const FVector TargetLocation = Target->GetActorLocation();
    const FVector Side = (Guard->GetActorLocation() - TargetLocation).GetSafeNormal2D();
    double BestScore = -TNumericLimits<double>::Max();
    FVector Best = FVector::ZeroVector;
    for (int32 Index = 0; Index < Result->Items.Num(); ++Index)
    {
        const FVector Candidate = Result->GetItemAsLocation(Index);
        const double Range = FVector::Dist2D(Candidate, TargetLocation);
        if (Range < (bArcher ? 610.f : 300.f) || Range > (bArcher ? 1260.f : 500.f) ||
            FVector::DistSquared2D(Candidate, Home) > FMath::Square(LeashFor(*Guard))) continue;
        if (bArcher)
        {
            FHitResult Contact;
            FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MeadowArcherPosition), false, Guard);
            if (GetWorld()->LineTraceSingleByChannel(Contact, Candidate + FVector(0, 0, 137),
                TargetLocation, ECC_Visibility, QueryParams) && Contact.GetActor() != Target) continue;
        }
        const double Angle = FVector::DotProduct(Side, (Candidate - TargetLocation).GetSafeNormal2D());
        const double Score = Result->GetItemScore(Index) - FMath::Abs(Angle - .65) -
            FVector::Dist2D(Candidate, Guard->GetActorLocation()) / 1700.;
        if (Score > BestScore) { BestScore = Score; Best = Candidate; }
    }
    if (BestScore > -TNumericLimits<double>::Max()) MoveOnNav(Best, 55.f, bArcher ? 365.f : 285.f);
}

void AAelorMeadowGuardBrain::NoteBranch(EMeadowGuardBranch Branch)
{
    if (LastBranch.IsSet() && LastBranch.GetValue() == Branch) return;
    LastBranch = Branch;
    const TCHAR* Names[] = {TEXT("recover"), TEXT("engage"), TEXT("search"), TEXT("patrol")};
    const auto* Sentry = Cast<AAelorMeadowGuard>(GetPawn());
    if (Sentry && Sentry->IsOutpostGuard())
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: outpost guard=%s branch=%s"),
            *Sentry->OutpostId.ToString(), Names[static_cast<int32>(Branch)]);
    }
    else if (Sentry && Sentry->IsBridgeCaptain())
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: %s branch=%s"),
            *CastChecked<AAelorStoneBridgeCaptain>(Sentry)->EncounterName().ToString(), Names[static_cast<int32>(Branch)]);
    }
    else
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow guard=%s branch=%s"),
            Sentry ? *Sentry->MeadowId.ToString() : TEXT("unknown"), Names[static_cast<int32>(Branch)]);
    }
}

bool AAelorMeadowGuardBrain::RunBranch(EMeadowGuardBranch Action)
{
    auto* G = Cast<AAelorMeadowGuard>(GetPawn());
    auto* BB = GetBlackboardComponent();
    auto* PC = LocalController(*this);
    if (!G || !BB || !PC || !PC->IsRouteGuardActive(*G)) { StopMovement(); return Action == EMeadowGuardBranch::Recover; }
    const FVector Position = G->GetActorLocation();
    switch (Action)
    {
        case EMeadowGuardBranch::Recover:
            if (!G->IsRecovering()) return false;
            StopMovement();
            NoteBranch(Action);
            return true;
        case EMeadowGuardBranch::Engage:
            if (auto* Target = Cast<APawn>(BB->GetValueAsObject(TargetKey)); IsValid(Target) &&
                BB->GetValueAsBool(SightKey) && ClearSight(*G, *Target))
            {
                NoteBranch(Action);
                if (G->IsBridgeCaptain())
                {
                    const double Range = FVector::Dist2D(Position, Target->GetActorLocation());
                    if (Range < 620.f && G->TryWindup(*Target)) StopMovement();
                    else if (Range > 150.f) MoveOnNav(Target->GetActorLocation(), 125.f, CastChecked<AAelorStoneBridgeCaptain>(G)->IsGuardian() ? 315.f : 365.f);
                    else StopMovement();
                }
                else if (G->Role == EMeadowTacticalRole::Archer)
                {
                    const double Range = FVector::Dist2D(Position, Target->GetActorLocation());
                    if (Range >= 600.f && Range <= G->AttackReach())
                    {
                        StopMovement();
                        G->TryWindup(*Target);
                    }
                    else RequestCombatPosition();
                }
                else if (!G->IsOutpostGuard() && !PC->MeadowAttackBudgetAvailable())
                {
                    RequestCombatPosition();
                }
                else if (FVector::DistSquared2D(Position, Target->GetActorLocation()) <= FMath::Square(G->AttackReach() - 12.f))
                {
                    StopMovement();
                    G->TryWindup(*Target);
                }
                else MoveOnNav(Target->GetActorLocation(), G->AttackReach() - 30.f,
                    G->Role == EMeadowTacticalRole::Hound ? 510.f : G->Role == EMeadowTacticalRole::Shield ? 330.f : 420.f);
                return true;
            }
            return false;
        case EMeadowGuardBranch::Search:
            if (!BB->GetValueAsBool(SearchKey)) return false;
            if (const FVector Last = BB->GetValueAsVector(LastKey); FAISystem::IsValidLocation(Last))
            {
                NoteBranch(Action);
                if (FVector::DistSquared2D(Position, Last) > FMath::Square(88.f))
                    MoveOnNav(Last, 72.f, 245.f);
                else
                {
                    StopMovement();
                    const double Phase = (SearchUntil - GetWorld()->GetTimeSeconds()) * 2.;
                    G->SetActorRotation(FRotator(0, (Last - Home).Rotation().Yaw + FMath::Sin(Phase) * 45., 0));
                }
                return true;
            }
            return false;
        case EMeadowGuardBranch::Patrol:
        {
            NoteBranch(Action);
            if (G->IsBridgeCaptain())
            {
                if (FVector::DistSquared2D(Position, Home) > FMath::Square(90.f)) MoveOnNav(Home, 72.f, 240.f);
                else StopMovement();
                return true;
            }
            const FVector Other = G->IsOutpostGuard() ? G->OutpostPatrolEnd : Home + FVector(0, 260, 0);
            const FVector Goal = bPatrolFar ? Other : Home;
            if (FVector::DistSquared2D(Position, Goal) < FMath::Square(92.f)) bPatrolFar = !bPatrolFar;
            MoveOnNav(bPatrolFar ? Other : Home, 62.f, 176.f);
            return true;
        }
    }
    return false;
}

AAelorMeadowGuard::AAelorMeadowGuard()
{
    PrimaryActorTick.bCanEverTick = true;
    GetCapsuleComponent()->InitCapsuleSize(43.f, 100.f);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -100), FRotator(0, -90, 0));
    GetMesh()->SetCanEverAffectNavigation(false);
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0, 480, 0);
    bUseControllerRotationYaw = false;
    AIControllerClass = AAelorMeadowGuardBrain::StaticClass();
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

    EnemyHealthWidget = CreateDefaultSubobject<UWidgetComponent>(TEXT("EnemyHealthBar"));
    EnemyHealthWidget->SetupAttachment(GetCapsuleComponent());
    EnemyHealthWidget->SetRelativeLocation(FVector(0, 0, 130));
    EnemyHealthWidget->SetWidgetSpace(EWidgetSpace::Screen);
    EnemyHealthWidget->SetWidgetClass(UAelorRouteHealthWidget::StaticClass());
    EnemyHealthWidget->SetDrawSize(FVector2D(190, 36));
    EnemyHealthWidget->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    EnemyHealthWidget->SetVisibility(false);

    AttackTell = CreateDefaultSubobject<UPointLightComponent>(TEXT("AttackTell"));
    AttackTell->SetupAttachment(GetMesh(), TEXT("hand_r"));
    AttackTell->SetLightColor(FLinearColor(1.f, .35f, .08f));
    AttackTell->SetIntensity(3300.f);
    AttackTell->SetAttenuationRadius(160.f);
    AttackTell->SetCastShadows(false);
    AttackTell->SetVisibility(false);
}

void AAelorMeadowGuard::BeginPlay()
{
    Super::BeginPlay();
    using namespace AelorArrivalAssets;
    GetMesh()->SetSkeletalMesh(FindLoaded<USkeletalMesh>(GuardMesh));
    Idle = FindLoaded<UAnimSequence>(GuardIdle);
    Jog = FindLoaded<UAnimSequence>(GuardJog);
    Attack = FindLoaded<UAnimSequence>(GuardAttack);
    Flinch = FindLoaded<UAnimSequence>(GuardFlinch);
    Death = FindLoaded<UAnimSequence>(GuardDeath);
    TellSfx = FindLoaded<USoundBase>(GuardTell);
    if (Role == EMeadowTacticalRole::Hound)
    {
        GetCapsuleComponent()->SetCapsuleSize(49.f, 52.f);
        GetMesh()->SetRelativeLocation(FVector(0, 0, -52));
        EnemyHealthWidget->SetRelativeLocation(FVector(0, 0, 66));
        AttackTell->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
        GetMesh()->SetSkeletalMesh(FindLoaded<USkeletalMesh>(WolfMesh));
        Idle = FindLoaded<UAnimSequence>(WolfIdle);
        Walk = FindLoaded<UAnimSequence>(WolfWalk);
        Jog = FindLoaded<UAnimSequence>(WolfRun);
        Attack = FindLoaded<UAnimSequence>(WolfBite);
        Flinch = FindLoaded<UAnimSequence>(WolfHit);
        Death = FindLoaded<UAnimSequence>(WolfDeath);
        SetStartingHealth(68);
    }
    else if (Role == EMeadowTacticalRole::Archer)
    {
        GetMesh()->SetSkeletalMesh(FindLoaded<USkeletalMesh>(SparrowMesh));
        Idle = FindLoaded<UAnimSequence>(SparrowIdle);
        Jog = FindLoaded<UAnimSequence>(SparrowJog);
        Attack = FindLoaded<UAnimSequence>(SparrowFire);
        Flinch = FindLoaded<UAnimSequence>(SparrowHit);
        Death = FindLoaded<UAnimSequence>(SparrowDeath);
        AttackTell->SetLightColor(FLinearColor(.43f, .68f, 1.f));
        SetStartingHealth(68);
    }
    else if (Role == EMeadowTacticalRole::Shield)
    {
        GetMesh()->SetSkeletalMesh(FindLoaded<USkeletalMesh>(BorisMesh));
        Idle = FindLoaded<UAnimSequence>(BorisIdle);
        Jog = FindLoaded<UAnimSequence>(BorisJog);
        Attack = FindLoaded<UAnimSequence>(BorisAttack);
        Flinch = FindLoaded<UAnimSequence>(BorisFlinch);
        Death = FindLoaded<UAnimSequence>(BorisDeath);
        SetStartingHealth(136);
        // Component-space left hand sampled from the deployed Boris rig in PIE.
        EquipMeasuredShield(FQuat(.462344, .794699, -.344950, .188948), .90f);
    }
    PlayClip(Idle, true);
}

void AAelorMeadowGuard::PlayClip(UAnimSequence* Clip, bool bLoop)
{
    if (!Clip || Clip == PlayingClip) return;
    PlayingClip = Clip;
    GetMesh()->PlayAnimation(Clip, bLoop);
}

void AAelorMeadowGuard::Tick(float Delta)
{
    Super::Tick(Delta);
    if (!IsBridgeCaptain()) UpdateHealthWidget();
    if (bRetired || IsDefeated() || IsRecovering()) return;
    UpdateLocomotionPose(GetVelocity().Size2D());
}

void AAelorMeadowGuard::UpdateLocomotionPose(float Speed)
{
    const bool bWalk = Walk && Speed < 230.f;
    PlayClip(Speed > 22.f ? (bWalk ? Walk.Get() : Jog.Get()) : Idle.Get(), true);
    if (Speed > 22.f) GetMesh()->SetPlayRate(FMath::Clamp(Speed / (bWalk ? 176.f : 360.f), .5f, 1.45f));
}

void AAelorMeadowGuard::EquipMeasuredShield(const FQuat& GripRotationInMesh, float Scale)
{
    const FName Hand(TEXT("hand_l"));
    auto* ShieldAsset = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::MeadowShield);
    if (!ShieldAsset || !GetMesh()->DoesSocketExist(Hand)) return;
    const FBox Bounds = ShieldAsset->GetBoundingBox();
    // The imported disc spans X/Z and its back plane sits on the negative Y side.
    FVector BackGrip = Bounds.GetCenter();
    BackGrip.Y = Bounds.Min.Y;
    const FQuat FrontAtGuard = FRotationMatrix::MakeFromYZ(FVector::ForwardVector, FVector::UpVector).ToQuat();
    const FQuat PalmAtGuard = GetMesh()->GetRelativeRotation().Quaternion() * GripRotationInMesh.GetNormalized();
    const FQuat ShieldInHand = PalmAtGuard.Inverse() * FrontAtGuard;

    HeldShield = NewObject<UStaticMeshComponent>(this, TEXT("HeldShield"));
    HeldShield->SetStaticMesh(ShieldAsset);
    HeldShield->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    HeldShield->SetCanEverAffectNavigation(false);
    HeldShield->SetupAttachment(GetMesh(), Hand);
    HeldShield->SetRelativeTransform(FTransform(ShieldInHand,
        -ShieldInHand.RotateVector(BackGrip * Scale), FVector(Scale)));
    HeldShield->RegisterComponent();
}

FText AAelorMeadowGuard::EncounterLabel() const
{
    if (IsOutpostGuard() && OutpostId == TEXT("Village_WatchRidgeGuard"))
        return NSLOCTEXT("AelorGuard", "RidgeSentry", "Watch Ridge Sentry · Lv 3");
    if (IsOutpostGuard()) return NSLOCTEXT("AelorGuard", "OutpostGuard", "Outpost Guard · Lv 1");
    switch (Role)
    {
        case EMeadowTacticalRole::Hound: return NSLOCTEXT("AelorGuard", "RiftHound", "Rift Hound · Lv 9");
        case EMeadowTacticalRole::Shield: return NSLOCTEXT("AelorGuard", "ShieldInfantry", "Elite Shield Guard");
        case EMeadowTacticalRole::Archer: return NSLOCTEXT("AelorGuard", "SlopeArcher", "Slope Archer · Lv 9");
        default: return NSLOCTEXT("AelorGuard", "SlopeSentry", "Slope Sentry · Lv 10");
    }
}

void AAelorMeadowGuard::UpdateHealthWidget()
{
    const auto* PC = LocalController(*this);
    const APawn* Player = PC ? PC->GetPawn<APawn>() : nullptr;
    const bool bVisible = Player && !IsDefeated() && !bRetired && PC->IsRouteGuardActive(*this) &&
        (GetWorld()->GetTimeSeconds() < ShowHealthUntil ||
            (FVector::DistSquared(Player->GetActorLocation(), GetActorLocation()) <= FMath::Square(1500.) &&
                ClearSight(*this, *Player)));
    if (EnemyHealthWidget->IsVisible() != bVisible) EnemyHealthWidget->SetVisibility(bVisible);
    if (bVisible)
        if (auto* Widget = Cast<UAelorRouteHealthWidget>(EnemyHealthWidget->GetUserWidgetObject()))
            Widget->SetStatus(EncounterLabel(), HealthFraction());
}

bool AAelorMeadowGuard::IsRecovering() const
{
    return bRetired || IsDefeated() || GetWorld()->GetTimeSeconds() < RecoveryEnd;
}

void AAelorMeadowGuard::SetTelegraph(bool bVisible)
{
    AttackTell->SetVisibility(bVisible);
}

float AAelorMeadowGuard::AttackReach() const
{
    if (Role == EMeadowTacticalRole::Archer) return 1240.f;
    if (Role == EMeadowTacticalRole::Hound) return 205.f;
    return HitReach;
}

bool AAelorMeadowGuard::BlocksStrikeFrom(const FVector& Origin) const
{
    return Role == EMeadowTacticalRole::Shield && HeldShield && !IsRecovering() &&
        FVector::DotProduct(GetActorForwardVector(), (Origin - GetActorLocation()).GetSafeNormal2D()) >= .64;
}

void AAelorMeadowGuard::ReleaseAttackToken()
{
    if (auto* PC = LocalController(*this)) PC->ReleaseMeadowAttack(*this);
}

void AAelorMeadowGuard::LoseAttackTarget()
{
    ReleaseAttackToken();
    if (!GetWorldTimerManager().IsTimerActive(HitTimer)) return;
    GetWorldTimerManager().ClearTimer(HitTimer);
    AttackTarget.Reset();
    SetTelegraph(false);
}

void AAelorMeadowGuard::EndPlay(const EEndPlayReason::Type Reason)
{
    ReleaseAttackToken();
    Super::EndPlay(Reason);
}

bool AAelorMeadowGuard::TryWindup(APawn& Target)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < AttackAfter || IsRecovering()) return false;
    const bool bArcher = Role == EMeadowTacticalRole::Archer;
    if (!bArcher && !IsOutpostGuard())
    {
        auto* PC = LocalController(*this);
        if (!PC || !PC->ReserveMeadowAttack(*this)) return false;
    }
    if (IsOutpostGuard())
    {
        auto* PC = LocalController(*this);
        if (!PC || !PC->ReserveOutpostAttack(*this)) return false;
    }
    SetActorRotation(FRotator(0, (Target.GetActorLocation() - GetActorLocation()).Rotation().Yaw, 0));
    GetCharacterMovement()->StopMovementImmediately();
    const float Windup = bArcher ? .72f : .56f;
    const float Duration = bArcher ? 1.42f : 1.18f;
    AttackAfter = Now + (bArcher ? 2.35 : 1.75);
    RecoveryEnd = Now + Duration;
    AttackTarget = &Target;
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s tell reach_cm=%.1f windup_s=%.2f recovery_end_s=%.2f"),
        IsOutpostGuard() ? *OutpostId.ToString() : *MeadowId.ToString(),
        FVector::Dist2D(Target.GetActorLocation(), GetActorLocation()), Windup, Duration);
    PlayingClip = nullptr;
    PlayClip(Attack, false);
    if (Attack) GetMesh()->SetPlayRate(Attack->GetPlayLength() / Duration);
    SetTelegraph(true);
    if (TellSfx)
        UGameplayStatics::PlaySoundAtLocation(this, TellSfx, GetActorLocation(), .7f);
    GetWorldTimerManager().SetTimer(HitTimer, this, &AAelorMeadowGuard::HitWindow, Windup, false);
    return true;
}

void AAelorMeadowGuard::HitWindow()
{
    SetTelegraph(false);
    auto* Target = AttackTarget.Get();
    auto* PC = LocalController(*this);
    AttackTarget.Reset();
    ReleaseAttackToken();
    if (!IsValid(Target) || !PC || !PC->IsRouteGuardActive(*this) || PC->GetPawn() != Target) return;
    const FVector Offset = Target->GetActorLocation() - GetActorLocation();
    const TCHAR* Miss = Offset.SizeSquared2D() > FMath::Square(AttackReach()) || FMath::Abs(Offset.Z) > (Role == EMeadowTacticalRole::Archer ? 280.f : 92.f)
        ? TEXT("reach") : FVector::DotProduct(Offset.GetSafeNormal2D(), GetActorForwardVector()) < .55f
        ? TEXT("arc") : !ClearSight(*this, *Target) ? TEXT("cover") : nullptr;
    if (Miss)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: %s contact missed reason=%s"),
            IsOutpostGuard() ? *OutpostId.ToString() : TEXT("Meadow sentry"), Miss);
        return;
    }
    if (Role == EMeadowTacticalRole::Archer)
    {
        auto* ProjectileMesh = AelorArrivalAssets::FindLoaded<UStaticMesh>(AelorArrivalAssets::FieldArrow);
        const FName BowBone(TEXT("bow_base"));
        if (!ProjectileMesh || !GetMesh()->DoesSocketExist(BowBone)) return;
        const FVector Origin = GetMesh()->GetSocketLocation(BowBone);
        FHitResult BowObstruction;
        FCollisionQueryParams BowQuery(SCENE_QUERY_STAT(MeadowBowClearance), false, this);
        if (GetWorld()->LineTraceSingleByChannel(BowObstruction, GetActorLocation() + FVector(0, 0, 36),
            Origin, ECC_Visibility, BowQuery)) return;
        FActorSpawnParameters Spawn;
        Spawn.OverrideLevel = GetLevel();
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Arrow = GetWorld()->SpawnActor<AAelorFieldArrow>(Origin, FRotator::ZeroRotator, Spawn);
        if (Arrow) Arrow->LaunchEnemy(*this, *ProjectileMesh, (Target->GetActorLocation() - Origin).GetSafeNormal() * 2350.f, 12);
        return;
    }
    if (PC->TakeRouteGuardHit(*this, IsOutpostGuard() ? 16 : 14))
        if (auto* Hero = Cast<AAelorOpeningPawn>(Target))
        {
            if (!IsOutpostGuard() && PC->GetOpeningState().CurrentHealth > 0) Hero->ReactToMeadowHit(GetActorLocation());
            Hero->PlayContact(Target->GetActorLocation(), false);
        }
}

bool AAelorMeadowGuard::ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    return !BlocksStrikeFrom(Attacker.GetActorLocation()) && ApplyStrikeDamage(Attacker, Damage, true);
}

bool AAelorMeadowGuard::ApplyStrikeDamage(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger)
{
    auto* PC = Cast<AAelorOpeningController>(Attacker.GetController());
    if (!PC || !PC->IsRouteGuardActive(*this) || IsDefeated() || bRetired || Damage <= 0) return false;
    PC->AlertSlopeCamp(*this, Attacker.GetActorLocation());
    Health = FMath::Max(0, Health - Damage);
    ShowHealthUntil = GetWorld()->GetTimeSeconds() + 4.;
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s contact health=%d"),
        IsOutpostGuard() ? *OutpostId.ToString() : IsBridgeCaptain() ? TEXT("Stone Bridge Captain") : TEXT("slope sentry"), Health);
    if (!IsDefeated() && !bStagger) return true;
    ReleaseAttackToken();
    GetWorldTimerManager().ClearTimer(HitTimer);
    AttackTarget.Reset();
    SetTelegraph(false);
    if (auto* Brain = Cast<AAelorMeadowGuardBrain>(GetController())) Brain->StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    PlayingClip = nullptr;
    if (IsDefeated())
    {
        if (auto* Brain = Cast<AAelorMeadowGuardBrain>(GetController())) Brain->StopGuard();
        GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        GetCharacterMovement()->DisableMovement();
        PlayClip(Death, false);
        PC->OnRouteGuardDefeated(*this);
    }
    else
    {
        ++Staggers;
        RecoveryEnd = GetWorld()->GetTimeSeconds() + .44;
        PlayClip(Flinch, false);
    }
    return true;
}

void AAelorMeadowGuard::Retire()
{
    bRetired = true;
    ReleaseAttackToken();
    GetWorldTimerManager().ClearTimer(HitTimer);
    if (auto* Brain = Cast<AAelorMeadowGuardBrain>(GetController())) { Brain->StopGuard(); Brain->Destroy(); }
    Destroy();
}
