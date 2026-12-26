// ============================================================================
// 文件：FuelHudInternal.h
// 所属模块：HUD / 菜单界面绘制基础设施（仅被 FuelHud*.cpp 包含的内部头文件）
// 文件职责：
//   提供基于 UCanvas 的原生绘制（不依赖任何贴图资产，除少量界面图）所需的调色板与绘图工具：
//   - 命名空间 HC：HUD 调色板（Paper 纸白、Dim 次亮、Faint 淡灰、Orange 橙、Cyan 青、Ink 墨黑、Red 红、Gold 金、Silver 银、
//     Bronze 铜、Green 绿）；
//   - 颜色/文本工具：WithA（缩放透明度）、LerpC（线性插值）、Tracked（字间距加宽的小标题）、FormatInt（千分位整数）、
//     MedalColor/MedalName（金/银/铜牌/无奖牌颜色与名称）；
//   - 结构体 FFuelHudPainter：HUD 画家对象，持有 UCanvas* 与按 1920×1080 设计稿的缩放系数 S（DW/DH 为设计空间尺寸），
//     所有坐标均以设计单位传入、内部乘 S 输出到画布；提供 MakeFont/Measure/TextW（Slate 字体测量，支持 Light..Black/Mono 字重）、
//     Tile/Image（纯色/贴图矩形）、Line/Disc/Ring（线/圆/圆环）、Text（带阴影文本，支持左/中/右对齐）、
//     GradHorizontal/GradVertical（逐顶点渐变三角带）、AddTri/FlushTris（把三角加入批次并一次提交）、
//     RoundPath/RoundFill/RoundStroke/SoftShadow/GlassCard（P15 圆角“玻璃”卡片体系）、CapsuleBar（胶囊进度条）、
//     ArcBand（粗圆弧带）、Poly/Diamond/Glow（多边形/菱形/径向光晕）、Panel（菜单/HUD 通用卡片，带竖向高光）；
//   - 自由函数：WrapText（贪心换行：拉丁词按空格断、CJK 按字断，行首禁则标点粘连前一单元，超长词硬断）、KeyCap（按键提示小胶囊）、
//     LegendWidth（图例条总宽，用于居中）、DrawWeatherIcon（程序化天气图标：晴/沙暴/雷暴/暴雪）、DrawBrand（标题品牌角标）、
//     DrawProfile（右上角积分与奖牌数）、DrawWeatherChip（实时天气卡片：图标、时间、天气名、抓地力百分比与进度条）、
//     DrawEventRouteMap（赛事路线小地图：网格、路线双层描边、控制点编号、起点/终点脉冲标记）。
// ============================================================================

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

// ── 命名空间 HC：HUD 全局调色板（纸白/次亮/淡灰/橙/青/墨黑/红/金/银/铜/绿）──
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

// 函数：WithA —— 返回颜色 C 但阿尔法乘以 A（用于按透明度生成雾化/半透明变体）──
inline FLinearColor WithA(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * A); }

// 函数：LerpC —— 两个线性颜色按 T 线性插值 ──
inline FLinearColor LerpC(const FLinearColor& A, const FLinearColor& B, float T) { return FMath::Lerp(A, B, T); }



// P15: wide letter-spacing for short caps labels ("ELAPSED" -> "E L A S P E D"-style tracking; CJK gets thin air too).
// 函数：Tracked —— P15：在小标题字母间插入空格做加宽字距（如 "ELAPSED" → "E L A S P E D"，中文同样留有呼吸感）──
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

// 函数：FormatInt —— 整数转带千分位逗号的字符串（支持负数）──
inline FString FormatInt(int32 Value)
{
	FString S = FString::FromInt(FMath::Abs(Value));
	for (int32 i = S.Len() - 3; i > 0; i -= 3) S.InsertAt(i, TEXT(","));
	if (Value < 0) S = TEXT("-") + S;
	return S;
}

// 函数：MedalColor / MedalName —— 奖牌数 3/2/1 → 金/银/铜牌颜色，其余返回半透明纸白与“无奖牌”本地化名称 ──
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

