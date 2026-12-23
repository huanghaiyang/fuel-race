#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Engine.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"

namespace HC
{
	const FLinearColor Paper(0.94f, 0.955f, 0.97f, 1.f);
	const FLinearColor Dim(0.62f, 0.67f, 0.72f, 1.f);
	const FLinearColor Faint(0.40f, 0.44f, 0.49f, 1.f);
	const FLinearColor Orange(1.0f, 0.295f, 0.035f, 1.f);
	const FLinearColor Cyan(0.22f, 0.86f, 1.0f, 1.f);
	const FLinearColor Ink(0.014f, 0.019f, 0.028f, 1.f);
	const FLinearColor Red(1.0f, 0.17f, 0.09f, 1.f);
	const FLinearColor Gold(1.0f, 0.78f, 0.28f, 1.f);
	const FLinearColor Silver(0.80f, 0.86f, 0.92f, 1.f);
	const FLinearColor Bronze(0.86f, 0.50f, 0.25f, 1.f);
	const FLinearColor Green(0.36f, 0.95f, 0.50f, 1.f);
}

static FLinearColor WithA(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * A); }
static FLinearColor LerpC(const FLinearColor& A, const FLinearColor& B, float T) { return FMath::Lerp(A, B, T); }

static FString FormatInt(int32 Value)
{
	FString S = FString::FromInt(FMath::Abs(Value));
	for (int32 i = S.Len() - 3; i > 0; i -= 3) S.InsertAt(i, TEXT(","));
	if (Value < 0) S = TEXT("-") + S;
	return S;
}

static FLinearColor MedalColor(int32 M)
{
	if (M >= 3) return HC::Gold;
	if (M == 2) return HC::Silver;
	if (M == 1) return HC::Bronze;
	return WithA(HC::Paper, 0.25f);
}

static FString MedalName(int32 M)
{
	if (M == 3) return FFuelLoc::T(TEXT("GOLD MEDAL"));
	if (M == 2) return FFuelLoc::T(TEXT("SILVER MEDAL"));
	if (M == 1) return FFuelLoc::T(TEXT("BRONZE MEDAL"));
	return FFuelLoc::T(TEXT("FINISHED  //  NO MEDAL"));
}

struct FFuelHudPainter
{
	UCanvas* Canvas = nullptr;
	float S = 1.f;
	float DW = 1920.f;
	float DH = 1080.f;
	FString FontDir;

	void Init(UCanvas* InCanvas)
	{
		Canvas = InCanvas;
		const float W = FMath::Max(1.f, Canvas->ClipX);
		const float H = FMath::Max(1.f, Canvas->ClipY);
		S = FMath::Max(0.1f, FMath::Min(W / 1920.f, H / 1080.f));
		DW = W / S;
		DH = H / S;
		FontDir = FPaths::EngineContentDir() / TEXT("Slate/Fonts");
	}

	FSlateFontInfo MakeFont(float Px, int32 Weight) const
	{
		// CoreStyle's default composite font ships with Roboto typefaces (Regular/Bold/Black/...).
		const TCHAR* Face = TEXT("Regular");
		switch (Weight)
		{
		case 0: Face = TEXT("Light"); break;
		case 1: Face = TEXT("Regular"); break;
		case 2: Face = TEXT("Medium"); break;
		case 3: Face = TEXT("Bold"); break;
		case 4: Face = TEXT("Black"); break;
		case 5: Face = TEXT("BoldCondensed"); break;
		case 6: Face = TEXT("Mono"); break;
		default: break;
		}
		return FCoreStyle::GetDefaultFontStyle(FName(Face), FMath::Max(4.f, Px * 0.72f * S));
	}

	FVector2D Measure(const FString& Str, float Px, int32 Weight) const
	{
		if (Str.IsEmpty()) return FVector2D::ZeroVector;
		const FSlateFontInfo F = MakeFont(Px, Weight);
		const TSharedRef<FSlateFontMeasure> FM = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FVector2D Sz = FM->Measure(Str, F);
		return Sz / S;
	}

	float TextW(const FString& Str, float Px, int32 Weight) const { return Measure(Str, Px, Weight).X; }

	void Tile(float x, float y, float w, float h, const FLinearColor& C) const
	{
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f) return;
		FCanvasTileItem T(FVector2D(x * S, y * S), FVector2D(w * S, h * S), C);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	}

	// P9: textured tile (cover-fit backdrop art / key visuals). UV window in [0,1].
	void Image(const UTexture2D* Tex, float x, float y, float w, float h, float U0, float V0, float U1, float V1) const
	{
		if (!Tex || !Tex->GetResource() || w <= 0.f || h <= 0.f) return;
		FCanvasTileItem T(FVector2D(x * S, y * S), Tex->GetResource(), FVector2D(w * S, h * S), FVector2D(U0, V0), FVector2D(U1, V1), FLinearColor::White);
		T.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(T);
	}

	void Line(float x1, float y1, float x2, float y2, const FLinearColor& C, float Thick = 1.5f) const
	{
		if (C.A <= 0.001f) return;
		FCanvasLineItem L(FVector2D(x1 * S, y1 * S), FVector2D(x2 * S, y2 * S));
		L.SetColor(C);
		L.LineThickness = Thick * S;
		Canvas->DrawItem(L);
	}

	void Disc(float cx, float cy, float R, const FLinearColor& C, int32 Sides = 24) const
	{
		if (R <= 0.01f || C.A <= 0.001f) return;
		FCanvasNGonItem D(FVector2D(cx * S, cy * S), FVector2D(R * S, R * S), Sides, C);
		D.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(D);
	}

	void Ring(float cx, float cy, float R, const FLinearColor& C, float Thick = 2.f, int32 Segs = 48, float A0 = 0.f, float A1 = PI * 2.f) const
	{
		if (C.A <= 0.001f || R <= 1.f) return;
		FVector2D Prev(cx + FMath::Cos(A0) * R, cy + FMath::Sin(A0) * R);
		for (int32 i = 1; i <= Segs; ++i)
		{
			const float A = FMath::Lerp(A0, A1, (float)i / (float)Segs);
			const FVector2D Cur(cx + FMath::Cos(A) * R, cy + FMath::Sin(A) * R);
			Line(Prev.X, Prev.Y, Cur.X, Cur.Y, C, Thick);
			Prev = Cur;
		}
	}

	void Panel(float x, float y, float w, float h, const FLinearColor& Fill, const FLinearColor& Border, float BorderPx = 1.5f, float LeftBar = 0.f, const FLinearColor& LeftCol = FLinearColor::Transparent) const
	{
		Tile(x, y, w, h, Fill);
		if (LeftBar > 0.f && LeftCol.A > 0.001f) Tile(x, y, LeftBar, h, LeftCol);
		const FLinearColor B = Border;
		if (B.A > 0.002f)
		{
			Line(x, y, x + w, y, B, BorderPx);
			Line(x + w, y, x + w, y + h, B, BorderPx);
			Line(x + w, y + h, x, y + h, B, BorderPx);
			Line(x, y + h, x, y, B, BorderPx);
		}
	}

	void Text(const FString& Str, float x, float y, float Px, const FLinearColor& C, int32 Weight = 1, int32 Align = 0, float ShadowPx = 1.5f, float ShadowAlpha = 0.70f) const
	{
		if (Str.IsEmpty()) return;
		float PX = x * S;
		const float PY = y * S;
		if (Align == 2)
		{
			const FVector2D Sz = Measure(Str, Px, Weight);
			PX -= Sz.X * S;
		}
		const FSlateFontInfo F = MakeFont(Px, Weight);
		// FCanvasTextItem requires a non-null UFont for HasValidText(); the actual glyphs come from SlateFontInfo.
		FCanvasTextItem Item(FVector2D(PX, PY), FText::FromString(Str), GEngine->GetMediumFont(), C);
		Item.SlateFontInfo = F;
		if (Align == 1) Item.bCentreX = true;
		if (ShadowPx > 0.f) Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, ShadowAlpha), FVector2D(ShadowPx * S, ShadowPx * S * 1.4f));
		Canvas->DrawItem(Item);
	}

	const FLinearColor InkColor(const FLinearColor& C, float A) const { return FLinearColor(C.R, C.G, C.B, FMath::Clamp(A, 0.f, 1.f)); }

	// P9: gradients are now real per-vertex interpolated triangle strips (one batched draw, smooth in the interior of
	// every cell) instead of stacks of translucent tiles: the old stepped version showed 30+ px vertical seams and
	// horizontal bands on bright backdrops (the title key art made them obvious).
	void GradHorizontal(float x, float y, float w, float h, const FLinearColor& C, bool bOpaqueAtLeft = true, int32 Steps = 28) const
	{
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f) return;
		const int32 N = 16;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(N * 2);
		const float XS = x * S, Y0 = y * S, Y1 = (y + h) * S;
		for (int32 i = 0; i < N; ++i)
		{
			const float T0 = (float)i / (float)N;
			const float T1 = (float)(i + 1) / (float)N;
			const float A0 = bOpaqueAtLeft ? (1.f - T0) : T0;
			const float A1 = bOpaqueAtLeft ? (1.f - T1) : T1;
			const FLinearColor C0 = InkColor(C, C.A * A0 * A0);
			const FLinearColor C1 = InkColor(C, C.A * A1 * A1);
			const float X0 = XS + w * S * T0, X1 = XS + w * S * T1;
			FCanvasUVTri A, B;
			A.V0_Pos = FVector2D(X0, Y0); A.V0_UV = FVector2D(0, 0); A.V0_Color = C0;
			A.V1_Pos = FVector2D(X1, Y0); A.V1_UV = FVector2D(1, 0); A.V1_Color = C1;
			A.V2_Pos = FVector2D(X1, Y1); A.V2_UV = FVector2D(1, 1); A.V2_Color = C1;
			B.V0_Pos = FVector2D(X0, Y0); B.V0_UV = FVector2D(0, 0); B.V0_Color = C0;
			B.V1_Pos = FVector2D(X1, Y1); B.V1_UV = FVector2D(1, 1); B.V1_Color = C1;
			B.V2_Pos = FVector2D(X0, Y1); B.V2_UV = FVector2D(0, 1); B.V2_Color = C0;
			Tris.Add(A); Tris.Add(B);
		}
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	void GradVertical(float x, float y, float w, float h, const FLinearColor& C, float AStart, float AEnd, int32 Steps = 12) const
	{
		if (w <= 0.f || h <= 0.f) return;
		const int32 N = 12;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(N * 2);
		const float X0 = x * S, X1 = (x + w) * S, YS = y * S;
		for (int32 i = 0; i < N; ++i)
		{
			const float T0 = (float)i / (float)N;
			const float T1 = (float)(i + 1) / (float)N;
			const FLinearColor C0 = InkColor(C, FMath::Lerp(AStart, AEnd, T0));
			const FLinearColor C1 = InkColor(C, FMath::Lerp(AStart, AEnd, T1));
			const float Y0 = YS + h * S * T0, Y1 = YS + h * S * T1;
			FCanvasUVTri A, B;
			A.V0_Pos = FVector2D(X0, Y0); A.V0_UV = FVector2D(0, 0); A.V0_Color = C0;
			A.V1_Pos = FVector2D(X1, Y0); A.V1_UV = FVector2D(1, 0); A.V1_Color = C0;
			A.V2_Pos = FVector2D(X1, Y1); A.V2_UV = FVector2D(1, 1); A.V2_Color = C1;
			B.V0_Pos = FVector2D(X0, Y0); B.V0_UV = FVector2D(0, 0); B.V0_Color = C0;
			B.V1_Pos = FVector2D(X1, Y1); B.V1_UV = FVector2D(1, 1); B.V1_Color = C1;
			B.V2_Pos = FVector2D(X0, Y1); B.V2_UV = FVector2D(0, 1); B.V2_Color = C1;
			Tris.Add(A); Tris.Add(B);
		}
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}
};

// Greedy line wrapper: Latin words break at spaces, CJK text breaks between characters.
// Closing punctuation stays attached to the preceding unit so a line never starts with it.
static void WrapText(const FFuelHudPainter& P, const FString& Str, float MaxW, float Px, int32 Weight, TArray<FString>& Out)
{
	Out.Reset();
	struct FUnit { FString Text; bool bSpace; };
	TArray<FUnit> Units;
	FString Word;
	auto FlushWord = [&]() { if (!Word.IsEmpty()) { Units.Add({ Word, false }); Word.Empty(); } };
	auto IsCJK = [](TCHAR C) { return C >= 0x2E80; };
	auto IsNoLineStart = [](TCHAR C)
	{
		return C == TEXT('，') || C == TEXT('。') || C == TEXT('、') || C == TEXT('；') || C == TEXT('：') || C == TEXT('！') || C == TEXT('？')
			|| C == TEXT('）') || C == TEXT('》') || C == TEXT('」') || C == TEXT('』') || C == TEXT('”') || C == TEXT('’')
			|| C == TEXT(',') || C == TEXT('.') || C == TEXT(';') || C == TEXT(':') || C == TEXT('!') || C == TEXT('?') || C == TEXT(')');
	};
	for (int32 i = 0; i < Str.Len(); ++i)
	{
		const TCHAR C = Str[i];
		if (C == TEXT(' '))
		{
			FlushWord();
			Units.Add({ FString(TEXT(" ")), true });
		}
		else if (IsCJK(C))
		{
			if (IsNoLineStart(C) && Units.Num() > 0 && !Units.Last().bSpace)
			{
				Units.Last().Text.AppendChar(C);
			}
			else
			{
				FlushWord();
				Units.Add({ FString::Chr(C), false });
			}
		}
		else
		{
			Word.AppendChar(C);
		}
	}
	FlushWord();

	FString Line;
	float LineW = 0.f;
	auto PushLine = [&]() { if (!Line.IsEmpty()) { Out.Add(Line); Line.Empty(); LineW = 0.f; } };
	auto SpaceW = P.TextW(FString(TEXT(" ")), Px, Weight);
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		const FUnit& U = Units[i];
		if (U.bSpace)
		{
			if (i + 1 >= Units.Num()) break; // trailing space at the end of the paragraph
			if (Line.IsEmpty()) continue;    // never start a line with a space
			if (LineW + SpaceW <= MaxW) { Line.AppendChar(TEXT(' ')); LineW += SpaceW; }
			else { PushLine(); }
			continue;
		}
		const float UW = P.TextW(U.Text, Px, Weight);
		if (LineW + UW > MaxW && !Line.IsEmpty()) PushLine();
		if (LineW + UW > MaxW)
		{
			// A single unit wider than the whole line (very long word): hard-break it by characters.
			for (int32 k = 0; k < U.Text.Len(); ++k)
			{
				const FString Ch = FString::Chr(U.Text[k]);
				const float CW = P.TextW(Ch, Px, Weight);
				if (LineW + CW > MaxW && !Line.IsEmpty()) PushLine();
				Line += Ch;
				LineW += CW;
			}
			continue;
		}
		Line += U.Text;
		LineW += UW;
	}
	PushLine();
}

static float KeyCap(const FFuelHudPainter& P, float x, float y, const FString& Label)
{
	const float W = FMath::Max(30.f, P.TextW(Label, 13, 6) + 18.f);
	P.Panel(x, y, W, 28.f, WithA(HC::Paper, 0.08f), WithA(HC::Paper, 0.28f), 1.2f);
	P.Text(Label, x + W * 0.5f, y + 7.f, 13.f, HC::Paper, 6, 1, 0.f);
	return x + W + 7.f;
}

// Bottom-of-screen control legend. Caps are keycaps for keyboard/mouse or Xbox glyph labels (A / B / RT / LS ...).
void AFuelPlayerController::DrawLegend(const FFuelHudPainter& P, float X, float Y, const TArray<FLegendEntry>& Items, bool bLastPrimary) const
{
	float CX = X;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		CX = KeyCap(P, CX, Y, Items[i].Cap);
		const FString Label = FFuelLoc::T(Items[i].Label);
		const FLinearColor Col = (bLastPrimary && i == Items.Num() - 1) ? HC::Paper : HC::Dim;
		P.Text(Label, CX + 4.f, Y + 7.f, 13.f, Col, 6);
		CX += P.TextW(Label, 13, 6) + 28.f;
	}
}

static void DrawBrand(const FFuelHudPainter& P)
{
	P.Tile(94.f, 52.f, 4.f, 30.f, HC::Orange);
	P.Text(TEXT("FUEL: AFTERBURN"), 110.f, 50.f, 22.f, HC::Paper, 3);
	P.Text(FFuelLoc::T(TEXT("ORIGINAL TRIBUTE  //  UE 5.9 + BLENDER")), 110.f, 80.f, 12.f, HC::Dim, 6);
}

static void DrawProfile(const FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	int32 Medals = 0;
	for (int32 M : GM->Save->Medals) if (M > 0) ++Medals;
	const float RX = P.DW - 96.f;
	P.Text(FFuelLoc::T(TEXT("CREDITS")), RX, 50.f, 12.f, HC::Dim, 6, 2);
	P.Text(FormatInt(GM->Save->Credits), RX, 66.f, 26.f, HC::Paper, 4, 2);
	P.Text(FFuelLoc::Tf(TEXT("MEDALS %d / %d"), Medals, 3 * FFuelEvents::Count()), RX, 100.f, 12.f, HC::Orange, 6, 2);
}

static void DrawWeatherChip(const FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float W, float H, const FLinearColor& Accent, const FString& Note = FString())
{
	if (!GM || !GM->World) return;
	EFuelWeather Wx = GM->World->GetWeather();
	P.Panel(X, Y, W, H, WithA(HC::Ink, 0.72f), WithA(HC::Paper, 0.16f), 1.4f, 4.f, Accent);
	P.Text(FFuelLoc::T(TEXT("WEATHER  //  LIVE")), X + 20.f, Y + 11.f, 12.f, HC::Dim, 6);
	P.Text(GM->World->GetTimeString(), X + W - 16.f, Y + 11.f, 12.f, HC::Dim, 6, 2);
	P.Text(FFuelText::WeatherName(Wx), X + 20.f, Y + 29.f, 22.f, HC::Paper, 3);
	const int32 GripPct = FMath::RoundToInt((GM->World ? GM->World->GetWeatherGrip() : 1.f) * 100.f);
	P.Text(FFuelLoc::Tf(TEXT("GRIP %d%%"), GripPct), X + W - 16.f, Y + 31.f, 15.f, Accent, 6, 2);
	if (!Note.IsEmpty()) P.Text(Note, X + 20.f, Y + H + 8.f, 12.f, HC::Dim, 6);
}

