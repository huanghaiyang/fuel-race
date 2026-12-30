// ============================================================================
// 文件：FuelGameModeEnv.cpp
// 所属模块：GameMode（P16/P28 赛前环境设置：读取最终环境、赛事签名发车时刻、实时预览、行调节与确认）
// 文件职责：
//   - BuildEventEnv：从存档组装最终生效的环境 FFuelEventEnv：bCustom（是否自定义覆盖）、Hour(0..23.75)、Weather(0..3)、CloudBias(-0.4..0.5)、
//     WindScale(0.5..1.5)、Tornado(0 关/1 标准/2 强)、TimeScale(0 暂停..32x)，全部夹取到合法范围；无存档返回默认结构。
//   - GetEventDefaultHour：赛事签名发车小时：西奈(IsSinaiEvent) 四场分别为 8.4（清晨晴天）、6.15（日出耐力）、12.3（正午冲刺）、
//     16.6（黄金时刻沙暴）；非西奈赛事沿用世界当前时刻（无世界时 10 点）。
//   - ApplyEventEnvPreview：把当前设置实时预览到世界：推送环境覆盖(云量/风力/龙卷风)与时间流速；自定义时应用 Hour 与 Weather，否则用
//     赛事签名时间与天气；bInstant 决定是否是瞬时切换（false 为 P28 渐进过渡：锋面渐变推入、沙暴逐步增强）。
//   - AdjustEnvRow：调节环境设置行（0..5）：首次手动编辑时 SeedCustom 把赛事签名环境作为自定义覆盖的种子；各行方向/步进：
//     0 TIME 小时 ±0.25 循环 24h；1 WEATHER 0..3 循环；2 CLOUDS 云量偏差 ±0.1 夹 -0.4..0.5；3 WIND 风力倍率 ±0.1 夹 0.5..1.5；
//     4 TORNADO 0..2 循环；5 TIME SPEED 时间流速档位循环（FuelEnv::TimeScaleStepIndex/Step，0 暂停、1x..32x）；随后播放移动音并
//     调用 ApplyEventEnvPreview(false) 渐变预览。
//   - ConfirmEnvRow：确认环境设置行：0..5 立即循环/加一（AdjustEnvRow(Row,1)）；6=RESET 清除自定义覆盖（云量 0、风力 1、龙卷风标准、
//     时间流速 1）并渐变回赛事签名、保存、弹 ENVIRONMENT RESET 横幅；7=START 保存并开始当前赛事（世界已就绪直接 StartEvent，
//     否则走 BeginLoading(Event) 加载管线）。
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

// 函数：BuildEventEnv —— 组装最终环境：bCustom 来自 Save->bEnvCustom，各字段从存档读取并夹到合法范围（时 0..23.75、天气 0..3、云量偏差 -0.4..0.5、风力 0.5..1.5、龙卷风 0..2、时间流速 0..32）──
FFuelEventEnv AFuelGameMode::BuildEventEnv() const
{
	FFuelEventEnv E;
	if (!Save) return E;
	E.bCustom = Save->bEnvCustom;
	E.Hour = FMath::Clamp(Save->EnvHour, 0.f, 23.75f);
	E.Weather = static_cast<EFuelWeather>(FMath::Clamp(Save->EnvWeather, 0, 3));
	E.CloudBias = FMath::Clamp(Save->EnvCloudBias, -0.4f, 0.5f);
	E.WindScale = FMath::Clamp(Save->EnvWindScale, 0.5f, 1.5f);
	E.Tornado = FMath::Clamp(Save->EnvTornado, 0, 2);
	E.TimeScale = FMath::Clamp(Save->EnvTimeScale, 0.f, 32.f);
	return E;
}

// 函数：GetEventDefaultHour —— 赛事签名发车小时：西奈四场见 case 表；非西奈赛事返回世界当前时刻（无世界返回 10 点）──
float AFuelGameMode::GetEventDefaultHour(int32 EventIdx) const
{
	if (FFuelTracks::IsSinaiEvent(EventIdx))
	{
		switch (EventIdx)
		{
		// ── 西奈赛事签名时刻表：0=Sinai Rally Raid 8.4h 清爽清晨、3=Sinai Endurance 6.15h 日出、4=Sinai Sprint Cup 12.3h 正午、5=Khamsin Rush 16.6h 黄金时刻沙暴 ──
		case 0: return 8.4f;    // Sinai Rally Raid: clear desert morning
		case 3: return 6.15f;   // Sinai Endurance: sunrise
		case 4: return 12.3f;   // Sinai Sprint Cup: high noon
		case 5: return 16.6f;   // Khamsin Rush: golden-hour sandstorm
		default: return 8.4f;
		}
	}
	return World ? World->GetTimeOfDayHours() : 10.f;
}

