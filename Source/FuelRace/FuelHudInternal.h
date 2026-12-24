#pragma once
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

inline FLinearColor WithA(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * A); }

inline FLinearColor LerpC(const FLinearColor& A, const FLinearColor& B, float T) { return FMath::Lerp(A, B, T); }



// P15: wide letter-spacing for short caps labels ("ELAPSED" -> "E L A S P E D"-style tracking; CJK gets thin air too).
inline FString Tracked(const FString& Str)
{
	FString Out;
	Out.Reserve(Str.Len() * 2);
	for (int32 i = 0; i < Str.Len(); ++i)
	{
		if (i > 0) Out.AppendChar(TEXT(' '));
		Out.AppendChar(Str[i]);
	}
	return Out;
}

inline FString FormatInt(int32 Value)
{
	FString S = FString::FromInt(FMath::Abs(Value));
	for (int32 i = S.Len() - 3; i > 0; i -= 3) S.InsertAt(i, TEXT(","));
	if (Value < 0) S = TEXT("-") + S;
	return S;
}

inline FLinearColor MedalColor(int32 M)
{
	if (M >= 3) return HC::Gold;
	if (M == 2) return HC::Silver;
	if (M == 1) return HC::Bronze;
	return WithA(HC::Paper, 0.25f);
}

