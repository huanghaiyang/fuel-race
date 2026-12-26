// ============================================================================
// 文件：FuelLocFormat.cpp
// 所属模块：本地化 / 运行期格式化
// 文件职责：
//   实现 FFuelLoc::FormatRuntime —— 一个极简的 printf 风格格式化器。
//   为什么需要它：本地化模板在运行期才由 T() 决定（英文或中文），无法满足 UE 5.9
//   FString::Printf / FCString::Sprintf 的编译期格式串检查，因此手写一个只支持
//   UI 实际用到占位符的子集：%% %d %i %u %x %X %c %s %f（可带 - 0 + 空格、宽度、.精度）。
// 说明：
//   - 长度修饰符 l / h 会被跳过（变参提升后一律按 int32 / double 取）；
//   - %f 走字面量格式串分支输出，保证 %d/%f 等能通过 UE 的编译期检查；
//   - %s 遇空指针输出 "(null)"；未识别转换符原样输出该字符。
// ============================================================================

#include "FuelLoc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// ----------------------------------------------------------------------------
// 函数：FFuelLoc::FormatRuntime
// 作用：按 Fmt 模板逐个字符扫描并输出；遇到 '%' 解析 [标志][宽度][.精度][长度]转换符后从变参取值格式化。
// 参数：Fmt 格式模板（可为空，空则返回空串），... 与占位符对应的参数。
// 返回：格式化后的字符串。
// ----------------------------------------------------------------------------
FString FFuelLoc::FormatRuntime(const TCHAR* Fmt, ...)
{
	FString Out;
	if (!Fmt) return Out;

	TCHAR Buf[128];
	va_list Args;
	va_start(Args, Fmt);
	// ── 主扫描循环：普通字符直接追加到输出 ──
	for (const TCHAR* P = Fmt; *P; )
	{
		if (*P != TEXT('%'))
		{
			Out.AppendChar(*P++);
			continue;
		}
		++P;
		if (*P == TEXT('%')) { Out.AppendChar(TEXT('%')); ++P; continue; }

		// flags / width
		FString Spec(TEXT("%"));
		bool bLeft = false, bZero = false;
		// ── 解析标志位（- 左对齐、0 补零、+ 正号、空格）与十进制宽度，记录到 Spec（仅用于推进指针）──
		while (*P == TEXT('-') || *P == TEXT('0') || *P == TEXT('+') || *P == TEXT(' '))
		{
			if (*P == TEXT('-')) bLeft = true;
			if (*P == TEXT('0')) bZero = true;
			Spec.AppendChar(*P++);
		}
		while (FChar::IsDigit(*P)) Spec.AppendChar(*P++);
		// precision
		int32 Precision = -1;
		if (*P == TEXT('.'))
		{
			Spec.AppendChar(*P++);
			Precision = 0;
			while (FChar::IsDigit(*P)) { Precision = Precision * 10 + (*P - TEXT('0')); Spec.AppendChar(*P++); }
		}
		// length modifiers (ignored: args are promoted to int / double)
		while (*P == TEXT('l') || *P == TEXT('h')) ++P;

		const TCHAR Conv = *P;
		if (Conv == 0) break;
		++P;

		// ── 按转换符分发：d/i -> int32；u/x/X -> uint32；（宽字符/十六进制大小写）；c -> 字符；s -> 字符串；f -> double ──
		switch (Conv)
		{
		case TEXT('d'):
		case TEXT('i'):
		{
			const int32 V = va_arg(Args, int32);
			FCString::Sprintf(Buf, TEXT("%d"), V);
			Out += Buf;
			break;
		}
		case TEXT('u'):
		case TEXT('x'):
		case TEXT('X'):
		{
			const uint32 V = va_arg(Args, uint32);
			if (Conv == TEXT('u')) FCString::Sprintf(Buf, TEXT("%u"), V);
			else if (Conv == TEXT('x')) FCString::Sprintf(Buf, TEXT("%x"), V);
			else FCString::Sprintf(Buf, TEXT("%X"), V);
			Out += Buf;
			break;
		}
		case TEXT('c'):
		{
			Out.AppendChar((TCHAR)va_arg(Args, int32));
			break;
		}
		case TEXT('s'):
		{
			const TCHAR* S = va_arg(Args, const TCHAR*);
			if (!S) S = TEXT("(null)");
			Out += S;
			break;
		}
		case TEXT('f'):
		{
			const double V = va_arg(Args, double);
			// Select a literal format so the compile-time checker is satisfied.
			if (Precision < 0) { FCString::Sprintf(Buf, TEXT("%f"), V); }
			else if (Precision == 0) { FCString::Sprintf(Buf, TEXT("%.0f"), V); }
			else if (Precision == 1) { FCString::Sprintf(Buf, TEXT("%.1f"), V); }
			else if (Precision == 2) { FCString::Sprintf(Buf, TEXT("%.2f"), V); }
			else if (Precision == 3) { FCString::Sprintf(Buf, TEXT("%.3f"), V); }
			else { FCString::Sprintf(Buf, TEXT("%.4f"), V); }
			Out += Buf;
			break;
		}
		default:
			Out.AppendChar(Conv);
			break;
		}
	}
	va_end(Args);
	return Out;
}
