// ============================================================================
// 文件：FuelRace.Build.cs
// 所属模块：构建配置（UnrealBuildTool 模块规则）
// 文件职责：
//   声明 FuelRace 游戏模块依赖的 UE 模块列表。
// 依赖说明：
//   - Core / CoreUObject / Engine：UE 基础框架；
//   - InputCore：键鼠/手柄输入；
//   - ProceduralMeshComponent：程序化网格（路标、碎石、布料、拖尾等动态网格）；
//   - Slate / SlateCore / ApplicationCore：HUD 与窗口/平台相关；
//   - AssetRegistry：运行时枚举/查询资产（材质、模型）；
//   - RenderCore / RHI：P7 严格进场门控用到的着色器管线缓存与 PSO 预编译查询。
// ============================================================================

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
			"RHI",
			// P90 developer mode: issue markers / camera pose persisted as JSON under Saved/DevMode
			"Json",
			"JsonUtilities"
		});
		// ── P65 NVIDIA RTX Reflex：引擎自带插件（Engine/Plugins/Runtime/Nvidia/Reflex，.uproject 内已启用）提供
		//    UReflexBlueprintLibrary（睡眠限帧低延迟 / 延迟标记 / 延迟读数），仅 Win64 客户端模块 ──
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicDependencyModuleNames.Add("Reflex");
		}
	}
}