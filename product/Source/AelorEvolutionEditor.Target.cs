using UnrealBuildTool;
using System.Collections.Generic;
public class AelorEvolutionEditorTarget : TargetRules {
    public AelorEvolutionEditorTarget(TargetInfo Target) : base(Target) {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("AelorEvolution");
    }
}
