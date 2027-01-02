// ============================================================================
// 文件：FuelGraphics.cpp
// 所属模块：图形/显示设置（FFuelGraphics 实现）
// 文件职责：
//   实现 FuelGraphics.h 声明的全部图形设置逻辑。核心是 FFuelGraphics::Apply()：把 UFuelSaveGame 里的画质/显示选项翻译成
//   UGameUserSettings 可缩放组（视距、阴影、GI、反射、抗锯齿、纹理、特效、后处理、植被、着色、地形）、分辨率缩放、垂直同步、
//   帧率上限，再逐一覆盖关键控制台变量（动态模糊 r.MotionBlurQuality、Lumen GI/反射、SSR、虚拟阴影贴图 r.Shadow.Virtual.Enable、
//   抗锯齿方法 r.AntiAliasingMethod、TSR 历史更新质量与历史分辨率、各向异性过滤 r.MaxAnisotropy、贴图清晰度 mip 偏置与流送池预算、
//   以及 P3/P10 的 3A 画质档位 CVar 表），最后按需应用分辨率与窗口模式；全部使用 ECVF_SetByGameSetting 优先级，立即生效。
//   其余函数：GetVehicleQuality/GetVehicleFxScale（P27 车辆独立画质档缓存与车轮特效倍率 0.5/0.8/1.0/1.25）、Resolutions（可选分辨率表）、
//   ResetDefaults（出厂默认：HIGH 预设、4K、车辆画质 HIGH、动态模糊关、无边框、垂直同步开、不限帧）、EnsureValid（逐版本迁移存档
//   v1→v6 并夹取全部字段）、CyclePreset（0..3 预设循环并同步所有对应行）、AdjustRow（各行左右调节/开关切换/语言切换即时生效）、
//   RowConfirmable/RowConfirmToggles（确认键语义）。
// ============================================================================

#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "FuelSaveGame.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformMisc.h"
#include "FuelGraphicsInternal.h"
#include "FuelShadowLOD.h"
#include "FuelShadowRefresh.h"
#include "FuelAudio.h"
#if PLATFORM_WINDOWS
#include "ReflexBlueprint.h" // P65：NVIDIA Reflex（引擎插件 Reflex 的 UReflexBlueprintLibrary）
#endif

// P27: live vehicle-only quality tier (set by Apply, read by the vehicle + wheel-FX systems every tick).
// ── P27：全局生效中的“仅车辆”画质档缓存（默认 2=HIGH）；Apply() 写入，车辆与车轮特效系统每帧读取 ──
static int32 GVehicleQuality = 2;

// P72: live racing-line guide toggle (1 = on, default). Apply() writes it; the Sinai map overlay reads it every tick.
// ── P72：全局生效中的地面引导线开关缓存（默认 1=开）；Apply() 写入，西奈地图叠加层每帧读取 ──
static int32 GRacingLine = 1;

// 函数：GetVehicleQuality —— 返回夹取到 0..3 的车辆画质档 ──
int32 FFuelGraphics::GetVehicleQuality()
{
	return FMath::Clamp(GVehicleQuality, 0, 3);
}

// 函数：GetVehicleFxScale —— 按车辆画质档返回车轮烟尘/碎石/沙粒发射预算倍率：LOW 0.5 / MEDIUM 0.8 / HIGH 1.0 / ULTRA 1.25 ──
float FFuelGraphics::GetVehicleFxScale()
{
	// LOW 0.5 / MEDIUM 0.8 / HIGH 1.0 / ULTRA 1.25 wheel dust + gravel + grain emission budget
	switch (GetVehicleQuality())
	{
	case 0: return 0.5f;
	case 1: return 0.8f;
	case 2: return 1.0f;
	default: return 1.25f;
	}
}

// 函数：GetRacingLineEnabled —— 返回 Apply() 推送后的引导线开关缓存（1=开 / 0=关）；未跑过 Apply 时默认开 ──
int32 FFuelGraphics::GetRacingLineEnabled()
{
	return GRacingLine != 0 ? 1 : 0;
}

// 函数：Resolutions —— 静态分辨率候选表（720p/900p/1080p/1440p/3440×1440 超宽/4K），供选项界面与 Apply() 使用 ──
const TArray<FIntPoint>& FFuelGraphics::Resolutions()
{
	static const TArray<FIntPoint> List = {
		FIntPoint(1280, 720),
		FIntPoint(1600, 900),
		FIntPoint(1920, 1080),
		FIntPoint(2560, 1440),
		FIntPoint(3440, 1440),
		FIntPoint(3840, 2160)
	};
	return List;
}

// ----------------------------------------------------------------------------
// 函数：ResetDefaults —— 把所有图形字段恢复出厂默认：
//   画质预设 HIGH(2) 及阴影/视距/特效/后处理/GI/反射/AA 全部 2、贴图 4K(2)、车辆画质 HIGH(2)、虚拟阴影开、缩放 100%、
//   动态模糊关（P1：行驶中动态模糊会抹糊 4K 地面细节，可手动重开）、无边框全屏(1)、垂直同步开、不限帧率；
//   分辨率用 PickDesktopDefaults 选不超过桌面的最大项；语言与驾驶偏好属于偏好不属于图形，保持不变；GraphicsVersion 置 6。
// ----------------------------------------------------------------------------
void FFuelGraphics::ResetDefaults(UFuelSaveGame* S)
{
	if (!S) return;
	S->QualityPreset = 2;
	S->BaseQuality = 2;
	S->ShadowQuality = 2;
	S->ViewDistanceQuality = 2;
	S->EffectsQuality = 2;
	S->PostProcessQuality = 2;
	S->TextureClarity = 2; // 4K textures
	S->VehicleQuality = 2;  // P27: vehicle-only quality HIGH (independent of the world preset)
	S->GIQuality = 2;
	S->ReflectionQuality = 2;
	S->VirtualShadows = 1;
	S->AntiAliasingQuality = 2;
	S->AAMethod = 3;        // P100 default TSR
	S->ShadowTech = 0;      // P100 default VSM
	S->ShadowDistance = 1;
	S->ShadowSoftness = 1;
	S->ResolutionScale = 100;
	// P1 clarity: motion blur defaults OFF (it smeared the 4K ground detail while driving); can be re-enabled in Options.
	S->MotionBlur = 0;
	S->WindowMode = 1; // borderless at desktop resolution
	S->VSync = 1;
	S->ReflexMode = 1; // P65: RTX Reflex low latency ON by default (OFF / ON / ON+BOOST)
	S->NoiseGrain = 0; // P67-3: screen noise (tonemapper grain quantization) OFF by default
	S->RacingLine = 1; // P72: on-track racing line guide ON by default
	S->FrameRateLimit = 0;
	PickDesktopDefaults(S);
	// Language and P1 driving options are preferences, not graphics: a defaults reset leaves them untouched.
	S->GraphicsVersion = 9;
}