// ----------------------------------------------------------------------------
// 函数：ApplyEventEnvPreview —— 把最终环境实时预览到世界：推送 SetEnvOverride(云量偏差/风力倍率/龙卷风) 与时间流速（自定义用 EnvTimeScale，
//   否则 1x），再按是否自定义设置时间与天气（自定义 → Hour/Weather；否则 → 赛事签名时刻/天气）；bInstant=false 时天气渐变过渡。
// ----------------------------------------------------------------------------
void AFuelGameMode::ApplyEventEnvPreview(bool bInstant)
{
	if (!World || !Save) return;
	const FFuelEventEnv E = BuildEventEnv();
	const int32 EI = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	World->SetEnvOverride(E.CloudBias, E.WindScale, E.Tornado);
	// P28: day-cycle speed set on the Event Setup screen (0 = frozen clock, 1 = normal, up to 32x)
	World->SetEnvTimeScale(E.bCustom ? E.TimeScale : 1.f);
	if (E.bCustom)
	{
		World->SetTimeOfDayHours(E.Hour);
		World->SetWeather(E.Weather, bInstant);
	}
	else
	{
		World->SetTimeOfDayHours(GetEventDefaultHour(EI));
		World->SetWeather(Def.Weather, bInstant);
	}
}

// ----------------------------------------------------------------------------
// 函数：AdjustEnvRow —— 左右调节环境设置行（0..5，Dir 为 ±1）：首次编辑调用 SeedCustom 以赛事签名环境为种子开启自定义覆盖，然后各行
//   按固定步进/循环修改存档值；最后播放移动音并 ApplyEventEnvPreview(false) 渐变预览。非法行直接返回。
// ----------------------------------------------------------------------------
void AFuelGameMode::AdjustEnvRow(int32 Row, int32 Dir)
{
	if (!Save) return;
	const int32 EI = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	// First manual edit seeds the custom override from the event's signature environment.
	// 函数（lambda）：SeedCustom —— 若尚未处于自定义覆盖，则以赛事签名时刻/天气为种子开启 bEnvCustom，并把云量偏差/风力/龙卷风/时间流速归为默认 ──
	auto SeedCustom = [&]()
	{
		if (Save->bEnvCustom) return;
		Save->bEnvCustom = true;
		Save->EnvHour = GetEventDefaultHour(EI);
		Save->EnvWeather = static_cast<int32>(Def.Weather);
		Save->EnvCloudBias = 0.f;
		Save->EnvWindScale = 1.f;
		Save->EnvTornado = 1;
		Save->EnvTimeScale = 1.f;
	};
	switch (Row)
	{
	// ── 行 0..5 的步进规则：0 时间 ±0.25h 按 24h 回绕；1 天气 0..3 循环；2 云量偏差 ±0.1；3 风力倍率 ±0.1；4 龙卷风 0/1/2 循环；5 时间流速按档位表循环 ──
	case 0: // TIME (0.25 h steps)
		SeedCustom();
		Save->EnvHour = FMath::Fmod(Save->EnvHour + Dir * 0.25f + 24.f, 24.f);
		break;
	case 1: // WEATHER
		SeedCustom();
		Save->EnvWeather = ((Save->EnvWeather + Dir) % 4 + 4) % 4;
		break;
	case 2: // CLOUDS (coverage bias, 0.1 steps)
		SeedCustom();
		Save->EnvCloudBias = FMath::Clamp(FMath::RoundToFloat((Save->EnvCloudBias + Dir * 0.1f) * 10.f) / 10.f, -0.4f, 0.5f);
		break;
	case 3: // WIND (multiplier, 0.1 steps)
		SeedCustom();
		Save->EnvWindScale = FMath::Clamp(FMath::RoundToFloat((Save->EnvWindScale + Dir * 0.1f) * 10.f) / 10.f, 0.5f, 1.5f);
		break;
	case 4: // TORNADO (0 off / 1 standard / 2 strong)
		SeedCustom();
		Save->EnvTornado = ((Save->EnvTornado + Dir) % 3 + 3) % 3;
		break;
	// ── 时间流速：用 FuelEnv::TimeScaleStepIndex 找当前档位，按 Dir 循环到下一档再写回档位数值 ──
	case 5: // TIME SPEED (day-cycle multiplier: PAUSED, 1x, 2x, 4x, 8x, 16x, 32x)
		SeedCustom();
		{
			const int32 Cur = FuelEnv::TimeScaleStepIndex(Save->EnvTimeScale);
			const int32 N = FuelEnv::TimeScaleStepCount();
			const int32 Next = ((Cur + Dir) % N + N) % N;
			Save->EnvTimeScale = FuelEnv::TimeScaleStep(Next);
		}
		break;
	// ── P72：行 6 = DRIVERS：总车手数 2..16 循环（1 玩家 + N-1 AI），不触碰环境自定义种子；P78 同步夹紧玩家发车位 ──
	case 6:
		Save->DriversTotal = FMath::Clamp(Save->DriversTotal + Dir, FuelConst::MinDrivers, FuelConst::MaxDrivers);
		Save->PlayerGridSlot = FMath::Clamp(Save->PlayerGridSlot, -1, Save->DriversTotal - 1);
		SaveProfile();
		PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		UE_LOG(LogTemp, Display, TEXT("[FR-P72] Drivers total=%d (AI=%d)"), Save->DriversTotal, GetAICount());
		return;
	// ── P78：行 7 = GRID ORDER：玩家发车位循环（随机 -1 → P1 0 → P2 1 … P<N> N-1 → 随机）──
	case 7:
	{
		const int32 N = GetDriversTotal();
		const int32 Cur = FMath::Clamp(Save->PlayerGridSlot, -1, N - 1);
		// 序列索引：0 = RANDOM(-1)，1..N = P1..PN
		const int32 Idx = (Cur < 0) ? 0 : Cur + 1;
		const int32 SeqLen = N + 1;
		const int32 Next = ((Idx + Dir) % SeqLen + SeqLen) % SeqLen;
		Save->PlayerGridSlot = (Next == 0) ? -1 : Next - 1;
		SaveProfile();
		PlayUISound(TEXT("SFX_UIMove"), 0.55f);
		UE_LOG(LogTemp, Display, TEXT("[FR-P78] Player grid order=%s (slot=%d / %d)"), Save->PlayerGridSlot < 0 ? TEXT("RANDOM") : TEXT("FIXED"), Save->PlayerGridSlot, N);
		return;
	}
	default:
		return;
	}
	// ── 任一行发生改变：播放移动音，并以渐进方式(非瞬切)预览到世界 ──
	PlayUISound(TEXT("SFX_UIMove"), 0.55f);
	// P28: preview changes fade in gradually (weather front rolling in, sandstorm ramping up) instead of snapping
	ApplyEventEnvPreview(false);
}