inline FString MedalName(int32 M)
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

	// P15: every menu / HUD card goes through here, so upgrading Panel to a rounded glass card re-skins the
	// whole menu flow (title, events, locations, garage, options) in one place.
	void Panel(float x, float y, float w, float h, const FLinearColor& Fill, const FLinearColor& Border, float BorderPx = 1.5f, float LeftBar = 0.f, const FLinearColor& LeftCol = FLinearColor::Transparent) const
	{
		if (w <= 0.f || h <= 0.f || Fill.A <= 0.001f) return;
		const float R = FMath::Min(16.f, FMath::Min(w, h) * 0.30f);
		// vertical sheen: slightly lifted top, deeper bottom
		const FLinearColor Top = FLinearColor(Fill.R * 1.22f + 0.012f, Fill.G * 1.22f + 0.014f, Fill.B * 1.22f + 0.018f, Fill.A);
		const FLinearColor Bot = FLinearColor(Fill.R * 0.78f, Fill.G * 0.78f, Fill.B * 0.82f, Fill.A);
		SoftShadow(x, y, w, h, R, 14.f, 0.34f);
		RoundFill(x, y, w, h, R, Top, Bot, true);
		if (LeftBar > 0.f && LeftCol.A > 0.001f)
		{
			const float BW = FMath::Max(3.5f, LeftBar);
			RoundFill(x + 1.2f, y + h * 0.15f, BW, h * 0.70f, FMath::Min(BW * 0.5f, 4.f), WithA(LeftCol, LeftCol.A * 0.96f), WithA(LeftCol, LeftCol.A * 0.55f), true);
		}
		if (Border.A > 0.002f)
		{
			RoundStroke(x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, R, FMath::Max(1.2f, BorderPx), WithA(Border, FMath::Min(1.f, Border.A * 1.25f)), WithA(Border, Border.A * 0.55f));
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
	// ================= P15: rounded "glass" primitives (batched triangle strips, no assets) =================
	void AddTri(TArray<FCanvasUVTri>& T, const FVector2D& A, const FLinearColor& CA, const FVector2D& B, const FLinearColor& CB, const FVector2D& C, const FLinearColor& CC) const
	{
		FCanvasUVTri V;
		V.V0_Pos = A; V.V0_UV = FVector2D(0.f, 0.f); V.V0_Color = CA;
		V.V1_Pos = B; V.V1_UV = FVector2D(1.f, 0.f); V.V1_Color = CB;
		V.V2_Pos = C; V.V2_UV = FVector2D(1.f, 1.f); V.V2_Color = CC;
		T.Add(V);
	}

	void FlushTris(TArray<FCanvasUVTri>& T) const
	{
		if (T.Num() == 0) return;
		FCanvasTriangleItem Item(T, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
		T.Reset();
	}

	// Rounded-rectangle outline in design units, running clockwise on screen (TL -> TR -> BR -> BL).
	void RoundPath(float x, float y, float w, float h, float R, TArray<FVector2D>& Out, int32 Seg = 6) const
	{
		Out.Reset();
		R = FMath::Clamp(R, 0.f, FMath::Min(w, h) * 0.5f);
		const float CXR[4] = { x + w - R, x + w - R, x + R, x + R };
		const float CYR[4] = { y + R, y + h - R, y + h - R, y + R };
		const float A0[4] = { -PI * 0.5f, 0.f, PI * 0.5f, PI };
		for (int32 C = 0; C < 4; ++C)
		{
			for (int32 i = 0; i <= Seg; ++i)
			{
				const float A = A0[C] + (PI * 0.5f) * (float)i / (float)Seg;
				Out.Add(FVector2D(CXR[C] + FMath::Cos(A) * R, CYR[C] + FMath::Sin(A) * R));
			}
		}
	}

	// Filled rounded rectangle: vertical (default) or horizontal two-colour gradient, fanned from the centre.
	void RoundFill(float x, float y, float w, float h, float R, const FLinearColor& C0, const FLinearColor& C1, bool bVertical = true) const
	{
		if (w <= 0.f || h <= 0.f) return;
		TArray<FVector2D> Path;
		RoundPath(x, y, w, h, R, Path);
		auto ColAt = [&](const FVector2D& Q) -> FLinearColor
		{
			const float Tt = FMath::Clamp((float)(bVertical ? ((Q.Y - y) / h) : ((Q.X - x) / w)), 0.f, 1.f);
			return LerpC(C0, C1, Tt);
		};
		TArray<FCanvasUVTri> T;
		T.Reserve(Path.Num());
		const FVector2D Ctr((x + w * 0.5f) * S, (y + h * 0.5f) * S);
		const FLinearColor Cc = LerpC(C0, C1, 0.5f);
		const int32 N = Path.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D& Pa = Path[i];
			const FVector2D& Pb = Path[(i + 1) % N];
			AddTri(T, Ctr, Cc, Pa * S, ColAt(Pa), Pb * S, ColAt(Pb));
		}
		FlushTris(T);
	}

	// Rounded outline stroke; top/bottom colours let a rim brighten towards the top ("glass sheen").
	void RoundStroke(float x, float y, float w, float h, float R, float Thick, const FLinearColor& ColTop, const FLinearColor& ColBot) const
	{
		if (w <= 0.f || h <= 0.f || Thick <= 0.f) return;
		TArray<FVector2D> Path;
		RoundPath(x, y, w, h, R, Path);
		const int32 N = Path.Num();
		auto ColAt = [&](const FVector2D& Q) -> FLinearColor
		{
			const float Tt = FMath::Clamp((float)((Q.Y - y) / h), 0.f, 1.f);
			return LerpC(ColTop, ColBot, Tt);
		};
		TArray<FCanvasUVTri> T;
		T.Reserve(N * 2);
		const float Ht = Thick * 0.5f;
		FVector2D PrevI(0.f, 0.f), PrevO(0.f, 0.f);
		FLinearColor PrevC = ColTop;
		for (int32 i = 0; i <= N; ++i)
		{
			const FVector2D Pp = Path[i % N];
			FVector2D Tan = Path[(i + 1) % N] - Path[(i + N - 1) % N];
			if (!Tan.Normalize()) Tan = FVector2D(1.f, 0.f);
			const FVector2D Nrm(Tan.Y, -Tan.X);
			const FVector2D Pi = Pp - Nrm * Ht, Po = Pp + Nrm * Ht;
			const FLinearColor Cc = ColAt(Pp);
			if (i > 0)
			{
				AddTri(T, PrevO * S, PrevC, PrevI * S, PrevC, Pi * S, Cc);
				AddTri(T, PrevO * S, PrevC, Pi * S, Cc, Po * S, Cc);
			}
			PrevI = Pi; PrevO = Po; PrevC = Cc;
		}
		FlushTris(T);
	}

	// Soft drop shadow built from a few expanding rounded strokes.
	void SoftShadow(float x, float y, float w, float h, float R, float Spread = 16.f, float Alpha = 0.40f) const
	{
		for (int32 k = 0; k < 4; ++k)
		{
			const float E = Spread * (float)(k + 1) / 4.f;
			const float A = Alpha * (0.30f - 0.065f * k);
			RoundStroke(x - E, y - E + E * 0.35f, w + E * 2.f, h + E * 2.f, R + E, FMath::Max(2.f, E * 0.62f), FLinearColor(0.f, 0.f, 0.f, A), FLinearColor(0.f, 0.f, 0.f, A));
		}
	}

	// The HUD's standard glass card: drop shadow + deep ink gradient + hairline rim (brighter on top) + optional accent notch.
	void GlassCard(float x, float y, float w, float h, float R, float A = 1.f, const FLinearColor& Accent = FLinearColor::Transparent, float Shadow = 1.f) const
	{
		if (w <= 0.f || h <= 0.f || A <= 0.001f) return;
		SoftShadow(x, y, w, h, R, 16.f, 0.46f * Shadow * A);
		RoundFill(x, y, w, h, R, FLinearColor(0.090f, 0.110f, 0.152f, 0.74f * A), FLinearColor(0.012f, 0.016f, 0.026f, 0.88f * A), true);
		RoundStroke(x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, R, 1.3f, WithA(HC::Paper, 0.30f * A), WithA(HC::Paper, 0.08f * A));
		if (Accent.A > 0.01f)
		{
			RoundFill(x + 0.8f, y + 18.f, 4.f, h - 36.f, 2.f, WithA(Accent, 0.98f * A), WithA(Accent, 0.50f * A), true);
		}
	}

	// Capsule progress bar: recessed rounded track + two-colour gradient fill + glossy top line + glowing head.
	void CapsuleBar(float x, float y, float w, float h, float Frac, const FLinearColor& C0, const FLinearColor& C1, float TrackA = 1.f) const
	{
		if (w <= 0.f || h <= 0.f) return;
		const float R = h * 0.5f;
		RoundFill(x, y, w, h, R, FLinearColor(0.06f, 0.075f, 0.10f, 0.90f * TrackA), FLinearColor(0.015f, 0.02f, 0.03f, 0.92f * TrackA), true);
		RoundStroke(x, y, w, h, R, 1.f, WithA(HC::Paper, 0.16f * TrackA), WithA(HC::Paper, 0.05f * TrackA));
		const float Fw = FMath::Clamp(Frac, 0.f, 1.f) * w;
		if (Fw > 1.f)
		{
			RoundFill(x, y, Fw, h, FMath::Min(R, Fw * 0.5f), C0, C1, false);
			if (Fw > h * 1.6f && h >= 7.f)
			{
				RoundFill(x + R, y + 1.3f, Fw - R * 2.f, FMath::Max(1.4f, h * 0.26f), FMath::Max(0.7f, h * 0.13f), FLinearColor(1.f, 1.f, 1.f, 0.30f), FLinearColor(1.f, 1.f, 1.f, 0.06f), false);
			}
			if (Fw >= h * 1.6f)
			{
				const float Hx = x + Fw - R, Hy = y + R;
				Disc(Hx, Hy, R * 2.3f, WithA(C1, 0.16f), 18);
				Disc(Hx, Hy, R * 1.25f, WithA(FLinearColor::White, 0.34f), 14);
			}
		}
	}

	// Thick ring band (arc) with a colour gradient from a0 to a1 and optional round end caps.
	void ArcBand(float cx, float cy, float r, float Thick, float a0, float a1, const FLinearColor& C0, const FLinearColor& C1, int32 Segs = 48, bool bCapEnd = false, bool bCapStart = false) const
	{
		if (FMath::Abs(a1 - a0) < 1e-4f || Thick <= 0.f) return;
		const float Ht = Thick * 0.5f;
		TArray<FCanvasUVTri> T;
		T.Reserve(Segs * 2 + 2);
		FVector2D PrevI(0.f, 0.f), PrevO(0.f, 0.f);
		FLinearColor PrevC = C0;
		for (int32 i = 0; i <= Segs; ++i)
		{
			const float Tt = (float)i / (float)Segs;
			const float A = FMath::Lerp(a0, a1, Tt);
			const FLinearColor Cc = LerpC(C0, C1, Tt);
			const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
			const FVector2D Pi = FVector2D(cx, cy) + Dir * (r - Ht), Po = FVector2D(cx, cy) + Dir * (r + Ht);
			if (i > 0)
			{
				AddTri(T, PrevO * S, PrevC, PrevI * S, PrevC, Pi * S, Cc);
				AddTri(T, PrevO * S, PrevC, Pi * S, Cc, Po * S, Cc);
			}
			PrevI = Pi; PrevO = Po; PrevC = Cc;
		}
		FlushTris(T);
		if (bCapStart) { const FVector2D Dir(FMath::Cos(a0), FMath::Sin(a0)); Disc(cx + Dir.X * r, cy + Dir.Y * r, Ht, C0, 20); }
		if (bCapEnd) { const FVector2D Dir(FMath::Cos(a1), FMath::Sin(a1)); Disc(cx + Dir.X * r, cy + Dir.Y * r, Ht, C1, 20); }
	}

	// Convex polygon fan (design-space points) in one flat colour.
	void Poly(const TArray<FVector2D>& Pts, const FLinearColor& C) const
	{
		if (Pts.Num() < 3) return;
		TArray<FCanvasUVTri> T;
		T.Reserve(Pts.Num());
		for (int32 i = 1; i + 1 < Pts.Num(); ++i) AddTri(T, Pts[0] * S, C, Pts[i] * S, C, Pts[i + 1] * S, C);
		FlushTris(T);
	}

	void Diamond(float cx, float cy, float R, const FLinearColor& C) const
	{
		TArray<FVector2D> P;
		P.Add(FVector2D(cx, cy - R)); P.Add(FVector2D(cx + R, cy)); P.Add(FVector2D(cx, cy + R)); P.Add(FVector2D(cx - R, cy));
		Poly(P, C);
	}

	// Soft radial glow from nested translucent discs (no shader needed).
	void Glow(float cx, float cy, float R, const FLinearColor& C, float A = 0.30f) const
	{
		Disc(cx, cy, R, WithA(C, A * 0.42f), 30);
		Disc(cx, cy, R * 0.66f, WithA(C, A * 0.70f), 28);
		Disc(cx, cy, R * 0.38f, WithA(C, FMath::Min(1.f, A * 1.15f)), 24);
	}
};


// Greedy line wrapper: Latin words break at spaces, CJK text breaks between characters.
// Closing punctuation stays attached to the preceding unit so a line never starts with it.
inline void WrapText(const FFuelHudPainter& P, const FString& Str, float MaxW, float Px, int32 Weight, TArray<FString>& Out)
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

inline float KeyCap(const FFuelHudPainter& P, float x, float y, const FString& Label)
{
	const float W = FMath::Max(30.f, P.TextW(Label, 12, 6) + 20.f);
	P.RoundFill(x, y, W, 26.f, 8.f, FLinearColor(0.24f, 0.27f, 0.33f, 0.95f), FLinearColor(0.075f, 0.09f, 0.125f, 0.96f), true);
	P.RoundStroke(x, y, W, 26.f, 8.f, 1.2f, WithA(HC::Paper, 0.42f), WithA(HC::Paper, 0.14f));
	P.Text(Label, x + W * 0.5f, y + 6.f, 12.f, HC::Paper, 6, 1, 0.f);
	return x + W + 8.f;
}


// P15: total width of a legend strip (used to centre the glass pill).
inline float LegendWidth(const FFuelHudPainter& P, const TArray<FLegendEntry>& Items)
{
	float Total = 0.f;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		Total += FMath::Max(30.f, P.TextW(Items[i].Cap, 12, 6) + 20.f) + 8.f + P.TextW(FFuelLoc::T(Items[i].Label), 12, 6);
		if (i + 1 < Items.Num()) Total += 22.f;
	}
	return Total;
}


