// ============================================================================
// 文件：FuelSaveGame.h
// 所属模块：存档（Save Game）
// 文件职责：
//   定义游戏的全部持久化数据 UFuelSaveGame（继承自引擎 USaveGame）。
//   所有字段都带 UPROPERTY，交给 UE 的反射/序列化系统自动写入存档槽。
// 数据分组：
//   1. 生涯进度：所选车辆/颜色、积分、最佳成绩、奖牌、收集物、自由探索里程；
//   2. 画面选项：画质预设、阴影/视距/特效/后处理/贴图清晰度、车辆画质、分辨率缩放、
//      动态模糊、GI/反射/虚拟阴影/抗锯齿、分辨率索引、窗口模式、垂直同步、帧率上限；
//   3. 界面语言（默认简体中文）与驾驶选项（FOV、转向灵敏度、手柄死区、震动、辅助、FPS、难度）；
//   4. 生涯进度细分：赛段最佳分段、本地前五成绩、升级件等级、自由冲刺纪录、音乐音量；
//   5. P16 车库调校与赛前环境：车辆调校滑块、已装零件、赛前时间/天气/云量/风力/龙卷风/时间流速。
// 注意事项：
//   - 增删字段时必须保持向后兼容：旧存档缺字段时会取 C++ 默认值；
//     GraphicsVersion / bLangChosen 这类版本标记用于判断旧档并做默认值迁移；
//   - 任何字段改名都相当于丢档（UE 按字段名序列化）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "FuelTypes.h"
#include "FuelSaveGame.generated.h"