// ----------------------------------------------------------------------------
// 函数：EnsureValid —— 校验/迁移存档中的图形字段，返回是否发生版本升级：
//   v<1：整体 ResetDefaults；v<2：补语言字段（默认简体中文）；v<3：补贴图清晰度=4K；v<4：按 BaseQuality 补 GI/反射/AA 与 VSM；
//   v<5：P1 驾驶选项默认值（FOV 82、转向灵敏度 1.0、死区 0.16、震动 1.0、辅助开、显示 FPS、难度 1）；v<6：动态模糊强制关。
//   随后逐项夹取/归一：FOV 70..100、转向灵敏度 0.6..1.4、死区 0.08..0.28、震动 0..1、布尔归一、难度 0..2、音量 0..1、
//   StageBests 补足 10 项（-1 表示无成绩）、Upgrades 补足 9 项并夹 0..3、TopTimes 最多 5 条、贴图/车辆/高级档夹取、
//   分辨率缩放与帧限对齐到标准档位表、窗口模式 0..2、分辨率索引合法化。
// ----------------------------------------------------------------------------
bool FFuelGraphics::EnsureValid(UFuelSaveGame* S)
{
	if (!S) return false;
	bool bUpgraded = false;
	if (S->GraphicsVersion < 1)
	{
		ResetDefaults(S);
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 2)
	{
		// Profiles written before the language row existed start on the game's default language (Simplified Chinese, P17).
		if (S->Language < 0) S->Language = FFuelLoc::DefaultLanguage();
		S->GraphicsVersion = 2;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 3)
	{
		// Profiles written before the texture clarity row existed default to the full 4K texture set.
		S->TextureClarity = 2;
		S->GraphicsVersion = 3;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 4)
	{
		// Profiles written before the advanced rendering rows existed inherit the preset's GI / reflection / AA
		// levels and keep virtual shadow maps on (cascaded shadows for the LOW preset).
		const int32 L = FMath::Clamp(S->BaseQuality, 0, 3);
		S->GIQuality = L;
		S->ReflectionQuality = L;
		S->AntiAliasingQuality = L;
		S->VirtualShadows = L >= 1 ? 1 : 0;
		S->GraphicsVersion = 4;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 5)
	{
		// P1: driving options / progression arrays introduced with profile version 5.
		S->FOV = 82.f;
		S->SteerSensitivity = 1.0f;
		S->GamepadDeadzone = 0.16f;
		S->RumbleIntensity = 1.0f;
		S->DriveAssist = 1;
		S->ShowFPS = 1;
		S->Difficulty = 1;
		S->GraphicsVersion = 5;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 6)
	{
		// P1 clarity pass: profiles written with motion blur on inherit the new OFF default (re-enable in Options).
		S->MotionBlur = 0;
		S->GraphicsVersion = 6;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 7)
	{
		// ── P65：旧档升级到 v7 —— 补 NVIDIA Reflex 字段并默认开启（ON）；不支持 Reflex 的硬件/驱动下 Apply 会自动跳过 ──
		S->ReflexMode = 1;
		S->GraphicsVersion = 7;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 8)
	{
		// ── P67-3：旧档升级到 v8 —— 补屏幕噪点开关，默认关闭（P67 用户："屏幕噪点提取为选项，而不是默认开启"）──
		S->NoiseGrain = 0;
		S->GraphicsVersion = 8;
		bUpgraded = true;
	}
	if (S->GraphicsVersion < 9)
	{
		// ── P72：旧档升级到 v9 —— 补地面引导线开关，默认开启 ──
		S->RacingLine = 1;
		S->GraphicsVersion = 9;
		bUpgraded = true;
	}
	S->ReflexMode = FMath::Clamp(S->ReflexMode, 0, 2);
	S->NoiseGrain = S->NoiseGrain ? 1 : 0;
	S->RacingLine = S->RacingLine ? 1 : 0;
	S->FOV = FMath::Clamp(S->FOV, 70.f, 100.f);
	S->SteerSensitivity = FMath::Clamp(S->SteerSensitivity, 0.6f, 1.4f);
	S->GamepadDeadzone = FMath::Clamp(S->GamepadDeadzone, 0.08f, 0.28f);
	S->RumbleIntensity = FMath::Clamp(S->RumbleIntensity, 0.f, 1.f);
	S->DriveAssist = S->DriveAssist ? 1 : 0;
	S->ShowFPS = S->ShowFPS ? 1 : 0;
	S->Difficulty = FMath::Clamp(S->Difficulty, 0, 2);
	S->MusicVolume = FMath::Clamp(S->MusicVolume, 0.f, 1.f);
	// P62：音量字段夹到 0..1（旧档缺字段时由 UFuelSaveGame 的 C++ 默认值 0.85 接住；0 表示静音，合法）
	S->MasterVolume = FMath::Clamp(S->MasterVolume, 0.f, 1.f);
	S->SfxVolume = FMath::Clamp(S->SfxVolume, 0.f, 1.f);
	if (S->StageBests.Num() != 10)
	{
		const int32 OldN = S->StageBests.Num();
		S->StageBests.SetNum(10);
		for (int32 I = OldN; I < 10; ++I) S->StageBests[I] = -1.f;
	}
	if (S->Upgrades.Num() != 9)
	{
		S->Upgrades.SetNumZeroed(9);
	}
	for (int32& U : S->Upgrades) U = FMath::Clamp(U, 0, 3);
	if (S->TopTimes.Num() > 5) S->TopTimes.SetNum(5);
	S->FreeRideSprintBest = FMath::Max(0, S->FreeRideSprintBest);
	S->TextureClarity = FMath::Clamp(S->TextureClarity, 0, 2);
	S->VehicleQuality = FMath::Clamp(S->VehicleQuality, 0, 3); // P27: vehicle-only tier (never touched by the preset rows)
	S->GIQuality = ClampLevel(S->GIQuality);
	S->ReflectionQuality = ClampLevel(S->ReflectionQuality);
	S->AntiAliasingQuality = ClampLevel(S->AntiAliasingQuality);
	S->VirtualShadows = S->VirtualShadows ? 1 : 0;
	// ── P100：新 AA 方法 / 阴影技术 / 阴影距离 / 软度字段迁移与夹取 ──
	if (S->GraphicsVersion < 10)
	{
		S->AAMethod = (S->AntiAliasingQuality == 0) ? 0 : 3;
		S->ShadowTech = S->VirtualShadows ? 0 : 1;
		S->ShadowDistance = 1;
		S->ShadowSoftness = 1;
		S->GraphicsVersion = 10;
		bUpgraded = true;
	}
	S->AAMethod = FMath::Clamp(S->AAMethod, 0, 3);
	S->ShadowTech = FMath::Clamp(S->ShadowTech, 0, 2);
	S->ShadowDistance = FMath::Clamp(S->ShadowDistance, 0, 3);
	S->ShadowSoftness = FMath::Clamp(S->ShadowSoftness, 0, 2);
	S->VirtualShadows = (S->ShadowTech == 0) ? 1 : 0;
	if (S->Language < 0) S->Language = FFuelLoc::DefaultLanguage();
	S->Language = FMath::Clamp(S->Language, 0, FFuelLoc::NumLanguages - 1);
	S->QualityPreset = ClampPreset(S->QualityPreset);
	S->BaseQuality = ClampLevel(S->BaseQuality);
	S->ShadowQuality = ClampLevel(S->ShadowQuality);
	S->ViewDistanceQuality = ClampLevel(S->ViewDistanceQuality);
	S->EffectsQuality = ClampLevel(S->EffectsQuality);
	S->PostProcessQuality = ClampLevel(S->PostProcessQuality);
	if (S->QualityPreset <= 3) S->BaseQuality = S->QualityPreset;
	S->ResolutionScale = GResolutionScaleSteps[IndexOfScale(S->ResolutionScale)];
	S->MotionBlur = S->MotionBlur ? 1 : 0;
	S->VSync = S->VSync ? 1 : 0;
	S->WindowMode = FMath::Clamp(S->WindowMode, 0, 2);
	S->ResolutionIndex = FMath::Clamp(S->ResolutionIndex, 0, Resolutions().Num() - 1);
	S->FrameRateLimit = GFrameLimitValues[IndexOfFrameLimit(S->FrameRateLimit)];
	return bUpgraded;
}

// ── P63 清晰度（P74 修订）：内部 3D 渲染像素目标 = 玩家在“渲染分辨率”行选中的分辨率（SavedRes）。
//    无边框/独占全屏输出为桌面原生分辨率时，用 r.ScreenPercentage 把内部 3D 缩放到所选分辨率
//    （例：4K 桌面 + 选 1080p → 输出 3840×2160、r.ScreenPercentage=50% → 内部 3D 1920×1080，由 TSR 放大回 4K 输出，GPU 按 1080p 跑）；
//    窗口化时输出=所选分辨率，r.ScreenPercentage=玩家选的“分辨率缩放”百分比。不再用固定 1440p 像素上限覆盖玩家的分辨率选择。
//    GClarityScalePct 记最近一次 Apply() 的“分辨率缩放”百分比，GRenderTargetRes 记所选渲染分辨率，GLastBudgetRes 记上次据此写过
//    r.ScreenPercentage 的实际输出像素基准，RefreshScreenBudget() 比较当前视口像素与它，只在视口真正落定 / 尺寸变化时重算一次。──
namespace
{
	int32 GClarityScalePct = 100;
	FIntPoint GRenderTargetRes(0, 0);
	FIntPoint GLastBudgetRes(0, 0);
	float ClarityBudgetPct(const FIntPoint& OutPx)
	{
		const int64 OutputPixels = (int64)OutPx.X * (int64)OutPx.Y;
		const int64 TargetPixels = (int64)GRenderTargetRes.X * (int64)GRenderTargetRes.Y;
		float ResPct = 100.f;
		if (OutputPixels > 0 && TargetPixels > 0)
		{
			ResPct = FMath::Clamp(100.f * FMath::Sqrt((float)TargetPixels / (float)OutputPixels), 25.f, 100.f);
		}
		const float ScalePct = (float)FMath::Clamp(GClarityScalePct, 50, 100);
		return FMath::Clamp(FMath::RoundToFloat(ResPct * ScalePct * 10.f / 100.f) / 10.f, 25.f, 100.f);
	}

	// ── P65 NVIDIA Reflex：把存档里的 ReflexMode（0 OFF / 1 ON / 2 ON+BOOST）推给引擎自带 Reflex 插件 ──
	//    · GetReflexAvailable() 要求“限帧处理器 + 延迟标记”两个模块都可用（NVIDIA 显卡 + D3D11/D3D12 + 驱动 ≥ 455）；
	//      本机不支持时写日志并跳过，绝不报错；
	//    · t.EnableReflexInEditor=1：开发期用 UnrealEditor.exe -game 运行时 GIsEditor 仍为真，不打这个开关限帧/睡眠逻辑在编辑器
	//      二进制里不生效；打包版 GIsEditor=false，不受影响；
	//    · 重复 Apply 且模式未变时不重复下发（SetReflexMode 会遍历模块并改睡眠标志）。
	bool PushReflexMode(int32 Mode, FString& OutInfo)
	{
		Mode = FMath::Clamp(Mode, 0, 2);
#if PLATFORM_WINDOWS
		const bool bAvail = UReflexBlueprintLibrary::GetReflexAvailable();
		OutInfo = FString::Printf(TEXT("available=%d desired=%d"), bAvail ? 1 : 0, Mode);
		if (!bAvail) return false;
		if (IConsoleVariable* EnableInEditor = IConsoleManager::Get().FindConsoleVariable(TEXT("t.EnableReflexInEditor")))
		{
			EnableInEditor->Set(1, ECVF_SetByGameSetting);
		}
		const int32 WantFlags = (Mode == 0) ? 0 : (Mode == 1 ? 1 : 3); // EReflexMode: Disabled=0 / Enabled=1 / EnabledPlusBoost=3
		static int32 GLastPushedFlags = -1;
		if (WantFlags != GLastPushedFlags || (int32)UReflexBlueprintLibrary::GetReflexMode() != WantFlags)
		{
			const EReflexMode EM = (Mode == 0) ? EReflexMode::Disabled : (Mode == 1 ? EReflexMode::Enabled : EReflexMode::EnabledPlusBoost);
			UReflexBlueprintLibrary::SetReflexMode(EM);
			UReflexBlueprintLibrary::SetFlashIndicatorEnabled(false);
			GLastPushedFlags = WantFlags;
		}
		OutInfo += FString::Printf(TEXT(" applied=%d"), (int32)UReflexBlueprintLibrary::GetReflexMode());
		return true;
#else
		OutInfo = TEXT("not-win64");
		return false;
#endif
	}
}