// P15: procedural weather glyph inside a tinted round chip (no texture assets).
inline void DrawWeatherIcon(const FFuelHudPainter& P, float cx, float cy, EFuelWeather Wx, const FLinearColor& Accent)
{
	P.Disc(cx, cy, 22.f, WithA(Accent, 0.16f), 28);
	P.Ring(cx, cy, 22.f, WithA(Accent, 0.60f), 1.4f, 28);
	const FLinearColor PaperCol = WithA(HC::Paper, 0.94f);
	switch (Wx)
	{
	case EFuelWeather::Clear:
	{
		P.Glow(cx, cy, 16.f, HC::Gold, 0.50f);
		P.Disc(cx, cy, 5.6f, HC::Gold, 18);
		for (int32 i = 0; i < 8; ++i)
		{
			const float A = PI * 0.25f * (float)i;
			P.Line(cx + FMath::Cos(A) * 8.8f, cy + FMath::Sin(A) * 8.8f, cx + FMath::Cos(A) * 12.4f, cy + FMath::Sin(A) * 12.4f, WithA(HC::Gold, 0.95f), 2.f);
		}
		break;
	}
	case EFuelWeather::Sandstorm:
	{
		// three sweeping wind / sand arcs
		for (int32 i = 0; i < 3; ++i)
		{
			const float Rr = 7.5f + i * 1.2f;
			P.Ring(cx - 4.f, cy - 9.f + i * 7.5f + Rr, Rr, WithA(i == 1 ? HC::Gold : HC::Paper, 0.88f), 2.2f, 12, PI * 0.95f, PI * 1.80f);
		}
		break;
	}
	case EFuelWeather::Thunder:
	{
		// cloud + double wedge bolt
		P.Disc(cx - 6.f, cy - 4.f, 6.2f, PaperCol, 18);
		P.Disc(cx + 1.f, cy - 7.f, 7.2f, PaperCol, 18);
		P.Disc(cx + 7.f, cy - 3.f, 5.6f, PaperCol, 18);
		P.RoundFill(cx - 11.f, cy - 4.f, 22.f, 6.f, 3.f, PaperCol, PaperCol);
		{
			TArray<FVector2D> Up;
			Up.Add(FVector2D(cx + 3.f, cy + 0.5f)); Up.Add(FVector2D(cx - 5.5f, cy + 10.5f)); Up.Add(FVector2D(cx - 0.5f, cy + 10.5f));
			P.Poly(Up, WithA(HC::Gold, 0.96f));
			TArray<FVector2D> Dn;
			Dn.Add(FVector2D(cx - 3.5f, cy + 19.5f)); Dn.Add(FVector2D(cx + 6.5f, cy + 8.5f)); Dn.Add(FVector2D(cx + 1.5f, cy + 8.5f));
			P.Poly(Dn, WithA(HC::Gold, 0.96f));
		}
		break;
	}
	case EFuelWeather::Blizzard:
	default:
	{
		// snow crystal: three crossed strokes + a bright core
		for (int32 i = 0; i < 3; ++i)
		{
			const float A = PI * (float)i / 3.f;
			const float Dx = FMath::Cos(A) * 11.5f, Dy = FMath::Sin(A) * 11.5f;
			P.Line(cx - Dx, cy - Dy, cx + Dx, cy + Dy, WithA(HC::Cyan, 0.95f), 2.f);
		}
		P.Disc(cx, cy, 3.f, HC::Cyan, 12);
		break;
	}
	}
}

