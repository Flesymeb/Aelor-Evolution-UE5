#include "Core/ChapterDirectorSubsystem.h"
#include "Core/ChapterArrivalAssets.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Chapters/Ch01_Village.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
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
            Director->StreamToChapter(World, FName(*Args[0]), true);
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
    if (UWorld* Old = StreamWorld.Get())
    {
        RestoreLoadingPriority(*Old);
        Old->GetTimerManager().ClearTimer(TransitionTimer);
        Old->GetTimerManager().ClearTimer(MeadowPrefetchTimer);
    }
    bRestoreLoadingPriority = false;
    ClearPrefetch();
    if (auto* Stream = PendingStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    if (auto* Stream = ActiveStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    ActiveStream.Reset();
    PendingStream.Reset();
    if (PendingArrivalAssets) PendingArrivalAssets->CancelHandle();
    RequiredArrivalPaths.Reset();
    PendingArrivalAssets.Reset();
    ActiveArrivalAssets.Reset();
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
        Deadline = RequestTime + 300.;
        Controller.BeginArrival(Id, RequestTime, true);
        QueueArrivalAssets(Id, false);
        World->GetTimerManager().SetTimer(TransitionTimer, this,
            &UChapterDirectorSubsystem::PollTransition, .08f, true);
        return true;
    }
    return false;
}

ULevelStreamingDynamic* UChapterDirectorSubsystem::QueueHiddenLevel(UWorld& World, FName ChapterId)
{
    const auto* Entry = Chapters.Find(ChapterId);
    if (!Entry) return nullptr;
    ULevelStreamingDynamic::FLoadLevelInstanceParams Params(
        &World, Entry->ChapterWorld.GetLongPackageName(), FTransform::Identity);
    Params.bInitiallyVisible = false;
    bool bQueued = false;
    auto* Stream = ULevelStreamingDynamic::LoadLevelInstance(Params, bQueued);
    return bQueued ? Stream : nullptr;
}

void UChapterDirectorSubsystem::ClearPrefetch()
{
    if (auto* Stream = PrefetchedStream.Get()) Stream->SetIsRequestingUnloadAndRemoval(true);
    PrefetchedStream.Reset();
    PrefetchedId = NAME_None;
    PrefetchedArrivalAssets.Reset();
}

void UChapterDirectorSubsystem::PrefetchVillage(UWorld* World)
{
    if (!World || World->GetGameInstance() != GetGameInstance()) return;
    ResetForWorld(World);
    if (IsPending() || !ActiveId.IsNone() || PrefetchedStream.IsValid()) return;
    PrefetchedStream = QueueHiddenLevel(*World, VillageId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = VillageId;
    TArray<FSoftObjectPath> HeroPaths;
    for (const TCHAR* Path : AelorArrivalAssets::Hero) HeroPaths.Emplace(Path);
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(HeroPaths));
    UE_LOG(LogTemp, Display, TEXT("Aelor: frontend Village prefetch queued (hidden)"));
    CSV_EVENT_GLOBAL(TEXT("AelorVillagePrefetchQueued"));
}

void UChapterDirectorSubsystem::ScheduleMeadowPrefetch(UWorld* World)
{
    if (World && World == StreamWorld.Get() && ActiveId == VillageId && !bDirectActive)
        World->GetTimerManager().SetTimer(MeadowPrefetchTimer, this,
            &UChapterDirectorSubsystem::PrefetchMeadow, 4.f, false);
}