static void DrawEventRouteMap(FFuelHudPainter& P, int32 EventIdx, float X, float Y, float W, float H, bool bLabels, const FLinearColor& Accent)
{
	const TArray<FFuelEventDef>& All = FFuelEvents::All();
	if (!All.IsValidIndex(EventIdx)) return;
	const FTrackData& Tk = FFuelTracks::Get(EventIdx);
	if (Tk.Samples.Num() < 2) return;
	const int32 N = All[EventIdx].ControlMeters.Num();
	const float Pad = 24.f;
	float MinX = 1e9f, MaxX = -1e9f, MinY = 1e9f, MaxY = -1e9f;
	for (int32 i = 0; i < Tk.Samples.Num(); i += 3)
	{
		MinX = FMath::Min(MinX, Tk.Samples[i].X); MaxX = FMath::Max(MaxX, Tk.Samples[i].X);
		MinY = FMath::Min(MinY, Tk.Samples[i].Y); MaxY = FMath::Max(MaxY, Tk.Samples[i].Y);
	}
	const float SpanX = FMath::Max(100.f, MaxX - MinX);
	const float SpanY = FMath::Max(100.f, MaxY - MinY);
	const float Sc = FMath::Min((W - Pad * 2.f) / SpanX, (H - Pad * 2.f) / SpanY);
	const float OX = X + (W - SpanX * Sc) * 0.5f;
	const float OY = Y + (H - SpanY * Sc) * 0.5f;
	auto MP = [&](const FVector& P3) -> FVector2D
	{
		return FVector2D(OX + (P3.X - MinX) * Sc, OY + (MaxY - P3.Y) * Sc);
	};
	// faint grid
	for (int32 g = 1; g <= 3; ++g)
	{
		P.Tile(X + 14.f, Y + H * g / 4.f, W - 28.f, 1.f, WithA(HC::Paper, 0.06f));
		P.Tile(X + W * g / 4.f, Y + 14.f, 1.f, H - 28.f, WithA(HC::Paper, 0.06f));
	}
	// route underlay + main
	const int32 Step = FMath::Max(2, Tk.Samples.Num() / 140);
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const FLinearColor C = Pass == 0 ? WithA(HC::Ink, 0.55f) : WithA(Accent, 0.92f);
		const float T = Pass == 0 ? 8.f : 3.6f;
		FVector2D Prev = MP(Tk.Samples[0]);
		for (int32 i = Step; i <= Tk.Samples.Num(); i += Step)
		{
			const int32 Idx = FMath::Min(i, Tk.Samples.Num() - 1);
			const FVector2D Cur = MP(Tk.Samples[Idx]);
			P.Line(Prev.X, Prev.Y, Cur.X, Cur.Y, C, T);
			Prev = Cur;
		}
	}
	// control points (open rally routes label their gates 1..10 instead of every control vertex)
	const bool bOpen = All[EventIdx].bOpen && All[EventIdx].GateControls.Num() > 0;
	if (bOpen)
	{
		const int32 GateN = All[EventIdx].GateControls.Num();
		for (int32 g = 0; g < GateN; ++g)
		{
			if (g == GateN - 1) continue; // the finish gate is drawn as the chequered finish marker below
			const FVector CP = FFuelTracks::ControlPosCm(EventIdx, All[EventIdx].GateControls[g]);
			const FVector2D Pt = MP(CP);
			P.Disc(Pt.X, Pt.Y, 5.2f, WithA(HC::Ink, 0.92f));
			P.Disc(Pt.X, Pt.Y, 3.2f, HC::Paper);
			if (bLabels) P.Text(FString::Printf(TEXT("%d"), g + 1), Pt.X + 8.f, Pt.Y - 10.f, 12.f, HC::Dim, 6, 0, 1.f);
		}
	}
	else
	{
		for (int32 c = 1; c < N; ++c)
		{
			const FVector CP = FFuelTracks::ControlPosCm(EventIdx, c);
			const FVector2D Pt = MP(CP);
			P.Disc(Pt.X, Pt.Y, 5.2f, WithA(HC::Ink, 0.92f));
			P.Disc(Pt.X, Pt.Y, 3.2f, HC::Paper);
			if (bLabels) P.Text(FString::Printf(TEXT("%d"), c), Pt.X + 8.f, Pt.Y - 10.f, 12.f, HC::Dim, 6, 0, 1.f);
		}
	}
	// start / finish
	const FVector S0 = FFuelTracks::ControlPosCm(EventIdx, 0);
	const FVector2D SP = MP(S0);
	const float Pulse = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 3.2f);
	P.Disc(SP.X, SP.Y, 11.f + Pulse * 3.f, WithA(Accent, 0.28f));
	P.Disc(SP.X, SP.Y, 6.5f, HC::Ink);
	P.Disc(SP.X, SP.Y, 4.2f, HC::Paper);
	if (bLabels)
	{
		const bool bRight = SP.X < X + W - 130.f;
		P.Text(bOpen ? FFuelLoc::T(TEXT("START")) : FFuelLoc::T(TEXT("START / FINISH")), SP.X + (bRight ? 16.f : -16.f), SP.Y - 9.f, 13.f, HC::Paper, 6, bRight ? 0 : 2, 1.f);
	}
	if (bOpen)
	{
		const FVector S1 = FFuelTracks::ControlPosCm(EventIdx, All[EventIdx].GateControls.Last());
		const FVector2D FP = MP(S1);
		P.Disc(FP.X, FP.Y, 11.f + Pulse * 3.f, WithA(Accent, 0.28f));
		P.Disc(FP.X, FP.Y, 6.5f, HC::Ink);
		P.Disc(FP.X, FP.Y, 4.2f, HC::Paper);
		if (bLabels)
		{
			const bool bRightF = FP.X < X + W - 130.f;
			P.Text(FFuelLoc::T(TEXT("FINISH")), FP.X + (bRightF ? 16.f : -16.f), FP.Y - 9.f, 13.f, HC::Paper, 6, bRightF ? 0 : 2, 1.f);
		}
	}
}

AFuelPlayerController::AFuelPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = false;
}

void AFuelPlayerController::BeginPlay()
{
	Super::BeginPlay();
	bShowMouseCursor = false;
	FInputModeGameOnly Mode;
	SetInputMode(Mode);
}

void AFuelPlayerController::FuelCell(const FString& CellName, float YawDeg)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !GM->Player || !GM->World) return;
	float CX = 0.f, CY = 0.f;
	if (!FFuelTerrain::SinaiGridCenterCm(CellName, CX, CY))
	{
		UE_LOG(LogTemp, Warning, TEXT("[FuelRace] FuelCell: unknown cell '%s' (expected A1..S20)"), *CellName);
		return;
	}
	FVector Dir = YawDeg != 0.f ? FRotator(0.f, YawDeg, 0.f).RotateVector(FVector(1.f, 0.f, 0.f)) : FVector(1.f, 0.f, 0.f);
	GM->Player->PlaceOnGround(CX, CY, Dir, true);
	GM->Player->FlipTimer = 0.f;
	GM->Player->StuckTimer = 0.f;
	int32 NearStage = 0; float NearDist = 0.f;
	FFuelTerrain::SinaiNearest(CX, CY, NearStage, NearDist);
	GM->Player->RaceSeq = NearStage;
	UE_LOG(LogTemp, Display, TEXT("[FuelRace] FuelCell %s -> pos=(%.0f,%.0f) stage=%d offRoute=%.1fm"), *CellName, CX, CY, NearStage + 1, NearDist * 0.01f);
#endif
}

void AFuelPlayerController::FuelGrid(int32 Show)
{
#if !UE_BUILD_SHIPPING
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (GM && GM->World) GM->World->SetDevGridVisible(Show != 0);
#endif
}

void AFuelPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM) return;

	// P5/P7: the loading screen owns the frame -- input is locked until the world/resources are ready
	// (the pending action starts automatically from AFuelGameMode::FinishLoading(); the start countdown is armed only
	// after the entry gate passed: resources compiled + streamed + grid view rendered).
	if (GM->Flow == EFuelFlow::Loading || GM->IsCountdownWarmup())
	{
		Pad.Poll(FMath::Clamp(DeltaTime, 0.0005f, 0.1f));
		if (GM->Player) GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
		return;
	}

	const float Dt = FMath::Clamp(DeltaTime, 0.0005f, 0.1f);
	SmoothedFrameMs = FMath::Lerp(SmoothedFrameMs, Dt * 1000.f, 0.07f);
	SmoothedFPS = 1000.f / FMath::Max(0.01f, SmoothedFrameMs);

	// ----- XInput gamepad poll (synthetic pad while the -AutoMode=ui QA tour runs) -----
	if (GM->bAutoDemo)
	{
		if (GM->AutoMode == 5 && GM->bAutoPadActive)
		{
			Pad.SetVirtual(true);
			Pad.ProcessRaw(GM->AutoPadRaw, Dt);
		}
		else
		{
			if (Pad.IsVirtual()) Pad.SetVirtual(false);
			Pad.Poll(Dt);
			return;
		}
	}
	else
	{
		Pad.Poll(Dt);
	}
	// P1: live-apply the saved driving options (deadzone, FOV, sensitivity, assist) every frame.
	if (GM->Save)
	{
		Pad.SetDeadzones(GM->Save->GamepadDeadzone, GM->Save->GamepadDeadzone);
		if (GM->Player && GM->Flow != EFuelFlow::Menu && GM->Flow != EFuelFlow::Results)
		{
			GM->Player->SetPlayerTuning(GM->Save->FOV, GM->Save->SteerSensitivity, GM->Save->DriveAssist != 0);
		}
	}
	const FFuelPadFrame& F = Pad.Get();

	// ----- Keyboard edges (classic controls) -----
	int32 DX = 0, DY = 0;
	const bool bKbW = WasInputKeyJustPressed(EKeys::W) || WasInputKeyJustPressed(EKeys::Up);
	const bool bKbS = WasInputKeyJustPressed(EKeys::S) || WasInputKeyJustPressed(EKeys::Down);
	const bool bKbA = WasInputKeyJustPressed(EKeys::A) || WasInputKeyJustPressed(EKeys::Left);
	const bool bKbD = WasInputKeyJustPressed(EKeys::D) || WasInputKeyJustPressed(EKeys::Right);
	if (bKbW) DY -= 1;
	if (bKbS) DY += 1;
	if (bKbA) DX -= 1;
	if (bKbD) DX += 1;
	const bool bKbConfirm = WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar);
	const bool bKbBack = WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace);

	// ----- Active device detection (drives the HUD button prompts) -----
	static const FKey TrackedKeys[] = {
		EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
		EKeys::Enter, EKeys::SpaceBar, EKeys::Escape, EKeys::BackSpace, EKeys::LeftShift, EKeys::RightShift,
		EKeys::P, EKeys::C, EKeys::R, EKeys::V, EKeys::F2, EKeys::T, EKeys::U, EKeys::Q, EKeys::E
	};
	bool bKeyDown = false;
	for (const FKey& K : TrackedKeys)
	{
		if (IsInputKeyDown(K)) { bKeyDown = true; break; }
	}
	if (bKeyDown && bUsingGamepad)
	{
		bUsingGamepad = false;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> KEYBOARD"));
	}
	if (F.bDirtyThisFrame && !bUsingGamepad)
	{
		bUsingGamepad = true;
		UE_LOG(LogTemp, Log, TEXT("[FuelRace] Active input device -> GAMEPAD (XINPUT)"));
	}

	// F2 cycles the quality preset from anywhere (also works mid-race; a banner confirms the level).
	if (WasInputKeyJustPressed(EKeys::F2)) GM->CycleQualityPreset(1);

	// ----- Menu / pause / results: keyboard + gamepad feed the same MenuInput -----
	if (GM->Flow == EFuelFlow::Menu || GM->Flow == EFuelFlow::Paused || GM->Flow == EFuelFlow::Results)
	{
		if (F.bNavUp) DY -= 1;
		if (F.bNavDown) DY += 1;
		if (F.bNavLeft) DX -= 1;
		if (F.bNavRight) DX += 1;
		bool bConfirm = bKbConfirm || F.bA;
		bool bBack = bKbBack || F.bB;
		if (F.bStart)
		{
			if (GM->Page == EFuelPage::Pause || (GM->Page == EFuelPage::Options && GM->bOptionsFromPause)) bBack = true;
			else bConfirm = true;
		}
		if (GM->Player) GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
		Pad.StopRumble();
		RumbleLow = RumbleHigh = RumbleImpulseLow = RumbleImpulseHigh = 0.f;
		if (GM->Page == EFuelPage::Garage && GM->Flow == EFuelFlow::Menu)
		{
			if (WasInputKeyJustPressed(EKeys::Q) || F.bLB) GM->CycleUpgradeSlot(-1);
			if (WasInputKeyJustPressed(EKeys::E) || F.bRB) GM->CycleUpgradeSlot(1);
			if (WasInputKeyJustPressed(EKeys::U) || F.bX) GM->TryBuyUpgrade(-1);
		}
		if (DX != 0 || DY != 0 || bConfirm || bBack) GM->MenuInput(DX, DY, bConfirm, bBack);
		return;
	}

	// ----- Driving: push analog channels to the vehicle, then dispatch action buttons -----
	if (GM->Player)
	{
		const bool bDriveCtx = (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide || GM->Flow == EFuelFlow::Countdown);
		if (bDriveCtx) GM->Player->SetPadInput(F.Throttle, F.Brake, F.Steer, F.bDriftHeld, F.bBoostHeld);
		else GM->Player->SetPadInput(0.f, 0.f, 0.f, false, false);
	}

	if (GM->Flow == EFuelFlow::Racing)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::P) || F.bStart)
		{
			GM->TogglePause();
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
	}
	else if (GM->Flow == EFuelFlow::FreeRide)
	{
		if (WasInputKeyJustPressed(EKeys::Escape) || F.bStart)
		{
			GM->ReturnToMenu(EFuelPage::Root);
			UpdatePadFeedback(Dt);
			return;
		}
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
		if (WasInputKeyJustPressed(EKeys::R) || F.bB) GM->ResetPlayerToTrack();
		if (WasInputKeyJustPressed(EKeys::V) || F.bBack || F.bRB) GM->CycleFreeRideWeather();
		if (WasInputKeyJustPressed(EKeys::T) || F.bX) GM->StartFreeRideSprint();
	}
	else if (GM->Flow == EFuelFlow::Countdown)
	{
		if ((WasInputKeyJustPressed(EKeys::C) || F.bY || F.bLB) && GM->Player) GM->Player->CycleCamera();
	}

	UpdatePadFeedback(Dt);
}

void AFuelPlayerController::UpdatePadFeedback(float Dt)
{
	UWorld* W = GetWorld();
	AFuelGameMode* GM = W ? W->GetAuthGameMode<AFuelGameMode>() : nullptr;
	AFuelVehicle* Pl = GM ? GM->Player : nullptr;
	const bool bDriving = Pl && (GM->Flow == EFuelFlow::Racing || GM->Flow == EFuelFlow::FreeRide);

	float TargetLow = 0.f, TargetHigh = 0.f;
	if (bDriving)
	{
		const float Spd = FMath::Clamp(FMath::Abs(Pl->GetForwardSpeed()) / 45.f, 0.f, 1.f);
		// Surface vibration: light on hard-pack, heavy when off the racing line or sliding.
		TargetLow = 0.08f + 0.20f * Spd * Spd;
		if (!Pl->bOnTrack) TargetLow = FMath::Max(TargetLow, 0.16f + 0.42f * Spd);
		if (Pl->SlipAmount > 0.35f) TargetLow = FMath::Max(TargetLow, 0.24f + 0.26f * FMath::Min(1.f, Pl->SlipAmount));
		// Nitro buzz on the high-frequency motor, faint rumble at speed otherwise.
		TargetHigh = Pl->IsBoostingNow() ? 0.58f : 0.07f * Spd;

		// Landing thump
		if (PrevAirTime > 0.22f && Pl->AirTime < 0.02f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(PrevAirTime / 1.1f, 0.35f, 1.f));
		}
		// Impact: a hard hit scrubs forward speed within a single frame
		const float CurFwd = Pl->GetForwardSpeed();
		const float Drop = PrevFwdSpeed - CurFwd;
		if (Drop > 4.5f)
		{
			RumbleImpulseLow = FMath::Max(RumbleImpulseLow, FMath::Clamp(Drop / 13.f, 0.25f, 1.f));
			// P1: hard impacts add body damage (penalises engine output, drawn on the HUD).
			Pl->AddDamage(FMath::Clamp((Drop - 4.5f) / 34.f, 0.004f, 0.10f));
		}
		// Checkpoint confirmation
		if (Pl->CheckpointFlash > LastCheckpointFlash + 0.2f)
		{
			RumbleImpulseHigh = FMath::Max(RumbleImpulseHigh, 0.68f);
		}
		PrevAirTime = Pl->AirTime;
		PrevFwdSpeed = CurFwd;
		LastCheckpointFlash = Pl->CheckpointFlash;
	}
	else
	{
		PrevAirTime = 0.f;
		PrevFwdSpeed = 0.f;
		LastCheckpointFlash = 0.f;
	}

	RumbleImpulseLow = FMath::Max(0.f, RumbleImpulseLow - Dt * 3.4f);
	RumbleImpulseHigh = FMath::Max(0.f, RumbleImpulseHigh - Dt * 3.8f);
	const float L = FMath::Clamp(FMath::Max(TargetLow, RumbleImpulseLow), 0.f, 1.f);
	const float H = FMath::Clamp(FMath::Max(TargetHigh, RumbleImpulseHigh), 0.f, 1.f);
	const float A = FMath::Clamp(Dt * 14.f, 0.f, 1.f);
	RumbleLow = FMath::Lerp(RumbleLow, L, A);
	RumbleHigh = FMath::Lerp(RumbleHigh, H, A);
	const float RInt = (GM && GM->Save) ? FMath::Clamp(GM->Save->RumbleIntensity, 0.f, 1.f) : 1.f;
	Pad.SetRumble(RumbleLow * RInt, RumbleHigh * RInt);
}

void AFuelHUD::DrawHUD()
{
	Super::DrawHUD();
	AFuelPlayerController* PC = Cast<AFuelPlayerController>(PlayerOwner);
	if (PC && Canvas) PC->DrawFuelHUD(Canvas);
}

