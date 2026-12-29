// ============================================================================
// 文件：FuelGameModeGarage.cpp
// 所属模块：GameMode（P1 难度/升级/自由冲刺 + P16 车库调校工坊、零件箱、赛前环境设置的数据读写与预览接口）
// 文件职责：
//   - P1 难度与升级：GetDifficultyScale 按存档难度(0 简单/1 普通/2 困难)返回 AI 技巧倍率 0.94 / 1.0 / 1.045；GetUpgradeLevel 读某车某槽
//     (0 发动机/1 轮胎/2 氮气)升级级别(0..3)；GetUpgradeCost 返回下一级价格（900/1800/3200）；CycleUpgradeSlot 循环选中升级槽；
//     TryBuyUpgrade 校验未满级与积分是否足够，扣款升级、保存、实时刷新展车属性并弹横幅/音效/日志。
//   - P1 自由冲刺：StartFreeRideSprint 仅在自由驾驶流程且未激活时启动 90 秒计时、记录起始已收集缓存数并弹横幅。
//   - P16 调校：GetTuningFor 由存档该车滑杆数组(经 DecodeTuning 并叠加已装备空气动力套件影响)解码出物理调校 FVehicleTuning；
//     AdjustTuneSlider 把选中滑杆按 Delta 调整并夹到 0..1（步进 0.01 四舍五入），有变化即实时更新展车；ApplyTunePreset 将预设值
//     （或按 bCycle 循环到下一个预设：MatchPreset 判断当前匹配项）写入滑杆并弹横幅；ResetGarageTuning 恢复原厂（全部 0.5）。
//   - P16 零件：GetPartOption/SetPartOption 读写某车某槽选项（夹到 OptionCount 范围，写入前归一化数组）；
//     ApplyGarageSetupToShowroom 把当前车的升级等级、调校、空气动力套件推送到展厅玩家车实时预览；CyclePartOption 在可多选槽位循环
//     选项并刷新展车/保存/音效/日志；ConfirmPartSlot 确认槽位：升级类槽位(Track>=0)调用 TryBuyUpgrade 并刷新展车，套件类槽位（空力套件/
//     车身套件）确认即循环到下一选项。
// ============================================================================

#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelSandbox.h"
#include "FuelVehicle.h"
#include "FuelPlayerController.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "GameFramework/HUD.h"
// P5 loading pipeline
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetCompilingManager.h"
#include "StaticMeshCompiler.h"
#include "TextureCompiler.h"
#include "ShaderCompiler.h"
// P7 strict entry gate
#include "ContentStreaming.h"
#include "ShaderPipelineCache.h"
#include "FuelGameModeLocal.h"
#include "FuelVoice.h"

// ---------------------------------------------------------------------------------------------
// P1: difficulty, garage upgrades, free-ride sprint
// ---------------------------------------------------------------------------------------------

// 函数：GetDifficultyScale —— 难度倍率（AI 技巧缩放）：0=EASY 0.94、1=NORMAL 1.0、2=HARD 1.045（存档缺失时按 NORMAL）──
float AFuelGameMode::GetDifficultyScale() const
{
	switch (Save ? FMath::Clamp(Save->Difficulty, 0, 2) : 1)
	{
	case 0: return 0.94f;
	case 2: return 1.045f;
	default: return 1.0f;
	}
}

// 函数：GetUpgradeLevel / GetUpgradeCost —— 读某车某槽升级等级（越界返回 0，夹到 0..3）；下一级价格表 {900, 1800, 3200}（按当前等级索引）──
int32 AFuelGameMode::GetUpgradeLevel(int32 Vehicle, int32 Slot) const
{
	if (!Save || !Save->Upgrades.IsValidIndex(Vehicle * 3 + Slot)) return 0;
	return FMath::Clamp(Save->Upgrades[Vehicle * 3 + Slot], 0, 3);
}

int32 AFuelGameMode::GetUpgradeCost(int32 Level) const
{
	static const int32 Costs[3] = { 900, 1800, 3200 };
	return Costs[FMath::Clamp(Level, 0, 2)];
}

