using UnrealBuildTool;

public class SoftBodyContactTarget : TargetRules
{
    public SoftBodyContactTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("SoftBodyContact");
    }
}
