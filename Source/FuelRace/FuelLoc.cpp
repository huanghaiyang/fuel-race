// ============================================================================
// 文件：FuelLoc.cpp
// 所属模块：本地化（实现）
// 文件职责：
//   - 首次使用时把 FuelLocTable.h 中的中英对照数组 GZhTable 构建成哈希表
//     （FStringView -> 中文 UTF-8/TCHAR 指针），避免每次翻译线性扫描；
//   - 维护全局当前语言 GCurrentLanguage（默认简体中文）；
//   - 实现语言探测（引擎 Culture / Windows 显示语言）、命令行 -Lang= 解析、翻译函数 T。
// 注意：
//   - GetTable() 内部静态指针只初始化一次（线程安全 C++11 局部静态），之后只读；
//   - T(const TCHAR*) 在英文模式或未命中时返回原字符串副本，调用方无需关心生命周期。
// ============================================================================

#include "FuelLoc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
#include "FuelLocTable.h"

namespace
{
	using FuelLocData::FLocEntry;
	using FuelLocData::GZhTable;

	// 惰性构建并返回“英文 -> 中文”哈希表：把 GZhTable 的全部 FLocEntry 填入 TMap 并预留容量；只构建一次
	inline const TMap<FStringView, const TCHAR*>& GetTable()
	{
		static const TMap<FStringView, const TCHAR*>* Table = []()
		{
			TMap<FStringView, const TCHAR*>* M = new TMap<FStringView, const TCHAR*>();
			M->Reserve(UE_ARRAY_COUNT(GZhTable));
			for (const FLocEntry& E : GZhTable) M->Add(FStringView(E.En), E.Zh);
			return M;
		}();
		return *Table;
	}

	// P17: the game boots in Simplified Chinese; English is opt-in (Options > Language or `-Lang=en`).
	// 当前界面语言（进程级全局），P17 起默认 ZH；英文需在设置中切换或命令行 -Lang=en
	int32 GCurrentLanguage = FFuelLoc::ZH;
}

// 返回默认语言：简体中文
int32 FFuelLoc::DefaultLanguage()
{
	return ZH;
}

// 探测系统语言：
// 1) 优先看引擎当前 Culture 名是否以 zh 开头（编辑器 -game 或带 -culture=zh-* 的构建）；
// 2) Windows Shipping 包默认文化常为 en，因此回退到 GetUserDefaultUILanguage()，
//    主语言为中文即返回 ZH；其余返回 EN。
int32 FFuelLoc::DetectSystemLanguage()
{
	// 1) The engine culture (editor -game, or a build started with -culture=zh-*).
	const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
	if (Culture.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) return ZH;
#if PLATFORM_WINDOWS
	// 2) Packaged Shipping builds report the default "en" UE culture unless a culture switch is passed,
	//    so fall back to the Windows display language: any Chinese UI language selects Simplified Chinese.
	const LANGID UiLang = ::GetUserDefaultUILanguage();
	if (PRIMARYLANGID(UiLang) == LANG_CHINESE) return ZH;
#endif
	return EN;
}

// 解析命令行 -Lang=<值>：zh* / chinese / cn / 中文 -> ZH；en* / english -> EN；未提供或无法识别返回 -1
int32 FFuelLoc::ParseCommandLineLanguage()
{
	FString Val;
	if (!FParse::Value(FCommandLine::Get(), TEXT("Lang="), Val)) return -1;
	Val = Val.ToLower();
	if (Val.StartsWith(TEXT("zh")) || Val == TEXT("chinese") || Val == TEXT("cn") || Val == TEXT("中文")) return ZH;
	if (Val.StartsWith(TEXT("en")) || Val == TEXT("english")) return EN;
	return -1;
}

// 读取当前语言；IsZh 判断是否中文；SetLanguage 设置语言（只接受 ZH，其它一律置为 EN）
int32 FFuelLoc::GetLanguage()
{
	return GCurrentLanguage;
}

bool FFuelLoc::IsZh()
{
	return GCurrentLanguage == ZH;
}

void FFuelLoc::SetLanguage(int32 Lang)
{
	GCurrentLanguage = (Lang == ZH) ? ZH : EN;
}

// 语言的自称（用于设置界面语言选项）：ZH -> "简体中文"，其余 -> "ENGLISH"
FString FFuelLoc::LanguageName(int32 Lang)
{
	return (Lang == ZH) ? FString(TEXT("简体中文")) : FString(TEXT("ENGLISH"));
}

// 翻译 C 字符串：空指针返回空串；非中文模式原样返回；中文模式查表，未命中回退英文原串
FString FFuelLoc::T(const TCHAR* English)
{
	if (!English) return FString();
	if (GCurrentLanguage != ZH) return FString(English);
	if (const TCHAR* const* Found = GetTable().Find(FStringView(English))) return FString(*Found);
	return FString(English);
}

// 翻译 FString 版本：空串或非中文模式直接返回原串；中文模式以 FStringView 查表，未命中回退原串
FString FFuelLoc::T(const FString& English)
{
	if (GCurrentLanguage != ZH || English.IsEmpty()) return English;
	if (const TCHAR* const* Found = GetTable().Find(FStringView(*English, English.Len()))) return FString(*Found);
	return English;
}
