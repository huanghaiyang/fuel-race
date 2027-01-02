// ============================================================================
// 文件：FuelGraphics.h
// 所属模块：图形/显示设置（FFuelGraphics 命名空间声明）
// 文件职责：
//   定义 FUEL: AFTERBURN 的图形与显示选项模型：所有设置值保存在 UFuelSaveGame（随存档持久化），Apply() 推送到
//   UGameUserSettings / Scalability（真正的引擎可缩放组：Lumen GI 与反射、虚拟阴影贴图 VSM、TSR 历史质量、视距、特效、后处理、
//   纹理流送）、屏幕分辨率百分比 r.ScreenPercentage、垂直同步、帧率上限、动态模糊、渲染分辨率与窗口模式，全部运行时立即生效。
//   ERow 枚举列出选项界面的每一行（顺序即显示顺序）：预设、分辨率缩放、阴影、视距、特效、后处理、贴图清晰度、车辆单独画质(P27，
//   独立于世界预设)、动态模糊、分辨率、窗口模式、垂直同步、帧率上限、语言、高级渲染（GI、反射、虚拟阴影、抗锯齿）、P1 驾驶/玩法
//   行（FOV、转向灵敏度、死区、震动、辅助、显示 FPS、难度）以及重置动作行。
//   接口：Resolutions（可选分辨率列表 16:9+超宽）、ResetDefaults（恢复出厂默认 HIGH 预设/4K/原生无边框/100%/垂直同步开/全 GI 等）、
//   EnsureValid（夹取并升级旧存档，GraphicsVersion<4 补高级渲染默认，升级返回 true）、Apply（推送到引擎，bApplyDisplay 同时应用
//   分辨率和窗口模式）、CyclePreset（切换画质预设并同步各行）、AdjustRow（左右调节某行，行值变化返回 true）、RowConfirmable/
//   RowConfirmToggles、RowLabel/RowHint/RowValue/RowMeter/RowCvar（行文本与可视化）、GetVehicleQuality/GetVehicleFxScale（P27 车辆
//   画质档与车轮特效倍率）、PresetName/PresetDesc/QualityName/OnOffName/WindowModeName/FrameLimitName/ResolutionName/
//   ResolutionScaleName（本地化名称）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

class UFuelSaveGame;

/**
 * Graphics / display options for FUEL: AFTERBURN.
 *
 * Settings live in UFuelSaveGame so they persist with the profile. Apply() pushes them into
 * UGameUserSettings / Scalability (real engine scalability groups: Lumen GI + reflections, virtual
 * shadow maps, TSR history quality, view distance, effects, post processing, texture streaming),
 * the resolution scale (r.ScreenPercentage), vsync, frame-rate cap, motion blur, the render
 * resolution and the window mode - everything takes effect immediately at runtime.
 */