void AFuelPlayerController::DrawFuelHUD(UCanvas* InCanvas)
{
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !InCanvas) return;
	FFuelHudPainter P;
	P.Init(InCanvas);
	// P2: sun / moon discs projected from the world lighting state (follows the 24h clock + weather)
	if (GM->Flow != EFuelFlow::Results) DrawCelestial(P, GM);

	switch (GM->Flow)
	{
	case EFuelFlow::Menu:
		// P5: no world has been built yet on the interactive title screens -> pure canvas desert-dusk backdrop.
		if (!GM->World) DrawTitleBackdrop(P, GM);
		DrawMenuBackdrop(P, GM);
		if (GM->Page == EFuelPage::Events) DrawEvents(P, GM);
		else if (GM->Page == EFuelPage::Locations) DrawLocations(P, GM);
		else if (GM->Page == EFuelPage::Garage) DrawGarage(P, GM);
		else if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawRoot(P, GM);
		break;
	case EFuelFlow::Loading:
		DrawLoading(P, GM);
		break;
	case EFuelFlow::Countdown:
		// P7: while the entry gate is still draining the start-grid view, the loading screen stays on top and the
		// 3-2-1 countdown is NOT shown (it only begins once bCountdownArmed == true).
		if (GM->IsCountdownWarmup()) DrawLoading(P, GM);
		else { DrawRaceHud(P, GM); DrawCountdown(P, GM); }
		break;
	case EFuelFlow::Racing:
		DrawRaceHud(P, GM);
		DrawBanner(P, GM);
		break;
	case EFuelFlow::Paused:
		DrawRaceHud(P, GM);
		if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawPause(P, GM);
		break;
	case EFuelFlow::Results:
		DrawResults(P, GM);
		break;
	case EFuelFlow::FreeRide:
		DrawFreeRideHud(P, GM);
		DrawBanner(P, GM);
		break;
	}
#if !UE_BUILD_SHIPPING
	// Dev QA grid readout: the id (A1..S20) of the 100 m cell the car is in, drawn small under the stage header so
	// every screenshot self-identifies without any world-space text blocking the view.
	if (GM->World && GM->World->IsDevGridVisible() && GM->World->IsWorldBuilt() && GM->Player && (GM->Flow == EFuelFlow::Racing || (GM->Flow == EFuelFlow::Countdown && GM->IsCountdownArmed()) || GM->Flow == EFuelFlow::FreeRide))
	{
		const FVector CarCm = GM->Player->GetActorLocation();
		const FString Info = FString::Printf(TEXT("[DEV GRID] CELL %s   X=%.0f m  Y=%.0f m   (FuelGrid 0 hides)"),
			*FFuelTerrain::SinaiGridNameCm(CarCm.X, CarCm.Y), CarCm.X * 0.01f, CarCm.Y * 0.01f);
		P.Text(Info, 24.f, 252.f, 14.f, FLinearColor(0.25f, 0.95f, 1.f), 3, 0, 1.5f, 0.8f);
	}
#endif
}

// P5: procedural desert-dusk backdrop for the world-less title / location / event screens. The interactive boot no
// longer spawns AFuelWorld (zero terrain / mesh / texture loads at startup), so there is nothing 3D to render
// behind the menus: this paints sky gradient, stars, a setting sun with layered glow and 4 parallax dune ridges
// with a sunset rim light -- pure canvas tiles/discs, no assets, deterministic and allocation-light.
void AFuelPlayerController::DrawTitleBackdrop(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const float W = P.DW, H = P.DH;
	const float T = (float)FPlatformTime::Seconds();
	// ---- P9 title re-implementation: one 2K cinematic key visual (/Game/FuelRace/UI/T_TitleKeyArt, source
	// ArtSource/UI/T_TitleKeyArt.png) painted cover-fit with a slow Ken-Burns push-in + pan, a breathing sun glow over
	// the key art's sun (top-right) and two slowly drifting warm dust curtains above the horizon. Still zero world /
	// terrain / mesh data at the title: only this single texture is touched. The P5 procedural sunset below stays as
	// the fallback when the asset is missing.
	static TWeakObjectPtr<UTexture2D> KeyArtCache;
	if (!KeyArtCache.IsValid()) KeyArtCache = LoadObject<UTexture2D>(nullptr, TEXT("/Game/FuelRace/UI/T_TitleKeyArt.T_TitleKeyArt"));
	UTexture2D* KeyArt = KeyArtCache.Get();
	if (KeyArt && KeyArt->GetResource())
	{
		const float ImgAspect = 2048.f / 1152.f;
		const float ViewAspect = W / FMath::Max(1.f, H);
		float USpan = 1.f, VSpan = 1.f;
		if (ViewAspect > ImgAspect) VSpan = ImgAspect / ViewAspect; else USpan = ViewAspect / ImgAspect;
		const float Zoom = 0.86f + 0.10f * (0.5f + 0.5f * FMath::Sin(T * 0.05f));
		USpan *= Zoom; VSpan *= Zoom;
		const float U0 = (0.5f + 0.42f * FMath::Sin(T * 0.031f + 0.4f)) * (1.f - USpan);
		const float V0 = (0.5f + 0.42f * FMath::Sin(T * 0.023f)) * (1.f - VSpan);
		P.Image(KeyArt, 0.f, 0.f, W, H, U0, V0, U0 + USpan, V0 + VSpan);

		const float Pulse = 0.5f + 0.5f * FMath::Sin(T * 0.42f);
		P.Disc(W * 0.925f, H * 0.085f, H * 0.34f, FLinearColor(1.f, 0.66f, 0.34f, 0.026f + 0.020f * Pulse), 40);
		P.Disc(W * 0.925f, H * 0.085f, H * 0.16f, FLinearColor(1.f, 0.80f, 0.52f, 0.030f + 0.022f * Pulse), 36);
		for (int32 i = 0; i < 2; ++i)
		{
			const float Ph = T * (0.020f - 0.007f * (float)i) + (float)i * 1.7f;
			const float Cx = W * (0.32f + 0.36f * (float)i) + FMath::Sin(Ph) * W * 0.10f;
			const float Cy = H * (0.60f + 0.035f * (float)i) + FMath::Sin(Ph * 1.31f + 0.7f) * H * 0.012f;
			const float Cw = W * (0.52f - 0.10f * (float)i);
			const float Ch = H * (0.050f + 0.018f * (float)i);
			const float A0 = 0.028f + 0.012f * FMath::Sin(Ph * 0.9f + 1.3f);
			const int32 Steps = 22;
			for (int32 k = 0; k < Steps; ++k)
			{
				const float u = ((float)k + 0.5f) / (float)Steps;
				const float Env = FMath::Sin(u * PI);
				const float A = A0 * Env * Env;
				if (A > 0.002f) P.Tile(Cx - Cw * 0.5f + Cw * (float)k / (float)Steps, Cy - Ch, Cw / (float)Steps + 0.6f, Ch * 2.f, FLinearColor(1.f, 0.78f, 0.50f, A));
			}
		}
		P.GradVertical(0.f, H - H * 0.32f, W, H * 0.32f, FLinearColor(0.006f, 0.008f, 0.016f, 1.f), 0.f, 0.86f, 16);
		P.GradVertical(0.f, 0.f, W, H * 0.11f, FLinearColor(0.006f, 0.008f, 0.016f, 1.f), 0.45f, 0.f, 10);
		return;
	}

	// ---- fallback: P5 procedural desert-dusk sunset ----
	const float Horizon = H * 0.655f;

	// --- sky: cool zenith -> dusty violet -> hot amber band sitting on the horizon
	P.Tile(0.f, 0.f, W, H, FLinearColor(0.028f, 0.034f, 0.062f, 1.f));
	P.GradVertical(0.f, 0.f, W, Horizon, FLinearColor(0.10f, 0.115f, 0.205f, 1.f), 0.90f, 0.0f, 22);
	P.GradVertical(0.f, Horizon - H * 0.34f, W, H * 0.34f, FLinearColor(0.85f, 0.36f, 0.20f, 1.f), 0.0f, 0.55f, 24);
	P.GradVertical(0.f, Horizon - H * 0.13f, W, H * 0.13f, FLinearColor(1.0f, 0.56f, 0.22f, 1.f), 0.05f, 0.62f, 14);

	// --- stars (upper sky only; deterministic hash positions, gentle twinkle)
	for (int32 i = 0; i < 46; ++i)
	{
		const float fx = FMath::Frac(FMath::Sin((float)i * 12.9898f) * 43758.5453f);
		const float fy = FMath::Frac(FMath::Sin((float)i * 78.233f + 1.7f) * 12543.852f);
		const float sx = fx * W;
		const float sy = fy * fy * H * 0.46f;
		const float tw = 0.55f + 0.45f * FMath::Sin(T * (0.7f + fx * 1.3f) + (float)i);
		P.Disc(sx, sy, 1.1f + 1.3f * FMath::Frac(fx * 7.13f), FLinearColor(0.86f, 0.90f, 1.f, 0.42f * tw), 8);
	}

	// --- setting sun on the right, low over the dunes: layered halo + white-gold core
	const float SunX = W * 0.705f;
	const float SunY = Horizon - H * 0.055f;
	const float SunR = H * 0.070f;
	P.Disc(SunX, SunY, SunR * 6.4f, FLinearColor(1.f, 0.42f, 0.16f, 0.055f), 32);
	P.Disc(SunX, SunY, SunR * 3.6f, FLinearColor(1.f, 0.50f, 0.20f, 0.10f), 32);
	P.Disc(SunX, SunY, SunR * 1.95f, FLinearColor(1.f, 0.64f, 0.30f, 0.20f), 28);
	P.Disc(SunX, SunY, SunR * 1.16f, FLinearColor(1.f, 0.78f, 0.46f, 0.50f), 28);
	P.Disc(SunX, SunY, SunR, FLinearColor(1.f, 0.90f, 0.66f, 0.95f), 28);
	P.Disc(SunX, SunY - SunR * 0.12f, SunR * 0.72f, FLinearColor(1.f, 0.97f, 0.86f, 0.9f), 24);

	// --- four dune ridges (far -> near) built column by column; each front layer covers the previous one
	const FLinearColor DuneCol[4] = {
		FLinearColor(0.315f, 0.185f, 0.155f, 1.f),
		FLinearColor(0.185f, 0.110f, 0.100f, 1.f),
		FLinearColor(0.090f, 0.058f, 0.066f, 1.f),
		FLinearColor(0.028f, 0.026f, 0.038f, 1.f) };
	const float DuneBase[4] = { 0.012f, 0.050f, 0.108f, 0.170f }; // fraction of H below the horizon
	const float DuneAmp[4]  = { 0.014f, 0.026f, 0.040f, 0.058f }; // fraction of H
	const float DuneFreq[4] = { 0.0030f, 0.0022f, 0.0016f, 0.00115f };
	const float DuneSpeed[4] = { 0.012f, 0.020f, 0.032f, 0.048f };
	for (int32 L = 0; L < 4; ++L)
	{
		const float BaseY = Horizon + H * DuneBase[L];
		const float Amp = H * DuneAmp[L];
		const float Fq = DuneFreq[L];
		const float Ph = T * DuneSpeed[L] + (float)L * 1.9f;
		for (float x = 0.f; x < W; x += 12.f)
		{
			const float u = x * Fq;
			const float Ridge = BaseY - Amp * (0.62f * FMath::Sin(u + Ph) + 0.26f * FMath::Sin(u * 2.31f + Ph * 0.6f + 1.3f) + 0.12f * FMath::Sin(u * 4.7f - Ph * 0.35f + 0.4f));
			P.Tile(x, Ridge, 12.8f, H - Ridge + 1.f, DuneCol[L]);
			// sunset rim light on the crest, strongest on the sun side
			const float Dx = (x + 6.f - SunX) / (W * 0.24f);
			const float Hl = FMath::Exp(-Dx * Dx) * (0.46f - 0.09f * L);
			if (Hl > 0.01f) P.Tile(x, Ridge, 12.8f, 2.4f, FLinearColor(1.f, 0.62f, 0.32f, Hl));
		}
	}

	// --- vignettes
	P.GradVertical(0.f, H - H * 0.30f, W, H * 0.30f, FLinearColor(0.012f, 0.012f, 0.02f, 1.f), 0.f, 0.72f, 16);
	P.GradVertical(0.f, 0.f, W, H * 0.12f, FLinearColor(0.01f, 0.012f, 0.025f, 1.f), 0.50f, 0.f, 10);
}

// P5: resource loading screen (EFuelFlow::Loading). Shows the deferred-load destination, the current pipeline
// stage caption, a smooth monotonic progress bar with percentage and an animated spinner. Input is locked
// (PlayerTick + MenuInput both ignore input while loading): the player enters play only after FinishLoading().
void AFuelPlayerController::DrawLoading(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const float W = P.DW, H = P.DH;
	const float T = (float)FPlatformTime::Seconds();
	DrawTitleBackdrop(P, GM);
	P.Tile(0.f, 0.f, W, H, WithA(HC::Ink, 0.52f)); // dim the backdrop so the loading HUD reads clearly
	DrawBrand(P);
	DrawProfile(P, GM);

	const float X = 108.f;
	P.Text(TEXT("FUEL"), X - 4.f, 148.f, 150.f, HC::Paper, 4, 0, 4.f, 0.55f);
	P.Text(TEXT("AFTERBURN"), X + 6.f, 314.f, 56.f, HC::Orange, 5, 0, 3.f, 0.55f);
	P.Tile(X + 6.f, 388.f, 420.f, 3.f, HC::Orange);

	FString Dest;
	if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::Event)
	{
		const int32 EI = FMath::Clamp(GM->EventIndex, 0, FFuelEvents::Count() - 1);
		Dest = FFuelLoc::Tf(TEXT("ENTERING  //  %s"), *FFuelLoc::T(FFuelEvents::Get(EI).Name));
	}
	else if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::FreeRide)
	{
		Dest = FFuelLoc::T(TEXT("ENTERING  //  FREE RIDE  ·  PRIME RIDGE"));
	}
	else if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::Garage)
	{
		Dest = FFuelLoc::T(TEXT("ENTERING  //  GARAGE SHOWROOM"));
	}
	else
	{
		Dest = FFuelLoc::T(TEXT("PREPARING THE DESERT"));
	}
	P.Text(Dest, X + 8.f, 410.f, 24.f, HC::Paper, 3, 0, 2.f, 0.6f);

	const float BarX = X, BarW = W - 2.f * X, BarY = H - 152.f;
	const float Pct = FMath::Clamp(GM->LoadShownProgress, 0.f, 1.f);
	// P7: the green READY caption only lights up when the strict entry gate reports every async job drained and the
	// render settle is running (no more "READY" while 60+ compile jobs are still pending).
	const bool bReady = Pct >= 0.97f && GM->IsEntryResourcesReady();
	P.Panel(BarX - 26.f, BarY - 78.f, BarW + 52.f, 158.f, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.4f, 5.f, HC::Orange);

	// spinner (left of the stage caption) + caption
	const float SpX = BarX + 11.f, SpY = BarY - 43.f;
	P.Ring(SpX, SpY, 10.f, WithA(HC::Paper, 0.16f), 3.f, 20, 0.f, PI * 2.f);
	const float A0 = T * 5.0f;
	P.Ring(SpX, SpY, 10.f, bReady ? HC::Green : HC::Orange, 3.2f, 10, A0, A0 + 2.1f);
	const FString Caption = bReady ? FFuelLoc::T(TEXT("READY  //  ENTERING"))
		: FString::Printf(TEXT("%s  //  %s"), (GM->Flow == EFuelFlow::Loading && GM->LoadShownProgress < 0.90f) ? TEXT("LOADING") : TEXT("FINALIZING"), *GM->LoadStageText);
	P.Text(Caption, BarX + 30.f, BarY - 53.f, 17.f, bReady ? HC::Green : HC::Paper, 6);
	P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Pct * 100.f)), BarX + BarW, BarY - 62.f, 40.f, bReady ? HC::Green : HC::Orange, 4, 2, 2.f, 0.6f);

	// progress bar with track, fill, bevel, glint and 10 % ticks
	const float TrackH = 12.f;
	P.Tile(BarX, BarY, BarW, TrackH, WithA(HC::Paper, 0.10f));
	if (Pct > 0.001f)
	{
		P.Tile(BarX, BarY, BarW * Pct, TrackH, bReady ? HC::Green : HC::Orange);
		P.Tile(BarX, BarY, BarW * Pct, 3.f, WithA(FLinearColor::White, 0.35f));
		const float EdgeX = BarX + BarW * Pct;
		P.Tile(FMath::Max(BarX, EdgeX - 3.f), BarY - 4.f, 6.f, TrackH + 8.f, WithA(HC::Paper, 0.95f));
	}
	for (int32 i = 1; i < 10; ++i) P.Tile(BarX + BarW * (float)i * 0.1f - 1.f, BarY - 3.f, 2.f, TrackH + 6.f, WithA(HC::Ink, 0.55f));

	const FString Sub = FFuelLoc::T(TEXT("PRELOADING TEXTURES · MESHES · MATERIALS · AUDIO  //  THE WORLD IS BUILT ONLY WHEN YOU PLAY"));
	P.Text(Sub, BarX, BarY + 30.f, 13.f, HC::Dim, 6);
}

void AFuelPlayerController::DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const EFuelPage Pg = GM->Page;
	if (Pg == EFuelPage::Root)
	{
		P.GradHorizontal(0.f, 0.f, 1180.f, P.DH, WithA(HC::Ink, 0.90f), true, 32);
		P.GradVertical(0.f, 0.f, P.DW, 140.f, HC::Ink, 0.55f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 130.f, P.DW, 130.f, HC::Ink, 0.0f, 0.65f, 10);
	}
	else if (Pg == EFuelPage::Locations)
	{
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.40f));
		P.GradHorizontal(0.f, 0.f, 980.f, P.DH, WithA(HC::Ink, 0.72f), true, 26);
		P.GradVertical(0.f, P.DH - 130.f, P.DW, 130.f, HC::Ink, 0.0f, 0.62f, 8);
		P.GradVertical(0.f, 0.f, P.DW, 130.f, HC::Ink, 0.55f, 0.0f, 8);
	}
	else if (Pg == EFuelPage::Events)
	{
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.46f));
		P.GradHorizontal(0.f, 0.f, 900.f, P.DH, WithA(HC::Ink, 0.62f), true, 24);
		P.GradVertical(0.f, P.DH - 120.f, P.DW, 120.f, HC::Ink, 0.0f, 0.6f, 8);
	}
	else if (Pg == EFuelPage::Options)
	{
		// Options from the title: keep the live showroom visible around the panels as a quality preview.
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.50f));
		P.GradVertical(0.f, 0.f, P.DW, 170.f, HC::Ink, 0.68f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 150.f, P.DW, 150.f, HC::Ink, 0.0f, 0.70f, 10);
	}
	else
	{
		// Garage: keep the live 3D showcase clear in the centre
		P.GradVertical(0.f, 0.f, P.DW, 150.f, HC::Ink, 0.55f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 150.f, P.DW, 150.f, HC::Ink, 0.0f, 0.62f, 10);
		P.GradHorizontal(0.f, 0.f, 760.f, P.DH, WithA(HC::Ink, 0.55f), true, 22);
		P.GradHorizontal(P.DW, 0.f, -660.f, P.DH, WithA(HC::Ink, 0.5f), true, 20);
	}
}

