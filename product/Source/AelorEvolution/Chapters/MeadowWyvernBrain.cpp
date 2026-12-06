#include "Chapters/MeadowWyvern.h"

#include "AISystem.h"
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
#include "Engine/World.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"

namespace
{
const FName TargetKey(TEXT("TargetActor")), LastKey(TEXT("LastKnownLocation")), SightKey(TEXT("HasLineOfSight")),
    HearingKey(TEXT("HearingAlert")), HomeKey(TEXT("HomeLocation")), LeashKey(TEXT("LeashRadius")),
    CooldownKey(TEXT("AttackCooldown")), TokenKey(TEXT("HasAttackToken")), PhaseKey(TEXT("FlightPhase")),
    SearchKey(TEXT("Investigating"));
constexpr double Leash = 1500.;

AAelorOpeningController* EncounterController(const AActor& Actor)
{
    return Cast<AAelorOpeningController>(Actor.GetWorld()->GetFirstPlayerController());
}

bool ClearFlightSight(const AAelorMeadowWyvern& Wyvern, const APawn& Target)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WyvernSight), false, &Wyvern);
    FHitResult Hit;
    return !Wyvern.GetWorld()->LineTraceSingleByChannel(Hit, Wyvern.GetActorLocation(),
        Target.GetPawnViewLocation(), ECC_Visibility, Query) || Hit.GetActor() == &Target;
}
}

void UAelorWyvernTask::SetBranch(EWyvernBranch Branch)
{
    Action = Branch;
    const TCHAR* Names[] = {TEXT("Hold reveal or abort inactive attack"), TEXT("Hold telegraph"), TEXT("Resolve swept dive"),
        TEXT("Recover and climb"), TEXT("Lock visible landing"), TEXT("Investigate last known position"), TEXT("Orbit home")};
    NodeName = Names[static_cast<uint8>(Branch)];
}

EBTNodeResult::Type UAelorWyvernTask::ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory)
{
    auto* FlightBrain = Cast<AAelorWyvernBrain>(Owner.GetAIOwner());
    return FlightBrain && FlightBrain->RunBranch(Action) ? EBTNodeResult::Succeeded : EBTNodeResult::Failed;
}

AAelorWyvernBrain::AAelorWyvernBrain()
{
    Senses = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("WindgapPerception"));
    SetPerceptionComponent(*Senses);
    auto* Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("WindgapSight"));
    Sight->SightRadius = 1900.f;
    Sight->LoseSightRadius = 2100.f;
    // Flight circles change heading independently of where the wyvern can look down.
    Sight->PeripheralVisionAngleDegrees = 180.f;
    Sight->DetectionByAffiliation.bDetectEnemies = true;
    Sight->DetectionByAffiliation.bDetectFriendlies = true;
    Sight->DetectionByAffiliation.bDetectNeutrals = true;
    Sight->SetMaxAge(1.f);
    auto* Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("WindgapHearing"));
    Hearing->HearingRange = 1650.f;
    Hearing->DetectionByAffiliation.bDetectEnemies = true;
    Hearing->DetectionByAffiliation.bDetectFriendlies = true;
    Hearing->DetectionByAffiliation.bDetectNeutrals = true;
    Hearing->SetMaxAge(3.f);
    Senses->ConfigureSense(*Sight);
    Senses->ConfigureSense(*Hearing);
    Senses->SetDominantSense(Sight->GetSenseImplementation());
    Senses->OnTargetPerceptionUpdated.AddDynamic(this, &AAelorWyvernBrain::OnSensed);
}

