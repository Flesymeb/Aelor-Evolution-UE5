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
};
