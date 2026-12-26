// ============================================================================
// 文件：FuelLoc.h
// 所属模块：本地化（Localisation，English / 简体中文）
// 文件职责：
//   轻量级 UI 文本本地化接口 FFuelLoc。HUD 里所有可见字符串在代码中以英文书写，
//   经 FFuelLoc::T / Tf 翻译；FuelLocTable.h 中保存了英文→简体中文的对照表，
//   未收录的字符串原样返回英文。切换语言即时生效（HUD 每帧都重新调用 T()）。
// 说明：
//   - 游戏默认语言为简体中文（P17：DefaultLanguage() 返回 ZH，英文本地化需玩家主动选择或 -Lang=en）；
//   - 语言也可由命令行 -Lang=zh / -Lang=en 指定，或按系统区域自动探测；
//   - Tf 是带格式化的翻译：先翻译模板再填参数（模板在运行期才确定，所以不能用 FString::Printf 的编译期格式检查）。
// ============================================================================

#pragma once

#include "CoreMinimal.h"

/**
 * Lightweight UI localisation for FUEL: AFTERBURN (English / Simplified Chinese).
 *
 * Every visible HUD string is authored in English in code (or in the event/vehicle data tables) and
 * passed through FFuelLoc::T / FFuelLoc::Tf - or through the data providers (weather, stage, biome,
 * surface names) that localise their own return value. The table in FuelLoc.cpp maps the English
 * source strings to Simplified Chinese; unknown strings fall back to the English text unchanged.
 * Switching the language is instant: the HUD re-queries T() on every frame.
 */
namespace FFuelLoc
{
	// 语言枚举：EN = 0（英文），ZH = 1（简体中文），NumLanguages = 语言总数
	enum ELang
	{
		EN = 0,
		ZH = 1,
		NumLanguages = 2
	};

	/** P17: the game ships in Simplified Chinese: a fresh profile (or one that never picked a language) uses this. */
	// 返回游戏出厂默认语言（P17 起为简体中文 ZH）
	int32 DefaultLanguage();

	/** Language implied by the engine culture (zh* -> Chinese, everything else -> English). Kept for diagnostics / -Lang fallback. */
	// 根据引擎当前区域设置（zh* -> 中文）与 Windows 显示语言（主语言为中文 -> 中文）推断系统语言，仅作诊断/回退用
	int32 DetectSystemLanguage();

	/** Reads -Lang=en / -Lang=zh (also accepts en-US, english, zh-CN, zh-Hans, chinese, cn). Returns -1 when not given. */
	// 解析命令行 -Lang=en / -Lang=zh（兼容 en-US、english、zh-CN、zh-Hans、chinese、cn）；未指定返回 -1
	int32 ParseCommandLineLanguage();

	/** Current UI language (ELang). Safe to call every frame. */
	// 当前 UI 语言（ELang），可每帧安全调用；IsZh() 为“是否中文”的快捷判断；SetLanguage 设置语言（非法值回退英文）
	int32 GetLanguage();
	bool IsZh();
	void SetLanguage(int32 Lang);

	/** Native display name of a language for the options row: "ENGLISH" / "简体中文". */
	// 语言的原生显示名（设置界面语言行用）："ENGLISH" / "简体中文"
	FString LanguageName(int32 Lang);

	/** Translate an English source string. Unknown strings are returned unchanged. */
	// 翻译英文源串：中文模式下查表（未命中返回原文），英文模式直接原样返回
	FString T(const TCHAR* English);
	FString T(const FString& English);

	/** Unchecked runtime formatter used by Tf. Supports %% %d %i %u %c %s and %[width][.precision]f. */
	// Tf 使用的运行期格式化器：支持 %% %d %i %u %x %X %c %s 与 %[宽度][.精度]f，其余字符原样输出
	FString FormatRuntime(const TCHAR* Fmt, ...);

	/** Translate a printf-style template, then format it with the given arguments. */
	template <typename... ArgTypes>
	// 翻译 printf 风格模板并填充参数：先 T(模板) 得到当前语言模板，再交给 FormatRuntime 格式化；
	// 编译期 static_assert 限制参数只能是算术类型或指针（HUD 模板只用这些）
	FString Tf(const TCHAR* EnglishFormat, ArgTypes... Args)
	{
		// The template is chosen at runtime (EN or ZH), so UE 5.9's compile-time format validator on
		// FString::Printf cannot be used here. FormatRuntime is the small unchecked formatter that
		// understands the specifiers used by the UI (%d %s %f with precision and %%). It only accepts
		// arithmetic and pointer arguments, which is all the HUD templates ever pass.
		static_assert(((std::is_arithmetic_v<ArgTypes> || std::is_pointer_v<ArgTypes>) && ...),
			"FFuelLoc::Tf arguments must be arithmetic values or pointers");
		const FString Fmt = T(EnglishFormat);
		return FormatRuntime(*Fmt, Args...);
	}
}