// ── 结构体 FFuelHudPainter：HUD/菜单画家的全部绘制方法（设计空间 1920×1080，S 为实际分辨率适配缩放）──
struct FFuelHudPainter
{
	UCanvas* Canvas = nullptr;
	float S = 1.f;
	float DW = 1920.f;
	float DH = 1080.f;
	FString FontDir;

	// 函数：Init —— 绑定画布并计算缩放 S = min(宽/1920, 高/1080)，DW/DH 为缩放后的设计空间宽高；FontDir 指向引擎字体目录 ──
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

	// 函数：MakeFont —— 按字重（0 Light / 1 Regular / 2 Medium / 3 Bold / 4 Black / 5 BoldCondensed / 6 Mono）与像素大小构造
	//   Slate 字体（实际字号 Px*0.72*S，CoreStyle 默认复合字体带 Roboto 字族）──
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

	// 函数：Measure / TextW —— 用 Slate 字体测量服务测算字符串在设计空间的宽高 / 宽度（结果除以 S 换算回设计单位）──
	FVector2D Measure(const FString& Str, float Px, int32 Weight) const
	{
		if (Str.IsEmpty()) return FVector2D::ZeroVector;
		const FSlateFontInfo F = MakeFont(Px, Weight);
		const TSharedRef<FSlateFontMeasure> FM = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FVector2D Sz = FM->Measure(Str, F);
		return Sz / S;
	}

	float TextW(const FString& Str, float Px, int32 Weight) const { return Measure(Str, Px, Weight).X; }

