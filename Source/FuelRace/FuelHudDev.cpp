// ============================================================================
// 文件：FuelHudDev.cpp
// 所属模块：开发者模式 HUD 叠加层（准星 / 世界内问题标记 / 顶部开发者信息面板 / 选中标记详情 / 按键提示 / Toast）
// 文件职责：
//   - DrawDevOverlay：在开发者模式激活时替代常规赛车 HUD（DrawFuelHUD 最前面分派），只绘制：
//       * 世界内标记：把每条 FFuelDevMarker 的 Pos 用 ProjectWorldLocationToScreen 投到屏幕（设计空间 = 像素 / P.S），
//         画菱形编号 + 分类色标签 + 网格单元 + 当前相机距离；选中的标记画外圈高亮并在最后绘制以免被遮挡；
//       * 中心准星：分类色圆环 + 十字刻度 + 下方提示“M 标记问题 · 当前分类”；
//       * 左上信息面板：自由相机坐标/海拔/网格、漫游速度、标记数量与显隐状态、当前分类、三行操作提示；
//       * 选中标记详情卡：编号、分类、时间、网格/海拔/离路线/赛段、世界坐标与落点类型、最多三行备注（WrapText）；
//       * 底部按键提示条与 Toast（DevToastUntil 前显示，最后 0.5 秒淡出）。
//   - 所有坐标按 1920×1080 设计空间书写，由 FFuelHudPainter 负责分辨率适配；不修改全局 HUD 状态。
// ============================================================================

#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelHudInternal.h"
#include "FuelTypes.h"
#include "Engine/World.h"
#include "Misc/Paths.h"

