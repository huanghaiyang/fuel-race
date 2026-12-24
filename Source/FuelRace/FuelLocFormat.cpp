#include "FuelLoc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

FString FFuelLoc::FormatRuntime(const TCHAR* Fmt, ...)
{
	FString Out;
	if (!Fmt) return Out;

	TCHAR Buf[128];
	va_list Args;
	va_start(Args, Fmt);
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
