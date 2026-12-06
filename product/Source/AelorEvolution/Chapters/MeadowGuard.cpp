#include "Chapters/Ch02_Meadow.h"
#include "Chapters/StoneBridgeCaptain.h"
#include "Components/WidgetComponent.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "UI/AelorOpeningUI.h"
#include "Core/ChapterArrivalAssets.h"
#include "Core/AelorBowCombat.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"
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

UAelorMeadowPositionGenerator::UAelorMeadowPositionGenerator()
{
    ItemType = UEnvQueryItemType_Point::StaticClass();
}

void UAelorMeadowPositionGenerator::GenerateItems(FEnvQueryInstance& Query) const
{
    const auto* Guard = Cast<AAelorMeadowGuard>(Query.Owner.Get());
    const auto* Brain = Guard ? Cast<AAIController>(Guard->GetController()) : nullptr;
    const auto* BB = Brain ? Brain->GetBlackboardComponent() : nullptr;
    auto* Nav = Guard ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(Guard->GetWorld()) : nullptr;
    if (!BB || !Nav) return;
    const FVector Center = BB->GetValueAsVector(LastKey);
    if (!FAISystem::IsValidLocation(Center)) return;
    // A standoff ring around the sensed or last known position, sampled on the NavMesh.
    for (const float Radius : {700.f, 900.f, 1100.f})
    {
        for (int32 Sector = 0; Sector < 12; ++Sector)
        {
            const FVector Direction = FRotator(0, Sector * 30.f, 0).Vector();
            FNavLocation Point;
            if (Nav->ProjectPointToNavigation(Center + Direction * Radius, Point, FVector(55, 55, 250)))
                Query.AddItemData<UEnvQueryItemType_Point>(Point);
        }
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
        ArcherPositionQuery = NewObject<UEnvQuery>(this, TEXT("SlopeArcherStandoff"));
        auto* Option = NewObject<UEnvQueryOption>(ArcherPositionQuery);
        Option->Generator = NewObject<UAelorMeadowPositionGenerator>(ArcherPositionQuery);
        ArcherPositionQuery->GetOptionsMutable().Add(Option);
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
    CancelCombatPosition();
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
    if (bPreviouslyVisible != bVisible)
    {
        CancelCombatPosition();
        StopMovement();
    }
    if (bVisible)
    {
        BB->SetValueAsObject(TargetKey, Target);
        BB->SetValueAsVector(LastKey, Target->GetActorLocation());
        SearchUntil = Now + 4.3;
        if (!bPreviouslyVisible) PC->AlertMeadowCamp(*G, Target->GetActorLocation());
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

void AAelorMeadowGuardBrain::CancelCombatPosition()
{
    const int32 Previous = PositionQueryId;
    PositionQueryId = INDEX_NONE;
    SearchPosition.Reset();
    if (Previous != INDEX_NONE)
        if (auto* Manager = UEnvQueryManager::GetCurrent(GetWorld())) Manager->AbortQuery(Previous);
}

void AAelorMeadowGuardBrain::RequestCombatPosition()
{
    auto* Guard = Cast<AAelorMeadowGuard>(GetPawn());
    const auto* BB = GetBlackboardComponent();
    const double Now = GetWorld()->GetTimeSeconds();
    if (!Guard || !BB || PositionQueryId != INDEX_NONE || Now < NextPositionQuery) return;
    const bool bArcher = Guard->Role == EMeadowTacticalRole::Archer;
    bQueryFromSight = BB->GetValueAsBool(SightKey);
    QueryCenter = BB->GetValueAsVector(LastKey);
    if ((!bArcher && !bQueryFromSight) || !FAISystem::IsValidLocation(QueryCenter)) return;
    const UEnvQuery* Query = bArcher ? ArcherPositionQuery.Get()
        : AelorArrivalAssets::FindLoaded<UEnvQuery>(AelorArrivalAssets::FlankQuery);
    if (!Query) return;
    NextPositionQuery = Now + .65;
    FEnvQueryRequest Request(Query, Guard);
    if (!bArcher)
    {
        Request.SetFloatParam(TEXT("Min Flank Distance"), 300.f);
        Request.SetFloatParam(TEXT("Max Flank Distance"), 500.f);
    }
    PositionQueryId = Request.Execute(EEnvQueryRunMode::AllMatching, this, &AAelorMeadowGuardBrain::OnCombatPosition);
}

void AAelorMeadowGuardBrain::OnCombatPosition(TSharedPtr<FEnvQueryResult> Result)
{
    if (!Result || Result->QueryID != PositionQueryId) return;
    PositionQueryId = INDEX_NONE;
    const auto* Guard = Cast<AAelorMeadowGuard>(GetPawn());
    const auto* PC = LocalController(*this);
    const auto* BB = GetBlackboardComponent();
    if (!Result->IsSuccessful() || !Guard || !PC || !BB || !PC->IsRouteGuardActive(*Guard) ||
        Guard->IsRecovering() || BB->GetValueAsBool(SightKey) != bQueryFromSight ||
        (!bQueryFromSight && GetWorld()->GetTimeSeconds() >= SearchUntil)) return;
    const auto* Target = Cast<APawn>(BB->GetValueAsObject(TargetKey));
    if (bQueryFromSight && (!Target || !ClearSight(*Guard, *Target))) return;
    const bool bArcher = Guard->Role == EMeadowTacticalRole::Archer;
    if (!bArcher && PC->MeadowAttackBudgetAvailable()) return;
    const FVector Center = bQueryFromSight ? Target->GetActorLocation() : BB->GetValueAsVector(LastKey);
    if (FVector::DistSquared2D(Center, QueryCenter) > FMath::Square(150.)) return;
    const FVector Position = Guard->GetActorLocation();
    const FVector Side = (Position - Center).GetSafeNormal2D();
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* NavData = Nav ? Nav->GetNavDataForProps(Guard->GetNavAgentPropertiesRef(), Position) : nullptr;
    if (!NavData) return;

    TArray<TPair<double, FVector>> Candidates;
    for (int32 Index = 0; Index < Result->Items.Num(); ++Index)
    {
        const FVector Candidate = Result->GetItemAsLocation(Index);
        const double Range = FVector::Dist2D(Candidate, Center);
        if (Range < (bArcher ? 610.f : 300.f) || Range > (bArcher ? 1240.f : 500.f) ||
            FVector::DistSquared2D(Candidate, Home) > FMath::Square(LeashFor(*Guard))) continue;
        if (bArcher)
        {
            FHitResult Contact;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(MeadowArcherPosition), false, Guard);
            if (GetWorld()->LineTraceSingleByChannel(Contact, Candidate + FVector(0, 0, 137),
                Center + FVector(0, 0, 28), ECC_Visibility, Params) && Contact.GetActor() != Target) continue;
        }
        const double Angle = FVector::DotProduct(Side, (Candidate - Center).GetSafeNormal2D());
        const double Score = Result->GetItemScore(Index) - FMath::Abs(Angle - .55) -
            FVector::Dist2D(Candidate, Position) / 1700.;
        Candidates.Emplace(Score, Candidate);
    }
    Candidates.Sort([](const auto& A, const auto& B) { return A.Key > B.Key; });
    for (const auto& Candidate : Candidates)
    {
        FPathFindingQuery Path(Guard, *NavData, Guard->GetNavAgentLocation(), Candidate.Value);
        Path.SetAllowPartialPaths(false);
        if (!Nav->TestPathSync(Path)) continue;
        if (!bQueryFromSight) SearchPosition = Candidate.Value;
        MoveOnNav(Candidate.Value, 40.f, bArcher ? 365.f : 285.f);
        UE_LOG(LogTemp, Display, TEXT("Aelor: Meadow EQS id=%s mode=%s radius_cm=%.0f position=%s"),
            *Guard->MeadowId.ToString(), bArcher ? (bQueryFromSight ? TEXT("standoff") : TEXT("last-known")) : TEXT("flank"),
            FVector::Dist2D(Center, Candidate.Value), *Candidate.Value.ToCompactString());
        break;
    }
}

void AAelorMeadowGuardBrain::NoteBranch(EMeadowGuardBranch Branch)
{
    if (LastBranch.IsSet() && LastBranch.GetValue() == Branch) return;
    const auto* Sentry = Cast<AAelorMeadowGuard>(GetPawn());
    if (Sentry && (Sentry->IsOutpostGuard() || Sentry->MeadowId == TEXT("Meadow_Sentry01")) &&
        Branch == EMeadowGuardBranch::Patrol && LastBranch.IsSet())
    {
        StopMovement();
        bPatrolFar = false;
        NextPatrolMove = 0.;
    }
    LastBranch = Branch;
    const TCHAR* Names[] = {TEXT("recover"), TEXT("engage"), TEXT("search"), TEXT("patrol")};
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

void AAelorMeadowGuardBrain::PatrolBetween(AAelorMeadowGuard& Guard, const FVector& End)
{
    constexpr float ArrivalRadius = 34.f;
    constexpr float MoveRadius = 24.f;
    if (FVector::DistSquared2D(Home, End) < FMath::Square(145.f)) return;

    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < NextPatrolMove) return;

    const FVector Goal = bPatrolFar ? End : Home;
    const double Distance = FVector::Dist2D(Guard.GetActorLocation(), Goal);
    if (Distance <= ArrivalRadius)
    {
        StopMovement();
        bPatrolFar = !bPatrolFar;
        NextPatrolMove = Now + .52;
        UE_LOG(LogTemp, Display, TEXT("Aelor: %s patrol arrived id=%s goal=%s remaining_cm=%.1f"),
            Guard.IsOutpostGuard() ? TEXT("Outpost") : TEXT("Meadow"),
            *(Guard.IsOutpostGuard() ? Guard.OutpostId : Guard.MeadowId).ToString(), *Goal.ToCompactString(), Distance);
        return;
    }
    if (GetMoveStatus() == EPathFollowingStatus::Moving) return;

    // A blocked or invalid request retries the same leg. Only actual arrival
    // advances the route, and each end has a short stationary beat.
    NextPatrolMove = Now + .65;
    Guard.GetCharacterMovement()->MaxWalkSpeed = 176.f;
    LastMove = Goal;
    MoveToLocation(Goal, MoveRadius, false, true, true, false, nullptr, false);
}

bool AAelorMeadowGuardBrain::RunBranch(EMeadowGuardBranch Action)
{
    auto* G = Cast<AAelorMeadowGuard>(GetPawn());
    auto* BB = GetBlackboardComponent();
    auto* PC = LocalController(*this);
    if (!G || !BB || !PC || !PC->IsRouteGuardActive(*G))
    {
        CancelCombatPosition();
        if (G) G->LoseAttackTarget();
        StopMovement();
        return Action == EMeadowGuardBranch::Recover;
    }
    const FVector Position = G->GetActorLocation();
    switch (Action)
    {
        case EMeadowGuardBranch::Recover:
            if (!G->IsRecovering()) return false;
            CancelCombatPosition();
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
                        CancelCombatPosition();
                        StopMovement();
                        G->TryWindup(*Target);
                    }
                    else RequestCombatPosition();
                }
                else if (!PC->MeadowAttackBudgetAvailable())
                {
                    RequestCombatPosition();
                }
                else if (FVector::DistSquared2D(Position, Target->GetActorLocation()) <= FMath::Square(G->WindupReach() - 12.f))
                {
                    CancelCombatPosition();
                    StopMovement();
                    G->TryWindup(*Target);
                }
                else MoveOnNav(Target->GetActorLocation(), G->WindupReach() - 30.f,
                    G->Role == EMeadowTacticalRole::Hound ? 510.f : G->Role == EMeadowTacticalRole::Shield ? 330.f : 420.f);
                return true;
            }
            return false;
        case EMeadowGuardBranch::Search:
            if (!BB->GetValueAsBool(SearchKey)) return false;
            if (const FVector Last = BB->GetValueAsVector(LastKey); FAISystem::IsValidLocation(Last))
            {
                NoteBranch(Action);
                if (G->Role == EMeadowTacticalRole::Archer)
                {
                    if (SearchPosition.IsSet()) MoveOnNav(SearchPosition.GetValue(), 40.f, 365.f);
                    RequestCombatPosition();
                    return true;
                }
                if (FVector::DistSquared2D(Position, Last) > FMath::Square(88.f))
                    MoveOnNav(Last, 72.f, 245.f);
                else StopMovement();
                return true;
            }
            return false;
        case EMeadowGuardBranch::Patrol:
        {
            CancelCombatPosition();
            NoteBranch(Action);
            if (G->IsBridgeCaptain())
            {
                if (FVector::DistSquared2D(Position, Home) > FMath::Square(90.f)) MoveOnNav(Home, 72.f, 240.f);
                else StopMovement();
                return true;
            }
            if (G->IsOutpostGuard())
            {
                PatrolBetween(*G, G->OutpostPatrolEnd);
                return true;
            }
            if (G->MeadowId == TEXT("Meadow_Sentry01"))
            {
                if (!SlopePatrolEnd.IsSet() && GetWorld()->GetTimeSeconds() >= NextPatrolMove)
                {
                    NextPatrolMove = GetWorld()->GetTimeSeconds() + 1.;
                    const auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
                    const auto* NavData = Nav ? Nav->GetNavDataForProps(G->GetNavAgentPropertiesRef()) : nullptr;
                    if (NavData)
                    {
                        const FVector Directions[] = {FVector::RightVector, -FVector::RightVector,
                            FVector::ForwardVector, -FVector::ForwardVector};
                        for (const FVector& Direction : Directions)
                        {
                            FNavLocation Point;
                            if (!Nav->ProjectPointToNavigation(Home + Direction * 405., Point, FVector(75, 75, 220), NavData)
                                || FVector::DistSquared2D(Home, Point.Location) < FMath::Square(320.)) continue;
                            FPathFindingQuery Path(G, *NavData, G->GetNavAgentLocation(), Point.Location);
                            Path.SetAllowPartialPaths(false);
                            if (!Nav->TestPathSync(Path)) continue;
                            SlopePatrolEnd = Point.Location;
                            NextPatrolMove = 0.;
                            break;
                        }
                    }
                }
                if (SlopePatrolEnd.IsSet()) PatrolBetween(*G, SlopePatrolEnd.GetValue());
                else if (FVector::DistSquared2D(Position, Home) > FMath::Square(85.)) MoveOnNav(Home, 65.f, 176.f);
                else StopMovement();
                return true;
            }
            const FVector Other = Home + FVector(0, 260, 0);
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

    EnemyHealthWidget = CreateDefaultSubobject<UAelorRouteHealthComponent>(TEXT("EnemyHealthBar"));
    EnemyHealthWidget->SetupAttachment(GetCapsuleComponent());
    EnemyHealthWidget->SetRelativeLocation(FVector(0, 0, HealthWidgetHeight));
    EnemyHealthWidget->SetWidgetSpace(EWidgetSpace::Screen);
    EnemyHealthWidget->SetWidgetClass(UAelorRouteHealthWidget::StaticClass());
    EnemyHealthWidget->SetDrawSize(UAelorRouteHealthComponent::PlateSize);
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
    if (IsOutpostGuard())
        if (auto* Pursuit = FindLoaded<UAnimSequence>(GuardRun); Pursuit && Jog && Pursuit->GetSkeleton() == Jog->GetSkeleton())
        {
            auto* AuthoredWalk = FindLoaded<UAnimSequence>(GuardPatrolWalk);
            Walk = AuthoredWalk && AuthoredWalk->GetSkeleton() == Jog->GetSkeleton() ? AuthoredWalk : Jog.Get();
            Jog = Pursuit;
        }
    Attack = FindLoaded<UAnimSequence>(GuardAttack);
    Flinch = FindLoaded<UAnimSequence>(GuardFlinch);
    Death = FindLoaded<UAnimSequence>(GuardDeath);
    TellSfx = FindLoaded<USoundBase>(GuardTell);
    if (Role == EMeadowTacticalRole::Hound)
    {
        GetCapsuleComponent()->SetCapsuleSize(49.f, 52.f);
        GetMesh()->SetRelativeLocation(FVector(0, 0, -52));
        HealthWidgetHeight = 66.;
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
        USkeletalMesh* Armor = FindLoaded<USkeletalMesh>(WatchMesh);
        GetMesh()->SetSkeletalMesh(Armor);
        Idle = FindLoaded<UAnimSequence>(WatchIdle);
        if (IsOutpostGuard()) Walk = FindLoaded<UAnimSequence>(OrenWalk);
        else SetStartingHealth(136);
        Jog = FindLoaded<UAnimSequence>(WatchJog);
        Attack = FindLoaded<UAnimSequence>(WatchAttack);
        ChargeWindup = FindLoaded<UAnimSequence>(WatchChargeWindup);
        Flinch = FindLoaded<UAnimSequence>(WatchFlinch);
        Death = FindLoaded<UAnimSequence>(WatchDeath);
        const int32 Glaive = GetMesh()->GetMaterialIndex(TEXT("M06_Weapon_skin07"));
        for (int32 LOD = 0; Armor && Glaive != INDEX_NONE && LOD < Armor->GetLODNum(); ++LOD)
            GetMesh()->ShowMaterialSection(Glaive, INDEX_NONE, false, LOD);

        // Evaluate the equipped guard pose before reading the live palm
        // orientation. The same shield asset keeps its measured back grip.
        PlayClip(Idle, true);
        GetMesh()->TickAnimation(0.f, false);
        GetMesh()->RefreshBoneTransforms();
        const FQuat Palm = GetMesh()->GetSocketTransform(TEXT("hand_l"), RTS_Component).GetRotation();
        EquipMeasuredShield(Palm, .90f);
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
    if (EnemyHealthWidget->IsVisible())
        if (const auto* PC = LocalController(*this); !PC || !PC->IsPlaying()) UpdateHealthWidget();
    if (CommittedAttackEnd > 0.) StepCommittedAttack(Delta);
    if (bRetired || IsDefeated() || IsRecovering()) return;
    UpdateLocomotionPose(GetVelocity().Size2D());
}

void AAelorMeadowGuard::UpdateLocomotionPose(float Speed)
{
    const bool bWalk = Walk && Speed < 230.f;
    PlayClip(Speed > 22.f ? (bWalk ? Walk.Get() : Jog.Get()) : Idle.Get(), true);
    if (Speed > 22.f) GetMesh()->SetPlayRate(FMath::Clamp(Speed / (bWalk ? 176.f : 360.f), .5f, 1.45f));
}

void AAelorMeadowGuard::EquipMeasuredShield(const FQuat& GripRotationInMesh, float Scale,
    const FVector& GripOffsetInShield)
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
        ShieldInHand.RotateVector(GripOffsetInShield - BackGrip * Scale), FVector(Scale)));
    HeldShield->RegisterComponent();
}

