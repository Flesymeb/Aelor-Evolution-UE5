#include "Core/ChapterDirectorSubsystem.h"
#include "Chapters/Ch01_Village.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

const FName UChapterDirectorSubsystem::VillageId(TEXT("Ch01_Village"));
const FName UChapterDirectorSubsystem::MeadowId(TEXT("Ch02_Meadow"));
const FName UChapterDirectorSubsystem::RiversideId(TEXT("Ch03_Riverside"));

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
    Entry.ChapterWorld = TSoftObjectPtr<UWorld>(FSoftObjectPath(
        TEXT("/Game/Chapters/Ch03_Riverside/L_Ch03_Riverside.L_Ch03_Riverside")));
    Entry.StartTag = RiversideId;
    Chapters.Add(RiversideId, Entry);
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
    RequestTime = PrepareDeadline = 0.;
    bReportedLoaded = false;
    StreamWorld = World;
}

APlayerStart* UChapterDirectorSubsystem::FindStart(ULevel* Level, FName Tag) const
{
    APlayerStart* Found = nullptr;
    if (Level)
        for (AActor* Actor : Level->Actors)
            if (auto* Start = Cast<APlayerStart>(Actor); IsValid(Start) && Start->PlayerStartTag == Tag)
            {
                if (Found) return nullptr;
                Found = Start;
            }
    return Found;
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
        RequestTime = FPlatformTime::Seconds();
        Controller.BeginArrival(Id);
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
    if (ActiveId == ChapterId || PendingId == ChapterId)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: repeat chapter request ignored id=%s"), *ChapterId.ToString());
        return true;
    }
    if (IsPending() || !Controller->CanBeginArrival()) return false;
    // A map opened directly is the persistent level and cannot be retired as a sublevel.
    if (bDirectActive)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: cross-chapter diagnostics require the frontend streaming shell"));
        return false;
    }
    if (!FPackageName::DoesPackageExist(Entry->ChapterWorld.GetLongPackageName()))
    {
        UE_LOG(LogTemp, Warning, TEXT("Aelor: chapter package not available id=%s"), *ChapterId.ToString());
        return false;
    }
    const double QueuedAt = FPlatformTime::Seconds();
    CSV_EVENT_GLOBAL(TEXT("AelorChapterRequest %s"), *ChapterId.ToString());

    bool bQueued = false;
    auto* Stream = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(
        World, Entry->ChapterWorld, FVector::ZeroVector, FRotator::ZeroRotator, bQueued);
    if (!bQueued || !Stream) return false;
    PendingId = ChapterId;
    PendingStream = Stream;
    RequestTime = QueuedAt;
    Deadline = RequestTime + 300.;
    PrepareDeadline = 0.;
    bReportedLoaded = false;
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter request id=%s"), *ChapterId.ToString());
    Controller->BeginArrival(ChapterId);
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
    if (!bDirectPending && !bReportedLoaded && Stream->GetLoadedLevel())
    {
        bReportedLoaded = true;
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter package loaded id=%s ms=%.1f"),
            *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterPackageLoaded %s"), *PendingId.ToString());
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
    if (PrepareDeadline == 0.)
    {
        const double Now = FPlatformTime::Seconds();
        PrepareDeadline = Now + 20.;
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter visible id=%s ms=%.1f"),
            *PendingId.ToString(), (Now - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterVisible %s"), *PendingId.ToString());
    }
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
    const FName TransitionId = PendingId;
    const double StartTime = RequestTime;
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter %s %s"), *TransitionId.ToString(), Diagnostic);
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
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter settled id=%s ready=%d control_ms=%.1f direct=%d"),
            *TransitionId.ToString(), bSuccess, (FPlatformTime::Seconds() - StartTime) * 1000., bWasDirect);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterSettled %s %d"), *TransitionId.ToString(), bSuccess);
    }
}