// 函数：CycleUpgradeSlot —— 在 3 个升级槽间循环移动并播放移动音 ──
void AFuelGameMode::CycleUpgradeSlot(int32 Dir)
{
	GarageUpgradeSlot = ((GarageUpgradeSlot + Dir) % 3 + 3) % 3;
	PlayUISound(TEXT("SFX_UIMove"), 0.7f);
}

// ----------------------------------------------------------------------------
// 函数：TryBuyUpgrade —— 尝试购买指定槽（<0 用当前选中槽）的下一级升级：已满级或积分不足时弹提示横幅+失败音并返回 false；
//   否则扣积分、等级+1、保存、实时刷新玩家车升级属性，弹升级成功横幅、确认音并记日志，返回 true。
// ----------------------------------------------------------------------------
bool AFuelGameMode::TryBuyUpgrade(int32 Slot)
{
	if (!Save) return false;
	FFuelGraphics::EnsureValid(Save);
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot >= 0 ? Slot : GarageUpgradeSlot, 0, 2);
	const int32 Idx = V * 3 + S;
	const int32 Lv = Save->Upgrades[Idx];
	static const FLinearColor Gold(1.f, 0.72f, 0.12f);
	const TCHAR* PartName = S == 0 ? TEXT("ENGINE") : (S == 1 ? TEXT("TYRES") : TEXT("NITRO"));
	if (Lv >= 3)
	{
		ShowBanner(FFuelLoc::T(TEXT("UPGRADE MAXED")), FFuelLoc::Tf(TEXT("%s ALREADY LEVEL 3 / 3"), PartName), 1.6f, Gold);
		PlayUISound(TEXT("SFX_UIBack"), 0.7f);
		return false;
	}
	const int32 Cost = GetUpgradeCost(Lv);
	if (Save->Credits < Cost)
	{
		ShowBanner(FFuelLoc::T(TEXT("NOT ENOUGH CREDITS")), FFuelLoc::Tf(TEXT("NEED %d  //  HAVE %d"), Cost, Save->Credits), 1.8f, FLinearColor(1.f, 0.3f, 0.1f));
		PlayUISound(TEXT("SFX_UIBack"), 0.8f);
		return false;
	}
	Save->Credits -= Cost;
	Save->Upgrades[Idx] = Lv + 1;
	SaveProfile();
	if (Player)
	{
		Player->SetUpgrades(Save->Upgrades[V * 3 + 0], Save->Upgrades[V * 3 + 1], Save->Upgrades[V * 3 + 2]);
	}
	ShowBanner(FFuelLoc::Tf(TEXT("%s UPGRADED"), PartName), FFuelLoc::Tf(TEXT("LEVEL %d / 3  //  -%d CREDITS"), Lv + 1, Cost), 2.0f, Gold);
	// P62：升级购买成功改用专用收银/升级到位音（叮当琶音 + 低频落锤）
	PlayUISound(TEXT("SFX_UIPurchase"), 0.9f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] UPGRADE vehicle=%d slot=%s -> Lv%d cost=%d credits=%d"), V, PartName, Lv + 1, Cost, Save->Credits);
	return true;
}

// 函数：StartFreeRideSprint —— 启动 P1 90 秒自由冲刺：仅在自由驾驶且未激活时；置激活、计时 90s、记录起始缓存数、弹横幅与音效 ──
void AFuelGameMode::StartFreeRideSprint()
{
	if (!Save || Flow != EFuelFlow::FreeRide || bSprintActive) return;
	bSprintActive = true;
	SprintTimeLeft = 90.f;
	SprintStartCaches = CountSetBits(Save->CollectedMask);
	ShowBanner(FFuelLoc::T(TEXT("90 SECOND SPRINT")), FFuelLoc::Tf(TEXT("SECURE AS MANY CACHES AS POSSIBLE  //  BEST %d"), Save->FreeRideSprintBest), 2.6f, FLinearColor(1.f, 0.45f, 0.08f));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.8f);
	// ── P68-2 冲刺开始语音播报 ──
	FuelVoice::Announce(GetWorld(), TEXT("VO_SprintStart"), 0.95f, FuelVoice::PrioHigh);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] SPRINT start caches=%d best=%d"), SprintStartCaches, Save->FreeRideSprintBest);
}


