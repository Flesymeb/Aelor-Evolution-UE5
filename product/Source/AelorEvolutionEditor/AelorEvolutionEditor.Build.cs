using UnrealBuildTool;

public class AelorEvolutionEditor : ModuleRules
{
    public AelorEvolutionEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        // Keep project compiles independent of the oversized engine-wide UnrealEd PCH.
        PCHUsage = PCHUsageMode.NoPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "PhysicsCore", "UnrealEd", "AnimGraph", "AnimGraphRuntime" });
    }
}
