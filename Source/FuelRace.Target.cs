// ============================================================================
// 文件：FuelRace.Target.cs
// 所属模块：构建目标（Game Target）
// 文件职责：
//   定义可发布/可运行的游戏目标 FuelRaceTarget（类型 Game）。
// 配置说明：
//   - DefaultBuildSettings = V8：使用 UE5 新版默认构建设置；
//   - IncludeOrderVersion = Unreal5_9：按 UE 5.9 的头文件包含顺序检查；
//   - ExtraModuleNames 加入 FuelRace 主模块。
// ============================================================================

using UnrealBuildTool;
using System.Collections.Generic;

public class FuelRaceTarget : TargetRules
{
	public FuelRaceTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("FuelRace");
	}
}