// ----------------------------------------------------------------------------
// 函数：RefreshScreenBudget —— P63 每帧轻量校正（由 AFuelGameMode::Tick 调用）：
//   Apply() 可能在窗口/视口尺寸尚未落定时执行（例如 -game -windowed 启动早期视口仍报桌面尺寸），等真实输出像素稳定后按
//   实际输出分辨率重算内部 3D 像素预算并写入 r.ScreenPercentage。同时覆盖运行时窗口缩放。
//   仅当视口像素与上次基准不同才动作；FR_PROBE_CVARS 显式指定 r.ScreenPercentage 时跳过，保留 QA A/B 覆盖能力。
// ----------------------------------------------------------------------------
void FFuelGraphics::RefreshScreenBudget()
{
	if (!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return;
	const FIntPoint VpPx = GEngine->GameViewport->Viewport->GetSizeXY();
	if (VpPx.X < 320 || VpPx.Y < 180 || VpPx == GLastBudgetRes) return;
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROBE_CVARS")).Contains(TEXT("ScreenPercentage"))) return;
	GLastBudgetRes = VpPx;
	const float EffectiveScreenPct = ClarityBudgetPct(VpPx);
	if (IConsoleVariable* ScreenPct = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		ScreenPct->Set(EffectiveScreenPct, ECVF_SetByGameSetting);
	}
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] P63 screen budget refreshed: output=%dx%d target=%dx%d scale=%d%% -> r.ScreenPercentage=%.1f"), VpPx.X, VpPx.Y, GRenderTargetRes.X, GRenderTargetRes.Y, GClarityScalePct, EffectiveScreenPct);
}

// ----------------------------------------------------------------------------
// 函数：GetActiveScreenPercentage —— 当前生效的 r.ScreenPercentage（内部 3D 渲染分辨率 / 输出视口，按轴线性百分比）：
//   4K 桌面无边框全屏 + 选择 1920×1080 时输出仍为 3840×2160（保持 UI 原生锐利），该值=50，内部 3D 为 1920×1080 再由 TSR 放大到 4K 输出；
//   车库遥测面板据此区分“渲染分辨率”和“输出分辨率”，避免把 4K 输出误读成 4K 渲染。
float FFuelGraphics::GetActiveScreenPercentage()
{
	if (const IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		return FMath::Clamp(CV->GetFloat(), 25.f, 100.f);
	}
	return 100.f;
}