void AFuelPlayerController::DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	const float X = 108.f;
	P.Text(TEXT("FUEL"), X - 4.f, 168.f, 196.f, HC::Paper, 4, 0, 4.f, 0.55f);
	P.Text(TEXT("AFTERBURN"), X + 8.f, 392.f, 74.f, HC::Orange, 5, 0, 3.f, 0.55f);
	P.Tile(X + 8.f, 492.f, 470.f, 3.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("OPEN-WORLD OFF-ROAD RACING TRIBUTE")), X + 8.f, 510.f, 24.f, HC::Paper, 0, 0, 2.f, 0.65f);
	P.Text(TEXT("原创致敬版  ·  开放地形  ·  极端天气  ·  AI 对手  ·  车辆涂装"), X + 9.f, 548.f, 20.f, HC::Dim, 9, 0, 1.5f);
	if (!GM->World)
	{
		// P5: world-less title screen -- the scene is not loaded until the player commits to play; say so quietly.
		const FString Hint = FFuelLoc::T(TEXT("WORLD LOADS ON DEMAND  //  NO SCENE DATA UNTIL YOU ENTER"));
		const float HintW = P.TextW(Hint, 13, 6) + 44.f;
		P.Panel(X + 9.f, 586.f, HintW, 30.f, WithA(HC::Ink, 0.62f), WithA(HC::Orange, 0.70f), 1.4f, 3.f, HC::Orange);
		P.Tile(X + 24.f, 598.f, 6.f, 6.f, HC::Orange);
		P.Text(Hint, X + 38.f, 594.f, 13.f, WithA(HC::Paper, 0.88f), 6);
	}

	static const TCHAR* Descs[5] =
	{
		TEXT("3 LANDMARK EVENTS  //  CANYON RUSH, STORM CHASE, WHITEOUT"),
		TEXT("2.6 KM OPEN WORLD  //  12 HIDDEN FUEL CACHES  //  4 WEATHER STATES"),
		TEXT("3 OFF-ROAD MACHINES  //  12 LIVERIES  //  LIVE SHOWROOM PREVIEW"),
		TEXT("QUALITY PRESETS  //  RESOLUTION & DISPLAY  //  MOTION BLUR  //  FPS CAP"),
		TEXT("EXIT TO DESKTOP")
	};

	const float StartY = 628.f;
	const float RowH = 64.f;
	for (int32 i = 0; i < 5; ++i)
	{
		const float Y = StartY + i * RowH;
		const bool bSel = (GM->RootIndex == i);
		if (bSel)
		{
			P.Tile(X - 18.f, Y - 10.f, 640.f, 56.f, WithA(HC::Paper, 0.085f));
			P.Tile(X - 18.f, Y - 10.f, 5.f, 56.f, HC::Orange);
		}
		P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 4.f, Y + 5.f, 20.f, bSel ? HC::Orange : HC::Faint, 6);
		P.Text(GM->GetRootLabel(i), X + 56.f, Y - (bSel ? 3.f : 0.f), bSel ? 26.f : 27.f, bSel ? HC::Paper : HC::Dim, bSel ? 3 : 2, 0, 2.f, 0.6f);
		if (bSel)
		{
			P.Tile(X + 618.f, Y - 10.f, 4.f, 56.f, HC::Orange);
			P.Text(FFuelLoc::T(Descs[i]), X + 58.f, Y + 29.f, 13.f, WithA(HC::Paper, 0.82f), 0, 0, 1.2f, 0.55f);
		}
	}

	// Bottom control legend (switches between keyboard keycaps and Xbox glyphs with the active device)
	const float CY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 108.f, CY, { { TEXT("D-PAD"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("B"), TEXT("BACK") } });
	}
	else
	{
		DrawLegend(P, 108.f, CY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("ADJUST") }, { TEXT("D"), TEXT("ADJUST") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("BACK") } });
	}

	P.Text(FFuelLoc::T(TEXT("PRIME RIDGE  //  BUILD 1.1  //  ORIGINAL FAN TRIBUTE")), P.DW - 96.f, CY + 7.f, 13.f, WithA(HC::Paper, 0.42f), 6, 2);
}

void AFuelPlayerController::DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	const int32 EI = FMath::Clamp(GM->EventIndex, 0, FFuelEvents::Count() - 1);
	const int32 Loc = AFuelGameMode::LocationOfEvent(EI);
	const int32 Count = AFuelGameMode::LocationEventCount(Loc);
	const TCHAR* LocName = (Loc == 1) ? TEXT("PRIME RIDGE") : TEXT("SINAI DESERT");
	const FLinearColor LocAccent = (Loc == 1) ? HC::Cyan : HC::Orange;

	P.Tile(94.f, 104.f, 6.f, 84.f, LocAccent);
	P.Text(FFuelLoc::Tf(TEXT("STEP 02 / 02  ·  LOCATION: %s"), *FFuelLoc::T(LocName)), 116.f, 100.f, 15.f, LocAccent, 6);
	P.Text(FFuelLoc::T(TEXT("SELECT EVENT")), 114.f, 120.f, 58.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::Tf(TEXT("%d EVENTS IN THIS REGION  //  A / D SWITCHES REGION  //  ESC GOES BACK TO LOCATION"), Count), 118.f, 194.f, 17.f, HC::Dim, 0);

	const float CardX = 84.f, CardW = 656.f, CardTop = 228.f, Gap = 14.f;
	const float CardH = (Count >= 4) ? 150.f : 204.f;
	const bool bCompact = CardH < 180.f;
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		const int32 i = AFuelGameMode::LocationEventAt(Loc, Slot);
		const FFuelEventDef& Def = FFuelEvents::Get(i);
		const float Y = CardTop + Slot * (CardH + Gap);
		const bool bSel = (EI == i);
		const float AccA = bSel ? 1.f : 0.55f;
		P.Panel(CardX, Y, CardW, CardH, bSel ? WithA(HC::Ink, 0.88f) : WithA(HC::Ink, 0.58f), bSel ? WithA(Def.Accent, 0.95f) : WithA(HC::Paper, 0.14f), bSel ? 2.2f : 1.2f, bSel ? 6.f : 0.f, Def.Accent);

		P.Text(FFuelLoc::Tf(TEXT("EVENT %02d / %02d"), i + 1, FFuelEvents::Count()), CardX + 28.f, Y + (bCompact ? 12.f : 18.f), 12.f, WithA(Def.Accent, AccA), 6);
		P.Text(FFuelLoc::T(Def.Name), CardX + 28.f, Y + (bCompact ? 28.f : 38.f), bCompact ? 32.f : 40.f, bSel ? HC::Paper : WithA(HC::Paper, 0.72f), 4);
		P.Text(FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle)), CardX + 30.f, Y + (bCompact ? 68.f : 94.f), bCompact ? 15.f : 18.f, WithA(Def.Accent, AccA), 2);

		const float LenM = FFuelTracks::Get(i).LengthMeters;
		FString Meta;
		if (Def.bOpen)
		{
			Meta = FFuelLoc::Tf(TEXT("%d STAGES  ·  %.2f KM  ·  GOLD %s"), Def.GateControls.Num(), LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		else if (FFuelLoc::IsZh())
		{
			Meta = FFuelLoc::Tf(TEXT("%d 圈  ·  %.2f 公里  ·  金牌 %s"), Def.Laps, LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		else
		{
			Meta = FString::Printf(TEXT("%d LAP%s  ·  %.2f KM  ·  GOLD %s"), Def.Laps, Def.Laps > 1 ? TEXT("S") : TEXT(""), LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		P.Text(Meta, CardX + 30.f, Y + (bCompact ? 94.f : 128.f), bCompact ? 14.f : 17.f, HC::Dim, 1);

		const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(i)) ? GM->Save->BestTimes[i] : -1.f;
		const FString BestStr = Best > 0.f ? FFuelLoc::Tf(TEXT("BEST  %s"), *FFuelText::FormatTime(Best)) : FFuelLoc::T(TEXT("BEST  --:--.--"));
		const int32 Medal = (GM->Save && GM->Save->Medals.IsValidIndex(i)) ? GM->Save->Medals[i] : 0;
		P.Text(BestStr, CardX + 30.f, Y + (bCompact ? 118.f : 164.f), 14.f, Medal > 0 ? MedalColor(Medal) : HC::Dim, 6);

		for (int32 m = 0; m < 3; ++m)
		{
			const int32 Level = 3 - m;
			const bool bEarned = Medal >= Level;
			const FLinearColor MC = Level == 3 ? HC::Gold : (Level == 2 ? HC::Silver : HC::Bronze);
			const float MX = CardX + CardW - 120.f + m * 32.f;
			const float MY = Y + (bCompact ? 118.f : 166.f);
			P.Disc(MX, MY, 8.f, bEarned ? MC : WithA(HC::Paper, 0.10f));
			if (bEarned) P.Ring(MX, MY, 12.f, WithA(MC, 0.55f), 1.6f, 20);
		}
	}

	// ---------------- Detail panel ----------------
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	const float DX = 780.f, DY = 228.f, DW = 1056.f, DH = 666.f;
	P.Panel(DX, DY, DW, DH, WithA(HC::Ink, 0.82f), WithA(HC::Paper, 0.18f), 1.6f, 0.f);
	P.Tile(DX, DY, DW, 4.f, Def.Accent);

	const float LX = DX + 36.f;
	P.Text(FFuelLoc::Tf(TEXT("%s  //  EVENT %02d / %02d"), *FFuelLoc::T(LocName), EI + 1, FFuelEvents::Count()), LX, DY + 24.f, 14.f, Def.Accent, 6);
	P.Text(FFuelLoc::T(Def.Name), LX - 2.f, DY + 44.f, 56.f, HC::Paper, 4);
	{
		const FString SubStr = FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle));
		float SubPx = 24.f;
		if (P.TextW(SubStr, SubPx, 2) > 512.f) SubPx = 19.f;
		P.Text(SubStr, LX, DY + 122.f, SubPx, Def.Accent, 2);
	}

	TArray<FString> Lines;
	WrapText(P, FFuelLoc::T(Def.Description), 508.f, 18.f, 0, Lines);
	float TY = DY + 166.f;
	for (int32 l = 0; l < Lines.Num() && l < 4; ++l)
	{
		P.Text(Lines[l], LX, TY, 18.f, WithA(HC::Paper, 0.82f), 0, 0, 1.f, 0.5f);
		TY += 26.f;
	}

	const float LenM = FFuelTracks::Get(EI).LengthMeters;
	const float SX = LX, SY = DY + 286.f;
	auto StatCell = [&](float X, float Y, const FString& Label, const FString& Value, const FLinearColor& ValCol)
	{
		P.Text(Label, X, Y, 12.f, HC::Dim, 6);
		P.Text(Value, X, Y + 20.f, 31.f, ValCol, 4);
	};
	StatCell(SX, SY, FFuelLoc::T(TEXT("DISTANCE")), FFuelLoc::Tf(TEXT("%.2f KM"), LenM / 1000.f), HC::Paper);
	StatCell(SX + 248.f, SY, Def.bOpen ? FFuelLoc::T(TEXT("STAGES")) : FFuelLoc::T(TEXT("LAPS")), Def.bOpen ? FString::Printf(TEXT("%d"), Def.GateControls.Num()) : FString::Printf(TEXT("%d"), Def.Laps), HC::Paper);
	StatCell(SX, SY + 92.f, FFuelLoc::T(TEXT("GOLD PAR")), FFuelText::FormatTime(Def.ParGold), Def.Accent);
	StatCell(SX + 248.f, SY + 92.f, FFuelLoc::T(TEXT("PRIZE MONEY")), FString::Printf(TEXT("+%s"), *FormatInt(FMath::RoundToInt(Def.RewardGold))), HC::Paper);

	const float BY = SY + 194.f;
	const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(EI)) ? GM->Save->BestTimes[EI] : -1.f;
	const int32 Medal = (GM->Save && GM->Save->Medals.IsValidIndex(EI)) ? GM->Save->Medals[EI] : 0;
	P.Line(LX, BY - 10.f, LX + 520.f, BY - 10.f, WithA(HC::Paper, 0.14f), 1.2f);
	P.Text(FFuelLoc::T(TEXT("PERSONAL BEST")), LX, BY + 4.f, 12.f, HC::Dim, 6);
	P.Text(Best > 0.f ? FFuelText::FormatTime(Best) : FString(TEXT("--:--.--")), LX, BY + 24.f, 27.f, Best > 0.f ? HC::Paper : HC::Dim, 3);
	P.Text(FFuelLoc::T(TEXT("MEDAL")), LX + 250.f, BY + 4.f, 12.f, HC::Dim, 6);
	P.Disc(LX + 268.f, BY + 42.f, 10.f, Medal > 0 ? MedalColor(Medal) : WithA(HC::Paper, 0.12f));
	P.Text(Medal > 0 ? MedalName(Medal) : FFuelLoc::T(TEXT("NOT EARNED YET")), LX + 288.f, BY + 26.f, 19.f, Medal > 0 ? MedalColor(Medal) : HC::Dim, 3);

	// Route map sub panel (right)
	const float MX = DX + 588.f, MY = DY + 44.f, MW = 432.f, MH = 466.f;
	P.Panel(MX, MY, MW, MH, WithA(HC::Ink, 0.55f), WithA(HC::Paper, 0.13f), 1.2f);
	P.Text(FFuelLoc::T(TEXT("ROUTE MAP")), MX + 18.f, MY + 14.f, 12.f, HC::Dim, 6);
	P.Text(Def.bOpen ? FFuelLoc::Tf(TEXT("%d STAGES"), Def.GateControls.Num()) : FFuelLoc::Tf(TEXT("%d CHECKPOINTS"), Def.ControlMeters.Num() - 1), MX + MW - 18.f, MY + 14.f, 12.f, Def.Accent, 6, 2);
	DrawEventRouteMap(P, EI, MX + 10.f, MY + 40.f, MW - 20.f, MH - 56.f, true, Def.Accent);

	// Prompt bar
	const float PY = DY + DH - 68.f;
	P.Line(DX + 1.f, PY - 10.f, DX + DW - 1.f, PY - 10.f, WithA(HC::Paper, 0.12f), 1.2f);
	if (bUsingGamepad)
	{
		DrawLegend(P, LX, PY + 8.f, { { TEXT("D-PAD"), TEXT("SELECT EVENT") }, { TEXT("LB/RB"), TEXT("REGION") }, { TEXT("A"), TEXT("START EVENT") }, { TEXT("B"), TEXT("BACK") } }, true);
	}
	else
	{
		DrawLegend(P, LX, PY + 8.f, { { TEXT("W/S"), TEXT("SELECT EVENT") }, { TEXT("A/D"), TEXT("REGION") }, { TEXT("ENTER"), TEXT("START EVENT") }, { TEXT("ESC"), TEXT("BACK") } });
	}
	P.Text(FFuelLoc::T(TEXT("3 AI RIVALS  //  BOOST RECHARGES AT EVERY CHECKPOINT")), DX + DW - 28.f, PY + 15.f, 13.f, HC::Dim, 6, 2);
}

void AFuelPlayerController::DrawLocations(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Tile(94.f, 104.f, 6.f, 84.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("STEP 01 / 02  ·  SELECT LOCATION")), 116.f, 100.f, 15.f, HC::Orange, 6);
	P.Text(FFuelLoc::T(TEXT("CHOOSE YOUR TERRAIN")), 114.f, 120.f, 58.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("TWO OPEN-WORLD THEATRES  //  NEXT: PICK THE TRACK INSIDE THAT REGION")), 118.f, 194.f, 17.f, HC::Dim, 0);

	struct FLocCard { const TCHAR* Name; const TCHAR* Tag; const TCHAR* Desc; const TCHAR* Surfaces; const TCHAR* Stat; int32 RepEv; FLinearColor Accent; };
	const FLocCard Infos[2] =
	{
		{ TEXT("SINAI DESERT"), TEXT("DESERT RALLY RAID  //  40 KM OPEN WORLD"), TEXT("10-STAGE RALLY RAID ACROSS DUNES, CANYON, COAST, WADI, SALT PAN, GRAVEL AND CITY  ·  24H DYNAMIC WEATHER + TORNADOES"), TEXT("DUNES · CANYON · COAST · WADI · SALT PAN · GRAVEL · CITY"), TEXT("4 EVENTS   ·   10 STAGES   ·   40 KM GRID"), 0, HC::Orange },
		{ TEXT("PRIME RIDGE"), TEXT("MOUNTAIN STRONGHOLD  //  STORM FRONT"), TEXT("HIGH-ALTITUDE RIDGES, FOREST, SNOW AND ROCK  ·  STORM CHASE & WHITEOUT EVENTS  ·  FOUR WEATHER STATES"), TEXT("RIDGES · FOREST · SNOW · ROCK"), TEXT("2 EVENTS   ·   LAPS + SPRINT"), 1, HC::Cyan }
	};
	const int32 SelLoc = FMath::Clamp(GM->LocationIndex, 0, 1);
	const float CX = 94.f, CY = 238.f, CW = 900.f, CH = 297.f, Gap = 24.f;
	for (int32 L = 0; L < 2; ++L)
	{
		const FLocCard& In = Infos[L];
		const float Y = CY + L * (CH + Gap);
		const bool bSel = (SelLoc == L);
		P.Panel(CX, Y, CW, CH, bSel ? WithA(HC::Ink, 0.90f) : WithA(HC::Ink, 0.58f), bSel ? WithA(In.Accent, 0.95f) : WithA(HC::Paper, 0.13f), bSel ? 2.4f : 1.2f, bSel ? 8.f : 0.f, In.Accent);
		P.Text(FString::Printf(TEXT("0%d"), L + 1), CX + 34.f, Y + 22.f, 84.f, WithA(In.Accent, bSel ? 1.f : 0.55f), 5);
		P.Text(FFuelLoc::T(In.Tag), CX + 196.f, Y + 26.f, 14.f, WithA(In.Accent, bSel ? 1.f : 0.6f), 6);
		P.Text(FFuelLoc::T(In.Name), CX + 194.f, Y + 48.f, 56.f, bSel ? HC::Paper : WithA(HC::Paper, 0.7f), 4);
		P.Text(FFuelLoc::T(In.Stat), CX + 198.f, Y + 128.f, 20.f, WithA(In.Accent, bSel ? 1.f : 0.65f), 6);
		P.Text(FFuelLoc::T(In.Surfaces), CX + 198.f, Y + 162.f, 15.f, HC::Dim, 2);
		P.Line(CX + 30.f, Y + CH - 84.f, CX + CW - 30.f, Y + CH - 84.f, WithA(HC::Paper, 0.12f), 1.2f);
		P.Text(FFuelLoc::T(In.Desc), CX + 34.f, Y + CH - 68.f, 14.f, WithA(HC::Paper, 0.80f), 0, 0, 1.2f, 0.5f);
		if (bSel)
		{
			P.Tile(CX + CW - 76.f, Y + 26.f, 46.f, 46.f, In.Accent);
			P.Disc(CX + CW - 53.f, Y + 49.f, 9.f, HC::Ink);
		}
	}

	// Right: big live region preview (featured route map)
	const FLocCard& Cur = Infos[SelLoc];
	const float MX = 1032.f, MY = 232.f, MW = 804.f, MH = 624.f;
	P.Panel(MX, MY, MW, MH, WithA(HC::Ink, 0.72f), WithA(HC::Paper, 0.16f), 1.4f);
	P.Tile(MX, MY, MW, 4.f, Cur.Accent);
	P.Text(FFuelLoc::T(TEXT("REGION ROUTE PREVIEW")), MX + 26.f, MY + 22.f, 13.f, HC::Dim, 6);
	P.Text(FFuelLoc::T(Cur.Name), MX + 26.f, MY + 42.f, 34.f, HC::Paper, 4);
	P.Text(FFuelLoc::T(Cur.Stat), MX + MW - 26.f, MY + 52.f, 15.f, Cur.Accent, 6, 2);
	DrawEventRouteMap(P, Cur.RepEv, MX + 16.f, MY + 96.f, MW - 32.f, MH - 120.f, true, Cur.Accent);

	// Prompts
	const float PY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 108.f, PY, { { TEXT("D-PAD"), TEXT("SELECT LOCATION") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("B"), TEXT("BACK") } });
	}
	else
	{
		DrawLegend(P, 108.f, PY, { { TEXT("W"), TEXT("SELECT LOCATION") }, { TEXT("S"), TEXT("SELECT LOCATION") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("BACK") } });
	}
}