FText AAelorMeadowGuard::EncounterLabel() const
{
    if (IsOutpostGuard() && OutpostId == TEXT("Village_WatchRidgeGuard"))
        return NSLOCTEXT("AelorGuard", "RidgeSentry", "Watch Ridge Sentry · Lv 3");
    if (IsOutpostGuard())
    {
        if (Role == EMeadowTacticalRole::Hound)
            return NSLOCTEXT("AelorGuard", "OutpostHound", "Outpost Rift Hound");
        if (OutpostId == TEXT("Village_Outpost_Reaver"))
            return NSLOCTEXT("AelorGuard", "OutpostReaver", "Outpost Reaver");
        return NSLOCTEXT("AelorGuard", "OutpostWatch", "Outpost Watch");
    }
    switch (Role)
    {
        case EMeadowTacticalRole::Hound: return NSLOCTEXT("AelorGuard", "RiftHound", "Rift Hound · Lv 9");
        case EMeadowTacticalRole::Shield: return NSLOCTEXT("AelorGuard", "ShieldInfantry", "Elite Shield Guard");
        case EMeadowTacticalRole::Archer: return MeadowId == TEXT("Meadow_RuinsArcher")
            ? NSLOCTEXT("AelorGuard", "RuinsArcher", "Forest Ambusher")
            : NSLOCTEXT("AelorGuard", "SlopeArcher", "Slope Archer · Lv 9");
        default: return NSLOCTEXT("AelorGuard", "SlopeSentry", "Slope Sentry · Lv 10");
    }
}