namespace
{
	// ── 分类颜色：视觉橙 / 地形沙金 / 车辆青 / 物理紫 / UI 金 / 其他银 ──
	FLinearColor DevCatColor(int32 Index)
	{
		switch ((Index % FuelDevCategoryCount() + FuelDevCategoryCount()) % FuelDevCategoryCount())
		{
		case 0: return HC::Orange;
		case 1: return FLinearColor(0.88f, 0.66f, 0.32f, 1.f);
		case 2: return HC::Cyan;
		case 3: return FLinearColor(0.72f, 0.46f, 1.0f, 1.f);
		case 4: return HC::Gold;
		default: return HC::Silver;
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawDevOverlay —— 开发者模式 HUD 叠加层（详见文件头）
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawDevOverlay(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!P.Canvas) return;
	const float DW = P.DW, DH = P.DH;
	const float Cx = DW * 0.5f, Cy = DH * 0.5f;
	const FLinearColor CatCol = DevCatColor(DevCategoryIndex);
	const FLinearColor PanelFill(0.012f, 0.017f, 0.026f, 0.76f);

	// ======================= 1) 世界内问题标记 =======================
	if (bDevShowMarkers)
	{
		// 两遍绘制：先未选中，最后选中（高亮压在最上层）
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (const FFuelDevMarker& M : DevMarkers)
			{
				const bool bSel = (M.Id == DevSelectedMarker);
				if ((Pass == 0 && bSel) || (Pass == 1 && !bSel)) continue;
				FVector2D Screen;
				if (!ProjectWorldLocationToScreen(M.Pos, Screen)) continue;
				const float Sx = Screen.X / P.S;
				const float Sy = Screen.Y / P.S;
				if (Sx < -40.f || Sx > DW + 40.f || Sy < -40.f || Sy > DH + 40.f) continue;

				const FLinearColor Col = DevCatColor(FuelDevCategoryIndex(M.Category));
				const float R = bSel ? 12.f : 9.f;
				if (bSel)
				{
					P.Ring(Sx, Sy, R + 8.f, WithA(Col, 0.92f), 2.2f, 28);
					P.Ring(Sx, Sy, R + 15.f, WithA(Col, 0.28f), 1.4f, 28);
				}
				// 菱形外框
				const FLinearColor LineCol = WithA(Col, bSel ? 1.f : 0.9f);
				P.Line(Sx, Sy - R, Sx + R, Sy, LineCol, 2.2f);
				P.Line(Sx + R, Sy, Sx, Sy + R, LineCol, 2.2f);
				P.Line(Sx, Sy + R, Sx - R, Sy, LineCol, 2.2f);
				P.Line(Sx - R, Sy, Sx, Sy - R, LineCol, 2.2f);
				P.Disc(Sx, Sy, bSel ? 4.2f : 3.2f, Col, 12);

				const float DistM = (float)FVector::Dist(DevCamLoc, M.Pos) * 0.01f;
				const FString L1 = FString::Printf(TEXT("#%d  %s%s"), M.Id, *M.Category, bSel ? TEXT("  · 已选") : TEXT(""));
				const FString L2 = FString::Printf(TEXT("%s · %.0f m%s"), *M.Cell, DistM, M.bGrounded ? TEXT("") : TEXT(" · 视线"));
				const float BoxW = FMath::Max(P.TextW(L1, 13.f, 6), P.TextW(L2, 11.5f, 6)) + 20.f;
				const float BoxH = 38.f;
				float Bx = Sx + 14.f;
				// 右侧放不下则翻到左侧
				if (Bx + BoxW > DW - 8.f) Bx = Sx - 14.f - BoxW;
				const float By = Sy - BoxH * 0.5f;
				P.Panel(Bx, By, BoxW, BoxH, FLinearColor(0.008f, 0.012f, 0.02f, bSel ? 0.86f : 0.70f), WithA(Col, bSel ? 0.85f : 0.50f), 1.2f, 2.5f, Col);
				P.Text(L1, Bx + 12.f, By + 5.f, 13.f, HC::Paper, 6);
				P.Text(L2, Bx + 12.f, By + 21.f, 11.5f, WithA(HC::Paper, 0.72f), 6);
				// 选中标记：从准星到标记连一条细引导线
				if (bSel)
				{
					P.Line(Cx, Cy + 13.f, Sx, Sy, WithA(Col, 0.38f), 1.2f);
				}
			}
		}
	}

	// ======================= 2) 中心准星 =======================
	P.Disc(Cx, Cy, 2.4f, WithA(HC::Paper, 0.96f), 12);
	P.Ring(Cx, Cy, 13.f, WithA(CatCol, 0.88f), 1.8f, 32);
	P.Line(Cx - 25.f, Cy, Cx - 9.f, Cy, WithA(CatCol, 0.9f), 2.f);
	P.Line(Cx + 9.f, Cy, Cx + 25.f, Cy, WithA(CatCol, 0.9f), 2.f);
	P.Line(Cx, Cy - 25.f, Cx, Cy - 9.f, WithA(CatCol, 0.9f), 2.f);
	P.Line(Cx, Cy + 9.f, Cx, Cy + 25.f, WithA(CatCol, 0.9f), 2.f);
	P.Text(FString::Printf(TEXT("M 标记问题并自动截屏 · 当前分类 [%s]"), FuelDevCategoryName(DevCategoryIndex)),
		Cx, Cy + 34.f, 12.5f, WithA(HC::Paper, 0.80f), 2, 1);

	// ======================= 3) 左上开发者信息面板 =======================
	const float PX = 26.f, PY = 22.f;
	const float PW = FMath::Min(680.f, DW - 52.f);
	const float PH = 184.f;
	P.Panel(PX, PY, PW, PH, PanelFill, WithA(HC::Cyan, 0.42f), 1.5f, 4.f, HC::Orange);
	const float TX = PX + 18.f;
	P.Text(FText::FromString(TEXT("开发者模式  DEV MODE")).ToString(), TX, PY + 14.f, 19.f, HC::Orange, 5);
	P.Text(TEXT("F R E E   C A M  /  I S S U E   M A R K E R"), TX + 206.f, PY + 20.f, 10.5f, WithA(HC::Dim, 0.9f), 6);
	P.Text(FText::FromString(TEXT("F9 / Esc 退出")).ToString(), PX + PW - 16.f, PY + 17.f, 12.5f, HC::Cyan, 6, 2);

	const FString CellName = FFuelTerrain::SinaiGridNameCm(DevCamLoc.X, DevCamLoc.Y);
	const FString Row1 = FString::Printf(TEXT("相机  X %.0f m   Y %.0f m   海拔 %.1f m   网格 %s"),
		DevCamLoc.X * 0.01f, DevCamLoc.Y * 0.01f, DevCamLoc.Z * 0.01f, *CellName);
	const FString Row2 = FString::Printf(TEXT("速度 %.0f m/s（Shift ×8 加速）   标记 %d 个 · 显示%s   当前分类 [%s]"),
		DevSpeedMps, DevMarkers.Num(), bDevShowMarkers ? TEXT("开") : TEXT("关"), FuelDevCategoryName(DevCategoryIndex));
	P.Text(Row1, TX, PY + 46.f, 14.f, HC::Paper, 2);
	P.Text(Row2, TX, PY + 68.f, 14.f, WithA(HC::Paper, 0.88f), 2);
	P.Tile(TX, PY + 94.f, PW - 34.f, 1.f, WithA(HC::Paper, 0.16f));

	const FLinearColor HintCol = WithA(HC::Dim, 0.96f);
	P.Text(FText::FromString(TEXT("WASD 移动 · 鼠标 环视 · Space / E 上升 · Ctrl / Q 下降")).ToString(), TX, PY + 103.f, 12.5f, HintCol, 2);
	P.Text(FText::FromString(TEXT("Shift 加速 ×8 · 滚轮 调速 · M 标记并截屏 · N 切换分类")).ToString(), TX, PY + 126.f, 12.5f, HintCol, 2);
	P.Text(FText::FromString(TEXT("[ / ] 轮换并跳转标记 · Delete 删除 · G 显隐标记 · F2 画质")).ToString(), TX, PY + 149.f, 12.5f, HintCol, 2);

	// ======================= 4) 选中标记详情卡 =======================
	const FFuelDevMarker* Sel = nullptr;
	if (DevSelectedMarker != 0)
	{
		for (const FFuelDevMarker& M : DevMarkers)
		{
			if (M.Id == DevSelectedMarker) { Sel = &M; break; }
		}
	}
	if (Sel)
	{
		const FLinearColor Col = DevCatColor(FuelDevCategoryIndex(Sel->Category));
		const TArray<FString> NoteLines = [&]()
		{
			TArray<FString> Lines;
			const FString NoteText = Sel->Note.IsEmpty() ? FString(TEXT("（无备注）")) : Sel->Note;
			WrapText(P, NoteText, PW - 36.f, 13.f, 2, Lines);
			return Lines;
		}();
		const int32 ShowLines = FMath::Min(3, NoteLines.Num());
		const bool bHasShot = !Sel->Shot.IsEmpty();
		const float CX = PX;
		const float CY = PY + PH + 10.f;
		const float CH = 98.f + (bHasShot ? 20.f : 0.f) + ShowLines * 20.f;
		P.Panel(CX, CY, PW, CH, PanelFill, WithA(Col, 0.48f), 1.5f, 4.f, Col);
		P.Text(FString::Printf(TEXT("标记 #%d   %s"), Sel->Id, *Sel->Category), CX + 18.f, CY + 10.f, 16.f, Col, 6);
		P.Text(Sel->CreatedAt, CX + PW - 16.f, CY + 13.f, 11.5f, WithA(HC::Dim, 0.95f), 6, 2);
		const FString Line1 = FString::Printf(TEXT("网格 %s · 海拔 %.0f m · 离路线 %.0f m · 赛段 SS%02d"),
			*Sel->Cell, Sel->AltM, FMath::Max(0.f, Sel->OffRouteM), FMath::Clamp(Sel->StageIdx + 1, 1, 99));
		const FString Line2 = FString::Printf(TEXT("坐标 X %.0f / Y %.0f m · %s"),
			Sel->Pos.X * 0.01f, Sel->Pos.Y * 0.01f, Sel->bGrounded ? TEXT("落点：地表射线命中") : TEXT("落点：视线前方（未命中地面）"));
		P.Text(Line1, CX + 18.f, CY + 38.f, 13.f, HC::Paper, 2);
		P.Text(Line2, CX + 18.f, CY + 58.f, 12.5f, WithA(HC::Paper, 0.78f), 2);
		float DivY = CY + 80.f;
		if (bHasShot)
		{
			P.Text(FString::Printf(TEXT("截图：%s"), *FPaths::GetCleanFilename(Sel->Shot)), CX + 18.f, CY + 78.f, 12.f, WithA(HC::Cyan, 0.90f), 2);
			DivY += 20.f;
		}
		if (ShowLines > 0)
		{
			P.Tile(CX + 16.f, DivY, PW - 32.f, 1.f, WithA(HC::Paper, 0.12f));
			for (int32 I = 0; I < ShowLines; ++I)
			{
				P.Text(NoteLines[I], CX + 18.f, DivY + 8.f + I * 20.f, 13.f, WithA(HC::Paper, 0.94f), 2);
			}
			if (NoteLines.Num() > ShowLines)
			{
				P.Text(TEXT("…"), CX + PW - 20.f, DivY + 8.f + (ShowLines - 1) * 20.f, 13.f, HC::Dim, 2, 2);
			}
		}
	}

	// ======================= 5) 底部按键提示条 =======================
	{
		const FString Bar = FText::FromString(TEXT("F9 / Esc 退出自由视角  ·  M 标记并截屏  ·  N 分类  ·  [ / ] 跳转标记  ·  Delete 删除  ·  G 显隐标记  ·  F2 画质")).ToString();
		const float BW = P.TextW(Bar, 12.5f, 2) + 36.f;
		const float BX = DW * 0.5f - BW * 0.5f;
		const float BY = DH - 42.f;
		P.Panel(BX, BY, BW, 30.f, FLinearColor(0.008f, 0.012f, 0.02f, 0.62f), WithA(HC::Paper, 0.16f), 1.f);
		P.Text(Bar, DW * 0.5f, BY + 7.f, 12.5f, WithA(HC::Paper, 0.80f), 2, 1);
	}

	// ======================= 6) Toast 提示 =======================
	const UWorld* W = GetWorld();
	const double Now = W ? W->GetRealTimeSeconds() : 0.0;
	if (!DevToastText.IsEmpty() && Now < DevToastUntil)
	{
		const float Remain = (float)(DevToastUntil - Now);
		const float A = FMath::Clamp(Remain / 0.5f, 0.f, 1.f);
		const float TW = P.TextW(DevToastText, 15.f, 3) + 46.f;
		const float TX2 = DW * 0.5f - TW * 0.5f;
		const float TY2 = DH - 96.f;
		P.Panel(TX2, TY2, TW, 42.f, FLinearColor(0.012f, 0.016f, 0.024f, 0.88f * A), WithA(HC::Cyan, 0.5f * A), 1.5f, 3.f, WithA(HC::Orange, A));
		P.Text(DevToastText, DW * 0.5f, TY2 + 10.f, 15.f, WithA(HC::Paper, A), 3, 1);
	}
}