// ----------------------------------------------------------------------------
// 函数：ConfirmEnvRow —— 确认环境设置行：0..7 直接循环/推进一格；8=RESET 恢复赛事签名（清 bEnvCustom，云量/风力/龙卷风/时间流速归默认）
//   并渐变预览、保存、弹 ENVIRONMENT RESET 横幅与确认音；9=START 保存、播放确认音并开始当前赛事（世界与玩家就绪则 StartEvent，
//   否则 BeginLoading(Event) 经加载管线进入）。
// ----------------------------------------------------------------------------
void AFuelGameMode::ConfirmEnvRow(int32 Row)
{
	if (!Save) return;
	if (Row >= 0 && Row <= 7)
	{
		AdjustEnvRow(Row, 1);
	}
	// ── 行 8 = RESET：回到赛事签名的时间与天气，保存并弹 ENVIRONMENT RESET 横幅 ──
	else if (Row == 8)
	{
		// RESET: back to the event's signature time + weather
		Save->bEnvCustom = false;
		Save->EnvCloudBias = 0.f;
		Save->EnvWindScale = 1.f;
		Save->EnvTornado = 1;
		Save->EnvTimeScale = 1.f;
		ApplyEventEnvPreview(false);
		SaveProfile();
		PlayUISound(TEXT("SFX_UIConfirm"), 0.7f);
		ShowBanner(FFuelLoc::T(TEXT("ENVIRONMENT RESET")), FFuelLoc::T(TEXT("EVENT SIGNATURE TIME & WEATHER RESTORED")), 1.6f, FLinearColor(0.22f, 0.86f, 1.f));
	}
	// ── 行 9 = START：提交设置并进入赛事（世界未加载时走 P5 加载管线）──
	else if (Row == 9)
	{
		// START: commit the setup and enter the event (through the loading pipeline when no world exists yet)
		SaveProfile();
		PlayUISound(TEXT("SFX_UIConfirm"), 0.75f);
		EventIndex = FMath::Clamp(EventIndex, 0, FFuelEvents::Count() - 1);
		if (World && Player) StartEvent(EventIndex);
		else BeginLoading(EFuelLoadTarget::Event);
	}
}