bool AAelorMeadowGuard::CanShowHealth(const AAelorOpeningController& PC, const APawn& Player) const
{
    return !IsDefeated() && !bRetired && PC.IsRouteGuardActive(*this) &&
        (GetWorld()->GetTimeSeconds() < ShowHealthUntil ||
            (GetSquaredDistanceTo(&Player) <= FMath::Square(1500.) && ClearSight(*this, Player)));
}

void AAelorMeadowGuard::UpdateHealthWidget()
{
    auto* PC = LocalController(*this);
    const APawn* Player = PC ? PC->GetPawn<APawn>() : nullptr;
    bool bVisible = Player && CanShowHealth(*PC, *Player);
    FVector WorldAnchor = FVector::ZeroVector;
    HealthScreenBox.Reset();
    if (bVisible)
    {
        const FVector2D Viewport = UWidgetLayoutLibrary::GetPlayerScreenWidgetGeometry(PC).GetLocalSize();
        constexpr double Inset = UAelorRouteHealthComponent::ViewportInset;
        FVector Eye;
        FRotator View;
        PC->GetPlayerViewPoint(Eye, View);
        const FVector CameraRight = FRotationMatrix(View).GetUnitAxis(EAxis::Y);
        const FBox2D Frame(FVector2D::ZeroVector, Viewport);
        const FCollisionQueryParams Sight(SCENE_QUERY_STAT(VisibleGuardStatus), false, Player);
        const auto Place = [&](const AAelorMeadowGuard& Guard, TConstArrayView<FBox2D> Occupied,
            FVector& WorldAnchor) -> TOptional<FBox2D>
        {
            const auto* Component = Guard.EnemyHealthWidget.Get();
            const auto* Capsule = Guard.GetCapsuleComponent();
            const FVector HeadAnchor = Capsule->GetComponentTransform().TransformPosition(
                FVector(0, 0, Guard.HealthWidgetHeight));
            FVector2D HeadScreen;
            const bool bHeadProjected = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                PC, HeadAnchor, HeadScreen, false);
            const auto IsVisiblePoint = [&](const FVector& Point, FVector2D& Screen)
            {
                if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Point, Screen, false) ||
                    !Frame.IsInside(Screen)) return false;
                FHitResult Block;
                return !GetWorld()->LineTraceSingleByChannel(Block, Eye, Point, ECC_Visibility, Sight) ||
                    Block.GetActor() == &Guard;
            };

            FVector2D Anchor;
            WorldAnchor = HeadAnchor;
            if (!IsVisiblePoint(HeadAnchor, Anchor))
            {
                // A close shoulder view can crop the head and center of the torso while
                // leaving the near shoulder or lower body visible. Anchor to that visible part.
                const FVector Body = Capsule->GetComponentLocation();
                const double HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
                const FVector Shoulder = CameraRight * (Capsule->GetScaledCapsuleRadius() * .65);
                bool bFound = false;
                for (const double Height : {.45, 0., -.45})
                {
                    const FVector Center = Body + FVector(0, 0, Height * HalfHeight);
                    for (const FVector& Point : {Center, Center - Shoulder, Center + Shoulder})
                    {
                        if (!IsVisiblePoint(Point, Anchor)) continue;
                        WorldAnchor = Point;
                        bFound = true;
                        break;
                    }
                    if (bFound) break;
                }
                if (!bFound) return {};
            }
            const FVector2D Size = FVector2D(Component->GetDrawSize());
            const FVector2D Origin = Anchor - Size * Component->GetPivot();
            const FVector2D DesiredOrigin = bHeadProjected ? HeadScreen - Size * Component->GetPivot() : Origin;
            const FVector2D Maximum = Viewport - Size - FVector2D(Inset);
            if (Maximum.X < Inset || Maximum.Y < Inset) return {};
            const FVector2D SafeOrigin(FMath::Clamp(DesiredOrigin.X, Inset, Maximum.X),
                FMath::Clamp(DesiredOrigin.Y, Inset, Maximum.Y));
            const FVector2D Directions[] = {
                {0, 0}, {0, -1}, {0, 1}, {0, -2}, {-.55, 0}, {.55, 0},
                {-.55, -1}, {.55, -1}, {0, -3}, {-1., 0}, {1., 0},
                {-.55, -2}, {.55, -2}, {-1., -1}, {1., -1}, {-1., -2}, {1., -2}
            };
            for (const FVector2D& Direction : Directions)
            {
                const FVector2D Position = SafeOrigin + Direction * (Size + FVector2D(8., 5.));
                const FBox2D Box(Position, Position + Size);
                if (Box.Min.X < Inset || Box.Min.Y < Inset || Box.Max.X > Viewport.X - Inset + .01 ||
                    Box.Max.Y > Viewport.Y - Inset + .01) continue;
                bool bOverlap = false;
                for (const auto& Other : Occupied) bOverlap |= Other.Intersect(Box.ExpandBy(4.));
                if (bOverlap) continue;
                return Box;
            }
            return {};
        };

        TArray<FBox2D, TInlineAllocator<8>> Occupied;
        const auto* Hero = Cast<ACharacter>(Player);
        const auto* HeroMesh = Hero ? Hero->GetMesh() : nullptr;
        if (HeroMesh && HeroMesh->DoesSocketExist(TEXT("head")))
        {
            const FVector Up = FRotationMatrix(View).GetUnitAxis(EAxis::Z);
            const auto ReservePose = [&](const FVector& Center, double Radius, double Height)
            {
                FBox2D Projected(ForceInit);
                for (const double Horizontal : {-Radius, Radius})
                    for (const double Vertical : {-Height, Height})
                    {
                        FVector2D Point;
                        if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
                            PC, Center + CameraRight * Horizontal + Up * Vertical, Point, false))
                            Projected += Point;
                    }
                if (Projected.bIsValid) Occupied.Add(Projected.ExpandBy(8.));
            };
            ReservePose(HeroMesh->GetSocketLocation(TEXT("head")) + FVector(0, 0, 8), 26., 28.);
            if (IsOutpostGuard() || !MeadowId.IsNone())
            {
                // A low Hound anchor can land across the player even when the face is clear.
                // Follow the posed armor and weapon hand through turns and crouched attacks.
                ReservePose(HeroMesh->GetSocketLocation(TEXT("spine_03")), 39., 43.);
                for (const FName Bone : {FName(TEXT("upperarm_l")), FName(TEXT("upperarm_r")), FName(TEXT("hand_r"))})
                    if (HeroMesh->DoesSocketExist(Bone))
                        ReservePose(HeroMesh->GetSocketLocation(Bone), 24., 24.);
            }
        }
        if (const UAelorOpeningHUD* OpeningHUD = PC->HUD.Get())
        {
            if (const auto Slot = OpeningHUD->HealingSlotBounds(Viewport))
                Occupied.Add(Slot->ExpandBy(8.));
            if (const auto Quest = OpeningHUD->ObjectiveBounds(Viewport))
                Occupied.Add(Quest->ExpandBy(8.));
        }
        const bool bVillage = IsOutpostGuard();
        const FName Id = bVillage ? OutpostId : MeadowId;
        const auto StatusId = [bVillage](const AAelorMeadowGuard& Guard)
        {
            return bVillage ? Guard.OutpostId : Guard.MeadowId;
        };
        TArray<const AAelorMeadowGuard*, TInlineAllocator<4>> Earlier;
        const auto Consider = [&](const AAelorMeadowGuard* Other)
        {
            if (Other && !Other->IsBridgeCaptain() && StatusId(*Other).LexicalLess(Id) &&
                Other->CanShowHealth(*PC, *Player)) Earlier.Add(Other);
        };
        if (bVillage && PC->OutpostGuards.FindRef(Id).Get() == this)
        {
            for (const auto& Pair : PC->OutpostGuards) Consider(Pair.Value.Get());
        }
        else if (!bVillage && !Id.IsNone())
        {
            for (const auto& Encounter : PC->MeadowEncounters)
            {
                Consider(Encounter.Enemy.Get());
                for (const auto& Guard : Encounter.Squad) Consider(Guard.Get());
            }
        }
        Earlier.Sort([&](const AAelorMeadowGuard& A, const AAelorMeadowGuard& B)
            { return StatusId(A).LexicalLess(StatusId(B)); });
        for (const auto* Guard : Earlier)
        {
            FVector OtherAnchor;
            if (const auto Box = Place(*Guard, Occupied, OtherAnchor)) Occupied.Add(Box.GetValue());
        }
        HealthScreenBox = Place(*this, Occupied, WorldAnchor);
        bVisible = HealthScreenBox.IsSet();
        if (bVisible)
        {
            const FVector2D WidgetDrawPivot = FVector2D(EnemyHealthWidget->GetDrawSize()) * EnemyHealthWidget->GetPivot();
            EnemyHealthWidget->ScreenOffset = HealthScreenBox->Min + WidgetDrawPivot - Viewport * .5;
        }
    }
    if (auto* Widget = Cast<UAelorRouteHealthWidget>(EnemyHealthWidget->GetUserWidgetObject()))
    {
        // The screen layer can still hold the previous slot until the component ticks.
        // Collapse the content immediately so another guard can take that space this frame.
        const auto Visibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
        if (Widget->GetVisibility() != Visibility) Widget->SetVisibility(Visibility);
        if (bVisible) Widget->SetStatus(EncounterLabel(), HealthFraction());
    }
    if (EnemyHealthWidget->IsVisible() != bVisible) EnemyHealthWidget->SetVisibility(bVisible);
    if (bVisible) EnemyHealthWidget->SetWorldLocation(WorldAnchor);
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

