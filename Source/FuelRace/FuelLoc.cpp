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
	int32 GCurrentLanguage = FFuelLoc::ZH;
}

int32 FFuelLoc::DefaultLanguage()
{
	return ZH;
}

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

int32 FFuelLoc::ParseCommandLineLanguage()
{
	FString Val;
	if (!FParse::Value(FCommandLine::Get(), TEXT("Lang="), Val)) return -1;
	Val = Val.ToLower();
	if (Val.StartsWith(TEXT("zh")) || Val == TEXT("chinese") || Val == TEXT("cn") || Val == TEXT("中文")) return ZH;
	if (Val.StartsWith(TEXT("en")) || Val == TEXT("english")) return EN;
	return -1;
}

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

FString FFuelLoc::LanguageName(int32 Lang)
{
	return (Lang == ZH) ? FString(TEXT("简体中文")) : FString(TEXT("ENGLISH"));
}

FString FFuelLoc::T(const TCHAR* English)
{
	if (!English) return FString();
	if (GCurrentLanguage != ZH) return FString(English);
	if (const TCHAR* const* Found = GetTable().Find(FStringView(English))) return FString(*Found);
	return FString(English);
}

FString FFuelLoc::T(const FString& English)
{
	if (GCurrentLanguage != ZH || English.IsEmpty()) return English;
	if (const TCHAR* const* Found = GetTable().Find(FStringView(*English, English.Len()))) return FString(*Found);
	return English;
}
