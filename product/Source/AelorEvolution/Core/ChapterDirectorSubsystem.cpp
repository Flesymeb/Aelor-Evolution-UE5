#include "Core/ChapterDirectorSubsystem.h"
#include "Chapters/Ch01_Village.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

const FName UChapterDirectorSubsystem::VillageId(TEXT("Ch01_Village"));
const FName UChapterDirectorSubsystem::MeadowId(TEXT("Ch02_Meadow"));

static FAutoConsoleCommandWithWorldAndArgs AelorLoadChapter(
    TEXT("HoH.LoadChapter"), TEXT("HoH.LoadChapter <ChapterId> [stream]"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (!World || !World->IsGameWorld() || !World->GetGameInstance() || Args.IsEmpty()) return;
        if (Args.Num() > 1 && !Args[1].Equals(TEXT("stream"), ESearchCase::IgnoreCase)) return;
        if (auto* Director = World->GetGameInstance()->GetSubsystem<UChapterDirectorSubsystem>())
            Director->StreamToChapter(World, FName(*Args[0]));
    }));

void UChapterDirectorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FHoHChapterEntry Entry;
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch01_Village/L_Ch01_Village.L_Ch01_Village")));
    Entry.StartTag = VillageId;
    Chapters.Add(VillageId, Entry);
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch02_Meadow/L_Ch02_Meadow.L_Ch02_Meadow")));
    Entry.StartTag = MeadowId;
    Chapters.Add(MeadowId, Entry);
}

void UChapterDirectorSubsystem::Deinitialize()
{
    ResetForWorld(nullptr);
    Super::Deinitialize();
}

void UChapterDirectorSubsystem::ResetForWorld(UWorld* World)
{
    if (StreamWorld.Get() == World && World) return;
    if (UWorld* Old = StreamWorld.Get()) Old->GetTimerManager().ClearTimer(TransitionTimer);
    if (auto* Stream = PendingStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    if (auto* Stream = ActiveStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    ActiveStream.Reset();
    PendingStream.Reset();
    PendingId = ActiveId = NAME_None;
    bDirectActive = bDirectPending = false;
    PrepareDeadline = 0.;
    StreamWorld = World;
}

APlayerStart* UChapterDirectorSubsystem::FindStart(ULevel* Level, FName Tag) const
{
    if (Level)
        for (AActor* Actor : Level->Actors)
            if (auto* Start = Cast<APlayerStart>(Actor); IsValid(Start) && Start->PlayerStartTag == Tag)
                return Start;
    return nullptr;
}

bool UChapterDirectorSubsystem::BootDirect(AAelorOpeningController& Controller)
{
    UWorld* World = Controller.GetWorld();
    for (const auto& [Id, Entry] : Chapters)
    {
        const FString Map = FPackageName::GetShortName(Entry.ChapterWorld.GetLongPackageName());
        if (!UGameplayStatics::GetCurrentLevelName(World, true).Equals(Map)) continue;
        ResetForWorld(World);
        PendingId = Id;
        bDirectPending = true;
        PrepareDeadline = 0.;
        Controller.BeginArrival();
        World->GetTimerManager().SetTimer(TransitionTimer, this,
            &UChapterDirectorSubsystem::PollTransition, .08f, true);
        return true;
    }
    return false;
}

bool UChapterDirectorSubsystem::StreamToChapter(UObject* Context, FName ChapterId)
{
    UWorld* World = GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull);
    if (!World || World->GetGameInstance() != GetGameInstance()) return false;
    ResetForWorld(World);
    const FHoHChapterEntry* Entry = Chapters.Find(ChapterId);
    auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
    if (!Entry || !Controller)
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: rejected unknown chapter %s"), *ChapterId.ToString());
        return false;
    }
    if (ActiveId == ChapterId || PendingId == ChapterId) return true;
    if (IsPending()) return false;
    // A map opened directly is the persistent level and cannot be retired as a sublevel.
    if (bDirectActive)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: cross-chapter diagnostics require the frontend streaming shell"));
        return false;
    }
    if (!FPackageName::DoesPackageExist(Entry->ChapterWorld.GetLongPackageName())) return false;

    bool bQueued = false;
    auto* Stream = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(
        World, Entry->ChapterWorld, FVector::ZeroVector, FRotator::ZeroRotator, bQueued);
    if (!bQueued || !Stream) return false;
    PendingId = ChapterId;
    PendingStream = Stream;
    Deadline = FPlatformTime::Seconds() + 300.;
    PrepareDeadline = 0.;
    Controller->BeginArrival();
    World->GetTimerManager().SetTimer(TransitionTimer, this,
        &UChapterDirectorSubsystem::PollTransition, .05f, true);
    return true;
}

void UChapterDirectorSubsystem::PollTransition()
{
    auto* Stream = PendingStream.Get();
    auto* World = StreamWorld.Get();
    if (!World) return;
    if (!bDirectPending && (!Stream || Stream->GetLevelStreamingState() == ELevelStreamingState::FailedToLoad ||
        (!Stream->IsLevelVisible() && FPlatformTime::Seconds() >= Deadline)))
    {
        Finish(false, TEXT("level did not become visible"));
        return;
    }
    if (!bDirectPending && !Stream->IsLevelVisible()) return;
    auto* Level = bDirectPending ? World->PersistentLevel.Get() : Stream->GetLoadedLevel();
    const auto* Entry = Chapters.Find(PendingId);
    auto* Start = Entry ? FindStart(Level, Entry->StartTag) : nullptr;
    auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
    if (!Start || !Controller)
    {
        Finish(false, TEXT("chapter start or controller missing"));
        return;
    }
    if (PrepareDeadline == 0.) PrepareDeadline = FPlatformTime::Seconds() + 20.;
    using Result = AAelorOpeningController::EArrivalResult;
    const Result State = Controller->PrepareChapter(PendingId, Level, *Start);
    if (State == Result::Waiting && FPlatformTime::Seconds() < PrepareDeadline) return;
    Finish(State == Result::Ready, State == Result::Ready ? TEXT("safe arrival") :
        State == Result::Waiting ? TEXT("navigation did not become ready") : TEXT("unsafe spawn or missing route actors"));

}

void UChapterDirectorSubsystem::Finish(bool bSuccess, const TCHAR* Diagnostic)
{
    auto* World = StreamWorld.Get();
    if (!World) return;
    World->GetTimerManager().ClearTimer(TransitionTimer);
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter %s %s"), *PendingId.ToString(), Diagnostic);
    const bool bWasDirect = bDirectPending;
    bDirectPending = false;
    if (bSuccess)
    {
        if (auto* Previous = ActiveStream.Get())
        {
            Previous->SetShouldBeVisible(false);
            Previous->SetShouldBeLoaded(false);
            Previous->SetIsRequestingUnloadAndRemoval(true);
        }
        bDirectActive = bWasDirect;
        ActiveStream = PendingStream;
        ActiveId = PendingId;
    }
    else if (auto* Failed = PendingStream.Get()) Failed->SetIsRequestingUnloadAndRemoval(true);
    PendingStream.Reset();
    PendingId = NAME_None;
    if (auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController()))
    {
        if (bSuccess) Controller->CompleteArrival(bWasDirect);
        else Controller->ShowArrivalFailure();
    }
}