void AFuelPlayerController::DrawCelestial(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->World) return;
	FVector CamLoc = FVector::ZeroVector;
	if (PlayerCameraManager) CamLoc = PlayerCameraManager->GetCameraLocation();
	else if (GM->Player) CamLoc = GM->Player->GetActorLocation();

	const FVector SunDir = GM->World->GetSunDirection();
	const FVector MoonDir = GM->World->GetMoonDirection();
	const float Elev = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SunDir.Z, -1.f, 1.f)));
	const EFuelWeather Wx = GM->World->GetWeather();
	float WeatherAlpha = 1.f;
	if (Wx == EFuelWeather::Sandstorm) WeatherAlpha = 0.30f;
	else if (Wx == EFuelWeather::Thunder) WeatherAlpha = 0.15f;
	else if (Wx == EFuelWeather::Blizzard) WeatherAlpha = 0.35f;

	auto ProjectDir = [&](const FVector& Dir, FVector2D& Out) -> bool
	{
		return ProjectWorldLocationToScreen(CamLoc + Dir * 500000.f, Out, true);
	};

	// ---------------- Sun ----------------
	float SunVis = FMath::SmoothStep(-2.5f, 4.5f, Elev) * WeatherAlpha;
	if (SunVis > 0.012f)
	{
		FVector2D Sp;
		if (ProjectDir(SunDir, Sp))
		{
			const float Low = 1.f - FMath::Clamp(Elev / 16.f, 0.f, 1.f);
			const FLinearColor Warm = FMath::Lerp(FLinearColor(1.f, 0.965f, 0.88f, 1.f), FLinearColor(1.f, 0.44f, 0.15f, 1.f), Low);
			const float Rc = P.DH * 0.0072f * (1.f + 0.55f * Low); // angular radius ~0.45 deg
			// P2: skip the whole sprite when the disc centre is well outside the viewport, otherwise the 13x outer halo
			// leaks in as a halo with no visible sun (seen top-right of the storm shots).
			const float SunMargin = Rc * 16.f;
			if (Sp.X < -SunMargin || Sp.X > P.DW + SunMargin || Sp.Y < -SunMargin || Sp.Y > P.DH + SunMargin) SunVis = 0.f; // zero alpha, moon pass still runs
			// layered atmospheric halo (inner bright, outer faint) + white-hot core
			P.Disc(Sp.X, Sp.Y, Rc * 13.f, WithA(Warm, 0.022f * SunVis), 28);
			P.Disc(Sp.X, Sp.Y, Rc * 7.5f, WithA(Warm, 0.040f * SunVis), 28);
			P.Disc(Sp.X, Sp.Y, Rc * 4.2f, WithA(Warm, 0.085f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc * 2.3f, WithA(Warm, 0.24f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc * 1.35f, WithA(LerpC(Warm, FLinearColor::White, 0.55f), 0.92f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc, WithA(FLinearColor::White, 0.98f * SunVis), 24);
			P.Ring(Sp.X, Sp.Y, Rc * 3.0f, WithA(Warm, 0.10f * (1.f - Low) * SunVis), 1.6f, 36);
		}
	}
	// ---------------- Moon (rises as the sun sets) ----------------
	const float NightVis = FMath::Clamp(-Elev / 7.f, 0.f, 1.f) * WeatherAlpha;
	if (NightVis > 0.012f)
	{
		FVector2D Mp;
		if (ProjectDir(MoonDir, Mp))
		{
			const FLinearColor MoonCol(0.86f, 0.90f, 1.f, 1.f);
			const float Rm = P.DH * 0.0060f;
			P.Disc(Mp.X, Mp.Y, Rm * 6.5f, WithA(MoonCol, 0.035f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm * 3.1f, WithA(MoonCol, 0.075f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm * 1.6f, WithA(MoonCol, 0.16f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm, WithA(MoonCol, 0.96f * NightVis), 24);
			// crescent shadow bite
			P.Disc(Mp.X + Rm * 0.45f, Mp.Y - Rm * 0.22f, Rm * 0.95f, WithA(FLinearColor(0.012f, 0.020f, 0.050f, 1.f), 0.82f * NightVis), 20);
		}
	}
}

void AFuelPlayerController::DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Text(FFuelLoc::T(TEXT("GARAGE")), 92.f, 96.f, 66.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("CHOOSE YOUR MACHINE  //  D-PAD UP/DOWN VEHICLE   D-PAD LEFT/RIGHT PAINT   A SAVE") : TEXT("CHOOSE YOUR MACHINE  //  W/S VEHICLE   A/D PAINT   ENTER SAVE")), 96.f, 176.f, 18.f, HC::Dim, 0);

	const int32 VC = FFuelVehicles::Count();
	const float CX = 76.f, CY = 232.f, CW = 540.f, CH = 152.f, Gap = 14.f;
	for (int32 i = 0; i < VC; ++i)
	{
		const FVehicleSpec& Sp = FFuelVehicles::Get(i);
		const float Y = CY + i * (CH + Gap);
		const bool bSel = (GM->GarageVehicle == i);
		P.Panel(CX, Y, CW, CH, bSel ? WithA(HC::Ink, 0.88f) : WithA(HC::Ink, 0.56f), bSel ? WithA(HC::Orange, 0.95f) : WithA(HC::Paper, 0.14f), bSel ? 2.2f : 1.2f, bSel ? 6.f : 0.f, HC::Orange);
		P.Text(FString::Printf(TEXT("0%d"), i + 1), CX + 26.f, Y + 20.f, 14.f, bSel ? HC::Orange : HC::Faint, 6);
		P.Text(FFuelLoc::T(Sp.Name), CX + 26.f, Y + 40.f, 34.f, bSel ? HC::Paper : WithA(HC::Paper, 0.72f), 4);
		P.Text(FFuelLoc::T(Sp.ClassLabel), CX + 28.f, Y + 88.f, 17.f, bSel ? HC::Orange : HC::Dim, 2);
		P.Text(FFuelLoc::T(Sp.Tagline), CX + 28.f, Y + 116.f, 14.f, HC::Dim, 0);
		if (bSel) P.Tile(CX + CW - 5.f, Y, 5.f, CH, HC::Orange);
	}

	// Palette
	const int32 GI = FMath::Clamp(GM->GarageVehicle, 0, VC - 1);
	const FVehicleSpec& Sp = FFuelVehicles::Get(GI);
	const int32 CI = FMath::Clamp(GM->GarageColor, 0, FMath::Max(0, Sp.Colors.Num() - 1));
	const float PX = 76.f, PY = 734.f, PW = 540.f, PH = 258.f;
	P.Panel(PX, PY, PW, PH, WithA(HC::Ink, 0.82f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Text(FFuelLoc::T(TEXT("LIVERY")), PX + 24.f, PY + 20.f, 13.f, HC::Dim, 6);
	P.Text(FFuelLoc::Tf(TEXT("%d COLORS"), Sp.Colors.Num()), PX + PW - 24.f, PY + 20.f, 13.f, HC::Dim, 6, 2);
	const FString ColorName = FFuelLoc::T(Sp.ColorNames.IsValidIndex(CI) ? Sp.ColorNames[CI] : FString(TEXT("CUSTOM")));
	P.Text(ColorName, PX + 24.f, PY + 42.f, 30.f, HC::Paper, 4);
	const int32 ColCount = Sp.Colors.Num();
	for (int32 c = 0; c < ColCount && c < 8; ++c)
	{
		const float SXc = PX + 62.f + (c % 4) * 122.f;
		const float SYc = PY + 132.f + (c / 4) * 86.f;
		if (c == CI)
		{
			P.Disc(SXc, SYc, 36.f, WithA(HC::Paper, 0.10f));
			P.Ring(SXc, SYc, 34.f, HC::Paper, 2.8f, 28);
		}
		P.Disc(SXc, SYc, 25.f, Sp.Colors[c]);
		P.Ring(SXc, SYc, 25.f, WithA(HC::Paper, 0.30f), 1.2f, 28);
	}

	// Stats panel (right)
	// P1: upgrade strip (engine / tyres / nitro) above the stats panel - Q/E (pad LB/RB) select part, U (pad X) buy.
	const float RX = P.DW - 560.f, RY = 592.f, RW = 500.f, RH = 400.f;
	{
		const float UY = RY - 72.f, UH = 62.f;
		P.Panel(RX, UY, RW, UH, WithA(HC::Ink, 0.82f), WithA(HC::Paper, 0.16f), 1.4f, 0.f);
		static const TCHAR* PartNames[3] = { TEXT("ENGINE"), TEXT("TYRES"), TEXT("NITRO") };
		for (int32 S = 0; S < 3; ++S)
		{
			const int32 Lv = GM->GetUpgradeLevel(GI, S);
			const bool bSel = (GM->GarageUpgradeSlot == S);
			const float X = RX + 14.f + S * 162.f;
			P.Tile(X, UY + 8.f, 154.f, UH - 16.f, bSel ? WithA(HC::Orange, 0.22f) : WithA(HC::Paper, 0.05f));
			if (bSel) P.Tile(X, UY + 8.f, 154.f, 2.5f, HC::Orange);
			P.Text(FFuelLoc::T(PartNames[S]), X + 10.f, UY + 13.f, 13.f, bSel ? HC::Orange : HC::Dim, 6);
			for (int32 K = 0; K < 3; ++K) P.Tile(X + 10.f + K * 22.f, UY + 34.f, 18.f, 9.f, K < Lv ? HC::Gold : WithA(HC::Paper, 0.16f));
			const FString Cost = Lv >= 3 ? FFuelLoc::T(TEXT("MAX")) : FString::Printf(TEXT("%d"), GM->GetUpgradeCost(Lv));
			P.Text(Cost, X + 146.f, UY + 29.f, 14.f, Lv >= 3 ? HC::Green : HC::Paper, 2, 2);
		}
	}
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.82f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, HC::Orange);
	P.Text(FFuelLoc::T(Sp.Name), RX + 26.f, RY + 22.f, 34.f, HC::Paper, 4);
	P.Text(FFuelLoc::T(Sp.ClassLabel), RX + 28.f, RY + 68.f, 17.f, HC::Orange, 2);

	struct FStatRow { const TCHAR* Label; float Val; float MinV; float MaxV; FString Txt; };
	const FStatRow Rows[5] =
	{
		{ TEXT("ENGINE"), Sp.EngineAccel, 9.0f, 14.0f, FFuelLoc::Tf(TEXT("%.1f M/S2"), Sp.EngineAccel) },
		{ TEXT("NITRO"), Sp.BoostAccel, 5.5f, 9.5f, FFuelLoc::Tf(TEXT("%.1f M/S2"), Sp.BoostAccel) },
		{ TEXT("TOP SPEED"), Sp.TopSpeed, 50.f, 62.f, FFuelLoc::Tf(TEXT("%.0f KM/H"), Sp.TopSpeed * 3.6f) },
		{ TEXT("GRIP"), Sp.Grip, 0.90f, 1.18f, FString::Printf(TEXT("%.2f"), Sp.Grip) },
		{ TEXT("HANDLING"), Sp.Handling, 0.80f, 1.20f, FString::Printf(TEXT("%.2f"), Sp.Handling) }
	};
	const float BarX = RX + 190.f, BarW = 200.f;
	for (int32 r = 0; r < 5; ++r)
	{
		const float Y = RY + 114.f + r * 52.f;
		const float T = FMath::Clamp((Rows[r].Val - Rows[r].MinV) / (Rows[r].MaxV - Rows[r].MinV), 0.05f, 1.f);
		P.Text(FFuelLoc::T(Rows[r].Label), RX + 28.f, Y + 4.f, 14.f, HC::Dim, 6);
		P.Tile(BarX, Y + 9.f, BarW, 8.f, WithA(HC::Paper, 0.12f));
		P.Tile(BarX, Y + 9.f, BarW * T, 8.f, LerpC(HC::Orange, HC::Gold, T * 0.55f));
		P.Text(Rows[r].Txt, RX + RW - 24.f, Y + 2.f, 16.f, HC::Paper, 2, 2);
	}

	// Bottom prompt
	const float BY = P.DH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 96.f, BY, { { TEXT("D-PAD"), TEXT("VEHICLE / PAINT") }, { TEXT("LB/RB"), TEXT("PART") }, { TEXT("X"), TEXT("UPGRADE") }, { TEXT("A"), TEXT("SAVE & BACK") }, { TEXT("B"), TEXT("SAVE & BACK") } }, true);
	}
	else
	{
		DrawLegend(P, 96.f, BY, { { TEXT("W/S"), TEXT("VEHICLE") }, { TEXT("A/D"), TEXT("PAINT") }, { TEXT("Q/E"), TEXT("PART") }, { TEXT("U"), TEXT("UPGRADE") }, { TEXT("ENTER"), TEXT("SAVE & BACK") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("LIVE SHOWROOM  //  ROTATING PREVIEW")), P.DW - 96.f, BY + 7.f, 13.f, WithA(HC::Paper, 0.45f), 6, 2);
}

void AFuelPlayerController::DrawOptions(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	UFuelSaveGame* S = GM->Save;

	// Full-screen dim when opened from the pause menu (from the title the showroom stays visible behind).
	if (GM->Flow == EFuelFlow::Paused)
	{
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.90f));
	}
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Text(FFuelLoc::T(TEXT("OPTIONS")), 92.f, 98.f, 66.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("GRAPHICS & DISPLAY  //  EVERY CHANGE APPLIES TO THE LIVE RENDERER INSTANTLY AND SAVES TO YOUR PROFILE")), 96.f, 178.f, 17.f, HC::Dim, 0);

	auto PresetColor = [](int32 P) -> FLinearColor
	{
		switch (P)
		{
		case 0: return HC::Dim;
		case 1: return HC::Cyan;
		case 2: return HC::Green;
		case 3: return HC::Gold;
		default: return HC::Orange;
		}
	};
	const int32 Preset = FMath::Clamp(S->QualityPreset, 0, 4);
	const FLinearColor Accent = PresetColor(Preset);
	const int32 Base = (Preset <= 3) ? Preset : FMath::Clamp(S->BaseQuality, 0, 3);

	// ------------------------------------------------ Left: settings list ------------------------------------------------
	const float LX = 72.f, LY = 216.f, LW = 964.f, LH = 708.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(LX, LY, 6.f, LH, Accent);

	// 18 rows share the panel through a scrolling window: 12 rows visible at once
	// (6 px top inset + 11 * 50 px pitch + 45 px row = 601 px) + a 107 px footer with scroll position.
	const int32 Rows = FFuelGraphics::RowCount;
	const int32 Visible = FFuelGraphics::VisibleRows;
	const int32 First = FMath::Clamp(GM->OptionsScroll, 0, FMath::Max(0, Rows - Visible));
	const int32 Last = FMath::Min(Rows, First + Visible);
	if (GM->OptionsIndex >= 0 && GM->OptionsIndex < Rows && (GM->OptionsIndex < First || GM->OptionsIndex >= Last))
	{
		// Defensive: the selection can never sit outside the visible window.
		GM->OptionsScroll = FMath::Clamp(GM->OptionsIndex < First ? GM->OptionsIndex : GM->OptionsIndex - Visible + 1, 0, FMath::Max(0, Rows - Visible));
	}
	const int32 FirstRow = FMath::Clamp(GM->OptionsScroll, 0, FMath::Max(0, Rows - Visible));
	for (int32 i = FirstRow; i < FMath::Min(Rows, FirstRow + Visible); ++i)
	{
		const float Top = LY + 6.f + (i - FirstRow) * 50.f;
		const bool bSel = (GM->OptionsIndex == i);
		const bool bReset = (i == FFuelGraphics::RowReset);
		const bool bAdv = (i >= FFuelGraphics::RowGI && i <= FFuelGraphics::RowAntiAliasing);
		const FLinearColor RowAccent = bReset ? HC::Gold : (bAdv ? HC::Cyan : Accent);
		if (bSel)
		{
			P.Tile(LX + 8.f, Top, LW - 16.f, 45.f, WithA(HC::Paper, 0.085f));
			P.Tile(LX + 8.f, Top, 5.f, 45.f, RowAccent);
			P.Tile(LX + 13.f, Top, LW - 21.f, 1.f, WithA(RowAccent, 0.35f));
		}
		P.Text(FString::Printf(TEXT("%02d"), i + 1), LX + 20.f, Top + 15.f, 12.f, bSel ? RowAccent : HC::Faint, 6);
		P.Text(FFuelGraphics::RowLabel(i), LX + 52.f, Top + 1.f, 20.f, bSel ? HC::Paper : WithA(HC::Paper, 0.70f), bSel ? 3 : 2);
		P.Text(FFuelGraphics::RowHint(i), LX + 53.f, Top + 23.f, 11.5f, bSel ? WithA(HC::Paper, 0.62f) : HC::Faint, 0);

		// meter
		const float Meter = FFuelGraphics::RowMeter(S, i);
		if (Meter >= 0.f)
		{
			const float MX0 = LX + 52.f, MW = 400.f, MY = Top + 39.f;
			P.Tile(MX0, MY, MW, 3.f, WithA(HC::Paper, 0.10f));
			P.Tile(MX0, MY, MW * FMath::Clamp(Meter, 0.f, 1.f), 3.f, WithA(RowAccent, bSel ? 0.95f : 0.55f));
		}

		// value + arrows
		const FString Val = FFuelGraphics::RowValue(S, i);
		const float ValuePx = 21.f;
		const float VW = P.TextW(Val, ValuePx, 4);
		const float RB = LX + LW - 46.f;
		const FLinearColor ValCol = bReset ? HC::Gold : (bSel ? RowAccent : WithA(HC::Paper, 0.84f));
		P.Text(Val, RB, Top + 6.f, ValuePx, ValCol, 4, 2);
		if (bSel && !bReset)
		{
			const float ArrowY = Top + 6.f;
			P.Text(TEXT("<"), RB - VW - 34.f, ArrowY, 22.f, HC::Orange, 3, 1);
			P.Text(TEXT(">"), RB + 6.f, ArrowY, 22.f, HC::Orange, 3, 0);
		}
		else if (bSel && bReset)
		{
			P.Text(TEXT(">>"), RB + 14.f, Top + 9.f, 20.f, HC::Gold, 3, 0);
		}
	}

	// Scroll footer: position readout, scroll hint and a proportional scrollbar on the panel's right edge.
	P.Line(LX + 10.f, LY + 609.f, LX + LW - 26.f, LY + 609.f, WithA(HC::Paper, 0.10f), 1.1f);
	P.Text(FFuelLoc::Tf(TEXT("ROWS %02d-%02d OF %02d"), FirstRow + 1, FMath::Min(Rows, FirstRow + Visible), Rows), LX + 24.f, LY + 626.f, 13.f, WithA(Accent, 0.92f), 6);
	if (Rows > Visible)
	{
		if (FirstRow + Visible < Rows)
		{
			P.Text(FFuelLoc::T(TEXT("SCROLL  //  MORE SETTINGS BELOW")), LX + LW - 46.f, LY + 626.f, 12.f, HC::Faint, 6, 2);
		}
		const float TrackX = LX + LW - 16.f, TrackY = LY + 12.f, TrackH = LH - 24.f;
		const float ThumbH = FMath::Max(46.f, TrackH * (float)Visible / (float)Rows);
		const float ThumbY = TrackY + (TrackH - ThumbH) * ((float)FirstRow / (float)FMath::Max(1, Rows - Visible));
		P.Tile(TrackX, TrackY, 3.f, TrackH, WithA(HC::Paper, 0.12f));
		P.Tile(TrackX - 1.f, ThumbY, 5.f, ThumbH, WithA(Accent, 0.95f));
		P.Text(TEXT("^"), TrackX - 5.f, TrackY - 4.f, 12.f, FirstRow > 0 ? WithA(HC::Paper, 0.75f) : WithA(HC::Paper, 0.16f), 3, 1);
		P.Text(TEXT("v"), TrackX - 5.f, TrackY + TrackH - 10.f, 12.f, FirstRow + Visible < Rows ? WithA(HC::Paper, 0.75f) : WithA(HC::Paper, 0.16f), 3, 1);
	}

	// ------------------------------------------------ Right: live renderer telemetry ------------------------------------------------
	const float RX = 1060.f, RY = 216.f, RW = 788.f, RH = 708.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, Accent);
	P.Text(FFuelLoc::T(TEXT("LIVE RENDER TELEMETRY")), RX + 30.f, RY + 22.f, 13.f, HC::Dim, 6);
	P.Text(FFuelLoc::T(TEXT("AUTO-SAVED  //  PROFILE")), RX + RW - 30.f, RY + 22.f, 12.f, HC::Faint, 6, 2);

	P.Text(FFuelGraphics::PresetName(Preset), RX + 26.f, RY + 44.f, 66.f, HC::Paper, 4, 0, 3.f, 0.55f);
	P.Text(FFuelGraphics::PresetDesc(Preset), RX + 32.f, RY + 126.f, 13.5f, Accent, 2);
	P.Line(RX + 30.f, RY + 158.f, RX + RW - 30.f, RY + 158.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Live stats
	const int32 OutW = FMath::RoundToInt(P.DW * P.S);
	const int32 OutH = FMath::RoundToInt(P.DH * P.S);
	struct FStat { const TCHAR* Label; FString Value; FLinearColor Col; };
	const FStat Stats[3] =
	{
		{ TEXT("FRAME RATE"), FFuelLoc::Tf(TEXT("%d FPS"), FMath::RoundToInt(SmoothedFPS)), HC::Paper },
		{ TEXT("FRAME TIME"), FFuelLoc::Tf(TEXT("%.1f MS"), SmoothedFrameMs), HC::Paper },
		{ TEXT("OUTPUT"), FString::Printf(TEXT("%d x %d"), OutW, OutH), Accent }
	};
	for (int32 i = 0; i < 3; ++i)
	{
		const float SX = RX + 32.f + i * 248.f;
		P.Text(FFuelLoc::T(Stats[i].Label), SX, RY + 176.f, 12.f, HC::Dim, 6);
		P.Text(Stats[i].Value, SX - 2.f, RY + 194.f, 34.f, Stats[i].Col, 4);
	}
	P.Line(RX + 30.f, RY + 262.f, RX + RW - 30.f, RY + 262.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Active render features (mirrors the 4 advanced rows: GI / reflections / VSM / TSR can each be switched OFF)
	P.Text(FFuelLoc::T(TEXT("ACTIVE RENDER FEATURES")), RX + 30.f, RY + 276.f, 12.f, HC::Dim, 6);
	static const TCHAR* VDScale[4] = { TEXT("0.4x"), TEXT("0.6x"), TEXT("0.8x"), TEXT("1.0x") };
	auto AdvName = [](int32 Q) -> FString
	{
		switch (FMath::Clamp(Q, 0, 3))
		{
		case 1: return FFuelLoc::T(TEXT("LOW"));
		case 2: return FFuelLoc::T(TEXT("HIGH"));
		case 3: return FFuelLoc::T(TEXT("EPIC"));
		default: return FFuelLoc::T(TEXT("OFF"));
		}
	};
	const int32 GIQ = FMath::Clamp(S->GIQuality, 0, 3);
	const int32 ReflQ = FMath::Clamp(S->ReflectionQuality, 0, 3);
	const int32 AAQ = FMath::Clamp(S->AntiAliasingQuality, 0, 3);
	const int32 VSM = S->VirtualShadows ? 1 : 0;
	const int32 ShadowQ = FMath::Clamp(S->ShadowQuality, 0, 3);
	struct FFeat { const TCHAR* Name; FString Value; bool bOn; };
	const FFeat Feats[10] =
	{
		{ TEXT("LUMEN GLOBAL ILLUMINATION"), AdvName(GIQ), GIQ > 0 },
		{ TEXT("LUMEN REFLECTIONS"), AdvName(ReflQ), ReflQ > 0 },
		{ TEXT("VIRTUAL SHADOW MAPS"), VSM ? FFuelLoc::T(TEXT("ON")) : FFuelLoc::T(TEXT("OFF")), VSM != 0 },
		{ TEXT("ANTI-ALIASING (TSR)"), AdvName(AAQ), AAQ > 0 },
		{ TEXT("TSR UPSCALING"), AAQ > 0 ? FFuelLoc::Tf(TEXT("%d%% SCREEN"), S->ResolutionScale) : FFuelLoc::T(TEXT("OFF")), AAQ > 0 },
		{ TEXT("VIEW DISTANCE SCALE"), FFuelGraphics::QualityName(S->ViewDistanceQuality) + TEXT("  ") + VDScale[FMath::Clamp(S->ViewDistanceQuality, 0, 3)], true },
		{ TEXT("POST PROCESSING"), FFuelGraphics::QualityName(S->PostProcessQuality), true },
		{ TEXT("VISUAL EFFECTS"), FFuelGraphics::QualityName(S->EffectsQuality), true },
		{ TEXT("MOTION BLUR"), FFuelGraphics::OnOffName(S->MotionBlur), S->MotionBlur != 0 },
		{ TEXT("TEXTURE CLARITY"), FFuelGraphics::RowValue(S, FFuelGraphics::RowTextureClarity), true }
	};
	for (int32 i = 0; i < 10; ++i)
	{
		const float ColX = RX + 32.f + (i % 2) * 372.f;
		const float RowY = RY + 304.f + (i / 2) * 37.f;
		const FLinearColor DotCol = Feats[i].bOn ? HC::Green : WithA(HC::Paper, 0.22f);
		P.Disc(ColX + 6.f, RowY + 10.f, 5.f, DotCol);
		if (Feats[i].bOn) P.Ring(ColX + 6.f, RowY + 10.f, 8.5f, WithA(DotCol, 0.45f), 1.3f, 18);
		P.Text(FFuelLoc::T(Feats[i].Name), ColX + 22.f, RowY + 2.f, 13.f, WithA(HC::Paper, 0.72f), 6);
		P.Text(Feats[i].Value, ColX + 352.f, RowY, 16.f, Feats[i].bOn ? HC::Paper : HC::Faint, 3, 2);
		P.Tile(ColX, RowY + 30.f, 352.f, 1.f, WithA(HC::Paper, 0.08f));
	}
	P.Line(RX + 30.f, RY + 499.f, RX + RW - 30.f, RY + 499.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Live console variables straight from the engine (proves the values are really in effect)
	P.Text(FFuelLoc::T(TEXT("ENGINE STATE  //  LIVE CONSOLE VARIABLES")), RX + 30.f, RY + 510.f, 12.f, HC::Dim, 6);
	auto CVarVal = [](const TCHAR* Name) -> FString
	{
		if (const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) return V->GetString();
		return FString(TEXT("-"));
	};
	const TCHAR* CVarNames[8] = {
		TEXT("r.Lumen.DiffuseIndirect.Allow"), TEXT("r.Lumen.Reflections.Allow"),
		TEXT("r.Shadow.Virtual.Enable"), TEXT("r.AntiAliasingMethod"),
		TEXT("r.TSR.History.ScreenPercentage"), TEXT("r.MotionBlurQuality"),
		TEXT("r.ShadowQuality"), TEXT("r.MipMapLODBias")
	};
	for (int32 i = 0; i < 8; ++i)
	{
		const float ColX = RX + 32.f + (i % 2) * 372.f;
		const float RowY = RY + 534.f + (i / 2) * 27.f;
		P.Text(CVarNames[i], ColX, RowY, 12.5f, HC::Faint, 6);
		P.Text(CVarVal(CVarNames[i]), ColX + 352.f, RowY - 1.f, 14.f, HC::Cyan, 6, 2);
	}
	P.Text(FFuelLoc::T(TEXT("F2 QUICK-CYCLES THE QUALITY PRESET FROM ANY SCREEN  //  ESC / B RETURNS")), RX + 32.f, RY + RH - 38.f, 12.f, HC::Faint, 6);

	// ------------------------------------------------ Legend ------------------------------------------------
	const float CY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 92.f, CY, { { TEXT("D-PAD U/D"), TEXT("NAVIGATE") }, { TEXT("D-PAD L/R"), TEXT("ADJUST") }, { TEXT("A"), TEXT("TOGGLE / RESET") }, { TEXT("B"), TEXT("SAVE & BACK") } });
	}
	else
	{
		DrawLegend(P, 92.f, CY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("ADJUST") }, { TEXT("D"), TEXT("ADJUST") }, { TEXT("ENTER"), TEXT("TOGGLE / RESET") }, { TEXT("ESC"), TEXT("SAVE & BACK") } });
	}
	P.Disc(P.DW - 96.f - P.TextW(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), 13.f, 6) - 14.f, CY + 13.f, 5.f, bUsingGamepad ? HC::Green : HC::Cyan);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), P.DW - 96.f, CY + 7.f, 13.f, WithA(HC::Paper, 0.65f), 6, 2);
}

