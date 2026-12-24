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
	enum ELang
	{
		EN = 0,
		ZH = 1,
		NumLanguages = 2
	};

	/** P17: the game ships in Simplified Chinese: a fresh profile (or one that never picked a language) uses this. */
	int32 DefaultLanguage();

	/** Language implied by the engine culture (zh* -> Chinese, everything else -> English). Kept for diagnostics / -Lang fallback. */
	int32 DetectSystemLanguage();

	/** Reads -Lang=en / -Lang=zh (also accepts en-US, english, zh-CN, zh-Hans, chinese, cn). Returns -1 when not given. */
	int32 ParseCommandLineLanguage();

	/** Current UI language (ELang). Safe to call every frame. */
	int32 GetLanguage();
	bool IsZh();
	void SetLanguage(int32 Lang);

	/** Native display name of a language for the options row: "ENGLISH" / "简体中文". */
	FString LanguageName(int32 Lang);

	/** Translate an English source string. Unknown strings are returned unchanged. */
	FString T(const TCHAR* English);
	FString T(const FString& English);

	/** Unchecked runtime formatter used by Tf. Supports %% %d %i %u %c %s and %[width][.precision]f. */
	FString FormatRuntime(const TCHAR* Fmt, ...);

	/** Translate a printf-style template, then format it with the given arguments. */
	template <typename... ArgTypes>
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