float AAelorMeadowGuard::WindupReach() const
{
    if (Role == EMeadowTacticalRole::Hound && Attack) return 360.f;
    if (Role == EMeadowTacticalRole::Shield && ChargeWindup && Jog) return 475.f;
    // Start the Slope sentry's stationary exchange within the player's
    // blade reach on the incline. The actual contact test stays unchanged.
    if (MeadowId == TEXT("Meadow_Sentry01")) return 120.f;
    return AttackReach();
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
    if (CommittedAttackEnd > 0.) FinishCommittedAttack(TEXT("target lost"));
    if (!AttackTarget.IsValid() && !GetWorldTimerManager().IsTimerActive(HitTimer)) return;
    bCommittedWindup = false;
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
    const auto* Opening = LocalController(*this);
    if (Now < AttackAfter || IsRecovering() || !ClearSight(*this, Target) ||
        (Opening && !Opening->CanBeginMeadowGuardAttack(*this))) return false;
    const double Distance = FVector::Dist2D(Target.GetActorLocation(), GetActorLocation());
    const bool bHound = Role == EMeadowTacticalRole::Hound;
    // The Slope hound bites when already close and saves the moving pounce
    // for an approach. Both attacks still reserve the squad's melee token.
    const bool bCloseSlopeHound = MeadowId == TEXT("Meadow_SlopeHound") && Distance <= 145.f;
    bCommittedWindup = (bHound && Attack && !bCloseSlopeHound) ||
        (Role == EMeadowTacticalRole::Shield && ChargeWindup && Jog && Distance > AttackReach() - 8.f);
    const bool bArcher = Role == EMeadowTacticalRole::Archer;
    if (!bArcher)
    {
        auto* PC = LocalController(*this);
        if (!PC || !PC->ReserveMeadowAttack(*this)) return false;
    }
    SetActorRotation(FRotator(0, (Target.GetActorLocation() - GetActorLocation()).Rotation().Yaw, 0));
    GetCharacterMovement()->StopMovementImmediately();
    const float Windup = bCommittedWindup ? (bHound ? .39f : .67f) : bArcher ? .72f : .56f;
    const float Duration = bCommittedWindup ? Windup + .56f : bArcher ? 1.42f : 1.18f;
    // The Watch is the first sustained melee test. After its committed swing,
    // leave time to release guard and close the gap for a full blade contact window.
    const double WatchReset = OutpostId == TEXT("Village_Outpost_Watch") ? .40 : 0.;
    AttackAfter = Now + (bArcher ? 2.35 : 1.75) + WatchReset + AdditionalAttackInterval;
    const double RecoveryDuration = Duration + WatchReset + AdditionalAttackRecovery;
    RecoveryEnd = Now + RecoveryDuration;
    AttackTarget = &Target;
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s tell reach_cm=%.1f windup_s=%.2f recovery_end_s=%.2f"),
        IsOutpostGuard() ? *OutpostId.ToString() : *MeadowId.ToString(),
        FVector::Dist2D(Target.GetActorLocation(), GetActorLocation()), Windup, RecoveryDuration);
    PlayingClip = nullptr;
    UAnimSequence* WindupClip = bCommittedWindup && !bHound ? ChargeWindup.Get() : Attack.Get();
    PlayClip(WindupClip, false);
    if (WindupClip) GetMesh()->SetPlayRate(WindupClip->GetPlayLength() / Duration);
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
    if (!IsValid(Target) || !PC || !PC->IsRouteGuardActive(*this) || PC->GetPawn() != Target)
    {
        LoseAttackTarget();
        return;
    }
    if (bCommittedWindup)
    {
        bCommittedWindup = false;
        if (!ClearSight(*this, *Target))
        {
            FinishCommittedAttack(TEXT("cover"));
            return;
        }
        CommittedAttackEnd = GetWorld()->GetTimeSeconds() + .54;
        CommittedDistance = Role == EMeadowTacticalRole::Hound ? 340. : 440.;
        if (Role == EMeadowTacticalRole::Shield)
        {
            PlayClip(Jog, true);
            GetMesh()->SetPlayRate(1.25f);
        }
        return;
    }
    AttackTarget.Reset();
    ReleaseAttackToken();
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
    ApplyAttackContact(*Target, IsOutpostGuard() || Role == EMeadowTacticalRole::Hound ? 16 : 14, true);
}