// =====================================================================================================================
// P16: garage tuning workshop, modular part packs and pre-event environment setup
// =====================================================================================================================

// 函数：GetTuningFor —— 解码某车物理调校：无存档或数组不足时返回默认调校；否则把该车滑杆段与空气动力套件选项传给 FuelTune::DecodeTuning ──
FVehicleTuning AFuelGameMode::GetTuningFor(int32 Vehicle) const
{
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	if (!Save || Save->VehicleTune.Num() < (V + 1) * FuelTune::NumSliders) return FuelTune::DecodeTuning(nullptr, 0);
	return FuelTune::DecodeTuning(&Save->VehicleTune[V * FuelTune::NumSliders], GetPartOption(V, FuelParts::AeroKit));
}

// 函数：GetPartOption / SetPartOption —— 读写某车某槽的零件选项：索引 = 车×槽总数+槽，夹到该槽 OptionCount 合法范围；写入前先归一化数组 ──
int32 AFuelGameMode::GetPartOption(int32 Vehicle, int32 Slot) const
{
	if (!Save) return 0;
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Idx = V * FuelParts::Count + S;
	if (!Save->VehicleParts.IsValidIndex(Idx)) return 0;
	return FMath::Clamp(Save->VehicleParts[Idx], 0, FMath::Max(0, FuelParts::OptionCount(S) - 1));
}

void AFuelGameMode::SetPartOption(int32 Vehicle, int32 Slot, int32 Option)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(Vehicle, 0, FMath::Max(0, FFuelVehicles::Count() - 1));
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Idx = V * FuelParts::Count + S;
	if (Save->VehicleParts.IsValidIndex(Idx))
	{
		Save->VehicleParts[Idx] = FMath::Clamp(Option, 0, FMath::Max(0, FuelParts::OptionCount(S) - 1));
	}
}

// 函数：ApplyGarageSetupToShowroom —— P16 展厅实时预览：归一化数组后把当前车的三槽升级等级、调校、空气动力套件推送到展厅玩家车 ──
void AFuelGameMode::ApplyGarageSetupToShowroom()
{
	if (!Save || !Player) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	Player->SetUpgrades(GetUpgradeLevel(V, 0), GetUpgradeLevel(V, 1), GetUpgradeLevel(V, 2));
	Player->SetTuning(GetTuningFor(V));
	Player->SetPartsConfig(GetPartOption(V, FuelParts::AeroKit));
}

// ----------------------------------------------------------------------------
// 函数：AdjustTuneSlider —— 调节当前选中滑杆：值按 (Before+Delta) 四舍五入到 0.01 并夹到 0..1；有变化则实时刷新展车调校并播放移动音
//   （无变化时播更轻的反馈音）。
// ----------------------------------------------------------------------------
void AFuelGameMode::AdjustTuneSlider(float Delta)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(TuneSlider, 0, FuelTune::NumSliders - 1);
	const int32 Idx = V * FuelTune::NumSliders + S;
	const float Before = Save->VehicleTune[Idx];
	Save->VehicleTune[Idx] = FMath::Clamp(FMath::RoundToFloat((Before + Delta) * 100.f) / 100.f, 0.f, 1.f);
	if (!FMath::IsNearlyEqual(Before, Save->VehicleTune[Idx]))
	{
		if (Player) Player->SetTuning(GetTuningFor(V));
		PlayUISound(TEXT("SFX_UIMove"), 0.55f);
	}
	else
	{
		PlayUISound(TEXT("SFX_UIMove"), 0.35f);
	}
}

