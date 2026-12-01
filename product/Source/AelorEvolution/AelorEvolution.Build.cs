using UnrealBuildTool;
public class AelorEvolution : ModuleRules {
    public AelorEvolution(ReadOnlyTargetRules Target) : base(Target) {
        // Keep project compiles independent of the oversized engine-wide UnrealEd PCH.
        PCHUsage = PCHUsageMode.NoPCHs;
        PublicIncludePaths.AddRange(new string[] { ModuleDirectory });
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG", "CommonUI", "AIModule", "NavigationSystem", "Niagara", "LevelSequence", "MovieScene" });
        PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
    }
}
