// ============================================================================
// 文件：FuelRaceEditor.Target.cs
// 所属模块：构建目标（Editor Target）
// 文件职责：
//   定义编辑器目标 FuelRaceEditorTarget（类型 Editor），用于在编辑器中加载/运行本模块。
// 配置说明：与 Game 目标保持一致（BuildSettings V8、UE 5.9 包含顺序、FuelRace 主模块）。
// ============================================================================

using UnrealBuildTool;
using System.Collections.Generic;

public class FuelRaceEditorTarget : TargetRules
{
	public FuelRaceEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("FuelRace");
	}
}