	// 函数：Tile —— 绘制一块半透明纯色矩形（坐标乘 S）──
	void Tile(float x, float y, float w, float h, const FLinearColor& C) const
	{
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f) return;
		FCanvasTileItem T(FVector2D(x * S, y * S), FVector2D(w * S, h * S), C);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	}

	// P9: textured tile (cover-fit backdrop art / key visuals). UV window in [0,1].
	// 函数：Image —— P9：绘制带 UV 窗口 [U0,V0]-[U1,V1] 的不透明贴图矩形（封面/主视觉等界面图）──
	void Image(const UTexture2D* Tex, float x, float y, float w, float h, float U0, float V0, float U1, float V1) const
	{
		if (!Tex || !Tex->GetResource() || w <= 0.f || h <= 0.f) return;
		FCanvasTileItem T(FVector2D(x * S, y * S), Tex->GetResource(), FVector2D(w * S, h * S), FVector2D(U0, V0), FVector2D(U1, V1), FLinearColor::White);
		T.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(T);
	}

	// 函数：Line —— 绘制指定粗细的线段 ──
	void Line(float x1, float y1, float x2, float y2, const FLinearColor& C, float Thick = 1.5f) const
	{
		if (C.A <= 0.001f) return;
		FCanvasLineItem L(FVector2D(x1 * S, y1 * S), FVector2D(x2 * S, y2 * S));
		L.SetColor(C);
		L.LineThickness = Thick * S;
		Canvas->DrawItem(L);
	}

	// 函数：Disc —— 绘制实心圆（用 Sides 边正多边形逼近）──
	void Disc(float cx, float cy, float R, const FLinearColor& C, int32 Sides = 24) const
	{
		if (R <= 0.01f || C.A <= 0.001f) return;
		FCanvasNGonItem D(FVector2D(cx * S, cy * S), FVector2D(R * S, R * S), Sides, C);
		D.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(D);
	}

	// 函数：Ring —— 用 Segs 段线段逼近半径 R、粗细 Thick、角度范围 A0..A1 的圆环/圆弧 ──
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
	// ----------------------------------------------------------------------------
	// 函数：Panel —— P15：菜单与 HUD 的通用圆角卡片（标题/赛事/地点/车库/选项全流程共用此样式）：
	//   竖向光泽渐变（顶部提亮约 1.22x、底部压暗约 0.78x）+ 柔和投影 + 圆角填充 + 可选左侧彩色竖条(LeftBar/LeftCol) + 描边(Border/BorderPx)。
	// ----------------------------------------------------------------------------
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

	// ----------------------------------------------------------------------------
	// 函数：Text —— 绘制文本（带可选偏移阴影）：Align=0 左对齐、1 居中、2 右对齐；Weight 为字重；Px 为设计像素字号。
	//   注：FCanvasTextItem 需要非空 UFont 才能通过 HasValidText()，实际字形来自 SlateFontInfo。
	// ----------------------------------------------------------------------------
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

	// 函数：InkColor —— 保持 RGB 不变，把阿尔法夹到 0..1 ──
	const FLinearColor InkColor(const FLinearColor& C, float A) const { return FLinearColor(C.R, C.G, C.B, FMath::Clamp(A, 0.f, 1.f)); }

	// P9: gradients are now real per-vertex interpolated triangle strips (one batched draw, smooth in the interior of
	// every cell) instead of stacks of translucent tiles: the old stepped version showed 30+ px vertical seams and
	// horizontal bands on bright backdrops (the title key art made them obvious).
	// ----------------------------------------------------------------------------
	// 函数：GradHorizontal —— P9：水平渐变带，改用真实逐顶点插值三角带（16 段，一次提交，内部平滑），替代旧的多层半透明矩形堆叠
	//   （旧版在亮背景上会出现 30+px 竖缝与横纹）；bOpaqueAtLeft 指定不透明端在左还是右，透明度用 A*(1-t)^2 衰减。
	// ----------------------------------------------------------------------------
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

	// ----------------------------------------------------------------------------
	// 函数：GradVertical —— 垂直渐变带（12 段三角带），颜色 C 的阿尔法从顶部 AStart 线性渐变到底部 AEnd。
	// ----------------------------------------------------------------------------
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
	// 函数：AddTri / FlushTris —— 把带逐顶点颜色的三角形追加进批次数组；FlushTris 用白纹理把整批三角带一次绘制并清空（半透明混合）──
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
	// 函数：RoundPath —— 生成圆角矩形轮廓点列（屏幕坐标顺时针 TL→TR→BR→BL，每角 Seg 段圆弧，半径夹取不超过短边一半）──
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
	// 函数：RoundFill —— 圆角矩形填充：从中心做扇形三角化，顶点按竖直（默认）或水平方向在 C0→C1 间渐变，一次提交 ──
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
	// 函数：RoundStroke —— 圆角矩形描边：沿路径法线内外偏移 Thick/2 生成带状三角，颜色由顶 ColTop 渐变到底 ColBot（玻璃质感的顶部高光）──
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
	// 函数：SoftShadow —— 用 4 层逐层扩张且更淡的圆角描边模拟柔和投影（Spread 为扩散范围，Alpha 为总强度）──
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
	// ----------------------------------------------------------------------------
	// 函数：GlassCard —— HUD 标准“玻璃卡片”：柔和投影 + 深墨色竖向渐变 + 顶部更亮的细发丝描边 + 可选左侧彩色强调条(Accent)；
	//   A 为整体透明度，Shadow 为投影强度倍率。所有 HUD 卡片（天气、房间信息、提示条等）都基于它。
	// ----------------------------------------------------------------------------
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
	// ----------------------------------------------------------------------------
	// 函数：CapsuleBar —— 胶囊形进度条：凹陷的圆角轨道 + 两色渐变填充（长度 = clamp(Frac)*w）+ 顶部高光线 + 发光头部圆点。
	// ----------------------------------------------------------------------------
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
	// 函数：ArcBand —— 粗圆弧带（如速度表弧形），颜色从角度 a0 的 C0 渐变到 a1 的 C1，可在两端加圆头端帽 ──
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
	// 函数：Poly / Diamond —— 凸多边形扇形填充（单色）与菱形绘制 ──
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
	// 函数：Glow —— 用三层由大到小、由淡到浓的半透明圆叠出径向光晕（无需着色器）──
	void Glow(float cx, float cy, float R, const FLinearColor& C, float A = 0.30f) const
	{
		Disc(cx, cy, R, WithA(C, A * 0.42f), 30);
		Disc(cx, cy, R * 0.66f, WithA(C, A * 0.70f), 28);
		Disc(cx, cy, R * 0.38f, WithA(C, FMath::Min(1.f, A * 1.15f)), 24);
	}
};


