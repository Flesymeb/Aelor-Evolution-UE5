#include "AelorChapterAuthoring.h"

#include "Animation/AnimBlueprint.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_Slot.h"
#include "EdGraph/EdGraphPin.h"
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

bool UAelorChapterAuthoring::InstallTravelMontageSlot()
{
    auto* Blueprint = LoadObject<UAnimBlueprint>(nullptr,
        TEXT("/Game/Aelor/Animation/Unarmed/ABP_AelorUnarmedTravel.ABP_AelorUnarmedTravel"));
    if (!Blueprint) return false;

    TArray<UEdGraph*> Graphs;
    Blueprint->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        if (!Graph || Graph->GetFName() != TEXT("AnimGraph")) continue;
        TArray<UAnimGraphNode_Root*> Roots;
        Graph->GetNodesOfClass(Roots);
        if (Roots.Num() != 1) return false;
        UEdGraphPin* FinalPose = Roots[0]->FindPin(TEXT("Result"), EGPD_Input);
        if (!FinalPose || FinalPose->LinkedTo.Num() != 1) return false;
        UEdGraphPin* PreviousPose = FinalPose->LinkedTo[0];
        const FName SlotName(TEXT("DefaultSlot"));
        if (const auto* Existing = Cast<UAnimGraphNode_Slot>(PreviousPose->GetOwningNode()))
            return Existing->Node.SlotName == SlotName;

        Blueprint->Modify();
        Graph->Modify();
        FGraphNodeCreator<UAnimGraphNode_Slot> Creator(*Graph);
        UAnimGraphNode_Slot* Slot = Creator.CreateNode();
        Slot->Node.SlotName = SlotName;
        Slot->Node.bAlwaysUpdateSourcePose = true;
        Slot->NodePosX = Roots[0]->NodePosX - 200;
        Slot->NodePosY = Roots[0]->NodePosY;
        Creator.Finalize();

        UEdGraphPin* Input = Slot->FindPin(TEXT("Source"), EGPD_Input);
        UEdGraphPin* Output = Slot->FindPin(TEXT("Pose"), EGPD_Output);
        if (!Input || !Output)
        {
            Slot->DestroyNode();
            return false;
        }
        FinalPose->BreakLinkTo(PreviousPose);
        PreviousPose->MakeLinkTo(Input);
        Output->MakeLinkTo(FinalPose);
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        return Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings;
    }
    return false;
}