void AAelorWyvernBrain::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    Tree = NewObject<UBehaviorTree>(this, TEXT("WindgapWyvernTree"));
    Tree->BlackboardAsset = NewObject<UBlackboardData>(Tree, TEXT("WindgapBlackboard"));
    auto AddKey = [&](FName Key, UClass* Type)
    {
        auto& Entry = Tree->BlackboardAsset->Keys.AddDefaulted_GetRef();
        Entry.EntryName = Key;
        Entry.KeyType = NewObject<UBlackboardKeyType>(Tree->BlackboardAsset, Type);
        if (auto* ObjectType = Cast<UBlackboardKeyType_Object>(Entry.KeyType)) ObjectType->BaseClass = APawn::StaticClass();
    };
    AddKey(TargetKey, UBlackboardKeyType_Object::StaticClass());
    for (const FName Key : {LastKey, HomeKey}) AddKey(Key, UBlackboardKeyType_Vector::StaticClass());
    for (const FName Key : {SightKey, HearingKey, TokenKey, SearchKey}) AddKey(Key, UBlackboardKeyType_Bool::StaticClass());
    for (const FName Key : {CooldownKey, LeashKey}) AddKey(Key, UBlackboardKeyType_Float::StaticClass());
    AddKey(PhaseKey, UBlackboardKeyType_Int::StaticClass());

    Tree->RootNode = NewObject<UBTComposite_Selector>(Tree, TEXT("FlightPriorities"));
    for (const EWyvernBranch Branch : {EWyvernBranch::Inactive, EWyvernBranch::Telegraph, EWyvernBranch::Dive,
        EWyvernBranch::Recovery, EWyvernBranch::Acquire, EWyvernBranch::Investigate, EWyvernBranch::Orbit})
    {
        auto* Sequence = NewObject<UBTComposite_Sequence>(Tree);
        Tree->RootNode->Children.AddDefaulted_GetRef().ChildComposite = Sequence;
        auto* Task = NewObject<UAelorWyvernTask>(Tree);
        Task->SetBranch(Branch);
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Task;
        auto* Wait = NewObject<UBTTask_Wait>(Tree);
        Wait->WaitTime = .08f;
        Wait->RandomDeviation = 0.f;
        Sequence->Children.AddDefaulted_GetRef().ChildTask = Wait;
    }
    if (RunBehaviorTree(Tree))
    {
        GetBlackboardComponent()->SetValueAsVector(HomeKey, InPawn->GetActorLocation());
        GetBlackboardComponent()->SetValueAsFloat(LeashKey, Leash);
        GetWorldTimerManager().SetTimer(SenseTimer, this, &AAelorWyvernBrain::UpdatePerception, .15f, true);
    }
}

void AAelorWyvernBrain::StopFlight()
{
    GetWorldTimerManager().ClearTimer(SenseTimer);
    if (auto* FlightBrain = GetBrainComponent()) FlightBrain->StopLogic(TEXT("Wyvern inactive"));
    if (auto* Wyvern = Cast<AAelorMeadowWyvern>(GetPawn())) Wyvern->ClearDive();
    if (auto* BB = GetBlackboardComponent())
    {
        BB->ClearValue(TargetKey);
        BB->ClearValue(LastKey);
        for (const FName Key : {SightKey, HearingKey, SearchKey, TokenKey}) BB->SetValueAsBool(Key, false);
    }
}

void AAelorWyvernBrain::OnUnPossess()
{
    StopFlight();
    Super::OnUnPossess();
}

void AAelorWyvernBrain::OnSensed(AActor* Actor, FAIStimulus Stimulus)
{
    auto* BB = GetBlackboardComponent();
    const auto* PC = EncounterController(*this);
    const auto* Wyvern = Cast<AAelorMeadowWyvern>(GetPawn());
    if (!BB || !PC || !Wyvern || Actor != PC->GetPawn() || !PC->IsMeadowGuardActive(*Wyvern) ||
        !Stimulus.WasSuccessfullySensed() || Stimulus.Type != UAISense::GetSenseID<UAISense_Hearing>() ||
        FVector::DistSquared2D(Wyvern->Roost, Stimulus.StimulusLocation) > FMath::Square(Leash)) return;
    HeardUntil = GetWorld()->GetTimeSeconds() + 2.8;
    SearchUntil = FMath::Max(SearchUntil, HeardUntil);
    if (!BB->GetValueAsBool(SightKey)) BB->SetValueAsVector(LastKey, Stimulus.StimulusLocation);
}

