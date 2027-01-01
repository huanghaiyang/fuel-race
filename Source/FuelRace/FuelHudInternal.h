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
	// ── P84：游戏内 HUD 整体缩放/透明度（菜单保持原版）。ScaleForGameplay 缩小设计单位 S 后
	//   DW/DH 增大，所有用 DW-x/DH-y/中心锚定的卡片自动向屏幕两侧/底部贴边，同时字号与控件整体缩小。──
	float GlobalAlpha = 1.f;
	FString FontDir;
	// P96c：整帧 HUD 的纯色几何（面板/色块/渐变/线/圆/三角带）全部累积到这一份共享三角数组中，只在文字/贴图切换或帧末提交一次
	// FCanvasTriangleItem（旧版每个 Tile/Line/Disc/FlushTris 各自 DrawItem → 每帧 80+ Canvas RDG pass / ~3ms RT）。PH 拷贝共享同一缓冲区。
	TSharedPtr<TArray<FCanvasUVTri>> PendingTris;

	const FLinearColor Fade(const FLinearColor& C) const
	{
		return GlobalAlpha >= 0.999f ? C : FLinearColor(C.R, C.G, C.B, C.A * GlobalAlpha);
	}

	void ScaleForGameplay(float Scale, float Alpha)
	{
		if (!Canvas) return;
		S = FMath::Max(0.1f, S * FMath::Clamp(Scale, 0.5f, 1.f));
		const float W = FMath::Max(1.f, Canvas->ClipX);
		const float H = FMath::Max(1.f, Canvas->ClipY);
		DW = W / S;
		DH = H / S;
		GlobalAlpha *= FMath::Clamp(Alpha, 0.f, 1.f);
	}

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
		PendingTris = MakeShared<TArray<FCanvasUVTri>>();
		PendingTris->Reserve(4096);
	}

	// P96c：把当前累积的纯色三角一次性提交为一个 Canvas item，并清空缓冲（保持与文字/贴图的绘制先后顺序）
	void FlushPending() const
	{
		if (!Canvas || !PendingTris || PendingTris->Num() == 0) return;
		FCanvasTriangleItem Item(*PendingTris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
		PendingTris->Reset();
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
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f || !PendingTris) return;
		TArray<FCanvasUVTri>& T = *PendingTris;
		const FVector2D A(x * S, y * S), B((x + w) * S, y * S), Cc((x + w) * S, (y + h) * S), D(x * S, (y + h) * S);
		AddTri(T, A, C, B, C, Cc, C);
		AddTri(T, A, C, Cc, C, D, C);
	}

	// P9: textured tile (cover-fit backdrop art / key visuals). UV window in [0,1].
	// 函数：Image —— P9：绘制带 UV 窗口 [U0,V0]-[U1,V1] 的不透明贴图矩形（封面/主视觉等界面图）──
	void Image(const UTexture2D* Tex, float x, float y, float w, float h, float U0, float V0, float U1, float V1) const
	{
		if (!Tex || !Tex->GetResource() || w <= 0.f || h <= 0.f) return;
		FlushPending();
		FCanvasTileItem T(FVector2D(x * S, y * S), Tex->GetResource(), FVector2D(w * S, h * S), FVector2D(U0, V0), FVector2D(U1, V1), FLinearColor::White);
		T.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(T);
	}

	// 函数：Line —— 绘制指定粗细的线段 ──
	void Line(float x1, float y1, float x2, float y2, const FLinearColor& C, float Thick = 1.5f) const
	{
		if (C.A <= 0.001f || !PendingTris) return;
		TArray<FCanvasUVTri>& T = *PendingTris;
		const float X1 = x1 * S, Y1 = y1 * S, X2 = x2 * S, Y2 = y2 * S;
		const float DX = X2 - X1, DY = Y2 - Y1;
		const float Len = FMath::Sqrt(DX * DX + DY * DY);
		if (Len < 1e-3f) return;
		const float Hw = FMath::Max(0.5f, Thick * S * 0.5f);
		const float NX = -DY / Len * Hw, NY = DX / Len * Hw;
		const FVector2D A(X1 + NX, Y1 + NY), B(X1 - NX, Y1 - NY), Cc(X2 - NX, Y2 - NY), D(X2 + NX, Y2 + NY);
		AddTri(T, A, C, B, C, Cc, C);
		AddTri(T, A, C, Cc, C, D, C);
	}

	// 函数：Disc —— 绘制实心圆（用 Sides 边正多边形逼近）──
	void Disc(float cx, float cy, float R, const FLinearColor& C, int32 Sides = 24) const
	{
		if (R <= 0.01f || C.A <= 0.001f || !PendingTris) return;
		TArray<FCanvasUVTri>& T = *PendingTris;
		const int32 N = FMath::Clamp(Sides, 3, 48);
		const FVector2D Ctr(cx * S, cy * S);
		FVector2D Prev(Ctr.X + R * S, Ctr.Y);
		for (int32 i = 1; i <= N; ++i)
		{
			const float A = PI * 2.f * (float)i / (float)N;
			const FVector2D Cur(Ctr.X + FMath::Cos(A) * R * S, Ctr.Y + FMath::Sin(A) * R * S);
			AddTri(T, Ctr, C, Prev, C, Cur, C);
			Prev = Cur;
		}
	}

	// 函数：Ring —— 用 Segs 段线段逼近半径 R、粗细 Thick、角度范围 A0..A1 的圆环/圆弧 ──
	void Ring(float cx, float cy, float R, const FLinearColor& C, float Thick = 2.f, int32 Segs = 48, float A0 = 0.f, float A1 = PI * 2.f) const
	{
		if (C.A <= 0.001f || R <= 1.f) return;
		// P96c：圆弧改成一条三角带（等价 ArcBand）一次提交，替代旧版每段一个 FCanvasLineItem（Ring×48 段 × 多处调用 = HUD Canvas 上百条 line item / 多个 RDG pass）
		ArcBand(cx, cy, R, Thick, A0, A1, C, C, FMath::Max(8, FMath::Min(Segs, 48)), false, false);
	}

	// P59: Forza-inspired flat hard-edged tiles -- every menu / HUD card goes through Panel / GlassCard / ChamferFill,
	// so re-skinning these three primitives re-skins the whole UI in one place.
	// ----------------------------------------------------------------------------
	// 函数：Panel —— P59 Forza 风格通用面板：切角硬边（右上角 45° 切角 14px，无圆角/无柔影），竖向微渐变暗色填充，
	//   可选左侧整高纯色强调条(LeftBar/LeftCol)与发丝描边(Border/BorderPx)。标题/赛事/地点/车库/选项全流程共用。
	// ----------------------------------------------------------------------------
	void Panel(float x, float y, float w, float h, const FLinearColor& Fill, const FLinearColor& Border, float BorderPx = 1.5f, float LeftBar = 0.f, const FLinearColor& LeftCol = FLinearColor::Transparent) const
	{
		if (w <= 0.f || h <= 0.f || Fill.A <= 0.001f) return;
		const float Cut = FMath::Clamp(FMath::Min(w, h) * 0.10f, 8.f, 14.f);
		const FLinearColor Top = FLinearColor(FMath::Min(1.f, Fill.R * 1.12f + 0.012f), FMath::Min(1.f, Fill.G * 1.12f + 0.014f), FMath::Min(1.f, Fill.B * 1.12f + 0.018f), Fill.A);
		const FLinearColor Bot = FLinearColor(Fill.R * 0.86f, Fill.G * 0.86f, Fill.B * 0.90f, Fill.A);
		ChamferFill(x, y, w, h, Cut, 0, Top, Bot, true);
		if (LeftBar > 0.f && LeftCol.A > 0.001f)
		{
			const float BW = FMath::Max(3.5f, LeftBar);
			Tile(x, y, BW, h, WithA(LeftCol, LeftCol.A * 0.96f));
		}
		if (Border.A > 0.002f)
		{
			ChamferStroke(x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, Cut, 0, FMath::Max(1.f, BorderPx * 0.8f), WithA(Border, FMath::Min(1.f, Border.A * 1.15f)), WithA(Border, Border.A * 0.75f));
		}
	}

	// ----------------------------------------------------------------------------
	// 函数：Text —— 绘制文本（无阴影）：Align=0 左对齐、1 居中、2 右对齐；Weight 为字重；Px 为设计像素字号。
	//   注：FCanvasTextItem 需要非空 UFont 才能通过 HasValidText()，实际字形来自 SlateFontInfo。
	//   P61（用户：“去掉文字阴影”）：不再调用 EnableShadow —— ShadowPx/ShadowAlpha 仅为兼容既有调用点保留，全部忽略。
	// ----------------------------------------------------------------------------
	void Text(const FString& Str, float x, float y, float Px, const FLinearColor& C, int32 Weight = 1, int32 Align = 0, float ShadowPx = 0.f, float ShadowAlpha = 0.f) const
	{
		(void)ShadowPx; (void)ShadowAlpha;
		if (Str.IsEmpty() || !PendingTris) return;
		const FLinearColor Cf = Fade(C);
		if (Cf.A <= 0.001f) return;
		FlushPending();
		float PX = x * S;
		const float PY = y * S;
		if (Align == 2)
		{
			const FVector2D Sz = Measure(Str, Px, Weight);
			PX -= Sz.X * S;
		}
		const FSlateFontInfo F = MakeFont(Px, Weight);
		// FCanvasTextItem requires a non-null UFont for HasValidText(); the actual glyphs come from SlateFontInfo.
		FCanvasTextItem Item(FVector2D(PX, PY), FText::FromString(Str), GEngine->GetMediumFont(), Cf);
		Item.SlateFontInfo = F;
		if (Align == 1) Item.bCentreX = true;
		// P61: no Item.EnableShadow(...) here — all HUD / menu text is drawn flat per user request.
		Canvas->DrawItem(Item);
	}

	// 函数：InkColor —— 保持 RGB 不变，把阿尔法夹到 0..1 ──
	const FLinearColor InkColor(const FLinearColor& C, float A) const { return FLinearColor(C.R, C.G, C.B, FMath::Clamp(A, 0.f, 1.f) * GlobalAlpha); }

	// P9: gradients are now real per-vertex interpolated triangle strips (one batched draw, smooth in the interior of
	// every cell) instead of stacks of translucent tiles: the old stepped version showed 30+ px vertical seams and
	// horizontal bands on bright backdrops (the title key art made them obvious).
	// ----------------------------------------------------------------------------
	// 函数：GradHorizontal —— P9：水平渐变带，改用真实逐顶点插值三角带（16 段，一次提交，内部平滑），替代旧的多层半透明矩形堆叠
	//   （旧版在亮背景上会出现 30+px 竖缝与横纹）；bOpaqueAtLeft 指定不透明端在左还是右，透明度用 A*(1-t)^2 衰减。
	// ----------------------------------------------------------------------------
	void GradHorizontal(float x, float y, float w, float h, const FLinearColor& C, bool bOpaqueAtLeft = true, int32 Steps = 28) const
	{
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f || !PendingTris) return;
		TArray<FCanvasUVTri>& Tris = *PendingTris;
		const int32 N = 16;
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
	}

	// ----------------------------------------------------------------------------
	// 函数：GradVertical —— 垂直渐变带（12 段三角带），颜色 C 的阿尔法从顶部 AStart 线性渐变到底部 AEnd。
	// ----------------------------------------------------------------------------
	void GradVertical(float x, float y, float w, float h, const FLinearColor& C, float AStart, float AEnd, int32 Steps = 12) const
	{
		if (w <= 0.f || h <= 0.f || !PendingTris) return;
		TArray<FCanvasUVTri>& Tris = *PendingTris;
		const int32 N = 12;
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
	}
	// ================= P59: Forza-inspired hard-edged primitives (no rounding, no soft shadows) =================
	// 函数：ChamferPath —— 生成切角矩形轮廓点列（Corner：0=右上 1=右下 2=左上 3=底左；Cut 为切角边长，顺时针 TL→TR→BR→BL）──
	void ChamferPath(float x, float y, float w, float h, float Cut, int32 Corner, TArray<FVector2D>& Out) const
	{
		Out.Reset();
		Cut = FMath::Clamp(Cut, 0.f, FMath::Min(w, h) * 0.6f);
		if (Corner == 0)
		{
			Out.Add(FVector2D(x, y)); Out.Add(FVector2D(x + w - Cut, y)); Out.Add(FVector2D(x + w, y + Cut));
			Out.Add(FVector2D(x + w, y + h)); Out.Add(FVector2D(x, y + h));
		}
		else if (Corner == 1)
		{
			Out.Add(FVector2D(x, y)); Out.Add(FVector2D(x + w, y)); Out.Add(FVector2D(x + w, y + h - Cut));
			Out.Add(FVector2D(x + w - Cut, y + h)); Out.Add(FVector2D(x, y + h));
		}
		else if (Corner == 2)
		{
			Out.Add(FVector2D(x + Cut, y)); Out.Add(FVector2D(x + w, y)); Out.Add(FVector2D(x + w, y + h));
			Out.Add(FVector2D(x, y + h)); Out.Add(FVector2D(x, y + Cut));
		}
		else
		{
			Out.Add(FVector2D(x, y)); Out.Add(FVector2D(x + w, y)); Out.Add(FVector2D(x + w, y + h));
			Out.Add(FVector2D(x + Cut, y + h)); Out.Add(FVector2D(x, y + h - Cut));
		}
	}

	// 函数：ChamferFill —— 切角矩形渐变填充（凸多边形扇形三角化，顶点按竖向或横向在 C0→C1 间插值）──
	void ChamferFill(float x, float y, float w, float h, float Cut, int32 Corner, const FLinearColor& C0, const FLinearColor& C1, bool bVertical = true) const
	{
		if (w <= 0.f || h <= 0.f) return;
		TArray<FVector2D> Path;
		ChamferPath(x, y, w, h, Cut, Corner, Path);
		auto ColAt = [&](const FVector2D& Q) -> FLinearColor
		{
			const float Tt = FMath::Clamp((float)(bVertical ? ((Q.Y - y) / h) : ((Q.X - x) / w)), 0.f, 1.f);
			return LerpC(C0, C1, Tt);
		};
		TArray<FCanvasUVTri> T;
		T.Reserve(Path.Num());
		const int32 N = Path.Num();
		for (int32 i = 1; i + 1 < N; ++i)
		{
			AddTri(T, Path[0] * S, ColAt(Path[0]), Path[i] * S, ColAt(Path[i]), Path[i + 1] * S, ColAt(Path[i + 1]));
		}
		FlushTris(T);
	}

	// 函数：ChamferStroke —— 切角矩形描边（沿轮廓闭合折线逐段画线；上/左用 ColTop、下/右用 ColBot 近似玻璃高光）──
	void ChamferStroke(float x, float y, float w, float h, float Cut, int32 Corner, float Thick, const FLinearColor& ColTop, const FLinearColor& ColBot) const
	{
		if (w <= 0.f || h <= 0.f || Thick <= 0.f) return;
		TArray<FVector2D> Path;
		ChamferPath(x, y, w, h, Cut, Corner, Path);
		const int32 N = Path.Num();
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D& A = Path[i];
			const FVector2D& B = Path[(i + 1) % N];
			const bool bLower = A.Y > y + h * 0.5f && B.Y > y + h * 0.5f;
			Line(A.X, A.Y, B.X, B.Y, bLower ? ColBot : ColTop, Thick);
		}
	}

	// 函数：Parallelogram —— 平行四边形色块（顶边右移 Skew；斜切强调块/标签底/进度条头）：(x+Sk,y) (x+w+Sk,y) (x+w,y+h) (x,y+h) ──
	void Parallelogram(float x, float y, float w, float h, float Skew, const FLinearColor& C) const
	{
		if (w <= 0.f || h <= 0.f || C.A <= 0.001f) return;
		TArray<FVector2D> Pts;
		Pts.Add(FVector2D(x + Skew, y)); Pts.Add(FVector2D(x + w + Skew, y));
		Pts.Add(FVector2D(x + w, y + h)); Pts.Add(FVector2D(x, y + h));
		Poly(Pts, C);
	}

	// 函数：SkewTag —— P59 Forza 风格斜切标签：斜切纯色块 + 居中反白/深墨文字，返回标签总宽 ──
	float SkewTag(float x, float y, const FString& Str, float Px, int32 Weight, const FLinearColor& Fill, const FLinearColor& TextCol, float PadX = 14.f, float H = 28.f) const
	{
		const float TW = TextW(Str, Px, Weight) + PadX * 2.f;
		const float Sk = H * 0.36f;
		Parallelogram(x, y, TW, H, Sk, Fill);
		Text(Str, x + Sk * 0.5f + TW * 0.5f, y + (H - Px * 1.05f) * 0.5f + Px * 0.02f, Px, TextCol, Weight, 1, 0.f, 0.f);
		return TW + Sk;
	}

	// ================= P15: rounded "glass" primitives (batched triangle strips, no assets) =================
	// 函数：AddTri / FlushTris —— 把带逐顶点颜色的三角形追加进批次数组；FlushTris 用白纹理把整批三角带一次绘制并清空（半透明混合）──
	void AddTri(TArray<FCanvasUVTri>& T, const FVector2D& A, const FLinearColor& CA, const FVector2D& B, const FLinearColor& CB, const FVector2D& C, const FLinearColor& CC) const
	{
		FCanvasUVTri V;
		V.V0_Pos = A; V.V0_UV = FVector2D(0.f, 0.f); V.V0_Color = Fade(CA);
		V.V1_Pos = B; V.V1_UV = FVector2D(1.f, 0.f); V.V1_Color = Fade(CB);
		V.V2_Pos = C; V.V2_UV = FVector2D(1.f, 1.f); V.V2_Color = Fade(CC);
		T.Add(V);
	}

	void FlushTris(TArray<FCanvasUVTri>& T) const
	{
		if (!PendingTris) { if (T.Num() == 0) return; FCanvasTriangleItem Item(T, GWhiteTexture); Item.BlendMode = SE_BLEND_Translucent; Canvas->DrawItem(Item); T.Reset(); return; }
		if (T.Num() == 0) return;
		PendingTris->Append(T);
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

	// P59: everything is hard-edged now -- RoundFill is kept as an alias for a sharp two-colour gradient rectangle
	// (R is ignored) so the dozens of legacy call sites turn into flat Forza tiles without touching each one.
	// 函数：RoundFill —— P59：圆角已全面废弃，此函数退化为直角矩形渐变填充（忽略 R；C0→C1 竖向或横向渐变），旧调用点自动变成硬边色块 ──
	void RoundFill(float x, float y, float w, float h, float R, const FLinearColor& C0, const FLinearColor& C1, bool bVertical = true) const
	{
		(void)R;
		ChamferFill(x, y, w, h, 0.f, 0, C0, C1, bVertical);
	}

	// P59: sharp rectangular outline; ColTop on the upper half, ColBot on the lower half.
	// 函数：RoundStroke —— P59：退化为直角矩形描边（忽略 R）：上边/竖边用 ColTop，下边用 ColBot ──
	void RoundStroke(float x, float y, float w, float h, float R, float Thick, const FLinearColor& ColTop, const FLinearColor& ColBot) const
	{
		(void)R;
		if (w <= 0.f || h <= 0.f || Thick <= 0.f) return;
		Line(x, y, x + w, y, ColTop, Thick);
		Line(x, y, x, y + h, ColTop, Thick);
		Line(x + w, y, x + w, y + h, ColBot, Thick);
		Line(x, y + h, x + w, y + h, ColBot, Thick);
	}

	// P59: soft drop shadows are gone (flat hard-edge language) -- kept as a no-op so old call sites compile unchanged.
	// 函数：SoftShadow —— P59：Forza 扁平硬边语言不再使用柔和投影，保留为空实现（旧调用点无需改动）──
	void SoftShadow(float x, float y, float w, float h, float R, float Spread = 16.f, float Alpha = 0.40f) const
	{
		(void)x; (void)y; (void)w; (void)h; (void)R; (void)Spread; (void)Alpha;
	}

	// P59 Forza HUD plate: hard chamfered top-right corner, flat deep-ink gradient, hairline top/left edge (no glow,
	// no shadow, no rounding) + optional solid full-height accent stripe on the left.
	// ----------------------------------------------------------------------------
	// 函数：GlassCard —— P59 Forza 风格 HUD 面板（替换旧玻璃卡）：右上 45° 切角硬边 + 深墨竖向渐变（顶部微亮）+ 顶部/左侧发丝高光 +
	//   底边暗线 + 可选左侧整高纯色强调条(Accent)；R 仅用于推导切角大小（约 0.8R，夹在 10..22），Shadow 参数保留但不画投影。
	// ----------------------------------------------------------------------------
	void GlassCard(float x, float y, float w, float h, float R, float A = 1.f, const FLinearColor& Accent = FLinearColor::Transparent, float Shadow = 1.f) const
	{
		(void)Shadow;
		if (w <= 0.f || h <= 0.f || A <= 0.001f) return;
		const float Cut = FMath::Clamp(R * 0.8f, 10.f, 22.f);
		ChamferFill(x, y, w, h, Cut, 0, FLinearColor(0.086f, 0.098f, 0.122f, 0.80f * A), FLinearColor(0.016f, 0.020f, 0.030f, 0.90f * A), true);
		// hairlines: bright top & left, faint right, dark bottom
		Tile(x, y, w - Cut, 1.f, WithA(HC::Paper, 0.20f * A));
		Tile(x, y, 1.f, h, WithA(HC::Paper, 0.13f * A));
		Tile(x + w - 1.f, y + Cut, 1.f, h - Cut, WithA(HC::Paper, 0.08f * A));
		Tile(x, y + h - 1.f, w, 1.f, FLinearColor(0.f, 0.f, 0.f, 0.45f * A));
		// chamfer bevel: a short accent slash riding the cut corner
		Line(x + w - Cut, y, x + w, y + Cut, WithA(Accent.A > 0.01f ? Accent : HC::Paper, 0.55f * A), 1.6f);
		if (Accent.A > 0.01f)
		{
			Tile(x, y, 5.f, h, WithA(Accent, 0.97f * A));
		}
	}

	// P59 Forza flat progress bar: square track + solid gradient fill + bright 2px leading edge (no pills, no gloss).
	// ----------------------------------------------------------------------------
	// 函数：CapsuleBar —— P59 扁平进度条（替换旧胶囊条）：直角暗轨道 + 直角两色渐变填充（长度 = clamp(Frac)*w）+ 填充头部 2px 高亮竖线 ──
	void CapsuleBar(float x, float y, float w, float h, float Frac, const FLinearColor& C0, const FLinearColor& C1, float TrackA = 1.f) const
	{
		if (w <= 0.f || h <= 0.f) return;
		Tile(x, y, w, h, FLinearColor(1.f, 1.f, 1.f, 0.13f * TrackA));
		Tile(x, y + h - 1.f, w, 1.f, FLinearColor(0.f, 0.f, 0.f, 0.35f * TrackA));
		const float Fw = FMath::Clamp(Frac, 0.f, 1.f) * w;
		if (Fw > 0.5f)
		{
			Tile(x, y, Fw, h, C0);
			Tile(x + Fw - FMath::Min(Fw, 3.f), y, FMath::Min(Fw, 3.f), h, WithA(C1, 0.95f));
			if (Fw > 6.f) Tile(x, y, Fw - 3.f, 1.f, WithA(FLinearColor::White, 0.22f));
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

// 函数：KeyCap —— P59 Forza 风格按键帽：直角深色小方块（顶部纸白发丝边、底部 2px 亮度边、左右细边）+ 等宽字体标签，返回下一个提示的起始 x 坐标 ──
inline float KeyCap(const FFuelHudPainter& P, float x, float y, const FString& Label)
{
	const float W = FMath::Max(30.f, P.TextW(Label, 12, 6) + 20.f);
	P.Tile(x, y, W, 26.f, FLinearColor(0.022f, 0.026f, 0.036f, 0.80f));
	P.Tile(x, y, W, 1.4f, WithA(HC::Paper, 0.36f));
	P.Tile(x, y + 24.4f, W, 1.6f, WithA(HC::Paper, 0.62f));
	P.Tile(x, y, 1.2f, 26.f, WithA(HC::Paper, 0.22f));
	P.Tile(x + W - 1.2f, y, 1.2f, 26.f, WithA(HC::Paper, 0.22f));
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
	// P59: 斜切方形色块取代旧圆形色片（Forza 硬边语言），顶部加一条强调色亮边
	P.ChamferFill(cx - 23.f, cy - 21.f, 46.f, 42.f, 13.f, 0, WithA(Accent, 0.26f), WithA(Accent, 0.10f), true);
	P.Line(cx - 23.f, cy - 21.f, cx + 23.f - 13.f, cy - 21.f, WithA(Accent, 0.85f), 1.8f);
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

// 函数：DrawBrand —— P59 左上角品牌角标：双橙色斜杠 + "FUEL" 窄黑体白字 + 橙色 "// AFTERBURN" + 副标题等宽小字 ──
inline void DrawBrand(const FFuelHudPainter& P)
{
	P.Parallelogram(92.f, 48.f, 5.f, 34.f, 7.f, HC::Orange);
	P.Parallelogram(102.f, 48.f, 5.f, 34.f, 7.f, HC::Orange);
	P.Text(TEXT("FUEL"), 124.f, 45.f, 25.f, HC::Paper, 5, 0, 1.5f, 0.5f);
	const float FW = P.TextW(TEXT("FUEL"), 25.f, 5);
	P.Text(TEXT("// AFTERBURN"), 124.f + FW + 10.f, 45.f, 25.f, HC::Orange, 5, 0, 1.5f, 0.5f);
	P.Text(FFuelLoc::T(TEXT("ORIGINAL TRIBUTE  //  UE 5.9 + BLENDER")), 125.f, 78.f, 11.f, WithA(HC::Paper, 0.50f), 6);
}

// 函数：DrawProfile —— 右上角玩家档案：积分数（FormatInt 千分位，窄黑体大字）与橙色斜切标记 + 已获奖牌数 / 总奖牌数 ──
inline void DrawProfile(const FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	int32 Medals = 0;
	for (int32 M : GM->Save->Medals) if (M > 0) ++Medals;
	const float RX = P.DW - 96.f;
	P.Text(Tracked(FFuelLoc::T(TEXT("CREDITS"))), RX, 46.f, 9.5f, WithA(HC::Paper, 0.50f), 6, 2);
	P.Text(FormatInt(GM->Save->Credits), RX, 58.f, 30.f, HC::Paper, 5, 2, 1.5f, 0.5f);
	const float MW = P.TextW(FFuelLoc::Tf(TEXT("MEDALS %d / %d"), Medals, 3 * FFuelEvents::Count()), 11.5f, 6);
	P.Parallelogram(RX - MW - 20.f, 104.f, 7.f, 9.f, 3.f, HC::Orange);
	P.Text(FFuelLoc::Tf(TEXT("MEDALS %d / %d"), Medals, 3 * FFuelEvents::Count()), RX, 102.f, 11.5f, HC::Orange, 6, 2);
}

// 函数：DrawWeatherChip —— P59 实时天气卡片：切角深墨平板 + 斜切天气图标 + "WEATHER // LIVE" 小标题 + 当前时间 + 窄体天气名 +
//   左下抓地力扁平进度条与右下百分比（取 GM->World->GetWeatherGrip()，夹到 0..1）+ 可选卡片下方附注──
inline void DrawWeatherChip(const FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float W, float H, const FLinearColor& Accent, const FString& Note = FString())
{
	if (!GM || !GM->World) return;
	const EFuelWeather Wx = GM->World->GetWeather();
	P.GlassCard(X, Y, W, H, 18.f, 1.f, FLinearColor::Transparent, 0.8f);
	P.Tile(X, Y, 4.f, H, Accent);
	DrawWeatherIcon(P, X + 44.f, Y + H * 0.5f, Wx, Accent);
	P.Text(Tracked(FFuelLoc::T(TEXT("WEATHER  //  LIVE"))), X + 80.f, Y + 9.f, 9.5f, WithA(HC::Paper, 0.48f), 6, 0, 1.f, 0.45f);
	P.Text(GM->World->GetTimeString(), X + W - 18.f, Y + 9.f, 11.5f, WithA(HC::Paper, 0.62f), 6, 2, 1.f, 0.45f);
	// P91-3：晴天但太阳已落山时显示“晴朗夜空 / CLEAR NIGHT”，避免夜间晴天仍写“晴朗天空”让人误以为白昼变暗
	const bool bClearNight = (Wx == EFuelWeather::Clear && GM->World->GetSunElevationDeg() < -1.f);
	P.Text(bClearNight ? FFuelLoc::T(TEXT("CLEAR NIGHT")) : FFuelText::WeatherName(Wx), X + 79.f, Y + 23.f, 25.f, HC::Paper, 5, 0, 1.5f, 0.5f);
	const float Grip = FMath::Clamp(GM->World ? GM->World->GetWeatherGrip() : 1.f, 0.f, 1.f);
	const int32 GripPct = FMath::RoundToInt(Grip * 100.f);
	P.Text(FFuelLoc::Tf(TEXT("GRIP %d%%"), GripPct), X + W - 18.f, Y + H - 32.f, 12.5f, Accent, 6, 2, 1.f, 0.4f);
	const float BarW = W - 80.f - 108.f;
	if (BarW > 30.f) P.CapsuleBar(X + 80.f, Y + H - 24.f, BarW, 6.f, Grip, WithA(Accent, 0.55f), Accent);
	if (!Note.IsEmpty()) P.Text(Note, X + 4.f, Y + H + 8.f, 12.f, WithA(HC::Paper, 0.70f), 6);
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
	// P96c：路线双层描边合并为一次三角带提交（旧版每段 2×FCanvasLineItem，140 段 ≈ 140+ line item，HUD Canvas RDG pass 大头）
	const int32 Step = FMath::Max(2, Tk.Samples.Num() / 140);
	{
		TArray<FCanvasUVTri> TRoute;
		TRoute.Reserve((Tk.Samples.Num() / Step + 2) * 8);
		auto AddThickSeg = [&](const FVector2D& A, const FVector2D& B, float Thick, const FLinearColor& Col)
		{
			const float Ht = Thick * 0.5f * P.S;
			const FVector2D PA(A.X * P.S, A.Y * P.S), PB(B.X * P.S, B.Y * P.S);
			FVector2D Dir = PB - PA;
			const float Len = Dir.Size();
			if (Len < 0.01f) return;
			Dir /= Len;
			const FVector2D Nrm(-Dir.Y * Ht, Dir.X * Ht);
			const FLinearColor Cc = P.Fade(Col);
			const FVector2D Q0 = PA + Nrm, Q1 = PA - Nrm, Q2 = PB - Nrm, Q3 = PB + Nrm;
			P.AddTri(TRoute, Q0, Cc, Q1, Cc, Q2, Cc);
			P.AddTri(TRoute, Q0, Cc, Q2, Cc, Q3, Cc);
		};
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const FLinearColor C = Pass == 0 ? WithA(HC::Ink, 0.55f) : WithA(Accent, 0.92f);
			const float T = Pass == 0 ? 8.f : 3.6f;
			FVector2D Prev = MP(Tk.Samples[0]);
			for (int32 i = Step; i <= Tk.Samples.Num(); i += Step)
			{
				const int32 Idx = FMath::Min(i, Tk.Samples.Num() - 1);
				const FVector2D Cur = MP(Tk.Samples[Idx]);
				AddThickSeg(Prev, Cur, T, C);
				Prev = Cur;
			}
		}
		P.FlushTris(TRoute);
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
