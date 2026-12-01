using UnrealBuildTool;

public class AelorPresentation : ModuleRules
{
    public AelorPresentation(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UMG", "Slate", "SlateCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "MoviePlayer", "MediaAssets", "AudioMixer", "RenderCore", "RHI", "Landscape", "CommonUI", "InputCore", "Niagara" });
    }
}