bool AAelorMeadowGuard::ApplyAttackContact(APawn& Target, int32 Damage, bool bBlockable)
{
    auto* Hero = Cast<AAelorOpeningPawn>(&Target);
    auto* PC = Hero ? Cast<AAelorOpeningController>(Hero->GetController()) : nullptr;
    if (!PC) return false;
    bool bDefended = false;
    const bool bDamaged = PC->TakeRouteGuardHit(*this, Damage, bBlockable, &bDefended);
    if (bDamaged && !bDefended)
    {
        if (PC->GetOpeningState().CurrentHealth > 0) Hero->ReactToMeadowHit(GetActorLocation());
        Hero->PlayContact(Target.GetActorLocation(), false);
    }
    return bDamaged || bDefended;
}

void AAelorMeadowGuard::StepCommittedAttack(float DeltaSeconds)
{
    APawn* Target = AttackTarget.Get();
    const auto* PC = LocalController(*this);
    if (!Target || !PC || PC->GetPawn() != Target || !PC->IsRouteGuardActive(*this))
    {
        FinishCommittedAttack(TEXT("inactive"));
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now >= CommittedAttackEnd || CommittedDistance <= 1.)
    {
        FinishCommittedAttack(TEXT("miss"));
        return;
    }
    const bool bHound = Role == EMeadowTacticalRole::Hound;
    const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
    const double Step = FMath::Min(CommittedDistance, (bHound ? 695. : 845.) * DeltaSeconds);
    const FVector Feet = GetActorLocation() - FVector(0, 0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    const FVector Ahead = Feet + Forward * (Step + GetCapsuleComponent()->GetScaledCapsuleRadius());
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlopeCommittedFloor), false, this);
    Params.AddIgnoredActor(Target);
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Ahead + FVector(0, 0, 48),
        Ahead - FVector(0, 0, 60), ECC_Visibility, Params) || Floor.ImpactNormal.Z < .68)
    {
        FinishCommittedAttack(TEXT("terrain"));
        return;
    }
    FHitResult Contact;
    const FVector Before = GetActorLocation();
    AddActorWorldOffset(Forward * Step, true, &Contact);
    CommittedDistance -= FVector::Dist2D(Before, GetActorLocation());
    if (Contact.bBlockingHit)
    {
        const bool bHit = Contact.GetActor() == Target && !Contact.bStartPenetrating &&
            ApplyAttackContact(*Target, bHound ? 16 : 21);
        FinishCommittedAttack(bHit ? TEXT("contact") : TEXT("blocked"));
    }
}