// ── 命名空间 FFuelGraphics：图形设置行枚举与所有行操作/查询函数（实现见 FuelGraphics.cpp / FuelGraphicsText.cpp）──
namespace FFuelGraphics
{
	// ── ERow：图形/玩法选项行的枚举，顺序即选项列表显示顺序（RowCount 为总数）──
	enum ERow
	{
		// ── 世界画质预设行（LOW/MEDIUM/HIGH/ULTRA/CUSTOM）──
		RowPreset = 0,
		RowResolutionScale,
		RowShadows,
		RowViewDistance,
		RowEffects,
		RowPostProcess,
		RowTextureClarity,
		// P27: vehicle-only quality tier, adjusted independently of the world preset (see AFuelVehicle::ApplyVehicleQuality)
		// ── P27：车辆单独画质档（0 LOW..3 ULTRA），与世界预设互不影响（见 AFuelVehicle::ApplyVehicleQuality）──
		RowVehicleQuality,
		RowMotionBlur,
		RowResolution,
		RowWindowMode,
		RowVSync,
		RowFrameRateLimit,
		RowLanguage,
		// Advanced rendering rows: every one of these can be adjusted on its own and switched fully OFF.
		// ── 高级渲染行：GI / 反射 / 虚拟阴影贴图 / 抗锯齿，每一行都可独立调节并彻底关闭（OFF）──
		RowGI,
		RowReflections,
		RowVirtualShadows,   // P100: shadow technique (VSM / CSM / CSM+PCSS)
		RowShadowDistance,   // P100: shadow draw distance (NEAR..ULTRA)
		RowShadowSoftness,   // P100: shadow softness (SHARP / STD / SOFT)
		RowAntiAliasing,     // P100: AA method (OFF / FXAA / TAA / TSR)
		RowAAQuality,        // P100: AA quality (TAA/TSR)
		// P1 driving / gameplay rows (stored in the same profile, applied live while driving).
		// ── P1 驾驶/玩法行：视角 FOV、转向灵敏度、手柄摇杆死区、震动强度、驾驶辅助、显示 FPS、难度（同一存档、驾驶中实时生效）──
		RowFOV,
		RowSteerSens,
		RowDeadzone,
		RowRumble,
		RowAssist,
		RowShowFPS,
		RowDifficulty,
		// ── P62 音频音量行：主音量 / 音效音量（0..100%，步进 10%，实时生效并写入存档）──
		RowMasterVolume,
		RowSfxVolume,
		// ── P65 NVIDIA Reflex 低延迟行（OFF / ON / ON + BOOST，经引擎 Reflex 插件 SetReflexMode 实时生效）──
		RowReflex,
		// ── P67-3 屏幕噪点开关（r.Tonemapper.GrainQuantization，默认关）──
		RowNoiseGrain,
		// ── P72 赛道地面引导线开关（贴地中心线；缓弯黄、急弯红）──
		RowRacingLine,
		RowReset,
		// ── 枚举结束标记（行总数）──
		RowCount
	};

	/** Rows of the options list visible at once; the list scrolls when the selection leaves the window. */
	// ── 选项列表一屏可见 12 行，选中项离开窗口时列表随之滚动 ──
	const int32 VisibleRows = 12;

	/** Selectable render resolutions (16:9 + ultrawide). */
	// 函数：Resolutions —— 返回可选渲染分辨率列表（16:9 与 21:9 超宽）──
	const TArray<FIntPoint>& Resolutions();

	/** Reset every graphics field to the shipped defaults (HIGH preset, 4K texture clarity, native borderless, 100% scale, vsync on, full GI + reflections + VSM + TSR). */
	// 函数：ResetDefaults —— 把所有图形字段重置为出厂默认：HIGH 预设、4K 贴图清晰度、原生无边框、100% 缩放、垂直同步开、全 GI/反射/VSM/TSR ──
	void ResetDefaults(UFuelSaveGame* S);

	/** Clamp values, upgrade legacy profiles (GraphicsVersion < 4: adds the advanced rendering defaults). Returns true if the profile was upgraded. */
	// 函数：EnsureValid —— 夹取越界值并升级旧版存档（GraphicsVersion<4 时补写高级渲染默认值）；发生了升级返回 true ──
	bool EnsureValid(UFuelSaveGame* S);

	/** Push the stored settings to the engine. bApplyDisplay also applies render resolution / window mode. */
	// 函数：Apply —— 把存档中的图形设置推送到引擎（UGameUserSettings/Scalability/r.ScreenPercentage/垂直同步/帧限/动态模糊/分辨率/窗口模式），bApplyDisplay 时一并应用显示分辨率与窗口模式，全部即时生效 ──
	void Apply(UFuelSaveGame* S, bool bApplyDisplay);

	/** P63: per-frame budget correction - recompute r.ScreenPercentage once the real output viewport size is known / changes. */
	// 函数：RefreshScreenBudget —— P63 每帧轻量校正：等输出视口真实像素落定 / 窗口缩放后按内部 3D 像素预算重算 r.ScreenPercentage ──
	void RefreshScreenBudget();
	// 函数：GetActiveScreenPercentage —— 返回当前生效的 r.ScreenPercentage（内部 3D 渲染分辨率相对输出视口的百分比）──
	float GetActiveScreenPercentage();