// ----------------------------------------------------------------------------
// 函数：Apply —— 把存档图形设置推送到引擎，是整个图形配置的落点：
//   1) EnsureValid 后，除非为 CUSTOM(4) 否则用 QualityPreset 作为 Base，读取各单项级别；
//   2) 写入 GUS 的视距/阴影/GI/反射/AA/纹理/特效/后处理/植被/着色/地形质量、分辨率缩放、垂直同步、帧率上限并 ApplyNonResolutionSettings；
//   3) 覆盖动态模糊开关；按 GI/反射/VSM/AA 显式设置 Lumen GI、Lumen Ref 反射、SSR 质量、虚拟阴影、抗锯齿方法与 TSR 历史更新/拒绝质量；
//      P63 起所有 TSR 档位都用最高历史更新质量/拒绝质量/速度钳制采样，全档 16x 各向异性过滤，按 AA 档提高 TSR 历史分辨率百分比（100/150/200）；
//   4) 贴图清晰度：r.MipMapLODBias = ClarityMipBias（4K=0、2K=0.5、1K=1.5 半档偏置），r.Streaming.PoolSize 按清晰度档与平台给预算，
//      r.Streaming.MipBias 固定 0（编辑器忽略且避免双倍模糊）；
//   5) 3A 画质 CVar 表（P10 重新平衡）：Lumen 采样/降采样/辐射度缓存/八面体分辨率、反射降采样、VSM SMRT 光线数、体积雾网格、
//      FastSkyLUT、Tonemapper/Bloom/景深/色散/接触阴影，按 Base>=2 取 Hi 或 Lo；
//   6) QA 探针环境变量 FR_PROBE_CVARS（仅调测用，在最后强制覆盖 CVar 做 A/B 性能对比）；
//   7) bApplyDisplay 时设置屏幕分辨率与窗口模式（0 独占全屏 / 1 无边框 / 2 窗口）并 ApplyResolutionSettings；
//   8) 打印两行详细日志（实际生效的 CVar 值）便于排查。
// ----------------------------------------------------------------------------
void FFuelGraphics::Apply(UFuelSaveGame* S, bool bApplyDisplay)
{
	if (!S || !GEngine) return;
	UGameUserSettings* GUS = GEngine->GetGameUserSettings();
	if (!GUS) return;
	EnsureValid(S);

	// ── P27：把仅车辆画质档发布给车辆与车轮特效系统读取 ──
	GVehicleQuality = FMath::Clamp(S->VehicleQuality, 0, 3); // P27: publish the vehicle-only tier to the vehicle / wheel-FX systems
	// ── P72：把地面引导线开关发布给西奈地图叠加层读取 ──
	GRacingLine = S->RacingLine ? 1 : 0;
	// ── P62：同步主音量 / 音效音量到 FuelAudio 全局混音（所有音效/循环组件实时按新增益输出）──
	FuelAudio::SetMix(S->MasterVolume, S->SfxVolume);
	// ── P65：NVIDIA Reflex 低延迟（OFF / ON / ON+BOOST）下发到引擎 Reflex 插件并记录可用性日志 ──
	{
		FString ReflexInfo;
		const bool bReflexOk = PushReflexMode(S->ReflexMode, ReflexInfo);
		UFuelSaveGame* MutableS = S;
		MutableS->bReflexAvailable = bReflexOk ? 1 : 0;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] P65 Reflex: %s ok=%d"), *ReflexInfo, bReflexOk ? 1 : 0);
	}

	const int32 Base = (S->QualityPreset <= 3) ? S->QualityPreset : S->BaseQuality;
	const int32 Shadow = ClampLevel(S->ShadowQuality);
	const int32 ViewDist = ClampLevel(S->ViewDistanceQuality);
	const int32 Effects = ClampLevel(S->EffectsQuality);
	const int32 PostProc = ClampLevel(S->PostProcessQuality);
	const int32 GI = ClampLevel(S->GIQuality);
	const int32 Refl = ClampLevel(S->ReflectionQuality);
	const int32 AA = ClampLevel(S->AntiAliasingQuality);
	const int32 AASel = FMath::Clamp(S->AAMethod, 0, 3);          // P100: 0 OFF / 1 FXAA / 2 TAA / 3 TSR
	const int32 ShadowSel = FMath::Clamp(S->ShadowTech, 0, 2);    // P100: 0 VSM / 1 CSM / 2 CSM + PCSS
	const int32 ShadowDist = FMath::Clamp(S->ShadowDistance, 0, 3);
	const int32 ShadowSoft = FMath::Clamp(S->ShadowSoftness, 0, 2);
	const int32 VSM = (ShadowSel == 0) ? 1 : 0;

	// ── 把画质行写入引擎可缩放组（真实的 Scalability 组，随后的 CVar 覆盖在此基础上生效）──
	GUS->SetViewDistanceQuality(ViewDist);
	GUS->SetShadowQuality(Shadow);
	GUS->SetGlobalIlluminationQuality(GI);
	GUS->SetReflectionQuality(Refl);
	GUS->SetAntiAliasingQuality(AA);
	GUS->SetTextureQuality(FMath::Clamp(Base, 1, 3));
	GUS->SetVisualEffectQuality(Effects);
	GUS->SetPostProcessingQuality(PostProc);
	GUS->SetFoliageQuality(Base);
	GUS->SetShadingQuality(Base);
	GUS->SetLandscapeQuality(Base);
	GUS->SetResolutionScaleValueEx((float)FMath::Clamp(S->ResolutionScale, 50, 100));
	GUS->SetVSyncEnabled(S->VSync != 0);
	GUS->SetFrameRateLimit(S->FrameRateLimit > 0 ? (float)S->FrameRateLimit : 0.f);
	GUS->ApplyNonResolutionSettings();

	// Motion blur is a dedicated toggle: override whatever the post-process scalability level picked.
	// ECVF_SetByGameSetting survives later scalability passes until Apply() runs again.
	// ── 动态模糊独立开关：覆盖后处理可缩放组的取值（ECVF_SetByGameSetting 优先级，下次 Apply 前不会被可缩放组改回）──
	if (IConsoleVariable* MB = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")))
	{
		MB->Set(S->MotionBlur ? 3 : 0, ECVF_SetByGameSetting);
	}
	// ---- Advanced rendering overrides (live, each one independently switchable OFF) --------------------------
	// Lumen GI / reflection switches and per-tier Lumen tuning now live together in the P101 Lumen block further down
	// (after ApplyNonResolutionSettings), which writes every Lumen cvar explicitly for each GI / reflection level.
	// ── 高级渲染覆盖（实时、各自可独立关到 OFF）：Lumen GI、Lumen 反射/SSR、虚拟阴影贴图、抗锯齿方法、TSR 质量阶梯 ──
	// （Lumen 的开关与分档参数已移到下方 P101 专用段，按 GI/反射档逐项显式下发，避免切档后残留）
	// Virtual shadow maps toggle (OFF falls back to cascaded shadow maps).
	// ── P100 阴影技术：VSM / CSM / CSM+PCSS，距离四档、软度三档 ──
	if (IConsoleVariable* VSMVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable")))
	{
		VSMVar->Set(VSM, ECVF_SetByGameSetting);
	}
	{
		static const TCHAR* CascVarName = TEXT("r.Shadow.CSM.MaxCascades");
		const int32 Casc = (ShadowDist <= 0) ? 2 : ((ShadowDist == 1) ? 3 : 4);
		const float DistScale = (ShadowDist <= 0) ? 0.65f : ((ShadowDist == 1) ? 1.0f : ((ShadowDist == 2) ? 1.45f : 2.0f));
		const float TransScale = (ShadowSoft <= 0) ? 0.65f : ((ShadowSoft == 1) ? 1.1f : 1.8f);
		const int32 SoftKernel = (ShadowSoft <= 0) ? 4 : ((ShadowSoft == 1) ? 8 : 16);
		auto SetCV = [](const TCHAR* Name, float Val) { if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Val, ECVF_SetByGameSetting); };
		SetCV(CascVarName, (float)Casc);
		SetCV(TEXT("r.Shadow.DistanceScale"), DistScale);
		SetCV(TEXT("r.Shadow.CSM.TransitionScale"), TransScale);
		SetCV(TEXT("r.Shadow.MaxSoftKernelSize"), (float)SoftKernel);
		SetCV(TEXT("r.ContactShadows"), (ShadowSoft >= 1) ? 1.f : 0.f);
		SetCV(TEXT("r.Shadow.CSM.CascadeDistributionExponent"), (ShadowSel == 2) ? 2.6f : 3.1f);
		if (ShadowSel == 2 && VSM == 0)
		{
			SetCV(TEXT("r.Shadow.MaxCSMResolution"), (float)(ShadowSoft >= 2 ? 4096 : 2048));
		}
	}
	// ── P61（用户：“物体渲染体积越小，面数应该越低，车辆除外；不改模型，直接通过引擎降低面数”）：
	//    不往网格资产里烘 LOD / 不换低模 —— 纯运行时用 Nanite 的屏幕像素 LOD 控制台变量：Nanite 按物体在屏幕上的投影尺寸
	//    连续挑选簇层级，屏幕上越小（越远 / 模型本身越小）保留的三角形越少，贴近占满屏幕才回到全精度；r.Nanite.MaxPixelsPerEdge
	//    是目标三角形边长（单位像素，越大越粗）：EPIC 1.25 / HIGH 1.5 / MEDIUM 2.0 / LOW 2.6（原 P48：1.0 / 1.0 / 1.25 / 1.5）。
	//    该变量只作用于开了 Nanite 的网格（SM_FH_ 散布大树/巨石/灌木等）；车辆（SM_DuneReaper/SM_RidgeBreaker/SM_SandViper/车轮）
	//    导入时 build_nanite=False、走经典路径，天然不受影响 → “车辆除外”。（其余未开 Nanite 的经典网格没有簇层级，此变量管不到。）──
	if (IConsoleVariable* NaniteVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite")))
	{
		NaniteVar->Set(1, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* NaniteEdge = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.MaxPixelsPerEdge")))
	{
		NaniteEdge->Set(Base >= 3 ? 1.25f : (Base == 2 ? 1.5f : (Base == 1 ? 2.0f : 2.6f)), ECVF_SetByGameSetting);
	}
	// ── P67-3 屏幕噪点开关：r.Tonemapper.GrainQuantization 是引擎默认开启的 Tonemapper 抖动颗粒（天空/暗部渐变上的细噪点）──
	//    默认关闭（0）让画面干净；选项里打开后恢复引擎颗粒（1）。同时把 r.FilmGrain 一并锁定，避免其它默认值再引入噪点。
	if (IConsoleVariable* GrainQ = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Tonemapper.GrainQuantization")))
	{
		GrainQ->Set(S->NoiseGrain ? 1 : 0, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* FilmGrain = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FilmGrain")))
	{
		FilmGrain->Set(S->NoiseGrain ? 1 : 0, ECVF_SetByGameSetting);
	}
	// ── P100 抗锯齿方法：0 OFF / 1 FXAA / 2 TAA / 3 TSR（r.AntiAliasingMethod：0/1/2/4）──
	const int32 AAMethodInt = (AASel == 0) ? 0 : ((AASel == 1) ? 1 : ((AASel == 2) ? 2 : 4));
	auto SetAA = [](const TCHAR* Name, float Val) { if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Val, ECVF_SetByGameSetting); };
	SetAA(TEXT("r.AntiAliasingMethod"), (float)AAMethodInt);
	if (AASel == 3)
	{
		// TSR quality ladder: OFF/LOW 1, HIGH 2, EPIC 3 (top history update permutation for every level)
		SetAA(TEXT("r.TSR.History.ScreenPercentage"), (float)TSRHistoryPercent(AA));
		SetAA(TEXT("r.TSR.History.UpdateQuality"), 3.f);
		SetAA(TEXT("r.TSR.RejectionAntiAliasingQuality"), 2.f);
		SetAA(TEXT("r.TSR.Velocity.WeightClampingSampleCount"), 2.f);
	}
	else if (AASel == 2)
	{
		// TAA: spatial quality on the standard TAA history path
		SetAA(TEXT("r.TemporalAA.Quality"), (float)FMath::Clamp(AA, 0, 3));
	}
	else if (AASel == 1)
	{
		SetAA(TEXT("r.FXAA.Quality"), (float)FMath::Clamp(AA, 0, 3));
	}
	// UE 5.9 dropped the legacy r.PostProcessAAQuality cvar; the TSR quality ladder is driven by the
	// r.TSR.History.UpdateQuality / r.TSR.RejectionAntiAliasingQuality pair (0 = off ... 3 = max).
	// P1 clarity: the engine default for UpdateQuality is 3; the old ladder mapped HIGH (AA=2) to 2, i.e. below the
	// default, which visibly softened the 4K ground / gravel through TSR. HIGH and EPIC now run the top permutation.
	// ── P63 清晰度：引擎默认 UpdateQuality=3；LOW(AA=1) 过去只给 2/拒绝抗锯齿 1/速度钳制采样 4，行驶时发糊——
	//    现在所有开启 TSR 的档位（LOW 及以上）都跑最高历史更新置换 3 + 拒绝抗锯齿 2 + 速度钳制采样 2.0，
	//    LOW 与 HIGH 的差别只剩 TSR 历史分辨率（100% / 150% / 200%），降档不再牺牲锐度。──
	if (IConsoleVariable* TSRQ = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.UpdateQuality")))
	{
		TSRQ->Set(AA == 0 ? 0 : 3, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* TSRRej = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.RejectionAntiAliasingQuality")))
	{
		TSRRej->Set(AA == 0 ? 0 : 2, ECVF_SetByGameSetting);
	}
	// Sharpness guard against TSR temporal softening: clamp velocity weight so fast strafing / camera whip leaves a
	// crisper current-frame contribution instead of smearing history (engine default weight clamp count is 4).
	if (IConsoleVariable* TSRClamp = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.Velocity.WeightClampingSampleCount")))
	{
		TSRClamp->Set(AA > 0 ? 2.0f : 4.0f, ECVF_SetByGameSetting);
	}
	// v6 sharpness pass (4K textures): full anisotropic filtering on the ground / road / rock photo textures (the
	// road ribbon and desert floor are viewed at very grazing angles, where trilinear filtering smeared them), and a
	// higher TSR history resolution at HIGH/ULTRA so the temporal upscaler never softens the 4K detail.
	// ── P63 清晰度：各向异性过滤在全部档位都开满 16x（贴地沙地/赛道/岩石多为掠射角，8x/4x 会把远处地面抹成一条糊带；
	//    16x 在现代 GPU 上开销可以忽略），TSR 历史分辨率仍按 AA 档 100% / 150% / 200% 提升 ──
	if (IConsoleVariable* AF = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaxAnisotropy")))
	{
		AF->Set(16, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* TSR = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.ScreenPercentage")))
	{
		TSR->Set(TSRHistoryPercent(AA), ECVF_SetByGameSetting);
	}
	// 4K texture clarity control (1K / 2K / 4K): all world, road, scanned-rock and vehicle sets ship at 4096 px. The tier
	// drives the engine's global material mip bias r.MipMapLODBias (0 = full 4K, 1 = 2K mips, 2 = 1K mips). It is fed into
	// View.MaterialTextureMipBias every frame, so it takes effect instantly in editor -game and Shipping builds alike, keeps
	// anisotropic filtering intact on the shared world sampler, and also covers never_stream textures (shader-side bias).
	// r.Streaming.MipBias stays at 0 (it is ignored in editor builds and would double-blur cooked builds); the streamer pool
	// budget is sized per tier so 1K / 2K also free VRAM instead of keeping every 4K mip resident.
	// ── 4K 贴图清晰度控制（1K/2K/4K 三档）：全部贴图均为 4096px，靠全局材质 mip 偏置 r.MipMapLODBias（0=4K，1=2K，2=1K）实现，
	//    每帧进入 View.MaterialTextureMipBias，编辑器 -game 与 Shipping 包都即时生效且保留共享采样器的各向异性过滤；流送池预算随档位缩放 ──
	const int32 Clarity = FMath::Clamp(S->TextureClarity, 0, 2);
	const float MipBias = ClarityMipBias(Clarity);
	const int32 PoolMB = ClarityPoolMB(Base, Clarity);
	if (IConsoleVariable* GlobalBias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MipMapLODBias")))
	{
		GlobalBias->Set(MipBias, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* Pool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize")))
	{
		Pool->Set(PoolMB, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* Bias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.MipBias")))
	{
		Bias->Set(0, ECVF_SetByGameSetting);
	}
	// ── P66-7（用户："充分利用内存及gpu"）：把闲置的系统内存与显存用起来 ──
	//   · r.Streaming.MaxTempMemoryAllowed 50→128MB：流送换入时允许更大的临时解压/上传缓冲，高分辨率贴图批量换入更快、卡顿更少（吃系统内存，不占显存）；
	//   · r.Streaming.Boost=1.0：不做额外 mip 加减压，预算内尽量保持清晰 mip；
	//   · r.Nanite.Streaming.StreamingPoolSize（若引擎存在该 CVar）：Nanite 几何页驻留池加大到 256MB，减少大树/巨石的簇页换入换出；
	//   · r.Streaming.UseFixedPoolSize=0：允许流送池在预算内按需增长而不是提前卡在固定分配上。
	if (IConsoleVariable* TempMem = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.MaxTempMemoryAllowed")))
	{
		TempMem->Set(128, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* Boost = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.Boost")))
	{
		Boost->Set(1.0f, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* NanitePool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.Streaming.StreamingPoolSize")))
	{
		NanitePool->Set(256, ECVF_SetByGameSetting);
	}
	if (IConsoleVariable* FixedPool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.UseFixedPoolSize")))
	{
		FixedPool->Set(0, ECVF_SetByGameSetting);
	}

	// ---- P3 3A cinematic quality pass (quality-gated, live, ECVF_SetByGameSetting) -------------------------------
	// P10 perf rebalance: same feature set, no visible downgrade, but the most wasteful permutations are gone -
	//  * r.SkyAtmosphere.FastSkyLUT=1 at every tier: the full-res sky LUT was evaluated per sky pixel (and the engine's own
	//    "Fast Aerial Perspective ... will look wrong" on-screen warning fires when FastApplyOnOpaque runs without it).
	//  * Lumen gather / radiance cache / tracing octahedron at the engine default resolutions (the ULTRA-only bumps cost
	//    4-8x gather time for sub-pixel differences under TSR).
	//  * Lumen reflections stay half-res (DownsampleFactor 2), roughness trace kept at the HIGH tier value.
	//  * VSM SMRT directional shadows: 4 rays x 2 samples at every tier (8x4 at ULTRA measured 2-3x the VSM cost for a
	//    penumbra difference the desert sun angle makes invisible), shadow page LOD bias back to 0.
	//  * Volumetric fog froxel grid 12 px / 96 slices at HIGH+ (8 px / 128 = 4.1 M froxels was the single biggest
	//    full-screen cost; the fog volume is a 120 m dust shell, the coarser grid is visually indistinguishable).
	// ── P3 3A 电影级画质 + P10 性能再平衡：同一功能集不降观感，只砍最浪费的排列组合（FastSkyLUT 全档开启、Lumen 收集/缓存/追踪
	//    八面体用引擎默认分辨率、反射半分辨率、VSM SMRT 4×2、体积雾网格 16/12px×64/96、天空 LUT 128/256、Tonemapper/Bloom 3/5 等）──
	struct FQCVar { const TCHAR* Name; float Lo; float Hi; };
	// P101: Lumen GI / reflection entries were pulled out of this two-column table (see the dedicated Lumen tiers below).
	// Keeping them here forced HIGH and EPIC onto the same 16px screen-probe grid and half-res reflections.
	// ── P101：Lumen 条目已从本表拆出，改由下方按 GI/反射档独立下发 ──
	static const FQCVar QCVars[] = {
		{ TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional"), 4.f, 4.f },
		{ TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional"), 2.f, 2.f },
		// P81-1: r.Shadow.Virtual.ResolutionLodBiasDirectional 改由 FFuelShadowLOD::ApplyFromSettings 按阴影 LOD 档位 + 运行时状态下发
		{ TEXT("r.VolumetricFog.GridPixelSize"), 16.f, 12.f },
		{ TEXT("r.VolumetricFog.GridSizeZ"), 64.f, 96.f },
		{ TEXT("r.SkyAtmosphere.FastSkyLUT"), 1.f, 1.f },
		{ TEXT("r.SkyAtmosphere.FastSkyLUT.Width"), 128.f, 256.f },
		{ TEXT("r.Tonemapper.Quality"), 3.f, 5.f },
		{ TEXT("r.BloomQuality"), 3.f, 5.f },
		{ TEXT("r.SceneColorFringeQuality"), 0.f, 1.f },
		// P70-B: contact (screen-space) shadows enabled at LOW too. Engine default is 1 (ConsoleManager.cpp:4216) and no
		// scalability tier disables it (BaseScalability.ini has no ContactShadow entry); the pass is one depth-reprojection
		// mask for the single active directional light, so the cost is bounded. Light-side length/intensity live on SunLight.
		{ TEXT("r.ContactShadows"), 1.f, 1.f },
		{ TEXT("r.DepthOfFieldQuality"), 1.f, 2.f },
		// ── P69 强化天空观感：引擎 BaseScalability.ini 在最低可缩放档（Low）把 r.VolumetricCloud 设为 0（体积云整体消失 → 天空一片
		//    死灰平色）；这里在可缩放组之后全档强开体积云，并按档位限制单像素最多步进/阴影/环境遮蔽采样数：低档用少步进+最大距离
		//    提前收满（视觉上云团轮廓不变，GPU 开销可控），高档给足步进让云缘/自阴影更细腻。──
		{ TEXT("r.VolumetricCloud"), 1.f, 1.f },
		// P70-B: master switch for the volumetric-cloud shadow map (cloud shadows onto opaque surfaces + atmosphere).
		// Engine default 1 (VolumetricCloudRendering.cpp:171); set explicitly at every tier so a scalability/INI pass can't
		// turn it off at LOW. The per-light enable + strengths live on the SunLight component (FuelWorld.cpp constructor).
		{ TEXT("r.VolumetricCloud.ShadowMap"), 1.f, 1.f },
		{ TEXT("r.VolumetricCloud.DistanceToSampleMaxCount"), 28.f, 15.f },
		{ TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), 220.f, 512.f },
		{ TEXT("r.VolumetricCloud.Shadow.ViewRaySampleMaxCount"), 32.f, 80.f },
		{ TEXT("r.VolumetricCloud.ShadowMap.RaySampleMaxCount"), 64.f, 128.f },
		{ TEXT("r.VolumetricCloud.SkyAO.TraceSampleCount"), 6.f, 10.f },
	};
	const bool bHi3A = Base >= 2;
	for (const FQCVar& Q : QCVars)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Q.Name))
		{
			V->Set(bHi3A ? Q.Hi : Q.Lo, ECVF_SetByGameSetting);
		}
	}
	// ── P101 Lumen 分档优化 ──
	// 引擎 BaseScalability 的官方档位本身就是按 GPU 预算标定的：HIGH = 屏幕探针 32px 网格 / 16 射线辐射缓存 / 自适应探针 16，
	// EPIC = 16px 网格 / 32 射线 / 自适应 8 / Mesh SDF 追踪。旧实现把它们塞进上面的 Base>=2 二选一表，把 HIGH 与 EPIC 的
	// ScreenProbeGather.DownsampleFactor 统统钉在 16（1080p 均匀探针 120×68=8160 + 50% 自适应 ≈ 12240，官方 HIGH 只需
	// 60×34=2040 + 自适应 ≈ 3060），并把 Lumen.Reflections.DownsampleFactor 全档钉在 2（连官方 EPIC 的 1 也被降了半档），
	// 同时给所有档位追踪到粗糙度 0.4/0.5 的反射。这里按 GI/反射档分别显式下发全部受管 CVar：GameSetting 优先级高于
	// 可缩放组，所以每个档位都必须把每一项写全，否则从 EPIC 切回 HIGH 时会残留上一档的 GameSetting 值。
	// 其余未列出的 Lumen 变量（SurfaceCache 图集/卡片密度、DirectLighting/Radiosity 更新率、ShortRangeAO、TranslucencyVolume 等）
	// 仍由官方可缩放档位驱动——每次 Apply 都会先 ApplyNonResolutionSettings 重新套用当前档。
	auto SetLumenCV = [](const TCHAR* Name, float Val)
	{
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			V->Set(Val, ECVF_SetByGameSetting);
		}
	};
	struct FLumenGI { float Allow; float FinalGatherMethod; float Downsample; float RadProbeRes; float RadBudget; float Adaptive; float AllocFrac; float Octa; float TraceMeshSDF; };
	// GIQuality: 0 OFF / 1 LOW（辐照度场）/ 2 HIGH（屏幕探针 32px，3060 1080p 目标档）/ 3 EPIC（屏幕探针 16px + Mesh SDF）
	static const FLumenGI LumenGI[4] = {
		// Allow FGM Downsample ProbeRes Budget Adaptive AllocFrac Octa TraceMeshSDF
		{ 0.f, 0.f, 32.f, 16.f, 100.f, 8.f, 0.5f, 8.f, 0.f }, // 0 OFF（仅显式关掉，值不会运行）
		{ 1.f, 0.f, 32.f, 16.f, 100.f, 8.f, 0.5f, 8.f, 0.f }, // 1 LOW：Lumen Irradiance Volume（官方 @1，最省）
		{ 1.f, 1.f, 32.f, 16.f, 100.f, 12.f, 0.4f, 8.f, 0.f }, // 2 HIGH：官方 @2 的 32px 网格；自适应探针 16→12、上限 0.5→0.4（约 2856 探针，较旧 12240 降 77%）
		{ 1.f, 1.f, 16.f, 32.f, 150.f, 8.f, 0.5f, 8.f, 1.f }, // 3 EPIC：官方 @3（16px 网格 / 32 射线辐射缓存 / Mesh SDF / 全分辨率质量），八面体保持 8 射线
	};
	const FLumenGI& LG = LumenGI[FMath::Clamp(GI, 0, 3)];
	SetLumenCV(TEXT("r.Lumen.DiffuseIndirect.Allow"), LG.Allow);
	SetLumenCV(TEXT("r.Lumen.FinalGatherMethod"), LG.FinalGatherMethod);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.ScreenTraces"), 1.f);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), LG.Downsample);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution"), LG.RadProbeRes);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.NumProbesToTraceBudget"), LG.RadBudget);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.NumAdaptiveProbes"), LG.Adaptive);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.AdaptiveProbeAllocationFraction"), LG.AllocFrac);
	SetLumenCV(TEXT("r.Lumen.ScreenProbeGather.TracingOctahedronResolution"), LG.Octa);
	SetLumenCV(TEXT("r.Lumen.TraceMeshSDFs.Allow"), LG.TraceMeshSDF);
	struct FLumenRefl { float Allow; float SSR; float Downsample; float MaxRough; float FoliageRough; float ReconSamples; };
	// ReflectionQuality: 0 OFF / 1 LOW（仅 SSR）/ 2 HIGH（Lumen 半分辨率追踪）/ 3 EPIC（Lumen 全分辨率追踪）
	static const FLumenRefl LumenRefl[4] = {
		// Allow SSR Downsample MaxRough FoliageRough ReconSamples
		{ 0.f, 0.f, 2.f, 0.3f, 0.2f, 3.f }, // 0 OFF
		{ 0.f, 2.f, 2.f, 0.3f, 0.2f, 3.f }, // 1 LOW：仅屏幕空间反射
		{ 1.f, 2.f, 2.f, 0.3f, 0.2f, 3.f }, // 2 HIGH：半分辨率 Lumen 反射；粗糙度 > 0.3 的沙地/岩石交给 SSR 与反射捕获，不再白追专用射线
		{ 1.f, 3.f, 1.f, 0.5f, 0.4f, 5.f }, // 3 EPIC：恢复官方 @3 的全分辨率追踪（旧表强制 2 等于把 EPIC 降了半档）+ 0.5 粗糙度上限
	};
	const FLumenRefl& LR = LumenRefl[FMath::Clamp(Refl, 0, 3)];
	SetLumenCV(TEXT("r.Lumen.Reflections.Allow"), LR.Allow);
	SetLumenCV(TEXT("r.SSR.Quality"), LR.SSR);
	SetLumenCV(TEXT("r.Lumen.Reflections.ScreenTraces"), 1.f);
	SetLumenCV(TEXT("r.Lumen.Reflections.DownsampleFactor"), LR.Downsample);
	SetLumenCV(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"), LR.MaxRough);
	SetLumenCV(TEXT("r.Lumen.Reflections.MaxRoughnessToTraceForFoliage"), LR.FoliageRough);
	SetLumenCV(TEXT("r.Lumen.Reflections.ScreenSpaceReconstruction.NumSamples"), LR.ReconSamples);
	// ── P81-1 阴影 LOD：按阴影画质档 + VSM 开关下发 VSM clipmap First/LastLevel、粗页层级、方向光/局部光分辨率偏置；
	//    同时递增 generation，AFuelWorld::UpdateShadowLOD 下一帧把 CSM 级联/距离与相机高度/车速运行时 LOD 同步到光源组件 ──
	FFuelShadowLOD::ApplyFromSettings(S);
	// ── P81-2 阴影动态刷新频率控制：按阴影档位下发 VSM 静态页驻留阈值（LOW 24 / MEDIUM 32 / HIGH 48 / ULTRA 64 帧）──
	FFuelShadowRefresh::ApplyFromSettings(S);

	const TArray<FIntPoint>& R = Resolutions();
	// P96 QA-only：FR_QA_FORCE1080=1 强制窗口化 1920×1080 输出（不写存档），用于真实 1080p 帧率验收；
	// 此前 QA 存档 WindowMode=1(无边框)，会把 -windowed -ResX=1920 覆盖成桌面原生 3840×2160，测出来的是 4K 帧耗。
	const bool bQaForce1080 = !FPlatformMisc::GetEnvironmentVariable(TEXT("FR_QA_FORCE1080")).IsEmpty();
	const FIntPoint SavedRes = bQaForce1080 ? FIntPoint(1920, 1080) : (R.IsValidIndex(S->ResolutionIndex) ? R[S->ResolutionIndex] : FIntPoint(1920, 1080));
	// ── P63 清晰度：独占全屏(0) / 无边框全屏(1) 一律按当前显示器原生分辨率输出（1:1 像素映射，不再被旧存档里
	//    选过的 1920×1080 / 2560×1440 拖去非原生分辨率或让桌面合成器拉伸）；只有窗口模式(2)才用存档里选的 Resolutions 项。
	//    存档的 ResolutionIndex 本身不改，切回窗口模式仍按玩家之前选的分辨率。──
	FIntPoint DesktopRes = GUS->GetDesktopResolution();
	if (DesktopRes.X < 640 || DesktopRes.Y < 360) DesktopRes = SavedRes;
	const int32 WinModeEff = bQaForce1080 ? 2 : S->WindowMode;
	const FIntPoint Res = (WinModeEff == 2) ? SavedRes : DesktopRes;

	// ── P63 清晰度（P74 修订）：高 DPI 物理像素输出 + 内部 3D 分辨率按玩家所选渲染分辨率缩放 ──
	// 背景（实测）：-game 进程默认 DPI 未感知（bAllowHighDPIInGameMode 缺省 False），在 4K@150% 显示器上 Windows 只给它
	// 2560×1440 的逻辑桌面，整个窗口（3D + UI 文字）渲染完再由 DWM 1.5× 双线性拉伸到物理 3840×2160 → 全屏发糊。
	// DefaultEngine.ini 打开 bAllowHighDPIInGameMode=True 后进程按物理分辨率输出：UI/Slate 以 2.0× 物理像素重绘，
	// 文字和面板原生锐利。无边框/独占全屏的输出仍固定为桌面原生分辨率（1:1 像素映射，不靠桌面合成器拉伸），
	// 但内部 3D 渲染分辨率严格按玩家在“渲染分辨率”行选的值（SavedRes）缩放：4K 桌面选 1920×1080 → r.ScreenPercentage=50%
	// （3D 内部 1920×1080，TSR 放大到 4K 输出），选 2560×1440 → 66.7%，选原生 4K → 100%；窗口化时输出=所选分辨率 → 100%。
	// 玩家在设置里选的“分辨率缩放”百分比在此基础上按比例相乘（如 4K 桌面选 1080p 再设 80% → 40%、内部 1536×864）。
	// 预算基准分辨率：bApplyDisplay=true 时按即将切换到的输出分辨率 Res（无边框/独占 = 桌面原生，窗口 = 存档分辨率）；
	// 其他 Apply（选项调整 / 交互中改设置）取当前渲染目标 FViewport 的真实像素尺寸（物理像素，不受 Slate DPI 缩放影响）。
	// 注意：-game -windowed 启动早期的 InitGame Apply 里视口还没落定（仍报桌面尺寸），所以真正的校正交给每帧的
	// FFuelGraphics::RefreshScreenBudget()（首帧 / 窗口尺寸变化时按实际输出像素重算预算）。
	FIntPoint BudgetRes = Res;
	if (!bApplyDisplay && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint VpPx = GEngine->GameViewport->Viewport->GetSizeXY();
		if (VpPx.X >= 320 && VpPx.Y >= 180) BudgetRes = VpPx;
	}
	GClarityScalePct = S->ResolutionScale;
	GRenderTargetRes = SavedRes;
	GLastBudgetRes = BudgetRes;
	const float EffectiveScreenPct = ClarityBudgetPct(BudgetRes);
	// 应用内部 3D 像素预算后的 r.ScreenPercentage（ECVF_SetByGameSetting 高于可缩放组 sg.ResolutionQuality 推的
	// ECVF_SetByScalability，所以即使 ApplyNonResolutionSettings 刚把 100% 写进去，这里也能稳定覆盖）；
	// 放在 FR_PROBE_CVARS 探针之前，QA 仍可用探针强制别的 r.ScreenPercentage 做 A/B。
	if (IConsoleVariable* ScreenPct = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		ScreenPct->Set(EffectiveScreenPct, ECVF_SetByGameSetting);
	}

	// P10 QA-only probe hook (never set in normal play): FR_PROBE_CVARS="name=value;name=value" forces console variables
	// AFTER the preset / scalability pass, so perf QA runs can A/B individual GPU cost buckets (clouds, Lumen, VSM, fog...).
	// ── P10 QA 专用探针：环境变量 FR_PROBE_CVARS="name=value;..." 在预设/可缩放组之后强制设置 CVar，用于性能 QA 对单个 GPU 开销
	//    分项（云、Lumen、VSM、雾…）做 A/B 对比；正常游玩不会设置 ──
	if (const FString Probe = FPlatformMisc::GetEnvironmentVariable(TEXT("FR_PROBE_CVARS")); !Probe.IsEmpty())
	{
		TArray<FString> Items;
		Probe.ParseIntoArray(Items, TEXT(";"), true);
		for (const FString& It : Items)
		{
			FString N, V;
			if (It.Split(TEXT("="), &N, &V))
			{
				if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(*N.TrimStartAndEnd()))
				{
					CV->Set(*V.TrimStartAndEnd(), ECVF_SetByGameSetting);
					UE_LOG(LogTemp, Display, TEXT("[FuelRace] PROBE cvar %s=%s"), *N.TrimStartAndEnd(), *V.TrimStartAndEnd());
				}
			}
		}
	}
	// ── 按需应用显示设置：窗口模式 0=独占全屏 / 1=无边框全屏 / 2=窗口化，SetScreenResolution 后 ApplyResolutionSettings ──
	if (bApplyDisplay)
	{
		EWindowMode::Type Mode = EWindowMode::WindowedFullscreen;
		if (WinModeEff == 0) Mode = EWindowMode::Fullscreen;
		else if (WinModeEff == 2) Mode = EWindowMode::Windowed;
		GUS->SetScreenResolution(Res);
		GUS->SetFullscreenMode(Mode);
		GUS->ApplyResolutionSettings(false);
	}

	auto CVal = [](const TCHAR* Name) -> int32
	{
		const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
		return V ? V->GetInt() : -1;
	};
	auto CValF = [](const TCHAR* Name) -> float
	{
		const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name);
		return V ? V->GetFloat() : -1.f;
	};
	// ── 调试日志：打印所有已配置项以及从控制台变量读回的实际生效值，便于排查图形设置未生效问题 ──
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] Graphics applied: preset=%s base=%d shadow=%d view=%d fx=%d post=%d gi=%d refl=%d vsm=%d aa=%d clarity=%s mipBias=%.2f pool=%d scale=%d%% screenPct=%.1f(out=%dx%d render=%dx%d) mb=%d fullscreenmode=%d res=%dx%d (saved=%dx%d) vsync=%d cap=%d displayApplied=%d tsrHist=%d | live: ssgi=%d sslr=%d ssr=%d vsm=%d aam=%d tsrq=%d tsrpct=%d aniso=%d poolMB=%d mb=%d spCVar=%.1f"),
		*PresetName(S->QualityPreset), Base, Shadow, ViewDist, Effects, PostProc, GI, Refl, VSM, AA, ClarityName(Clarity), MipBias, PoolMB, S->ResolutionScale, EffectiveScreenPct, BudgetRes.X, BudgetRes.Y, SavedRes.X, SavedRes.Y, S->MotionBlur,
		(int32)S->WindowMode, Res.X, Res.Y, SavedRes.X, SavedRes.Y, S->VSync, S->FrameRateLimit, bApplyDisplay ? 1 : 0,
		TSRHistoryPercent(AA),
		CVal(TEXT("r.Lumen.DiffuseIndirect.Allow")), CVal(TEXT("r.Lumen.Reflections.Allow")), CVal(TEXT("r.SSR.Quality")),
		CVal(TEXT("r.Shadow.Virtual.Enable")), CVal(TEXT("r.AntiAliasingMethod")), CVal(TEXT("r.TSR.History.UpdateQuality")),
		CVal(TEXT("r.TSR.History.ScreenPercentage")), CVal(TEXT("r.MaxAnisotropy")), CVal(TEXT("r.Streaming.PoolSize")),
		CVal(TEXT("r.MotionBlurQuality")), CValF(TEXT("r.ScreenPercentage")));
	// ── P48/P61 Nanite 生效值日志（r.Nanite 开关 + MaxPixelsPerEdge + 档位，确认运行时 LOD 减免路径；车辆为经典非 Nanite 路径不受影响）──
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] P48/P61 nanite LOD: r.Nanite=%d maxPixelsPerEdge=%.2f base=%d (screen-size cluster LOD; vehicles classic non-nanite)"), CVal(TEXT("r.Nanite")), CValF(TEXT("r.Nanite.MaxPixelsPerEdge")), Base);
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] 3A pass (%s): lumenProbeRes=%d lumenDownsample=%d smrtRays=%d fogGrid=%d fogZ=%d fastSkyLUT=%d tonemapQ=%d bloomQ=%d"), bHi3A ? TEXT("HIGH") : TEXT("LOW"),
		CVal(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution")), CVal(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor")),
		CVal(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional")), CVal(TEXT("r.VolumetricFog.GridPixelSize")), CVal(TEXT("r.VolumetricFog.GridSizeZ")),
		CVal(TEXT("r.SkyAtmosphere.FastSkyLUT")), CVal(TEXT("r.Tonemapper.Quality")), CVal(TEXT("r.BloomQuality")));
	// ── P101 Lumen 生效值日志：核对 GI/反射逐档参数（含自适应探针与粗糙度上限）是否按档位准确落地 ──
	UE_LOG(LogTemp, Log, TEXT("[FuelRace] P101 Lumen: gi=%d refl=%d allow=%d fgm=%d downsample=%d probeRes=%d budget=%d adaptive=%d alloc=%.2f octa=%d traceMeshSDF=%d | reflAllow=%d downsample=%d maxRough=%.2f foliageRough=%.2f ssr=%d recon=%d"), GI, Refl,
		CVal(TEXT("r.Lumen.DiffuseIndirect.Allow")), CVal(TEXT("r.Lumen.FinalGatherMethod")), CVal(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor")),
		CVal(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution")), CVal(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.NumProbesToTraceBudget")),
		CVal(TEXT("r.Lumen.ScreenProbeGather.NumAdaptiveProbes")), CValF(TEXT("r.Lumen.ScreenProbeGather.AdaptiveProbeAllocationFraction")),
		CVal(TEXT("r.Lumen.ScreenProbeGather.TracingOctahedronResolution")), CVal(TEXT("r.Lumen.TraceMeshSDFs.Allow")),
		CVal(TEXT("r.Lumen.Reflections.Allow")), CVal(TEXT("r.Lumen.Reflections.DownsampleFactor")), CValF(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace")),
		CValF(TEXT("r.Lumen.Reflections.MaxRoughnessToTraceForFoliage")), CVal(TEXT("r.SSR.Quality")), CVal(TEXT("r.Lumen.Reflections.ScreenSpaceReconstruction.NumSamples")));
}

// ----------------------------------------------------------------------------
// 函数：CyclePreset —— 切换世界画质预设：CUSTOM(4) 时从 BaseQuality 起步，按 Dir 在 0..3 之间循环，并同步阴影/视距/特效/后处理/
//   GI/反射/AA 与 VSM（P>=1 开），预设档与各单项行保持一致。
// ----------------------------------------------------------------------------
void FFuelGraphics::CyclePreset(UFuelSaveGame* S, int32 Dir)
{
	if (!S || Dir == 0) return;
	int32 P;
	if (S->QualityPreset == 4) P = ClampLevel(S->BaseQuality) + Dir;
	else P = S->QualityPreset + Dir;
	P = ((P % 4) + 4) % 4;
	S->QualityPreset = P;
	S->BaseQuality = P;
	S->ShadowQuality = P;
	S->ViewDistanceQuality = P;
	S->EffectsQuality = P;
	S->PostProcessQuality = P;
	S->GIQuality = P;
	S->ReflectionQuality = P;
	S->AntiAliasingQuality = P;
	S->AAMethod = 3;
	S->ShadowTech = P >= 1 ? 0 : 1;
	S->VirtualShadows = P >= 1 ? 1 : 0;
	S->ShadowDistance = 1;
	S->ShadowSoftness = 1;
}

// ----------------------------------------------------------------------------
// 函数：AdjustRow —— 对选项列表某行应用一次左右调节（DX 为步进方向），返回存档值是否发生变化：
//   RowPreset 调 CyclePreset；RowResolutionScale 在缩放档位表移动；阴影/视距/特效/后处理/高级渲染行步进后 SyncPresetFromRows
//   反推预设（可能变为 CUSTOM）；RowTextureClarity 三态循环 1K→2K→4K；RowMotionBlur/RowVSync/RowAssist/RowShowFPS 为开关翻转；
//   RowVehicleQuality 独立 4 档循环并立刻更新全局缓存（不影响世界预设与任何世界行）；RowResolution/RowWindowMode/RowFrameRateLimit/
//   RowDifficulty 循环移动；RowLanguage 在中英文间切换并立即 SetLanguage（bLangChosen 标记用户显式选择，覆盖简体中文默认）；
//   RowGI/RowReflections/RowAntiAliasing 四档 OFF→LOW→HIGH→EPIC；RowVirtualShadows 开关；RowFOV 每次 ±2° 夹 70..100、
//   RowSteerSens 每次 ±0.05 夹 0.6..1.4、RowDeadzone 在 {0.08..0.28} 六档移动、RowRumble 在 {0,0.35,0.7,1} 四档移动；未知行返回 false。
// ----------------------------------------------------------------------------
bool FFuelGraphics::AdjustRow(UFuelSaveGame* S, int32 Row, int32 DX)
{
	if (!S || DX == 0) return false;
	EnsureValid(S);
	switch (Row)
	{
	case RowPreset:
		CyclePreset(S, DX > 0 ? 1 : -1);
		return true;
	case RowResolutionScale:
	{
		const int32 Old = S->ResolutionScale;
		const int32 Idx = FMath::Clamp(IndexOfScale(S->ResolutionScale) + (DX > 0 ? 1 : -1), 0, GNumScaleSteps - 1);
		S->ResolutionScale = GResolutionScaleSteps[Idx];
		return S->ResolutionScale != Old;
	}
	case RowShadows:
	{
		const int32 Old = S->ShadowQuality;
		S->ShadowQuality = ClampLevel(S->ShadowQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ShadowQuality != Old;
	}
	case RowViewDistance:
	{
		const int32 Old = S->ViewDistanceQuality;
		S->ViewDistanceQuality = ClampLevel(S->ViewDistanceQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ViewDistanceQuality != Old;
	}
	case RowEffects:
	{
		const int32 Old = S->EffectsQuality;
		S->EffectsQuality = ClampLevel(S->EffectsQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->EffectsQuality != Old;
	}
	case RowPostProcess:
	{
		const int32 Old = S->PostProcessQuality;
		S->PostProcessQuality = ClampLevel(S->PostProcessQuality + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->PostProcessQuality != Old;
	}
	case RowTextureClarity:
	{
		// 3-state cycle: 1K -> 2K -> 4K -> 1K (confirm cycles forward as well).
		const int32 Old = FMath::Clamp(S->TextureClarity, 0, 2);
		S->TextureClarity = (Old + (DX > 0 ? 1 : 2)) % 3;
		return S->TextureClarity != Old;
	}
	case RowMotionBlur:
		S->MotionBlur = S->MotionBlur ? 0 : 1;
		return true;
	case RowVehicleQuality:
	{
		// P27: independent 4-step vehicle-only tier (LOW / MEDIUM / HIGH / ULTRA); does not touch the preset or any
		// world row, so a player can keep the world at LOW while the car keeps full shadow + dust detail (or vice versa).
		const int32 Old = FMath::Clamp(S->VehicleQuality, 0, 3);
		S->VehicleQuality = (Old + (DX > 0 ? 1 : 3)) % 4;
		GVehicleQuality = S->VehicleQuality;
		return S->VehicleQuality != Old;
	}
	case RowResolution:
	{
		const int32 N = Resolutions().Num();
		const int32 Old = S->ResolutionIndex;
		S->ResolutionIndex = ((S->ResolutionIndex + (DX > 0 ? 1 : -1)) % N + N) % N;
		return S->ResolutionIndex != Old;
	}
	case RowWindowMode:
	{
		const int32 Old = S->WindowMode;
		S->WindowMode = ((S->WindowMode + (DX > 0 ? 1 : -1)) % 3 + 3) % 3;
		return S->WindowMode != Old;
	}
	case RowVSync:
		S->VSync = S->VSync ? 0 : 1;
		return true;
	case RowFrameRateLimit:
	{
		const int32 Old = S->FrameRateLimit;
		const int32 Idx = (IndexOfFrameLimit(S->FrameRateLimit) + (DX > 0 ? 1 : -1) + GNumFrameLimits) % GNumFrameLimits;
		S->FrameRateLimit = GFrameLimitValues[Idx];
		return S->FrameRateLimit != Old;
	}
	case RowLanguage:
	{
		// Two languages: left/right and confirm all flip to the other one and take effect immediately.
		const int32 Old = FMath::Clamp(S->Language < 0 ? FFuelLoc::GetLanguage() : S->Language, 0, FFuelLoc::NumLanguages - 1);
		S->Language = 1 - Old;
		S->bLangChosen = true; // P17: an explicit choice is the only thing that overrides the Simplified Chinese default
		FFuelLoc::SetLanguage(S->Language);
		return true;
	}
	case RowGI:
	{
		// 4-state advanced row: OFF -> LOW -> HIGH -> EPIC
		const int32 Old = ClampLevel(S->GIQuality);
		S->GIQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->GIQuality != Old;
	}
	case RowReflections:
	{
		const int32 Old = ClampLevel(S->ReflectionQuality);
		S->ReflectionQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->ReflectionQuality != Old;
	}
	case RowVirtualShadows:
	{
		// P100: cycle shadow technique VSM -> CSM -> CSM + PCSS
		const int32 Old = FMath::Clamp(S->ShadowTech, 0, 2);
		S->ShadowTech = (Old + (DX > 0 ? 1 : 2)) % 3;
		S->VirtualShadows = (S->ShadowTech == 0) ? 1 : 0;
		SyncPresetFromRows(S);
		return S->ShadowTech != Old;
	}
	case RowShadowDistance:
	{
		const int32 Old = FMath::Clamp(S->ShadowDistance, 0, 3);
		S->ShadowDistance = FMath::Clamp(Old + (DX > 0 ? 1 : -1), 0, 3);
		SyncPresetFromRows(S);
		return S->ShadowDistance != Old;
	}
	case RowShadowSoftness:
	{
		const int32 Old = FMath::Clamp(S->ShadowSoftness, 0, 2);
		S->ShadowSoftness = FMath::Clamp(Old + (DX > 0 ? 1 : -1), 0, 2);
		SyncPresetFromRows(S);
		return S->ShadowSoftness != Old;
	}
	case RowAntiAliasing:
	{
		// P100: cycle AA method OFF -> FXAA -> TAA -> TSR
		const int32 Old = FMath::Clamp(S->AAMethod, 0, 3);
		S->AAMethod = (Old + (DX > 0 ? 1 : 3)) % 4;
		SyncPresetFromRows(S);
		return S->AAMethod != Old;
	}
	case RowAAQuality:
	{
		const int32 Old = ClampLevel(S->AntiAliasingQuality);
		S->AntiAliasingQuality = ClampLevel(Old + (DX > 0 ? 1 : -1));
		SyncPresetFromRows(S);
		return S->AntiAliasingQuality != Old;
	}
	case RowFOV:
	{
		const float Old = S->FOV;
		S->FOV = FMath::Clamp(S->FOV + (DX > 0 ? 2.f : -2.f), 70.f, 100.f);
		return !FMath::IsNearlyEqual(S->FOV, Old);
	}
	case RowSteerSens:
	{
		const float Old = S->SteerSensitivity;
		S->SteerSensitivity = FMath::Clamp(FMath::RoundToFloat((S->SteerSensitivity + (DX > 0 ? 0.05f : -0.05f)) * 20.f) / 20.f, 0.6f, 1.4f);
		return !FMath::IsNearlyEqual(S->SteerSensitivity, Old);
	}
	case RowDeadzone:
	{
		static const float Dz[] = { 0.08f, 0.12f, 0.16f, 0.20f, 0.24f, 0.28f };
		int32 Best = 0, BestD = MAX_int32;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Dz); ++I) { const int32 D = FMath::Abs(FMath::RoundToInt(Dz[I] * 100.f) - FMath::RoundToInt(S->GamepadDeadzone * 100.f)); if (D < BestD) { BestD = D; Best = I; } }
		const int32 Next = FMath::Clamp(Best + (DX > 0 ? 1 : -1), 0, (int32)UE_ARRAY_COUNT(Dz) - 1);
		const float Old = S->GamepadDeadzone;
		S->GamepadDeadzone = Dz[Next];
		return !FMath::IsNearlyEqual(S->GamepadDeadzone, Old);
	}
	case RowRumble:
	{
		static const float Rm[] = { 0.f, 0.35f, 0.7f, 1.f };
		int32 Best = 0, BestD = MAX_int32;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Rm); ++I) { const int32 D = FMath::Abs(FMath::RoundToInt(Rm[I] * 100.f) - FMath::RoundToInt(S->RumbleIntensity * 100.f)); if (D < BestD) { BestD = D; Best = I; } }
		const int32 Next = FMath::Clamp(Best + (DX > 0 ? 1 : -1), 0, (int32)UE_ARRAY_COUNT(Rm) - 1);
		const float Old = S->RumbleIntensity;
		S->RumbleIntensity = Rm[Next];
		return !FMath::IsNearlyEqual(S->RumbleIntensity, Old);
	}
	case RowAssist:
		S->DriveAssist = S->DriveAssist ? 0 : 1;
		return true;
	case RowShowFPS:
		S->ShowFPS = S->ShowFPS ? 0 : 1;
		return true;
	case RowDifficulty:
	{
		const int32 Old = S->Difficulty;
		S->Difficulty = ((S->Difficulty + (DX > 0 ? 1 : -1)) % 3 + 3) % 3;
		return S->Difficulty != Old;
	}
	case RowMasterVolume:
	{
		// P62：主音量步进 10%，夹 0..100%
		const float Old = S->MasterVolume;
		S->MasterVolume = FMath::Clamp(FMath::RoundToFloat((S->MasterVolume + (DX > 0 ? 0.10f : -0.10f)) * 10.f) / 10.f, 0.f, 1.f);
		return !FMath::IsNearlyEqual(S->MasterVolume, Old);
	}
	case RowSfxVolume:
	{
		// P62：音效音量步进 10%，夹 0..100%
		const float Old = S->SfxVolume;
		S->SfxVolume = FMath::Clamp(FMath::RoundToFloat((S->SfxVolume + (DX > 0 ? 0.10f : -0.10f)) * 10.f) / 10.f, 0.f, 1.f);
		return !FMath::IsNearlyEqual(S->SfxVolume, Old);
	}
	case RowReflex:
	{
		// P65：NVIDIA Reflex 三态循环 OFF → ON → ON + BOOST（0/1/2）
		const int32 Old = FMath::Clamp(S->ReflexMode, 0, 2);
		S->ReflexMode = (Old + (DX > 0 ? 1 : 2)) % 3;
		return S->ReflexMode != Old;
	}
	case RowNoiseGrain:
	{
		// P67-3：屏幕噪点开关（默认关）
		const int32 Old = S->NoiseGrain ? 1 : 0;
		S->NoiseGrain = Old ? 0 : 1;
		return S->NoiseGrain != Old;
	}
	case RowRacingLine:
	{
		// P72：地面引导线开关（默认开）；即时发布到全局缓存，叠加层下一帧即按新值显隐
		const int32 Old = S->RacingLine ? 1 : 0;
		S->RacingLine = Old ? 0 : 1;
		GRacingLine = S->RacingLine;
		return S->RacingLine != Old;
	}
	default:
		return false;
	}
}

// 函数：RowConfirmable / RowConfirmToggles —— 确认键语义：RowConfirmable 表示该行可按确认键执行动作（重置）或切换开关；
//   RowConfirmToggles 表示确认时是“翻转/循环该行的值”而不是执行动作（如贴图清晰度、动态模糊、垂直同步、语言、高级渲染行、驾驶辅助、显示 FPS）──
bool FFuelGraphics::RowConfirmable(int32 Row)
{
	return Row == RowPreset || Row == RowTextureClarity || Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage
		|| Row == RowGI || Row == RowReflections || Row == RowVirtualShadows || Row == RowShadowDistance || Row == RowShadowSoftness
		|| Row == RowAntiAliasing || Row == RowAAQuality
		|| Row == RowAssist || Row == RowShowFPS || Row == RowReflex || Row == RowNoiseGrain || Row == RowRacingLine || Row == RowReset;
}

bool FFuelGraphics::RowConfirmToggles(int32 Row)
{
	return Row == RowTextureClarity || Row == RowMotionBlur || Row == RowVSync || Row == RowLanguage
		|| Row == RowGI || Row == RowReflections || Row == RowVirtualShadows || Row == RowShadowDistance || Row == RowShadowSoftness
		|| Row == RowAntiAliasing || Row == RowAAQuality
		|| Row == RowAssist || Row == RowShowFPS || Row == RowReflex || Row == RowNoiseGrain || Row == RowRacingLine;
}