// Greedy line wrapper: Latin words break at spaces, CJK text breaks between characters.
// Closing punctuation stays attached to the preceding unit so a line never starts with it.
// ----------------------------------------------------------------------------
// 函数：WrapText —— 贪心文本换行：把文本切成“单元”（拉丁词按空格分隔、CJK（>=0x2E80）按单字、行首禁则标点/右括号并入前一单元），
//   然后逐单元累加宽度，超过 MaxW 即换行；行首不出现空格、段尾空格丢弃；单个单元比整行还宽时按字符硬断。Out 返回各行文本。
// ----------------------------------------------------------------------------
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

// 函数：KeyCap —— 绘制一个按键提示胶囊（最小宽 30、等宽字体标签、上亮下暗渐变+细描边），返回下一个提示的起始 x 坐标 ──
inline float KeyCap(const FFuelHudPainter& P, float x, float y, const FString& Label)
{
	const float W = FMath::Max(30.f, P.TextW(Label, 12, 6) + 20.f);
	P.RoundFill(x, y, W, 26.f, 8.f, FLinearColor(0.24f, 0.27f, 0.33f, 0.95f), FLinearColor(0.075f, 0.09f, 0.125f, 0.96f), true);
	P.RoundStroke(x, y, W, 26.f, 8.f, 1.2f, WithA(HC::Paper, 0.42f), WithA(HC::Paper, 0.14f));
	P.Text(Label, x + W * 0.5f, y + 6.f, 12.f, HC::Paper, 6, 1, 0.f);
	return x + W + 8.f;
}


// P15: total width of a legend strip (used to centre the glass pill).
// 函数：LegendWidth —— P15：计算一行按键图例（若干 KeyCap + 本地化说明）的总宽度，用于在屏幕上居中的玻璃提示条 ──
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
// ----------------------------------------------------------------------------
// 函数：DrawWeatherIcon —— P15：在圆形色片内绘制程序化天气图标（无贴图资产）：Clear 金色太阳+8 道光芒、Sandstorm 三道横扫的
//   风沙弧线、Thunder 云团+双楔形闪电、Blizzard/默认 青色六角雪晶。
// ----------------------------------------------------------------------------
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

// 函数：DrawBrand —— 左上角品牌角标：橙色竖条 + "FUEL: AFTERBURN" 标题 + 副标题 ──
inline void DrawBrand(const FFuelHudPainter& P)
{
	P.Tile(94.f, 52.f, 4.f, 30.f, HC::Orange);
	P.Text(TEXT("FUEL: AFTERBURN"), 110.f, 50.f, 22.f, HC::Paper, 3);
	P.Text(FFuelLoc::T(TEXT("ORIGINAL TRIBUTE  //  UE 5.9 + BLENDER")), 110.f, 80.f, 12.f, HC::Dim, 6);
}

// 函数：DrawProfile —— 右上角玩家档案：积分数（FormatInt 千分位）与已获奖牌数 / 总奖牌数（3×赛事数）──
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

// 函数：DrawWeatherChip —— 实时天气卡片：玻璃卡底 + 天气图标 + "WEATHER // LIVE" 小标题 + 当前时间 + 天气名 + 左下抓地力进度条
//   与右下百分比（GRIP N%，取 GM->World->GetWeatherGrip()，夹到 0..1）+ 可选卡片下方附注──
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

// ----------------------------------------------------------------------------
// 函数：DrawEventRouteMap —— 在矩形区域 (X,Y,W,H) 内绘制赛事路线小地图：
//   读取 FFuelTracks::Get(EventIdx) 的采样点求包围盒，等比缩放居中映射；画浅色 3×3 网格；路线画两遍（墨色粗描边 + 强调色主线）；
//   控制点画墨/纸双层圆点并可选标注序号（开放赛段按 GateControls 标 1..N，最后一道门即终点；闭环赛段逐个控制点标号）；
//   起点（及开放赛段终点）画带呼吸脉冲的圆环标记与 START / FINISH 文字（按边缘自动左右翻转防出界）。
// ----------------------------------------------------------------------------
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