void AAelorMeadowGuard::FinishCommittedAttack(const TCHAR* Result)
{
    CommittedAttackEnd = 0.;
    AttackTarget.Reset();
    ReleaseAttackToken();
    RecoveryEnd = GetWorld()->GetTimeSeconds() + (Role == EMeadowTacticalRole::Hound ? .70 : 1.) +
        AdditionalAttackRecovery;
    AttackAfter = RecoveryEnd + .40 + AdditionalAttackInterval;
    if (Role == EMeadowTacticalRole::Shield) PlayClip(Idle, true);
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s %s result=%s"),
        IsOutpostGuard() ? *OutpostId.ToString() : *MeadowId.ToString(),
        Role == EMeadowTacticalRole::Hound ? TEXT("pounce") : TEXT("shield charge"), Result);
}

bool AAelorMeadowGuard::ReceiveStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    return !BlocksStrikeFrom(Attacker.GetActorLocation()) && ApplyStrikeDamage(Attacker, Damage, true);
}

bool AAelorMeadowGuard::ReceiveHeavyStrike(AAelorOpeningPawn& Attacker, int32 Damage)
{
    return ApplyStrikeDamage(Attacker, Damage, true);
}

bool AAelorMeadowGuard::ReceiveElement(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger)
{
    const double Now = GetWorld()->GetTimeSeconds();
    const bool bInterrupt = bStagger && Now >= ElementStaggerReadyAt;
    if (!ApplyStrikeDamage(Attacker, Damage, bInterrupt)) return false;
    if (bInterrupt) ElementStaggerReadyAt = Now + 1.8;
    return true;
}

