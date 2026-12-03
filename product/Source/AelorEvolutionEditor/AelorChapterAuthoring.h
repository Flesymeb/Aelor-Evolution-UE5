#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AelorChapterAuthoring.generated.h"

class UWorld;

UCLASS()
class UAelorChapterAuthoring : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    // Keeps the authored scene but detaches the incoming cinematic/gameplay event graph.
    UFUNCTION(BlueprintCallable, Category="Aelor|Chapter Authoring")
    static bool ClearReferenceLevelScript(UWorld* World);

    // Commandlets do not advance editor frames. Publish physics changes for a
    // scoped trace check without changing any component's saved collision flags.
    UFUNCTION(BlueprintCallable, Category="Aelor|Chapter Authoring")
    static bool SyncRiversideEditorQueries(UWorld* World);
 
    UFUNCTION(BlueprintCallable, Category="Aelor|Chapter Authoring")
    static bool InstallTravelMontageSlot();
};