UCLASS()
class FUELRACE_API UFuelSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	// ── 【生涯进度】所选车辆索引（0..2）、涂装颜色索引、当前积分 ──
	UPROPERTY() int32 SelectedVehicle = 0;
	UPROPERTY() int32 SelectedColor = 0;
	// ── P72：所选车漆质感下标（FuelPaint::FinishCount，0=原厂金属基线）；赛事总车手数（2..16，1 玩家 + N-1 AI）──
	UPROPERTY() int32 SelectedFinish = 0;
	UPROPERTY() int32 DriversTotal = FuelConst::DefaultDrivers;
	// ── P78：玩家发车位选择（-1 = 随机；0..DriversTotal-1 = P1..PN；默认 0 = 杆位）──
	UPROPERTY() int32 PlayerGridSlot = 0;
	// ── 积分、各赛事最佳用时（秒）、奖牌（0/1/2 = 无/铜/银/金）、收集物位掩码、自由探索累计里程（米） ──
	UPROPERTY() int32 Credits = 0;
	UPROPERTY() TArray<float> BestTimes;
	UPROPERTY() TArray<int32> Medals;
	UPROPERTY() int32 CollectedMask = 0;
	UPROPERTY() float FreeRideDistance = 0.f;

	// ----- Graphics / display options (see FuelGraphics.h) -----
	// QualityPreset: 0 LOW, 1 MEDIUM, 2 HIGH, 3 ULTRA, 4 CUSTOM
	// ── 【画面选项】画质预设：0 低 / 1 中 / 2 高（默认）/ 3 极致 / 4 自定义（逐项微调后即为自定义） ──
	UPROPERTY() int32 QualityPreset = 2;
	// Baseline level used for the engine groups that are not exposed as individual rows (GI, reflections, AA, textures, foliage, shading).
	// ── 基准画质档：用于未单独暴露的引擎画质组（GI、反射、抗锯齿、贴图、植被、着色等） ──
	UPROPERTY() int32 BaseQuality = 2;
	// ── 阴影、视距、特效、后处理四档：0 低 / 1 中 / 2 高 / 3 极致 ──
	UPROPERTY() int32 ShadowQuality = 2;
	UPROPERTY() int32 ViewDistanceQuality = 2;
	UPROPERTY() int32 EffectsQuality = 2;
	UPROPERTY() int32 PostProcessQuality = 2;
	// Streamed texture clarity (max texture resolution actually sampled): 0 = 1K, 1 = 2K, 2 = 4K (default)
	// ── 贴图清晰度（流送贴图实际采样的最大分辨率）：0 = 1K，1 = 2K，2 = 4K（默认） ──
	UPROPERTY() int32 TextureClarity = 2;
	// P27 vehicle-only quality tier (independent of the world preset): 0 LOW, 1 MEDIUM, 2 HIGH (default), 3 ULTRA
	// -> vehicle mesh shadow casting, headlight shadow casting, wheel dust / gravel / grain emission budget
	// ── P27 车辆单独画质档（独立于世界预设）：0 低 / 1 中 / 2 高（默认）/ 3 极致；影响车体投影、大灯投影、车轮尘烟/碎石/沙粒发射预算 ──
	UPROPERTY() int32 VehicleQuality = 2;
	// ── 渲染分辨率缩放百分比（r.ScreenPercentage，50..100）、动态模糊开关（0 关 / 1 开） ──
	UPROPERTY() int32 ResolutionScale = 100;      // r.ScreenPercentage, 50..100
	UPROPERTY() int32 MotionBlur = 1;             // 0 off, 1 on
	// Advanced rendering rows (each independently adjustable, level 0 = OFF):
	// 0 OFF, 1 LOW, 2 HIGH, 3 EPIC  -> sg.GlobalIlluminationQuality / r.Lumen.DiffuseIndirect.Allow
	// ── 高级渲染项（每项可独立调节，0 档表示关闭）：全局光照：0 关 / 1 低 / 2 高 / 3 极致 ──
	UPROPERTY() int32 GIQuality = 2;
	// 0 OFF, 1 LOW (SSR only), 2 HIGH, 3 EPIC -> sg.ReflectionQuality / r.Lumen.Reflections.Allow
	// ── 反射：0 关 / 1 低（仅 SSR）/ 2 高 / 3 极致 ──
	UPROPERTY() int32 ReflectionQuality = 2;
	// 0 OFF (cascaded shadow maps), 1 ON (virtual shadow maps) -> r.Shadow.Virtual.Enable
	// ── 虚拟阴影贴图：0 关（使用级联阴影 CSM）/ 1 开（VSM） ──
	UPROPERTY() int32 VirtualShadows = 1;
	// 0 OFF (no AA), 1 LOW, 2 HIGH, 3 EPIC (TSR) -> sg.AntiAliasingQuality + r.AntiAliasingMethod
	// ── 抗锯齿：0 关（无 AA）/ 1 低 / 2 高 / 3 极致（TSR 质量档；旧字段保留兼容）──
	UPROPERTY() int32 AntiAliasingQuality = 2;
	// ── P100：抗锯齿方法：0 OFF / 1 FXAA / 2 TAA / 3 TSR（默认 3，TSR 质量由 AntiAliasingQuality 控制）──
	UPROPERTY() int32 AAMethod = 3;
	// ── P100：阴影技术：0 虚拟阴影贴图 VSM（默认）/ 1 级联阴影 CSM / 2 CSM + PCSS 软阴影 ──
	UPROPERTY() int32 ShadowTech = 0;
	// ── P100：阴影距离档（0 近 / 1 中 / 2 远 / 3 极远）、阴影软度（0 锐利 / 1 标准 / 2 柔和）──
	UPROPERTY() int32 ShadowDistance = 1;
	UPROPERTY() int32 ShadowSoftness = 1;
	// ── 分辨率索引（指向 FFuelGraphics::Resolutions() 列表）、窗口模式：0 全屏 / 1 无边框 / 2 窗口化 ──
	UPROPERTY() int32 ResolutionIndex = 3;        // index into FFuelGraphics::Resolutions()
	UPROPERTY() int32 WindowMode = 1;             // 0 FULLSCREEN, 1 BORDERLESS, 2 WINDOWED
	// ── 垂直同步开关、帧率上限（0 = 不限） ──
	UPROPERTY() int32 VSync = 1;
	// ── P65 NVIDIA Reflex 低延迟：0 OFF / 1 ON / 2 ON + BOOST（Apply 时经 UReflexBlueprintLibrary::SetReflexMode 推送）──
	UPROPERTY() int32 ReflexMode = 1;
	// ── P65：Reflex 插件在本机是否可用（Apply() 每次刷新，不随存档序列化，仅用于选项界面显示 OFF / 不可用）──
	int32 bReflexAvailable = 0;
	// ── P67-3 屏幕噪点（Tonemapper 抖动颗粒 r.Tonemapper.GrainQuantization）：0 = 关（默认，画面干净） / 1 = 开 ──
	UPROPERTY() int32 NoiseGrain = 0;
	// ── P72 赛道地面引导线（racing line）开关：0 = 关 / 1 = 开（默认开；缓弯黄、急弯红，贴地铺在路线中心线）──
	UPROPERTY() int32 RacingLine = 1;
	UPROPERTY() int32 FrameRateLimit = 0;         // 0 = unlimited
	// ── 画面配置版本号：< 4 表示该档位早于高级渲染项（GI/反射/VSM/AA）出现，读档时需按预设迁移 ──
	UPROPERTY() int32 GraphicsVersion = 0;        // < 4 means the profile predates the advanced rendering rows (GI / reflections / VSM / AA)
	// UI language (see FuelLoc.h): 0 = English, 1 = Simplified Chinese (default). P17: the game defaults to
	// Simplified Chinese; the saved value is only honoured once the player has explicitly picked a language
	// in Options (bLangChosen), so legacy profiles that never made that choice (or were stamped by QA tours) stay ZH.
	// ── 【界面语言】0 = English，1 = 简体中文（默认）。仅当玩家在设置中明确选过语言（bLangChosen = true）才采用存档值，避免旧档/测试脚本留下的英文覆盖默认中文 ──
	UPROPERTY() int32 Language = 1;
	UPROPERTY() bool bLangChosen = false;

	// ----- P1: driving / gameplay options (also edited from the Options screen) -----
	// ── 【驾驶/玩法选项】相机视野 70..100、转向灵敏度 0.6..1.4、手柄摇杆死区 0.08..0.28、震动强度 0..1 ──
	UPROPERTY() float FOV = 82.f;              // camera field of view, 70..100
	UPROPERTY() float SteerSensitivity = 1.0f; // 0.6..1.4
	UPROPERTY() float GamepadDeadzone = 0.16f; // stick dead-zone 0.08..0.28
	UPROPERTY() float RumbleIntensity = 1.0f;  // 0..1
	// ── 驾驶辅助（0 关 / 1 开）、显示帧率（0 关 / 1 开）、难度：0 简单 / 1 普通 / 2 困难 ──
	UPROPERTY() int32 DriveAssist = 1;         // 0 OFF, 1 ON
	UPROPERTY() int32 ShowFPS = 1;             // 0 OFF, 1 ON
	UPROPERTY() int32 Difficulty = 1;          // 0 EASY, 1 NORMAL, 2 HARD
	// ----- P1/P2: progression, splits & local leaderboards -----
	// ── 【进度细分】西奈 10 个赛段（SS1..SS10）各自最佳分段用时（秒，-1 表示未跑过）、拉力赛本地前五完赛时间（升序）、3 车 × 3 升级件（引擎/轮胎/氮气）等级 0..3、90 秒自由冲刺最多收集数、音乐音量 ──
	UPROPERTY() TArray<float> StageBests;      // best split (s) for each Sinai stage SS1..SS10, -1 = unset
	UPROPERTY() TArray<float> TopTimes;        // local top-5 finish times on the Sinai rally, ascending
	UPROPERTY() TArray<int32> Upgrades;        // 3 vehicles x 3 parts (engine / tyres / nitro), level 0..3
	UPROPERTY() int32 FreeRideSprintBest = 0;  // most caches secured in a single 90 s free-ride sprint
	UPROPERTY() float MusicVolume = 0.8f;
	// ── P62 音频选项：主音量 / 音效音量（0..1，默认 85%），由 FFuelGraphics::Apply 写入 FuelAudio::SetMix 实时生效 ──
	UPROPERTY() float MasterVolume = 0.85f;
	UPROPERTY() float SfxVolume = 0.85f;

	// ----- P16: garage tuning, modular part packs and pre-event environment setup -----
	// Normalised tuning sliders: 3 vehicles x FuelTune::NumSliders entries, 0.5 = stock centre.
	// ── 【P16 车库调校 / 零件 / 赛前环境】车辆调校滑块：3 车 × FuelTune::NumSliders 项，0.5 表示原厂中点 ──
	UPROPERTY() TArray<float> VehicleTune;
	// Equipped part option index per FuelParts slot: 3 vehicles x FuelParts::Count entries (0 = stock).
	// ── 已装配零件选项下标：3 车 × FuelParts::Count 个槽位（0 = 原厂件） ──
	UPROPERTY() TArray<int32> VehicleParts;
	// Pre-event environment override edited on the Event Setup screen (follows the event signature when bEnvCustom = false).
	// ── 赛前环境覆盖开关：false 时沿用赛事签名（每场赛事自带的时间/天气）；true 时使用下方玩家自选参数 ──
	UPROPERTY() bool bEnvCustom = false;
	// ── 赛前环境参数：开赛时刻（小时，浮点）、天气索引、云量偏移、风力倍率、龙卷风开关（0/1）、P28 昼夜时间流速倍率 ──
	UPROPERTY() float EnvHour = 8.4f;
	UPROPERTY() int32 EnvWeather = 0;
	UPROPERTY() float EnvCloudBias = 0.f;
	UPROPERTY() float EnvWindScale = 1.f;
	UPROPERTY() int32 EnvTornado = 1;
	UPROPERTY() float EnvTimeScale = 1.f;   // P28: day-cycle speed multiplier set on the Event Setup screen
};