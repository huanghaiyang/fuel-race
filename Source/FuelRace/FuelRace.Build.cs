using UnrealBuildTool;

public class FuelRace : ModuleRules
{
	public FuelRace(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ProceduralMeshComponent",
			"Slate",
			"SlateCore",
			"ApplicationCore",
			"AssetRegistry",
			// P7 strict entry gate: FShaderPipelineCache::NumPrecompilesRemaining (RenderCore) + PSO precache (RHI)
			"RenderCore",
			"RHI"
		});
	}
}