bool AAelorMeadowGuard::ApplyStrikeDamage(AAelorOpeningPawn& Attacker, int32 Damage, bool bStagger)
{
    auto* PC = Cast<AAelorOpeningController>(Attacker.GetController());
    if (!PC || !PC->IsRouteGuardActive(*this) || IsDefeated() || bRetired || Damage <= 0) return false;
    PC->AlertMeadowCamp(*this, Attacker.GetActorLocation());
    Health = FMath::Max(0, Health - Damage);
    ShowHealthUntil = GetWorld()->GetTimeSeconds() + 4.;
    UE_LOG(LogTemp, Display, TEXT("Aelor: %s contact health=%d"),
        IsOutpostGuard() ? *OutpostId.ToString() : IsBridgeCaptain() ? TEXT("Stone Bridge Captain") : TEXT("slope sentry"), Health);
    if (!IsDefeated() && !bStagger) return true;
    LoseAttackTarget();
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
        if (IsOutpostGuard() && Flinch)
            UE_LOG(LogTemp, Display, TEXT("Aelor: %s flinch=%s additive=%d"),
                *OutpostId.ToString(), *Flinch->GetName(), Flinch->IsValidAdditive());
    }
    return true;
}

void AAelorMeadowGuard::ApplySwordDisplacement(const FVector& Origin, float Distance)
{
    if (IsDefeated() || bRetired || IsBridgeCaptain() || !GetCharacterMovement()->IsMovingOnGround()) return;
    const FVector Before = GetActorLocation();
    const FVector Delta = (Before - Origin).GetSafeNormal2D() * Distance;
    FFindFloorResult Floor;
    GetCharacterMovement()->FindFloor(Before + Delta, Floor, false);
    if (!Floor.IsWalkableFloor()) return;
    FHitResult Hit;
    AddActorWorldOffset(Delta, true, &Hit);
    UE_LOG(LogTemp, Display, TEXT("Aelor: sword recoil target=%s swept_cm=%.1f blocked=%d"), *GetName(),
        FVector::Dist2D(Before, GetActorLocation()), Hit.bBlockingHit);
}

