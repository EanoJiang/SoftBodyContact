using UnrealBuildTool;

public class SoftBodyContactEditorTarget : TargetRules
{
    public SoftBodyContactEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("SoftBodyContact");
    }
}