void AAelorWyvernBrain::UpdatePerception()
{
    auto* BB = GetBlackboardComponent();
    const auto* PC = EncounterController(*this);
    const auto* Wyvern = Cast<AAelorMeadowWyvern>(GetPawn());
    if (!BB || !Wyvern) return;
    APawn* Target = PC ? PC->GetPawn() : nullptr;
    const double Now = GetWorld()->GetTimeSeconds();
    const bool bActive = PC && IsValid(Target) && PC->IsMeadowGuardActive(*Wyvern) &&
        FVector::DistSquared2D(Wyvern->Roost, Target->GetActorLocation()) <= FMath::Square(Leash);
    TArray<AActor*> Seen;
    Senses->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Seen);
    const bool bVisible = bActive && Seen.Contains(Target) && ClearFlightSight(*Wyvern, *Target);
    if (bVisible)
    {
        BB->SetValueAsObject(TargetKey, Target);
        BB->SetValueAsVector(LastKey, Target->GetActorLocation());
        SearchUntil = Now + 3.8;
    }
    else BB->ClearValue(TargetKey);
    if (!bActive || Now >= SearchUntil) BB->ClearValue(LastKey);
    BB->SetValueAsBool(SightKey, bVisible);
    BB->SetValueAsBool(HearingKey, bActive && Now < HeardUntil);
    BB->SetValueAsBool(SearchKey, bActive && !bVisible && Now < SearchUntil && FAISystem::IsValidLocation(BB->GetValueAsVector(LastKey)));
    BB->SetValueAsBool(TokenKey, PC && PC->HoldsMeadowAttack(*Wyvern));
    BB->SetValueAsFloat(CooldownKey, FMath::Max(0., Wyvern->PhaseEnds - Now));
    BB->SetValueAsInt(PhaseKey, static_cast<uint8>(Wyvern->Phase));
}

bool AAelorWyvernBrain::RunBranch(EWyvernBranch Branch)
{
    using EFlight = AAelorMeadowWyvern::EFlightPhase;
    auto* Wyvern = Cast<AAelorMeadowWyvern>(GetPawn());
    auto* PC = EncounterController(*this);
    const auto* BB = GetBlackboardComponent();
    if (!Wyvern || !BB) return Branch == EWyvernBranch::Inactive;
    const auto Phase = Wyvern->Phase;
    const double Now = GetWorld()->GetTimeSeconds();
    const bool bInPlay = PC && Wyvern->IsConfigured() && PC->IsMeadowGuardActive(*Wyvern);
    const bool bCommitted = Phase == EFlight::Telegraph || Phase == EFlight::Dive;
    APawn* Player = PC ? PC->GetPawn() : nullptr;
    const bool bCommitValid = !bCommitted || (IsValid(Player) && Wyvern->LockedTarget.Get() == Player &&
        FVector::DistSquared2D(Wyvern->Roost, Player->GetActorLocation()) <= FMath::Square(Leash + 240.));
    switch (Branch)
    {
    case EWyvernBranch::Inactive:
        if (bInPlay && bCommitValid && Phase != EFlight::Reveal) return false;
        Wyvern->bInvestigating = false;
        if (bCommitted) Wyvern->StartClimb(Now);
        return true;
    case EWyvernBranch::Telegraph:
        if (Phase != EFlight::Telegraph) return false;
        if (Now >= Wyvern->PhaseEnds) Wyvern->StartDive(Now);
        return true;
    case EWyvernBranch::Dive:
        if (Phase != EFlight::Dive) return false;
        if (Wyvern->bMotionFinished) Wyvern->FinishDive(*PC, Now);
        return true;
    case EWyvernBranch::Recovery:
        if (Phase == EFlight::Grounded && Now >= Wyvern->PhaseEnds) Wyvern->StartClimb(Now);
        else if (Phase == EFlight::Climb && Wyvern->bMotionFinished) Wyvern->ReturnToOrbit(Now);
        return Phase == EFlight::Grounded || Phase == EFlight::Climb;
    case EWyvernBranch::Acquire:
        if (auto* Target = Cast<APawn>(BB->GetValueAsObject(TargetKey)); Target && Now >= Wyvern->PhaseEnds &&
            ClearFlightSight(*Wyvern, *Target) && Wyvern->StartTell(*PC, *Target, Now))
        {
            Wyvern->bInvestigating = false;
            return true;
        }
        return false;
    case EWyvernBranch::Investigate:
        if (!BB->GetValueAsBool(SearchKey)) return false;
        Wyvern->bInvestigating = true;
        {
            FVector Offset = BB->GetValueAsVector(LastKey) - Wyvern->Roost;
            Offset.Z = 0.;
            Wyvern->Investigation = Wyvern->Roost + Offset.GetClampedToMaxSize(620.);
        }
        return true;
    case EWyvernBranch::Orbit:
        Wyvern->bInvestigating = false;
        return true;
    }
    return false;
}