void AFuelPlayerController::DrawMinimap(FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float Size, bool bFreeRide)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl || !GM->World) return;
	P.Panel(X, Y, Size, Size, WithA(HC::Ink, 0.76f), WithA(HC::Paper, 0.20f), 1.5f);
	const float Inset = 18.f;
	const float MX = X + Inset, MY = Y + Inset, MW = Size - Inset * 2.f, MH = Size - Inset * 2.f;
	const FTrackData& Tk = FFuelTracks::Get(GM->SelectedEvent);
	float MinX = 1e9f, MaxX = -1e9f, MinY = 1e9f, MaxY = -1e9f;
	for (int32 i = 0; i < Tk.Samples.Num(); i += 3)
	{
		MinX = FMath::Min(MinX, Tk.Samples[i].X); MaxX = FMath::Max(MaxX, Tk.Samples[i].X);
		MinY = FMath::Min(MinY, Tk.Samples[i].Y); MaxY = FMath::Max(MaxY, Tk.Samples[i].Y);
	}
	if (bFreeRide)
	{
		for (const FVector& C : GM->World->GetCachePositions())
		{
			MinX = FMath::Min(MinX, C.X - 2000.f); MaxX = FMath::Max(MaxX, C.X + 2000.f);
			MinY = FMath::Min(MinY, C.Y - 2000.f); MaxY = FMath::Max(MaxY, C.Y + 2000.f);
		}
	}
	const float SpanX = FMath::Max(1000.f, MaxX - MinX);
	const float SpanY = FMath::Max(1000.f, MaxY - MinY);
	const float Sc = FMath::Min(MW / SpanX, MH / SpanY);
	const float OX = MX + (MW - SpanX * Sc) * 0.5f;
	const float OY = MY + (MH - SpanY * Sc) * 0.5f;
	auto MP = [&](const FVector& P3) -> FVector2D
	{
		return FVector2D(OX + (P3.X - MinX) * Sc, OY + (MaxY - P3.Y) * Sc);
	};
	// crosshair grid
	P.Line(X + Size * 0.5f, MY, X + Size * 0.5f, MY + MH, WithA(HC::Paper, 0.05f), 1.f);
	P.Line(MX, Y + Size * 0.5f, MX + MW, Y + Size * 0.5f, WithA(HC::Paper, 0.05f), 1.f);

	// route
	const FLinearColor RouteCol = bFreeRide ? WithA(HC::Paper, 0.30f) : WithA(HC::Paper, 0.62f);
	const int32 Step = FMath::Max(2, Tk.Samples.Num() / 90);
	FVector2D Prev = MP(Tk.Samples[0]);
	for (int32 i = Step; i <= Tk.Samples.Num(); i += Step)
	{
		const int32 Idx = FMath::Min(i, Tk.Samples.Num() - 1);
		const FVector2D Cur = MP(Tk.Samples[Idx]);
		P.Line(Prev.X, Prev.Y, Cur.X, Cur.Y, RouteCol, bFreeRide ? 2.2f : 3.0f);
		Prev = Cur;
	}

	if (bFreeRide)
	{
		const TArray<FVector>& Caches = GM->World->GetCachePositions();
		const int32 Mask = GM->Save ? GM->Save->CollectedMask : 0;
		FVector Nearest; float ND = 0.f;
		GM->GetNearestCacheInfo(Nearest, ND);
		const float Pulse = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 4.5f);
		for (int32 i = 0; i < Caches.Num(); ++i)
		{
			const FVector2D Pt = MP(Caches[i]);
			if (Mask & (1 << i))
			{
				P.Disc(Pt.X, Pt.Y, 3.4f, WithA(HC::Green, 0.85f));
			}
			else
			{
				const bool bNear = (Caches[i] - Nearest).SizeSquared2D() < 100.f;
				P.Disc(Pt.X, Pt.Y, 5.0f, HC::Orange);
				P.Ring(Pt.X, Pt.Y, 8.f + Pulse * 3.5f, WithA(HC::Orange, 0.45f + 0.35f * (1.f - Pulse)), 1.6f, 16);
				if (bNear) P.Ring(Pt.X, Pt.Y, 13.f, WithA(HC::Cyan, 0.8f), 1.8f, 20);
			}
		}
	}
	else
	{
		const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
		const int32 N = FMath::Max(1, Def.ControlMeters.Num());
		const bool bOpenRoute = Def.bOpen && Def.GateControls.Num() > 0;
		const int32 NextC = bOpenRoute ? GM->GetNextControlForSeq(Pl->RaceSeq) : ((Pl->RaceSeq + 1) % N);
		const FVector2D CPt = MP(FFuelTracks::ControlPosCm(GM->SelectedEvent, NextC));
		const float Pulse = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 5.f);
		P.Ring(CPt.X, CPt.Y, 8.f + Pulse * 4.f, WithA(Def.Accent, 0.85f), 2.2f, 18);
		P.Disc(CPt.X, CPt.Y, 4.5f, HC::Paper);

		// AI dots
		const FLinearColor AICols[3] = { HC::Cyan, HC::Gold, HC::Red };
		for (int32 i = 0; i < GM->AIVehicles.Num() && i < 3; ++i)
		{
			if (!GM->AIVehicles[i]) continue;
			const FVector2D P2 = MP(GM->AIVehicles[i]->GetActorLocation());
			P.Disc(P2.X, P2.Y, 5.0f, AICols[i]);
		}
		// start marker
		const FVector2D S2 = MP(FFuelTracks::ControlPosCm(GM->SelectedEvent, 0));
		P.Tile(S2.X - 4.f, S2.Y - 4.f, 8.f, 8.f, HC::Paper);
		P.Tile(S2.X - 2.f, S2.Y - 2.f, 4.f, 4.f, HC::Ink);
	}

	// player marker
	const FVector2D PP = MP(Pl->GetActorLocation());
	const FVector Fwd3 = Pl->GetForward2D();
	const FVector2D Fwd2(Fwd3.X, Fwd3.Y);
	const FVector2D MapDir(Fwd2.X, -Fwd2.Y);
	const float PulseP = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 6.f);
	P.Disc(PP.X, PP.Y, 9.f + PulseP * 3.f, WithA(HC::Orange, 0.25f));
	P.Disc(PP.X, PP.Y, 6.5f, HC::Orange);
	P.Ring(PP.X, PP.Y, 7.5f, HC::Paper, 1.8f, 20);
	P.Line(PP.X, PP.Y, PP.X + MapDir.X * 19.f, PP.Y + MapDir.Y * 19.f, HC::Paper, 2.6f);

	P.Text(FFuelLoc::T(TEXT("N")), X + Size - 16.f, Y + 12.f, 13.f, HC::Dim, 6, 2);
	P.Tile(X + Size - 26.f, Y + 34.f, 2.f, 12.f, HC::Dim);
	P.Tile(X + Size - 30.f, Y + 34.f, 10.f, 2.f, HC::Dim);
}