inline void DrawBrand(const FFuelHudPainter& P)
{
	P.Tile(94.f, 52.f, 4.f, 30.f, HC::Orange);
	P.Text(TEXT("FUEL: AFTERBURN"), 110.f, 50.f, 22.f, HC::Paper, 3);
	P.Text(FFuelLoc::T(TEXT("ORIGINAL TRIBUTE  //  UE 5.9 + BLENDER")), 110.f, 80.f, 12.f, HC::Dim, 6);
}

inline void DrawProfile(const FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	int32 Medals = 0;
	for (int32 M : GM->Save->Medals) if (M > 0) ++Medals;
	const float RX = P.DW - 96.f;
	P.Text(FFuelLoc::T(TEXT("CREDITS")), RX, 50.f, 12.f, HC::Dim, 6, 2);
	P.Text(FormatInt(GM->Save->Credits), RX, 66.f, 26.f, HC::Paper, 4, 2);
	P.Text(FFuelLoc::Tf(TEXT("MEDALS %d / %d"), Medals, 3 * FFuelEvents::Count()), RX, 100.f, 12.f, HC::Orange, 6, 2);
}

inline void DrawWeatherChip(const FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float W, float H, const FLinearColor& Accent, const FString& Note = FString())
{
	if (!GM || !GM->World) return;
	const EFuelWeather Wx = GM->World->GetWeather();
	P.GlassCard(X, Y, W, H, 18.f, 1.f, FLinearColor::Transparent, 0.8f);
	DrawWeatherIcon(P, X + 42.f, Y + H * 0.5f, Wx, Accent);
	P.Text(Tracked(FFuelLoc::T(TEXT("WEATHER  //  LIVE"))), X + 76.f, Y + 10.f, 10.5f, WithA(HC::Paper, 0.52f), 6, 0, 1.f, 0.45f);
	P.Text(GM->World->GetTimeString(), X + W - 18.f, Y + 11.f, 12.f, WithA(HC::Paper, 0.58f), 6, 2, 1.f, 0.45f);
	P.Text(FFuelText::WeatherName(Wx), X + 76.f, Y + 25.f, 23.f, HC::Paper, 4, 0, 1.5f, 0.5f);
	const float Grip = FMath::Clamp(GM->World ? GM->World->GetWeatherGrip() : 1.f, 0.f, 1.f);
	const int32 GripPct = FMath::RoundToInt(Grip * 100.f);
	P.Text(FFuelLoc::Tf(TEXT("GRIP %d%%"), GripPct), X + W - 18.f, Y + H - 34.f, 13.f, Accent, 6, 2, 1.f, 0.4f);
	const float BarW = W - 76.f - 112.f;
	if (BarW > 30.f) P.CapsuleBar(X + 76.f, Y + H - 24.f, BarW, 6.f, Grip, WithA(Accent, 0.70f), Accent);
	if (!Note.IsEmpty()) P.Text(Note, X + 20.f, Y + H + 8.f, 12.f, HC::Dim, 6);
}

inline void DrawEventRouteMap(FFuelHudPainter& P, int32 EventIdx, float X, float Y, float W, float H, bool bLabels, const FLinearColor& Accent)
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