bool AAelorMeadowGuard::RecoilFromParry(const AAelorOpeningPawn& Defender)
{
    if (IsDefeated() || bRetired || IsBridgeCaptain()) return false;
    LoseAttackTarget();
    if (auto* Brain = Cast<AAelorMeadowGuardBrain>(GetController())) Brain->StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    const double Now = GetWorld()->GetTimeSeconds();
    RecoveryEnd = FMath::Max(RecoveryEnd, Now + .76);
    AttackAfter = FMath::Max(AttackAfter, RecoveryEnd + .25);
    ++Staggers;
    PlayingClip = nullptr;
    UAnimSequence* Recoil = AelorArrivalAssets::FindLoaded<UAnimSequence>(AelorArrivalAssets::GuardFlinch);
    const USkeletalMesh* RecoilRig = GetMesh()->GetSkeletalMeshAsset();
    if (!Recoil || !RecoilRig || Recoil->GetSkeleton() != RecoilRig->GetSkeleton() || Recoil->IsValidAdditive())
        Recoil = Flinch && !Flinch->IsValidAdditive() ? Flinch : Idle;
    PlayClip(Recoil, false);
    ApplySwordDisplacement(Defender.GetActorLocation(), 46.f);
    return true;
}

void AAelorMeadowGuard::Retire()
{
    bRetired = true;
    LoseAttackTarget();
    if (auto* Brain = Cast<AAelorMeadowGuardBrain>(GetController())) { Brain->StopGuard(); Brain->Destroy(); }
    Destroy();
}
