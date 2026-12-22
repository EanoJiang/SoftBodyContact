using UnrealBuildTool;

public class SoftBodyContactDeformer : ModuleRules
{
    public SoftBodyContactDeformer(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ComputeFramework", "OptimusCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "Projects", "RenderCore", "Renderer", "RHI", "Slate", "SlateCore", "InputCore" });
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("MeshDescription");
        if (Target.ProjectFile != null && System.IO.File.Exists(System.IO.Path.Combine(Target.ProjectFile.Directory.FullName, "Content/Hero/Data/profile.bin")))
            RuntimeDependencies.Add("$(ProjectDir)/Content/Hero/Data/profile.bin", StagedFileType.UFS);
    }
}