void UChapterDirectorSubsystem::PrefetchMeadow()
{
    auto* World = StreamWorld.Get();
    if (!World || IsPending() || ActiveId != VillageId || PrefetchedStream.IsValid()) return;
    // There is only one lookahead slot, and it never registers the level or spawns encounters.
    PrefetchedStream = QueueHiddenLevel(*World, MeadowId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = MeadowId;
    PrefetchedStream->SetPriority(-5);
    // Prime the largest first-encounter rig while the player still controls Village.
    TArray<FSoftObjectPath> ScoutMeshPath = { FSoftObjectPath(AelorArrivalAssets::SparrowMesh) };
    PrefetchedArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(
        MoveTemp(ScoutMeshPath), FStreamableDelegate(), -5);
    UE_LOG(LogTemp, Display, TEXT("Aelor: next-chapter Meadow map and archer rig prefetch queued (hidden)"));
    CSV_EVENT_GLOBAL(TEXT("AelorMeadowPrefetchQueued"));
}

void UChapterDirectorSubsystem::PrefetchRiverside()
{
    auto* World = StreamWorld.Get();
    if (!World || IsPending() || bDirectActive || ActiveId != MeadowId || PrefetchedStream.IsValid()) return;
    PrefetchedStream = QueueHiddenLevel(*World, RiversideId);
    if (!PrefetchedStream.IsValid()) return;
    PrefetchedId = RiversideId;
    PrefetchedStream->SetPriority(-5);
    UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside map prefetch queued (hidden)"));
    CSV_EVENT_GLOBAL(TEXT("AelorRiversidePrefetchQueued"));
}

bool UChapterDirectorSubsystem::StreamToChapter(UObject* Context, FName ChapterId, bool bDiagnostic)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterQueueRequest);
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

    World->GetTimerManager().ClearTimer(MeadowPrefetchTimer);
    ULevelStreamingDynamic* Stream = PrefetchedId == ChapterId ? PrefetchedStream.Get() : nullptr;
    if (Stream && Stream->GetLevelStreamingState() != ELevelStreamingState::FailedToLoad)
    {
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter prefetch promoted id=%s package_already_loaded=%d"),
            *ChapterId.ToString(), Stream->GetLoadedLevel() != nullptr);
        PrefetchedStream.Reset();
        PrefetchedId = NAME_None;
    }
    else
    {
        ClearPrefetch();
        Stream = QueueHiddenLevel(*World, ChapterId);
    }
    if (!Stream) return false;
    PendingId = ChapterId;
    PendingStream = Stream;
    Stream->SetPriority(20);
    if (ChapterId == MeadowId || ChapterId == VillageId)
    {
        // Spend the larger registration budget only while gameplay input is locked.
        if (AWorldSettings* Settings = World->GetWorldSettings())
        {
            bRestoreLoadingPriority = true;
            bPreviousLoadingPriority = Settings->bHighPriorityLoadingLocal;
            Settings->bHighPriorityLoadingLocal = true;
        }
    }
    RequestTime = QueuedAt;
    Deadline = RequestTime + 300.;
    PrepareDeadline = 0.;
    bReportedLoaded = false;
    UE_LOG(LogTemp, Display, TEXT("Aelor: chapter request id=%s"), *ChapterId.ToString());
    Controller->BeginArrival(ChapterId, RequestTime, bDiagnostic);
    QueueArrivalAssets(ChapterId, Controller->NeedsSwordForVillageArrival());
    World->GetTimerManager().SetTimer(TransitionTimer, this,
        &UChapterDirectorSubsystem::PollTransition, .05f, true);
    return true;
}

void UChapterDirectorSubsystem::QueueArrivalAssets(FName ChapterId, bool bNeedsSword)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterQueueArrivalAssets);
    bArrivalAssetsChecked = false;
    RequiredArrivalPaths.Reset();
    if (ChapterId == MeadowId)
        for (const TCHAR* Path : AelorArrivalAssets::Meadow) RequiredArrivalPaths.Emplace(Path);
    else
    {
        for (const TCHAR* Path : AelorArrivalAssets::Hero) RequiredArrivalPaths.Emplace(Path);
        if (bNeedsSword || ChapterId == RiversideId)
            RequiredArrivalPaths.Emplace(AelorArrivalAssets::PatrolSword);
        if (ChapterId == RiversideId) RequiredArrivalPaths.Emplace(AelorArrivalAssets::DraughtPickup);
    }
    // Only the requested destination and equipment are required at handback.
    PendingArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(RequiredArrivalPaths);
    CSV_EVENT_GLOBAL(TEXT("AelorChapterAssetsQueued %s"), *ChapterId.ToString());
    if (ChapterId == MeadowId) CSV_EVENT_GLOBAL(TEXT("AelorMeadowAssetsQueued"));
}