// ----------------------------------------------------------------------------
// 函数：ApplyTunePreset —— 应用调校预设：bCycle 时由 MatchPreset 找出当前匹配预设(不匹配视为 -1)并循环到下一个；把预设值写入该车全部
//   滑杆、实时刷新展车、播放确认音、弹青色 TUNING PRESET 横幅并记日志。
// ----------------------------------------------------------------------------
void AFuelGameMode::ApplyTunePreset(int32 PresetIdx, bool bCycle)
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	int32 Idx = FMath::Clamp(PresetIdx, 0, FuelTune::PresetCount() - 1);
	if (bCycle)
	{
		// ── 循环预设：MatchPreset 返回与当前滑杆匹配的预设索引（-1 表示自定义），据此取下一个 ──
		const int32 Cur = FuelTune::MatchPreset(&Save->VehicleTune[V * FuelTune::NumSliders]);
		Idx = ((Cur < 0 ? -1 : Cur) + 1 + FuelTune::PresetCount()) % FuelTune::PresetCount();
	}
	float Vals[FuelTune::NumSliders];
	FuelTune::PresetValues(Idx, Vals);
	for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[V * FuelTune::NumSliders + i] = Vals[i];
	if (Player) Player->SetTuning(GetTuningFor(V));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
	ShowBanner(FFuelLoc::Tf(TEXT("TUNING PRESET  //  %s"), *FuelTune::PresetName(Idx)), FFuelLoc::T(TEXT("APPLIED TO YOUR SETUP")), 1.5f, FLinearColor(0.22f, 0.86f, 1.f));
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] TUNE vehicle=%d preset=%s"), V, *FuelTune::PresetName(Idx));
}

// 函数：ResetGarageTuning —— 恢复原厂调校：全部滑杆设回 FuelTune::DefaultNorm(0.5)，刷新展车并弹 STOCK TUNING RESTORED 横幅 ──
void AFuelGameMode::ResetGarageTuning()
{
	if (!Save) return;
	FuelTune::NormalizeTuningArrays(Save->VehicleTune, Save->VehicleParts, FFuelVehicles::Count());
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	for (int32 i = 0; i < FuelTune::NumSliders; ++i) Save->VehicleTune[V * FuelTune::NumSliders + i] = FuelTune::DefaultNorm;
	if (Player) Player->SetTuning(GetTuningFor(V));
	PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
	ShowBanner(FFuelLoc::T(TEXT("STOCK TUNING RESTORED")), FFuelLoc::Tf(TEXT("%s  //  FACTORY SETUP"), *FFuelLoc::T(FFuelVehicles::Get(V).Name)), 1.5f, FLinearColor(0.85f, 0.85f, 0.85f));
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] TUNE vehicle=%d reset to stock"), V);
}

// 函数：CyclePartOption —— 物品槽选项循环：单选槽（原厂件）直接返回；否则选项索引 (Cur+Dir) 取模，写回并刷新展车/保存/音效/日志 ──
void AFuelGameMode::CyclePartOption(int32 Slot, int32 Dir)
{
	if (!Save) return;
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Opts = FMath::Max(1, FuelParts::OptionCount(S));
	if (Opts <= 1) return; // single-option slots (stock parts) cannot be cycled here
	const int32 Cur = GetPartOption(V, S);
	SetPartOption(V, S, (Cur + Dir + Opts) % Opts);
	ApplyGarageSetupToShowroom();
	SaveProfile();
	PlayUISound(TEXT("SFX_UIMove"), 0.6f);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] PART vehicle=%d slot=%s -> %s"), V, *FuelParts::SlotName(S), *FuelParts::OptionName(S, GetPartOption(V, S)));
}

// 函数：ConfirmPartSlot —— 确认零件槽：若该槽映射到升级轨道(UpgradeTrackForSlot>=0) 则调用 TryBuyUpgrade 并刷新展车；否则为套件槽（空气动力/车身套件），多选项时循环到下一项 ──
void AFuelGameMode::ConfirmPartSlot(int32 Slot)
{
	if (!Save) return;
	const int32 V = FMath::Clamp(GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const int32 S = FMath::Clamp(Slot, 0, FuelParts::Count - 1);
	const int32 Track = FuelParts::UpgradeTrackForSlot(S);
	// ── 升级类槽位：购买下一级升级 ──
	if (Track >= 0)
	{
		TryBuyUpgrade(Track);
		ApplyGarageSetupToShowroom();
		return;
	}
	// pack slots (aero kit / body kit): confirm toggles to the next option
	if (FuelParts::OptionCount(S) > 1) CyclePartOption(S, 1);
}