	/** Step the quality preset by Dir (-1 / +1). PRESET and individual rows (incl. GI / reflections / VSM / AA) are kept in sync. */
	// 函数：CyclePreset —— 按方向 Dir(-1/+1) 切换画质预设，并让 PRESET 与各行（阴影/视距/特效/后处理/GI/反射/VSM/AA）保持同步 ──
	void CyclePreset(UFuelSaveGame* S, int32 Dir);

	/**
	 * Apply a left/right adjustment to one option row. Returns true when the stored value changed
	 * (RowReset is an action row handled by the caller and always returns false).
	 */
	// 函数：AdjustRow —— 对某一行做左右调节（DX 为步进方向）；存档值发生改变返回 true；RowReset 是动作行由调用方处理恒返回 false ──
	bool AdjustRow(UFuelSaveGame* S, int32 Row, int32 DX);

	/** True when confirming the row performs an action (reset) or a toggle. */
	// 函数：RowConfirmable / RowConfirmToggles —— 该行确认键是否可执行动作（如重置）或切换开关；确认是“切换值”而非“执行动作”时后者为 true ──
	bool RowConfirmable(int32 Row);
	/** True when confirming the row toggles its value rather than running an action. */
	bool RowConfirmToggles(int32 Row);

	/** Row description text. */
	// 函数：RowLabel / RowHint / RowValue / RowMeter / RowCvar —— 行标题、行说明提示、当前值文本、行背后分段能量条的 0..1 填充（无能量条返回负数）、能量条下方打印的渲染器映射说明 ──
	FString RowLabel(int32 Row);
	FString RowHint(int32 Row);
	/** Current value rendered in the options list. */
	FString RowValue(const UFuelSaveGame* S, int32 Row);
	/** 0..1 fill used to draw the segmented meter behind a row (negative when the row has no meter). */
	float RowMeter(const UFuelSaveGame* S, int32 Row);
	/** Short hint printed under the meter: what the row maps to in the renderer. */
	FString RowCvar(const UFuelSaveGame* S, int32 Row);

	/** P27: live vehicle-quality tier (0 LOW .. 3 ULTRA) pushed by Apply(); 1.0 multiplier for wheel FX at HIGH. */
	// 函数：GetVehicleQuality / GetVehicleFxScale —— P27：读取 Apply() 推送后生效的车辆画质档（0 LOW..3 ULTRA 缓存值）与车轮烟尘/碎石特效倍率（HIGH 档 = 1.0，低档递减）──
	int32 GetVehicleQuality();
	float GetVehicleFxScale();
	/** P72: cached racing-line guide toggle (1 = on), pushed by Apply(); read by the Sinai map overlay. */
	// 函数：GetRacingLineEnabled —— P72：读取 Apply() 推送后生效的地面引导线开关缓存（1=开/0=关），由西奈地图叠加层每帧读取 ──
	int32 GetRacingLineEnabled();

	// 函数：PresetName / PresetDesc / QualityName / OnOffName / WindowModeName / FrameLimitName / ResolutionName / ResolutionScaleName —— 各类预设、画质等级(LOW..EPIC)、开关、窗口模式、帧率上限、分辨率、缩放百分比的本地化显示名 ──
	FString PresetName(int32 P);        // LOW / MEDIUM / HIGH / ULTRA / CUSTOM
	FString PresetDesc(int32 P);
	FString QualityName(int32 Q);       // LOW / MEDIUM / HIGH / EPIC
	FString OnOffName(int32 B);
	FString WindowModeName(int32 W);
	FString FrameLimitName(int32 F);
	FString ResolutionName(int32 Index);
	FString ResolutionScaleName(int32 Pct);
}