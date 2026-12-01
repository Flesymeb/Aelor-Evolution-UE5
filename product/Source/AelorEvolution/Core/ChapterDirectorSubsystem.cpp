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
        if (auto* Start = FindStart(World->PersistentLevel, Entry.StartTag);
            Start && Controller.PrepareVillage(World->PersistentLevel, *Start))
        {
            ActiveId = Id;
            Controller.CompleteArrival(true);
            UE_LOG(LogTemp, Display, TEXT("Aelor: direct chapter boot %s"), *Id.ToString());
        }
        else Controller.ShowArrivalFailure();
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
    if (!FPackageName::DoesPackageExist(Entry->ChapterWorld.GetLongPackageName())) return false;

    bool bQueued = false;
    auto* Stream = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(
        World, Entry->ChapterWorld, FVector::ZeroVector, FRotator::ZeroRotator, bQueued);
    if (!bQueued || !Stream) return false;
    PendingId = ChapterId;
    PendingStream = Stream;
    Deadline = FPlatformTime::Seconds() + 300.;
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
    if (!Stream || Stream->GetLevelStreamingState() == ELevelStreamingState::FailedToLoad ||
        (!Stream->IsLevelVisible() && FPlatformTime::Seconds() >= Deadline))
    {
        Finish(false, TEXT("level did not become visible"));
        return;
    }
    if (!Stream->IsLevelVisible()) return;
    const auto* Entry = Chapters.Find(PendingId);
    auto* Start = Entry ? FindStart(Stream->GetLoadedLevel(), Entry->StartTag) : nullptr;
    auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController());
    const bool bArrived = Start && Controller && Controller->PrepareVillage(Stream->GetLoadedLevel(), *Start);
    Finish(bArrived, bArrived ? TEXT("safe arrival") : TEXT("unsafe spawn or missing route actors"));
}

void UChapterDirectorSubsystem::Finish(bool bSuccess, const TCHAR* Diagnostic)
{
    auto* World = StreamWorld.Get();
    if (!World) return;
    World->GetTimerManager().ClearTimer(TransitionTimer);
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter %s %s"), *PendingId.ToString(), Diagnostic);
    if (bSuccess)
    {
        if (auto* Previous = ActiveStream.Get()) Previous->SetIsRequestingUnloadAndRemoval(true);
        ActiveStream = PendingStream;
        ActiveId = PendingId;
    }
    else if (auto* Failed = PendingStream.Get()) Failed->SetIsRequestingUnloadAndRemoval(true);
    PendingStream.Reset();
    PendingId = NAME_None;
    if (auto* Controller = Cast<AAelorOpeningController>(World->GetFirstPlayerController()))
    {
        if (bSuccess) Controller->CompleteArrival(false);
        else Controller->ShowArrivalFailure();
    }
}