void AFuelPlayerController::DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const float CX = P.DW - 196.f;
	const float CY = P.DH - 216.f;
	const float R = 142.f;
	const float Kmh = FMath::Clamp(FMath::Abs(Pl->GetSpeedKmh()), 0.f, 260.f);
	const float Frac = FMath::Clamp(Kmh / 240.f, 0.f, 1.f);
	const float A0 = FMath::DegreesToRadians(135.f);
	const float Sweep = FMath::DegreesToRadians(270.f);
	auto Ang = [&](float F) { return A0 + Sweep * F; };

	const bool bBoost = Pl->IsBoostingNow();
	if (bBoost) P.Disc(CX, CY, R + 46.f, WithA(HC::Cyan, 0.10f));
	P.Disc(CX, CY, R + 32.f, WithA(HC::Ink, 0.62f));
	P.Ring(CX, CY, R + 31.f, WithA(bBoost ? HC::Cyan : HC::Paper, bBoost ? 0.45f : 0.12f), 1.6f, 60, 0.f, PI * 2.f);
	P.Ring(CX, CY, R + 24.f, WithA(HC::Paper, 0.07f), 1.f, 60, 0.f, PI * 2.f);
	// red zone
	P.Ring(CX, CY, R, WithA(HC::Red, 0.45f), 7.f, 10, Ang(0.84f), Ang(1.f));
	// base arc + value arc
	const int32 Segs = 54;
	for (int32 i = 0; i < Segs; ++i)
	{
		const float F0 = (float)i / Segs, F1 = (float)(i + 1) / Segs;
		P.Line(CX + FMath::Cos(Ang(F0)) * R, CY + FMath::Sin(Ang(F0)) * R, CX + FMath::Cos(Ang(F1)) * R, CY + FMath::Sin(Ang(F1)) * R, WithA(HC::Paper, 0.14f), 7.f);
	}
	const int32 Lit = FMath::Clamp(FMath::CeilToInt(Frac * Segs), 0, Segs);
	const FLinearColor ValCol = Pl->IsBoostingNow() ? HC::Cyan : (Frac > 0.86f ? HC::Red : HC::Orange);
	for (int32 i = 0; i < Lit; ++i)
	{
		const float F0 = (float)i / Segs, F1 = (float)(i + 1) / Segs;
		P.Line(CX + FMath::Cos(Ang(F0)) * R, CY + FMath::Sin(Ang(F0)) * R, CX + FMath::Cos(Ang(F1)) * R, CY + FMath::Sin(Ang(F1)) * R, ValCol, 8.f);
	}
	// ticks and labels
	for (int32 V = 0; V <= 240; V += 10)
	{
		const float F = V / 240.f;
		const float A = Ang(F);
		const bool bMajor = (V % 20 == 0);
		const float R1 = R - (bMajor ? 11.f : 5.f);
		const float R2 = R + (bMajor ? 10.f : 5.f);
		P.Line(CX + FMath::Cos(A) * R1, CY + FMath::Sin(A) * R1, CX + FMath::Cos(A) * R2, CY + FMath::Sin(A) * R2, WithA(HC::Paper, bMajor ? 0.7f : 0.3f), bMajor ? 2.f : 1.2f);
		if (V % 40 == 0)
		{
			const float RL = R - 34.f;
			P.Text(FString::Printf(TEXT("%d"), V), CX + FMath::Cos(A) * RL, CY + FMath::Sin(A) * RL - 8.f, 13.f, HC::Dim, 6, 1, 0.f);
		}
	}
	// needle
	const float AN = Ang(Frac);
	P.Line(CX - FMath::Cos(AN) * 16.f, CY - FMath::Sin(AN) * 16.f, CX + FMath::Cos(AN) * (R - 20.f), CY + FMath::Sin(AN) * (R - 20.f), HC::Paper, 3.2f);
	P.Disc(CX, CY, 10.f, HC::Paper);
	P.Disc(CX, CY, 5.f, HC::Ink);

	// digital readout
	P.Text(FString::Printf(TEXT("%.0f"), Kmh), CX, CY - 88.f, 66.f, HC::Paper, 4, 1, 2.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("KM/H")), CX, CY + 24.f, 14.f, HC::Dim, 6, 1, 0.f);
	P.Text(Pl->SurfaceName, CX, CY + 46.f, 12.f, WithA(HC::Paper, 0.62f), 6, 1, 0.f);

	// nitro bar
	const float BX = CX - 128.f, BY = CY + 76.f, BW = 256.f, BH = 12.f;
	P.Tile(BX, BY, BW, BH, WithA(HC::Ink, 0.75f));
	P.Line(BX, BY, BX + BW, BY, WithA(HC::Paper, 0.18f), 1.f);
	P.Line(BX, BY + BH, BX + BW, BY + BH, WithA(HC::Paper, 0.18f), 1.f);
	const float BF = Pl->GetBoostFraction();
	P.Tile(BX + 1.f, BY + 1.f, (BW - 2.f) * BF, BH - 2.f, BF > 0.25f ? HC::Cyan : HC::Red);
	P.Text(FFuelLoc::T(TEXT("NITRO")), BX, BY + 18.f, 13.f, HC::Dim, 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(BF * 100.f)), BX + BW, BY + 18.f, 13.f, HC::Paper, 6, 2, 0.f);

	// P1: optional live FPS / frame-time readout + body-damage bar.
	const bool bShowFps = GM->Save && GM->Save->ShowFPS;
	if (bShowFps)
	{
		P.Text(FString::Printf(TEXT("%.0f FPS   %.1f MS"), SmoothedFPS, SmoothedFrameMs), BX, BY + 40.f, 13.f, WithA(HC::Paper, 0.60f), 6, 0, 0.f);
	}
	const float Dmg = Pl->GetDamage();
	if (Dmg > 0.01f)
	{
		const float DYb = BY + (bShowFps ? 62.f : 40.f);
		P.Tile(BX, DYb, BW, 9.f, WithA(HC::Ink, 0.75f));
		P.Tile(BX + 1.f, DYb + 1.f, (BW - 2.f) * Dmg, 7.f, Dmg > 0.6f ? HC::Red : HC::Orange);
		P.Text(FFuelLoc::Tf(TEXT("DAMAGE %d%%"), FMath::RoundToInt(Dmg * 100.f)), BX + BW, DYb + 12.f, 12.f, WithA(HC::Paper, 0.65f), 6, 2, 0.f);
	}
}

void AFuelPlayerController::DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const float CX = P.DW * 0.5f, CY = P.DH * 0.47f;
	const float Frac = FMath::Clamp(GM->CountdownTime / 3.9f, 0.f, 1.f);
	const float CellFrac = FMath::Clamp(GM->CountdownTime - FMath::FloorToFloat(GM->CountdownTime), 0.f, 1.f);
	const int32 Digit = FMath::Clamp(GM->CountdownInt, 1, 3);

	P.Disc(CX, CY, 196.f, WithA(HC::Ink, 0.60f));
	P.Ring(CX, CY, 174.f, WithA(HC::Paper, 0.14f), 10.f, 72);
	const float StartA = -PI * 0.5f;
	P.Ring(CX, CY, 174.f, Def.Accent, 10.f, 64, StartA, StartA + Frac * PI * 2.f);
	P.Ring(CX, CY, 150.f, WithA(HC::Paper, 0.10f), 1.5f, 64);

	const float Pop = 1.f + 0.10f * CellFrac;
	P.Text(FString::Printf(TEXT("%d"), Digit), CX, CY - 112.f * Pop, 190.f * Pop, HC::Paper, 4, 1, 4.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("GET READY")), CX, CY - 232.f, 18.f, HC::Dim, 6, 1);
	P.Text(FFuelLoc::T(Def.Name), CX, CY + 212.f, 34.f, Def.Accent, 4, 1);
	if (Def.bOpen)
	{
		P.Text(FFuelLoc::Tf(TEXT("%s  //  %d STAGES  //  %d AI RIVALS"), *FFuelLoc::T(Def.Subtitle), Def.GateControls.Num(), 3), CX, CY + 256.f, 16.f, HC::Dim, 6, 1);
	}
	else if (FFuelLoc::IsZh())
	{
		P.Text(FFuelLoc::Tf(TEXT("%s  //  %d 圈  //  %d 名 AI 对手"), *FFuelLoc::T(Def.Subtitle), Def.Laps, 3), CX, CY + 256.f, 16.f, HC::Dim, 6, 1);
	}
	else
	{
		P.Text(FString::Printf(TEXT("%s  //  %d LAPS  //  %d AI RIVALS"), *Def.Subtitle, Def.Laps, 3), CX, CY + 256.f, 16.f, HC::Dim, 6, 1);
	}
}

void AFuelPlayerController::DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (GM->BannerTime <= 0.f || GM->BannerDuration <= 0.f) return;
	const float T = GM->BannerDuration - GM->BannerTime;
	const float A = FMath::Clamp(FMath::Min(T * 5.f, GM->BannerTime * 5.f), 0.f, 1.f);
	if (A <= 0.01f) return;
	const float TW = P.TextW(GM->BannerTitle, 38.f, 4);
	const float SW = GM->BannerSub.IsEmpty() ? 0.f : P.TextW(GM->BannerSub, 16.f, 1);
	const float W = FMath::Max(460.f, FMath::Max(TW, SW) + 150.f);
	const float H = GM->BannerSub.IsEmpty() ? 74.f : 106.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = 126.f + (1.f - A) * 12.f;

	P.Tile(X, Y, W, H, WithA(HC::Ink, 0.80f * A));
	P.Tile(X, Y, W, 3.f, WithA(GM->BannerColor, A));
	P.Tile(X, Y + H - 1.f, W, 1.f, WithA(HC::Paper, 0.16f * A));
	P.Tile(X, Y, 4.f, H, WithA(GM->BannerColor, A));
	P.Tile(X + W - 4.f, Y, 4.f, H, WithA(GM->BannerColor, A));
	const FLinearColor TitleCol = LerpC(GM->BannerColor, FLinearColor::White, 0.30f);
	P.Text(GM->BannerTitle, P.DW * 0.5f, Y + 14.f, 38.f, WithA(TitleCol, A), 4, 1, 2.f, 0.5f);
	if (!GM->BannerSub.IsEmpty())
	{
		P.Text(GM->BannerSub, P.DW * 0.5f, Y + 68.f, 16.f, WithA(HC::Paper, 0.9f * A), 1, 1, 1.f, 0.4f);
	}
}

void AFuelPlayerController::DrawRaceHud(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const bool bCountdown = (GM->Flow == EFuelFlow::Countdown);
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());
	const FLinearColor Accent = Def.Accent;

	// checkpoint flash frame
	if (Pl->CheckpointFlash > 0.01f && GM->Flow == EFuelFlow::Racing)
	{
		const float FA = Pl->CheckpointFlash * 0.45f;
		P.Tile(0.f, 0.f, P.DW, 5.f, WithA(Accent, FA));
		P.Tile(0.f, P.DH - 5.f, P.DW, 5.f, WithA(Accent, FA));
		P.Tile(0.f, 0.f, 5.f, P.DH, WithA(Accent, FA));
		P.Tile(P.DW - 5.f, 0.f, 5.f, P.DH, WithA(Accent, FA));
	}

	// P2: slim progress rail across the top edge (stage/sector progress, diamond markers at each checkpoint)
	{
		const int32 Stages = FMath::Max(1, Def.GateControls.Num());
		const float RFrac = bCountdown ? 0.f : FMath::Clamp((float)Pl->RaceSeq / (float)Stages, 0.f, 1.f);
		const float RY = 14.f, RX0 = 48.f, RX1 = P.DW - 48.f;
		P.Tile(RX0, RY, RX1 - RX0, 3.f, WithA(HC::Paper, 0.14f));
		P.Tile(RX0, RY, (RX1 - RX0) * RFrac, 3.f, Accent);
		for (int32 Sg = 0; Sg <= Stages; ++Sg)
		{
			const float SXp = RX0 + (RX1 - RX0) * ((float)Sg / (float)Stages);
			const bool bDone = (Sg <= Pl->RaceSeq && !bCountdown);
			P.Disc(SXp, RY + 1.5f, bDone ? 5.f : 3.5f, bDone ? Accent : WithA(HC::Paper, 0.45f), 10);
		}
	}
	// Top-left position / lap
	P.Tile(42.f, 46.f, 4.f, 84.f, Accent);
	P.Text(FFuelLoc::Tf(TEXT("EVENT 0%d // %s"), GM->SelectedEvent + 1, *FFuelLoc::T(Def.Name)), 54.f, 34.f, 14.f, Accent, 6);
	const int32 Place = bCountdown ? 3 : GM->GetPlayerPlace();
	const FString PlaceStr = FString::Printf(TEXT("P%d"), Place);
	P.Text(PlaceStr, 50.f, 48.f, 68.f, HC::Paper, 4, 0, 2.5f, 0.55f);
	P.Text(TEXT("/ 4"), 50.f + P.TextW(PlaceStr, 68.f, 4) + 6.f, 86.f, 24.f, HC::Dim, 2);

	const float LX = 246.f;
	const bool bOpenRace = Def.bOpen && Def.GateControls.Num() > 0;
	if (bOpenRace)
	{
		const int32 StageN = Def.GateControls.Num();
		const int32 StageNow = FMath::Clamp(Pl->RaceSeq + 1, 1, StageN);
		P.Text(FFuelLoc::Tf(TEXT("STAGE  %d / %d"), StageNow, StageN), LX, 56.f, 13.f, HC::Dim, 6);
		const FString StageStr = FFuelText::StageName(StageNow - 1);
		P.Text(StageStr, LX, 74.f, 26.f, HC::Paper, 4);
		// Keep the ELAPSED clock clear of the stage label whatever its length (SS10 is the longest).
		const float ClockX = LX + FMath::Max3(330.f, P.TextW(StageStr, 26.f, 4) + 34.f, StageStr.Len() * 13.8f + 34.f);
		P.Text(FFuelLoc::T(TEXT("ELAPSED")), ClockX, 56.f, 13.f, HC::Dim, 6);
		P.Text(FFuelText::FormatTime(GM->RaceTime), ClockX, 78.f, 26.f, HC::Paper, 2);
		P.Text(FFuelLoc::Tf(TEXT("CHECKPOINT  %d / %d  ·  %s"), FMath::Min(Pl->RaceSeq, StageN), StageN, *Pl->SurfaceName), 54.f, 136.f, 14.f, HC::Dim, 6);
	}
	else
	{
		P.Text(FFuelLoc::T(TEXT("LAP")), LX, 56.f, 13.f, HC::Dim, 6);
		P.Text(FString::Printf(TEXT("%d / %d"), FMath::Min(Pl->RaceLap + 1, Def.Laps), Def.Laps), LX, 74.f, 34.f, HC::Paper, 4);
		P.Text(FFuelLoc::T(TEXT("LAP TIME")), LX + 132.f, 56.f, 13.f, HC::Dim, 6);
		P.Text(FFuelText::FormatTime(GM->RaceTime), LX + 132.f, 78.f, 26.f, HC::Paper, 2);
		P.Text(FFuelLoc::Tf(TEXT("CHECKPOINT  %d / %d"), FMath::Min(Pl->RaceSeq, N - 1), FMath::Max(1, N - 1)), 54.f, 136.f, 14.f, HC::Dim, 6);
	}

	// Top-centre timer
	P.Text(FFuelText::FormatTime(GM->RaceTime), P.DW * 0.5f, 26.f, 48.f, HC::Paper, 4, 1, 2.5f, 0.6f);
	const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(GM->SelectedEvent)) ? GM->Save->BestTimes[GM->SelectedEvent] : -1.f;
	P.Text(FFuelLoc::Tf(TEXT("BEST %s   //   GOLD %s"), Best > 0.f ? *FFuelText::FormatTime(Best) : TEXT("--:--.--"), *FFuelText::FormatTime(Def.ParGold)), P.DW * 0.5f, 86.f, 14.f, HC::Dim, 6, 1);

	// Weather chip top-right
	DrawWeatherChip(P, GM, P.DW - 330.f, 32.f, 280.f, 66.f, Accent);

	// Left-bottom minimap
	DrawMinimap(P, GM, 48.f, P.DH - 320.f, 272.f, false);
	// Right-bottom speedometer
	DrawSpeedo(P, GM);

	// Bottom hints (prompt set follows the active device: keyboard keycaps or Xbox glyphs)
	if (bUsingGamepad)
	{
		P.Text(FFuelLoc::T(TEXT("RT THROTTLE  ·  LT BRAKE  ·  LS STEER  ·  A DRIFT  ·  X NITRO  ·  Y CAMERA  ·  B RECOVER  ·  START PAUSE")), P.DW * 0.5f, P.DH - 34.f, 13.f, WithA(HC::Paper, 0.60f), 6, 1, 1.f, 0.5f);
	}
	else
	{
		P.Text(FFuelLoc::T(TEXT("W/S THROTTLE  ·  A/D STEER  ·  SPACE DRIFT  ·  SHIFT NITRO  ·  C CAMERA  ·  R RECOVER  ·  ESC PAUSE")), P.DW * 0.5f, P.DH - 34.f, 13.f, WithA(HC::Paper, 0.60f), 6, 1, 1.f, 0.5f);
	}

	// Air time
	if (Pl->AirTime > 0.28f && GM->Flow == EFuelFlow::Racing)
	{
		P.Text(FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime), 54.f, 162.f, 20.f, HC::Cyan, 3);
	}
	else if (Pl->SlipAmount > 0.55f && GM->Flow == EFuelFlow::Racing)
	{
		P.Text(FFuelLoc::T(TEXT("DRIFTING")), 54.f, 162.f, 18.f, HC::Gold, 6);
	}

	// Wrong way
	if (!bCountdown && Pl->bWrongWay && GM->WrongWayTime > 0.35f && GM->Flow == EFuelFlow::Racing)
	{
		const float Blink = 0.55f + 0.45f * FMath::Abs(FMath::Sin((float)FPlatformTime::Seconds() * 8.f));
		P.Panel(P.DW * 0.5f - 300.f, 250.f, 600.f, 124.f, WithA(HC::Ink, 0.78f), WithA(HC::Red, 0.85f * Blink), 2.f, 6.f, WithA(HC::Red, Blink));
		P.Text(FFuelLoc::T(TEXT("WRONG WAY")), P.DW * 0.5f, 266.f, 62.f, WithA(HC::Red, 0.75f + 0.25f * Blink), 4, 1);
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("TURN AROUND  //  PRESS B TO RECOVER") : TEXT("TURN AROUND  //  PRESS R TO RECOVER")), P.DW * 0.5f, 338.f, 17.f, HC::Paper, 6, 1);
	}
}

