#include "AelorChapterAuthoring.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Modules/ModuleManager.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "ExternalPackageHelper.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "WorldPartition/WorldPartition.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, AelorEvolutionEditor)

bool UAelorChapterAuthoring::ClearReferenceLevelScript(UWorld* World)
{
    // Never touch a runtime world or an unrelated editor map.
    if (!IsValid(World) || World->WorldType != EWorldType::Editor || !World->PersistentLevel ||
        World->GetOutermost()->GetName() != TEXT("/Game/Aelor/Maps/L_Chapter03_Riverbank"))
        return false;
    ULevel* Level = World->PersistentLevel;
    if (UWorldPartition* Partition = World->GetWorldPartition())
    {
        // Force all authored spatial actors into the editor before removing partitioning.
        const int32 Before = Level->Actors.Num();
        Partition->SetEnableStreaming(false);
        if (!UWorldPartition::RemoveWorldPartition(World->GetWorldSettings())) return false;
        Level->ConvertAllActorsToPackaging(false);
        // Internalize external folder objects too. Packaging changes UObject hashes,
        // so gather first rather than mutating from the hash traversal callback.
        TArray<UObject*> LevelObjects;
        GetObjectsWithOuter(Level, LevelObjects, EGetObjectsFlags::None);
        for (UObject* Object : LevelObjects)
            if (Object->IsPackageExternal())
                FExternalPackageHelper::SetPackagingMode(Object, Level, false);
        UE_LOG(LogTemp, Display, TEXT("Aelor: reference map internalized actors_before=%d actors_after=%d"),
            Before, Level->Actors.Num());
    }
    ULevelScriptBlueprint* Blueprint = Level->GetLevelScriptBlueprint(true);
    if (!Blueprint) return true;

    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    int32 NumRemoved = 0;
    for (UEdGraph* Graph : Graphs)
    {
        if (!Graph) continue;
        const auto Nodes = Graph->Nodes;
        for (UEdGraphNode* Node : Nodes)
            if (Node)
            {
                FBlueprintEditorUtils::RemoveNode(Blueprint, Node, true);
                ++NumRemoved;
            }
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    UE_LOG(LogTemp, Display, TEXT("Aelor: removed %d reference level script nodes"), NumRemoved);
    return Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings;
}

bool UAelorChapterAuthoring::SyncRiversideEditorQueries(UWorld* World)
{
    if (!IsValid(World) || World->WorldType != EWorldType::Editor || !World->PersistentLevel ||
        World->GetOutermost()->GetFName() != FName(TEXT("/Game/Aelor/Maps/L_Chapter03_Riverbank")))
        return false;

    const bool bNeedsRegistration = !World->GetPhysicsScene() || !World->bEnableTraceCollision;
    if (bNeedsRegistration)
    {
        World->ClearWorldComponents();
        World->bEnableTraceCollision = true;
        if (!World->GetPhysicsScene()) World->CreatePhysicsScene();
        World->UpdateWorldComponents(false, true);
    }
    if (FPhysScene* Scene = World->GetPhysicsScene())
    {
        Scene->Flush();
        UE_LOG(LogTemp, Display, TEXT("Aelor: Riverside editor query scene flushed re_registered=%d"),
            bNeedsRegistration);
        return true;
    }
    return false;
}