void UChapterDirectorSubsystem::PollTransition()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorChapterPollTransition);
    auto* Stream = PendingStream.Get();
    auto* World = StreamWorld.Get();
    if (!World) return;
    if (!bDirectPending && (!Stream || Stream->GetLevelStreamingState() == ELevelStreamingState::FailedToLoad ||
        FPlatformTime::Seconds() >= Deadline))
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
    if (!bArrivalAssetsChecked && (!PendingArrivalAssets || PendingArrivalAssets->HasLoadCompleted()))
    {
        for (const FSoftObjectPath& Path : RequiredArrivalPaths)
            if (!Path.ResolveObject())
            {
                UE_LOG(LogTemp, Warning, TEXT("Aelor: arrival dependency missing id=%s asset=%s"), *PendingId.ToString(), *Path.ToString());
                Finish(false, TEXT("arrival asset missing"));
                return;
            }
        bArrivalAssetsChecked = true;
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter arrival assets ready id=%s ms=%.1f"),
            *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterAssetsReady %s"), *PendingId.ToString());
        if (PendingId == MeadowId) CSV_EVENT_GLOBAL(TEXT("AelorMeadowAssetsReady"));
    }
    if (!bDirectPending && !Stream->IsLevelVisible())
    {
        // A streamed actor's BeginPlay can run during AddToWorld. Install critical
        // presentation before starting registration, not merely before possession.
        if (bArrivalAssetsChecked && Stream->GetLoadedLevel() && !Stream->ShouldBeVisible())
        {
            Stream->SetShouldBeVisible(true);
            UE_LOG(LogTemp, Display, TEXT("Aelor: chapter registration requested id=%s ms=%.1f"),
                *PendingId.ToString(), (FPlatformTime::Seconds() - RequestTime) * 1000.);
            CSV_EVENT_GLOBAL(TEXT("AelorChapterRegistrationRequested %s"), *PendingId.ToString());
        }
        return;
    }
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
        PrepareDeadline = -1.;
        UE_LOG(LogTemp, Display, TEXT("Aelor: chapter visible id=%s ms=%.1f"),
            *PendingId.ToString(), (Now - RequestTime) * 1000.);
        CSV_EVENT_GLOBAL(TEXT("AelorChapterVisible %s"), *PendingId.ToString());
    }
    if (!bArrivalAssetsChecked)
    {
        if (FPlatformTime::Seconds() < Deadline) return;
        Finish(false, TEXT("arrival assets did not finish loading"));
        return;
    }
    if (PrepareDeadline < 0.) PrepareDeadline = FPlatformTime::Seconds() + 20.;
    TRACE_CPUPROFILER_EVENT_SCOPE(AelorPrepareChapter);
    using Result = AAelorOpeningController::EArrivalResult;
    const Result State = Controller->PrepareChapter(PendingId, Level, *Start);
    if (State == Result::Waiting && FPlatformTime::Seconds() < PrepareDeadline) return;
    Finish(State == Result::Ready, State == Result::Ready ? TEXT("safe arrival") :
        State == Result::Waiting ? TEXT("navigation did not become ready") : TEXT("unsafe spawn or missing route actors"));

}

void UChapterDirectorSubsystem::RestoreLoadingPriority(UWorld& World)
{
    if (!bRestoreLoadingPriority) return;
    if (AWorldSettings* Settings = World.GetWorldSettings())
        Settings->bHighPriorityLoadingLocal = bPreviousLoadingPriority;
    bRestoreLoadingPriority = false;
}

void UChapterDirectorSubsystem::Finish(bool bSuccess, const TCHAR* Diagnostic)
{
    auto* World = StreamWorld.Get();
    if (!World) return;
    World->GetTimerManager().ClearTimer(TransitionTimer);
    RestoreLoadingPriority(*World);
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
        ActiveArrivalAssets = MoveTemp(PendingArrivalAssets);
    }
    else
    {
        if (auto* Failed = PendingStream.Get()) Failed->SetIsRequestingUnloadAndRemoval(true);
        if (PendingArrivalAssets) PendingArrivalAssets->CancelHandle();
    }
    RequiredArrivalPaths.Reset();
    PendingArrivalAssets.Reset();
    PrefetchedArrivalAssets.Reset();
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