void AFuelPlayerController::DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl || !GM->World) return;
	const EFuelWeather Wx = GM->World->GetWeather();
	const FLinearColor Accent = (Wx == EFuelWeather::Thunder || Wx == EFuelWeather::Blizzard) ? HC::Cyan : HC::Orange;

	// Top-left
	P.Text(FFuelLoc::T(TEXT("FREE RIDE // PRIME RIDGE")), 54.f, 34.f, 14.f, HC::Orange, 6);
	P.Text(FFuelLoc::T(TEXT("OPEN WORLD")), 50.f, 48.f, 58.f, HC::Paper, 4, 0, 2.5f, 0.55f);
	P.Text(FString::Printf(TEXT("%s  //  %s"), *Pl->CurrentZone, *FFuelText::WeatherName(Wx)), 54.f, 122.f, 19.f, HC::Dim, 2);

	// Cache tracker panel
	const float CX = 54.f, CY = 162.f, CW = 392.f, CH = 120.f;
	P.Panel(CX, CY, CW, CH, WithA(HC::Ink, 0.72f), WithA(HC::Paper, 0.16f), 1.4f, 4.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("FUEL CACHES")), CX + 20.f, CY + 14.f, 13.f, HC::Dim, 6);
	P.Text(FString::Printf(TEXT("%d / 12"), GM->FreeRideCaches), CX + CW - 18.f, CY + 8.f, 26.f, HC::Paper, 4, 2);
	const int32 CacheMask = GM->Save ? GM->Save->CollectedMask : 0;
	for (int32 i = 0; i < 12; ++i)
	{
		const float PipX = CX + 20.f + i * 29.f;
		P.Tile(PipX, CY + 52.f, 22.f, 9.f, (CacheMask & (1 << i)) ? HC::Orange : WithA(HC::Paper, 0.16f));
	}
	FVector Nearest; float NDist = 0.f;
	if (GM->GetNearestCacheInfo(Nearest, NDist))
	{
		P.Text(FFuelLoc::Tf(TEXT("NEAREST CACHE  %d m"), FMath::RoundToInt(NDist)), CX + 20.f, CY + 80.f, 15.f, HC::Cyan, 6);
	}
	else
	{
		P.Text(FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE")), CX + 20.f, CY + 80.f, 15.f, HC::Green, 6);
	}

	// P1: 90 s free-ride sprint panel (T / pad X starts it, best count is saved in the profile).
	if (GM->bSprintActive)
	{
		const float SY = CY + CH + 12.f;
		P.Panel(CX, SY, CW, 56.f, WithA(HC::Ink, 0.80f), HC::Orange, 1.6f, 4.f, HC::Orange);
		P.Text(FFuelLoc::T(TEXT("90s SPRINT")), CX + 18.f, SY + 9.f, 13.f, HC::Orange, 6);
		P.Text(FFuelLoc::Tf(TEXT("%.0f s   //   %d CACHES   //   BEST %d"), FMath::Max(0.f, GM->SprintTimeLeft), FMath::Max(0, GM->FreeRideCaches - GM->SprintStartCaches), GM->Save ? GM->Save->FreeRideSprintBest : 0), CX + 18.f, SY + 28.f, 17.f, HC::Paper, 2);
	}
	else
	{
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("X  START 90s SPRINT") : TEXT("T  START 90s SPRINT")), CX + 20.f, CY + CH + 10.f, 14.f, WithA(HC::Paper, 0.62f), 6);
	}
	DrawWeatherChip(P, GM, P.DW - 330.f, 32.f, 280.f, 66.f, Accent, FFuelLoc::T(bUsingGamepad ? TEXT("VIEW / RB  CYCLE WEATHER") : TEXT("V  CYCLE WEATHER")));

	DrawMinimap(P, GM, 48.f, P.DH - 320.f, 272.f, true);
	DrawSpeedo(P, GM);

	if (bUsingGamepad)
	{
		P.Text(FFuelLoc::T(TEXT("RT THROTTLE  ·  LT BRAKE  ·  LS STEER  ·  A DRIFT  ·  X NITRO  ·  Y CAMERA  ·  VIEW WEATHER  ·  B RECOVER  ·  START MENU")), P.DW * 0.5f, P.DH - 34.f, 13.f, WithA(HC::Paper, 0.60f), 6, 1, 1.f, 0.5f);
	}
	else
	{
		P.Text(FFuelLoc::T(TEXT("W/S THROTTLE  ·  A/D STEER  ·  SPACE DRIFT  ·  SHIFT NITRO  ·  C CAMERA  ·  V WEATHER  ·  R RECOVER  ·  ESC MENU")), P.DW * 0.5f, P.DH - 34.f, 13.f, WithA(HC::Paper, 0.60f), 6, 1, 1.f, 0.5f);
	}

	if (Pl->AirTime > 0.28f)
	{
		P.Text(FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime), 54.f, 300.f, 20.f, HC::Cyan, 3);
	}
}

void AFuelPlayerController::DrawPause(FFuelHudPainter& P, AFuelGameMode* GM)
{
	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.68f));
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const float W = 680.f, H = 640.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = P.DH * 0.5f - H * 0.5f;
	P.Panel(X, Y, W, H, WithA(HC::Ink, 0.92f), WithA(HC::Paper, 0.2f), 1.6f, 0.f);
	P.Tile(X, Y, W, 4.f, Def.Accent);
	P.Text(FFuelLoc::T(TEXT("PAUSED")), P.DW * 0.5f, Y + 30.f, 76.f, HC::Paper, 4, 1);
	P.Text(FFuelLoc::Tf(TEXT("%s  //  %s  //  STAGE %d / %d"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), FMath::Clamp(GM->Player ? GM->Player->RaceSeq : 0, 0, Def.GateControls.Num()), Def.GateControls.Num()), P.DW * 0.5f, Y + 128.f, 18.f, Def.Accent, 2, 1);
	P.Text(FFuelLoc::Tf(TEXT("RACE TIME  %s   //   POSITION  P%d"), *FFuelText::FormatTime(GM->RaceTime), GM->GetPlayerPlace()), P.DW * 0.5f, Y + 160.f, 14.f, HC::Dim, 6, 1);
	P.Line(X + 70.f, Y + 200.f, X + W - 70.f, Y + 200.f, WithA(HC::Paper, 0.14f), 1.2f);

	for (int32 i = 0; i < 4; ++i)
	{
		const float RY = Y + 228.f + i * 68.f;
		const bool bSel = (GM->PauseIndex == i);
		if (bSel)
		{
			P.Tile(X + 64.f, RY - 8.f, W - 128.f, 56.f, WithA(HC::Paper, 0.085f));
			P.Tile(X + 64.f, RY - 8.f, 5.f, 56.f, Def.Accent);
		}
		P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 92.f, RY + 8.f, 16.f, bSel ? Def.Accent : HC::Faint, 6);
		P.Text(GM->GetPauseLabel(i), X + 136.f, RY, 30.f, bSel ? HC::Paper : HC::Dim, bSel ? 3 : 2);
		if (bSel) P.Text(TEXT(">>"), X + W - 92.f, RY + 4.f, 24.f, Def.Accent, 3, 2);
	}
	const float BY = Y + H - 76.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, X + 96.f, BY, { { TEXT("D-PAD"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("START"), TEXT("RESUME") } });
	}
	else
	{
		DrawLegend(P, X + 96.f, BY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("RESUME") } });
	}
}

void AFuelPlayerController::DrawResults(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const FLinearColor Accent = Def.Accent;

	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.70f));
	const float PW = 1600.f, PH = 980.f;
	const float PX = P.DW * 0.5f - PW * 0.5f, PY = P.DH * 0.5f - PH * 0.5f;
	P.Panel(PX, PY, PW, PH, WithA(HC::Ink, 0.90f), WithA(HC::Paper, 0.2f), 1.6f, 0.f);
	P.Tile(PX, PY, PW, 5.f, Accent);

	P.Text(FFuelLoc::T(TEXT("EVENT COMPLETE")), P.DW * 0.5f, PY + 24.f, 62.f, HC::Paper, 4, 1);
	FString ResultSub;
	if (Def.bOpen) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d STAGES"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.GateControls.Num());
	else if (FFuelLoc::IsZh()) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d 圈"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.Laps);
	else ResultSub = FString::Printf(TEXT("%s  //  %s  //  %d LAP%s"), *Def.Name, *Def.WeatherName, Def.Laps, Def.Laps > 1 ? TEXT("S") : TEXT(""));
	P.Text(ResultSub, P.DW * 0.5f, PY + 96.f, 22.f, Accent, 2, 1);
	P.Line(PX + 56.f, PY + 138.f, PX + PW - 56.f, PY + 138.f, WithA(HC::Paper, 0.14f), 1.2f);

	// ----- left column -----
	const float LX = PX + 56.f, LW = 680.f;
	P.Text(FFuelLoc::T(TEXT("FINISH TIME")), LX, PY + 156.f, 13.f, HC::Dim, 6);
	P.Text(FFuelText::FormatTime(GM->LastResultTime), LX - 4.f, PY + 170.f, 96.f, HC::Paper, 4, 0, 3.f, 0.55f);

	const FLinearColor MC = MedalColor(GM->LastResultMedal);
	P.Panel(LX, PY + 296.f, LW, 58.f, WithA(MC, 0.15f), WithA(MC, 0.55f), 1.5f, 6.f, MC);
	P.Disc(LX + 36.f, PY + 325.f, 11.f, MC);
	P.Text(MedalName(GM->LastResultMedal), LX + 62.f, PY + 307.f, 29.f, MC, 4);
	if (GM->bLastNewBest)
	{
		P.Text(FFuelLoc::T(TEXT("NEW PERSONAL BEST")), LX + LW - 20.f, PY + 313.f, 15.f, HC::Cyan, 6, 2);
	}
	const float PrevBest = GM->LastResultPrevBest;
	P.Text(PrevBest > 0.f ? FFuelLoc::Tf(TEXT("PREVIOUS BEST  %s"), *FFuelText::FormatTime(PrevBest)) : FFuelLoc::T(TEXT("FIRST RECORDED RUN ON THIS ROUTE")), LX + 2.f, PY + 366.f, 14.f, HC::Dim, 6);

	// position + medal thresholds side by side
	P.Text(FFuelLoc::T(TEXT("POSITION")), LX, PY + 410.f, 12.f, HC::Dim, 6);
	P.Text(FString::Printf(TEXT("P%d / %d"), GM->LastResultPlace, 4), LX - 2.f, PY + 426.f, 48.f, Accent, 4);
	P.Text(FFuelLoc::T(TEXT("CHEQUERED FLAG")), LX + 2.f, PY + 482.f, 12.f, HC::Dim, 6);

	const float TX = LX + 270.f, TW = 410.f;
	const float Pars[3] = { Def.ParGold, Def.ParSilver, Def.ParBronze };
	for (int32 m = 0; m < 3; ++m)
	{
		const int32 Level = 3 - m;
		const FLinearColor Col = MedalColor(Level);
		const bool bGot = GM->LastResultTime <= Pars[m];
		const float RY = PY + 410.f + m * 50.f;
		if (bGot) P.Tile(TX, RY, TW, 42.f, WithA(Col, 0.10f));
		P.Disc(TX + 18.f, RY + 21.f, 9.f, bGot ? Col : WithA(HC::Paper, 0.12f));
		P.Text(FFuelLoc::T(Level == 3 ? TEXT("GOLD") : (Level == 2 ? TEXT("SILVER") : TEXT("BRONZE"))), TX + 40.f, RY + 9.f, 20.f, bGot ? Col : HC::Dim, 3);
		P.Text(FFuelText::FormatTime(Pars[m]), TX + 188.f, RY + 9.f, 20.f, bGot ? HC::Paper : HC::Dim, 2);
		P.Text(FFuelLoc::T(bGot ? TEXT("EARNED") : TEXT("TARGET")), TX + TW - 8.f, RY + 13.f, 12.f, bGot ? Col : HC::Faint, 6, 2);
	}

	// Prize panel
	const float PY2 = PY + 764.f, PH2 = 144.f;
	P.Panel(LX, PY2, LW, PH2, WithA(HC::Orange, 0.13f), WithA(HC::Orange, 0.45f), 1.5f, 6.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("PURSE AWARDED")), LX + 28.f, PY2 + 16.f, 13.f, HC::Dim, 6);
	P.Text(FFuelLoc::Tf(TEXT("+%s CREDITS"), *FormatInt(FMath::RoundToInt(GM->LastResultReward))), LX + 26.f, PY2 + 34.f, 46.f, HC::Paper, 4);
	P.Text(FFuelLoc::Tf(TEXT("CREDIT BALANCE  %s"), GM->Save ? *FormatInt(GM->Save->Credits) : TEXT("0")), LX + 30.f, PY2 + 102.f, 14.f, HC::Dim, 6);

	// ----- right column: standings -----
	const float RX = PX + 800.f, RW = PW - 800.f - 56.f;
	P.Text(FFuelLoc::T(TEXT("STANDINGS")), RX, PY + 156.f, 14.f, HC::Dim, 6);
	P.Text(FFuelLoc::T(TEXT("FINAL CLASSIFICATION")), RX + RW, PY + 156.f, 12.f, HC::Faint, 6, 2);
	const float HY = PY + 194.f;
	P.Text(FFuelLoc::T(TEXT("POS")), RX + 14.f, HY, 12.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("DRIVER")), RX + 84.f, HY, 12.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("VEHICLE")), RX + 398.f, HY, 12.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("TIME")), RX + RW - 12.f, HY, 12.f, HC::Faint, 6, 2);
	P.Line(RX, HY + 26.f, RX + RW, HY + 26.f, WithA(HC::Paper, 0.16f), 1.2f);

	for (int32 i = 0; i < GM->ResultNames.Num() && i < 4; ++i)
	{
		const float RY = HY + 38.f + i * 70.f;
		const bool bMe = GM->ResultIsPlayer.IsValidIndex(i) && GM->ResultIsPlayer[i] != 0;
		const float PositionPulse = bMe ? 1.f : 0.f;
		if (bMe)
		{
			P.Tile(RX, RY, RW, 62.f, WithA(Accent, 0.17f));
			P.Tile(RX, RY, 5.f, 62.f, Accent);
		}
		else
		{
			P.Tile(RX, RY, RW, 62.f, WithA(HC::Paper, 0.035f));
		}
		const FLinearColor PosCol = i == 0 ? HC::Gold : (i == 1 ? HC::Silver : (i == 2 ? HC::Bronze : HC::Dim));
		P.Text(FString::Printf(TEXT("P%d"), i + 1), RX + 16.f, RY + 14.f, 28.f, PosCol, 4);
		const FString Driver = FFuelLoc::T(GM->ResultNames[i]);
		P.Text(Driver, RX + 86.f, RY + 17.f, 24.f, bMe ? HC::Paper : WithA(HC::Paper, 0.82f), bMe ? 4 : 3);
		const int32 VT = GM->ResultVehicles.IsValidIndex(i) ? FMath::Clamp(GM->ResultVehicles[i], 0, FFuelVehicles::Count() - 1) : 0;
		P.Text(FFuelLoc::T(FFuelVehicles::Get(VT).Name), RX + 398.f, RY + 21.f, 16.f, HC::Dim, 2);
		const bool bFin = GM->ResultFinished.IsValidIndex(i) && GM->ResultFinished[i];
		if (bFin && GM->ResultTimes.IsValidIndex(i))
		{
			P.Text(FFuelText::FormatTime(GM->ResultTimes[i]), RX + RW - 16.f, RY + 18.f, 23.f, HC::Paper, 3, 2);
		}
		else
		{
			P.Text(FFuelLoc::T(TEXT("ON TRACK")), RX + RW - 16.f, RY + 22.f, 15.f, HC::Faint, 6, 2);
		}
	}

	// Telemetry panel
	const float TY2 = PY + 552.f, TH2 = 260.f;
	P.Panel(RX, TY2, RW, TH2, WithA(HC::Paper, 0.045f), WithA(HC::Paper, 0.13f), 1.2f);
	P.Text(FFuelLoc::T(TEXT("RUN TELEMETRY")), RX + 22.f, TY2 + 16.f, 13.f, HC::Dim, 6);
	P.Line(RX + 22.f, TY2 + 42.f, RX + RW - 22.f, TY2 + 42.f, WithA(HC::Paper, 0.10f), 1.f);
	struct FTel { FString Label; FString Value; };
	const FTel Tel[6] =
	{
		{ FFuelLoc::T(TEXT("CHECKPOINTS PASSED")), FString::Printf(TEXT("%d"), Pl->CheckpointCount) },
		{ FFuelLoc::T(TEXT("RESETS USED")), FString::Printf(TEXT("%d"), Pl->Resets) },
		{ FFuelLoc::T(TEXT("VEHICLE")), FFuelLoc::T(FFuelVehicles::Get(Pl->GetVehicleType()).Name) },
		{ FFuelLoc::T(TEXT("WEATHER")), FFuelLoc::T(Def.WeatherName) },
		{ FFuelLoc::T(TEXT("BEST LAP")), Pl->BestLap > 0.f ? FFuelText::FormatTime(Pl->BestLap) : FString(TEXT("--:--.--")) },
		{ FFuelLoc::T(TEXT("SURFACE AT FINISH")), Pl->SurfaceName }
	};
	for (int32 i = 0; i < 6; ++i)
	{
		const int32 Col = i % 2, Row = i / 2;
		const float CX = RX + 22.f + Col * 356.f;
		const float CY = TY2 + 58.f + Row * 62.f;
		P.Text(Tel[i].Label, CX, CY, 12.f, HC::Dim, 6);
		P.Text(Tel[i].Value, CX, CY + 18.f, 23.f, HC::Paper, 3);
	}

	// Footer prompt
	const float BY = PY + PH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, PX + 56.f, BY, { { TEXT("A"), TEXT("BACK TO EVENTS") }, { TEXT("B"), TEXT("MAIN MENU") } }, true);
	}
	else
	{
		DrawLegend(P, PX + 56.f, BY, { { TEXT("ENTER"), TEXT("BACK TO EVENTS") }, { TEXT("ESC"), TEXT("MAIN MENU") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("PROFILE SAVED")), PX + PW - 56.f, BY + 7.f, 12.f, HC::Green, 6, 2);
}