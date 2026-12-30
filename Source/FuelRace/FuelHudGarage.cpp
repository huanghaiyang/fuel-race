// ============================================================================
// 文件：FuelHudGarage.cpp
// 所属模块：HUD / 车库与赛前设置界面（车库选车与涂装、调校工坊、零件箱、赛事环境设置、选项界面）
// 文件职责：
//   实现 AFuelPlayerController 的车库/设置类界面绘制：
//   - DrawGarage：车库展厅：左侧车辆列表卡（编号、名称、级别、标语，选中项高亮 + 橙色竖条）；左下 LIVERY 涂装面板（当前颜色名 +
//     最多 8 个颜色圆点，选中色加纸白圆环）；右侧统计面板上方发动机/轮胎/氮气三栏升级条（级别金块 + 价格或 MAX）；
//     统计面板 5 项条形图（ENGINE/NITRO/TOP SPEED/GRIP/HANDLING：区间归一化条 + 数值）；底部按键图例与展厅说明。
//   - DrawTune：P16 调校工坊：左侧车辆卡（车名、级别、当前激活预设名（匹配预设为青色，自定义为金色）、由调校派生的 9 项性能摘要：
//     动力、极速、抓地、转向、车身高度、弹簧、防倾杆、氮气、质量，带条形图）；右侧 BALANCE SHEET 8 根调校滑杆（选中行高亮，
//     围绕原厂中点的双向胶囊条：向上为橙金、向下为青色；中点刻度线、圆形滑块、数值文本、相对原厂的 ±% 或 STOCK 标签）；底部提示。
//   - DrawParts：P16 模块化零件箱：左侧车辆摘要卡（车名/级别/标语、由零件组装状态：已上线模块数与 10 个网格槽位在线绿点、
//     当前空气动力套件及质量倍率、积分余额）；右侧 2 列×N 行零件槽卡片（SLOT 编号、槽位名、当前选项名与描述、升级级别金块与下一级
//     价格/MAX LEVEL，或可切换选项计数 OPTION n/m）；底部按键图例。
//   - DrawEventEnv：P16/P28 赛前赛事环境设置：左侧赛事卡（赛事编号、名称、天气//副标题、赛事签名时间与天气、当前状态条：
//     金色“自定义覆盖生效”或绿色“遵循赛事签名”、发车线预览读数：时间/时段/天气/云量/风力/龙卷风/时间流速）；
//     右侧 8 行设置行（时段、天气、云量、风力、龙卷风、时间流速、重置环境、开始比赛）：行含名称、当前值与操作提示，
//     选中行高亮（开始比赛为绿色、重置为灰色、其余金色），底部按键图例。
//   - DrawOptions：选项界面：暂停时全屏压暗；左侧图形设置列表（964×708 面板，12 行滚动窗口显示 FFuelGraphics 的 RowCount 行，
//     每行：编号、标题、说明、0..1 能量条、右侧当前值与左右箭头；越界选择自动修正滚动；底部行范围读数 + 右侧比例滚动条）；
//     右侧实时渲染遥测面板（预设名与说明、FPS/帧耗时/输出分辨率、10 项活动渲染特性开关灯、8 个引擎实时控制台变量读数）；
//     底部按键图例与当前输入设备标识。
// ============================================================================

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
#include "FuelHudInternal.h"

// ----------------------------------------------------------------------------
// 函数：DrawGarage —— 车库主界面（详见文件头）：左列车辆卡片列表 + 涂装面板，右列升级条 + 车辆统计面板，底部图例与展厅提示。
//   GarageVehicle 为当前选中车辆，GarageColor 为选中涂装索引；升级条由 GarageUpgradeSlot 选中的部件槽高亮。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawGarage —— P59 Forza 风格车库主界面：页眉双斜切块 + 窄体大标题 GARAGE + 说明行；
//   左列车辆卡（540×152 切角面板：选中车 = 整卡实心品牌橙 + 深墨反白字（编号/车名窄体/级别/标语），未选中 = 深墨半透明 + 纸白字）；
//   左下 LIVERY 涂装面板（切角深墨板 + 顶部橙细线）：当前涂装名 + 8 个斜切方形色块（选中色 = 纸白斜切底板 + 橙侧条）；
//   右列上方升级条（ENGINE/TYRES/NITRO 三栏：选中栏 = 实心品牌橙斜切块 + 深墨字/深墨等级块，未选栏 = 暗格 + 金色等级块）；
//   右下统计面板（切角深墨板 + 顶部 5px 橙条 + 窄体车名）：5 项扁平属性条（橙→金渐变）；底部按键图例与展厅提示。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Orange);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("GARAGE")), 122.f, 96.f, 68.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("CHOOSE YOUR MACHINE  //  D-PAD UP/DOWN VEHICLE   D-PAD LEFT/RIGHT PAINT   A SAVE") : TEXT("CHOOSE YOUR MACHINE  //  W/S VEHICLE   A/D PAINT   TAB FINISH   ENTER SAVE")), 126.f, 176.f, 17.f, HC::Dim, 6);

	const int32 VC = FFuelVehicles::Count();
	// ── 车辆卡：选中车 = 整卡实心品牌橙（深墨反白字 + 底部深墨细条），未选中 = 深墨 58% ──
	// P86：车型扩到 8 台后，VC>4 自动切两列紧凑卡（4 行 × 2 列），避免列表越出屏幕/压住 LIVERY 面板。
	const float CX = 76.f, CY = 232.f, CH = 152.f, Gap = 14.f;
	const bool bCompact = VC > 4;
	const float CW = bCompact ? 263.f : 540.f;
	const float CardH = bCompact ? 114.f : CH;
	const float RowGap = bCompact ? 10.f : Gap;
	for (int32 i = 0; i < VC; ++i)
	{
		const FVehicleSpec& Sp = FFuelVehicles::Get(i);
		const float X = bCompact ? (CX + (i % 2) * (CW + 14.f)) : CX;
		const float Y = bCompact ? (CY + (i / 2) * (CardH + RowGap)) : (CY + i * (CH + Gap));
		const bool bSel = (GM->GarageVehicle == i);
		P.Panel(X, Y, CW, CardH, bSel ? WithA(HC::Orange, 0.96f) : WithA(HC::Ink, 0.58f), bSel ? FLinearColor::Transparent : WithA(HC::Paper, 0.12f), 1.1f, 0.f, FLinearColor::Transparent);
		if (bCompact)
		{
			if (bSel) P.Parallelogram(X + CW - 44.f, Y + 13.f, 9.f, 9.f, 4.f, HC::Ink);
			P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 16.f, Y + 10.f, 10.5f, bSel ? WithA(HC::Ink, 0.75f) : HC::Faint, 6);
			P.Text(FFuelLoc::T(Sp.Name), X + 15.f, Y + 25.f, 25.f, bSel ? HC::Ink : WithA(HC::Paper, 0.74f), 5, 0, bSel ? 0.f : 1.0f, 0.4f);
			P.Text(FFuelLoc::T(Sp.ClassLabel), X + 17.f, Y + 61.f, 12.5f, bSel ? WithA(HC::Ink, 0.86f) : WithA(HC::Orange, 0.92f), 6, 0, 0.6f, 0.3f);
			P.Text(FFuelLoc::T(Sp.Tagline), X + 17.f, Y + 84.f, 10.f, bSel ? WithA(HC::Ink, 0.70f) : HC::Dim, 2);
		}
		else
		{
			if (bSel) P.Parallelogram(X + CW - 64.f, Y + 18.f, 12.f, 12.f, 5.f, HC::Ink);
			P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 26.f, Y + 18.f, 13.f, bSel ? WithA(HC::Ink, 0.75f) : HC::Faint, 6);
			P.Text(FFuelLoc::T(Sp.Name), X + 25.f, Y + 36.f, 38.f, bSel ? HC::Ink : WithA(HC::Paper, 0.74f), 5, 0, bSel ? 0.f : 1.5f, 0.45f);
			P.Text(FFuelLoc::T(Sp.ClassLabel), X + 28.f, Y + 88.f, 17.f, bSel ? WithA(HC::Ink, 0.86f) : WithA(HC::Orange, 0.92f), 6, 0, 1.f, 0.35f);
			P.Text(FFuelLoc::T(Sp.Tagline), X + 28.f, Y + 116.f, 14.f, bSel ? WithA(HC::Ink, 0.70f) : HC::Dim, 2);
		}
	}

	// Palette
	const int32 GI = FMath::Clamp(GM->GarageVehicle, 0, VC - 1);
	const FVehicleSpec& Sp = FFuelVehicles::Get(GI);
	const int32 CI = FMath::Clamp(GM->GarageColor, 0, FMath::Max(0, Sp.Colors.Num() - 1));
	// ── 左下 LIVERY 涂装面板：切角深墨板 + 顶部橙细线；8 个斜切方形色块（选中色 = 纸白斜切底板 + 左侧橙条 + 内嵌色块）──
	const float PX = 76.f, PY = 734.f, PW = 540.f, PH = 258.f;
	P.Panel(PX, PY, PW, PH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(PX, PY, PW - 14.f, 2.f, HC::Orange);
	P.Text(Tracked(FFuelLoc::T(TEXT("LIVERY"))), PX + 26.f, PY + 20.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	// ── P72：质感名（金属/哑光/清漆/珠光/霓虹/缎面）显示在右上；Tab 循环切换 ──
	const int32 FinishIdx = GM->Save ? FuelPaint::ClampFinish(GM->Save->SelectedFinish) : 0;
	P.Text(FuelPaint::FinishName(FinishIdx), PX + PW - 24.f, PY + 18.f, 13.f, HC::Gold, 6, 2);
	P.Text(FFuelLoc::Tf(TEXT("%d COLORS"), Sp.Colors.Num()), PX + PW - 24.f, PY + 40.f, 11.f, HC::Dim, 6, 2);
	const FString ColorName = FFuelLoc::T(Sp.ColorNames.IsValidIndex(CI) ? Sp.ColorNames[CI] : FString(TEXT("CUSTOM")));
	P.Text(ColorName, PX + 25.f, PY + 40.f, 32.f, HC::Paper, 5, 0, 1.5f, 0.4f);
	const int32 ColCount = Sp.Colors.Num();
	for (int32 c = 0; c < ColCount && c < 8; ++c)
	{
		const float SXc = PX + 64.f + (c % 4) * 122.f;
		const float SYc = PY + 148.f + (c / 4) * 86.f;
		if (c == CI)
		{
			P.Parallelogram(SXc - 40.f, SYc - 28.f, 68.f, 56.f, 12.f, WithA(HC::Paper, 0.95f));
			P.Parallelogram(SXc - 34.f, SYc - 28.f, 8.f, 56.f, 12.f, HC::Orange);
			P.Parallelogram(SXc - 25.f, SYc - 18.f, 46.f, 36.f, 9.f, Sp.Colors[c]);
		}
		else
		{
			P.Parallelogram(SXc - 25.f, SYc - 18.f, 46.f, 36.f, 9.f, Sp.Colors[c]);
			P.Tile(SXc - 20.f, SYc + 22.f, 44.f, 2.f, WithA(Sp.Colors[c], 0.80f));
		}
	}

	// Stats panel (right)
	// P1/P59: upgrade strip (engine / tyres / nitro) above the stats panel - Q/E (pad LB/RB) select part, U (pad X) buy.
	const float RX = P.DW - 560.f, RY = 592.f, RW = 500.f, RH = 400.f;
	{
		// ── 升级条：ENGINE/TYRES/NITRO 三栏；选中栏 = 实心品牌橙斜切块 + 深墨字/深墨等级块，未选中 = 暗格 + 金色等级块 + 价格 ──
		const float UY = RY - 74.f, UH = 64.f;
		P.Panel(RX, UY, RW, UH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
		static const TCHAR* PartNames[3] = { TEXT("ENGINE"), TEXT("TYRES"), TEXT("NITRO") };
		for (int32 S = 0; S < 3; ++S)
		{
			const int32 Lv = GM->GetUpgradeLevel(GI, S);
			const bool bSel = (GM->GarageUpgradeSlot == S);
			const float X = RX + 14.f + S * 162.f;
			if (bSel) P.Parallelogram(X, UY + 10.f, 150.f, UH - 20.f, 10.f, WithA(HC::Orange, 0.96f));
			else P.Tile(X + 4.f, UY + 10.f, 146.f, UH - 20.f, WithA(HC::Paper, 0.06f));
			P.Text(FFuelLoc::T(PartNames[S]), X + 14.f + (bSel ? 4.f : 0.f), UY + 16.f, 12.5f, bSel ? WithA(HC::Ink, 0.82f) : HC::Dim, 6);
			for (int32 K = 0; K < 3; ++K) P.Tile(X + 14.f + (bSel ? 4.f : 0.f) + K * 20.f, UY + 37.f, 16.f, 8.f, K < Lv ? (bSel ? HC::Ink : HC::Gold) : (bSel ? WithA(HC::Ink, 0.25f) : WithA(HC::Paper, 0.16f)));
			const FString Cost = Lv >= 3 ? FFuelLoc::T(TEXT("MAX")) : FString::Printf(TEXT("%d"), GM->GetUpgradeCost(Lv));
			P.Text(Cost, X + 150.f - (bSel ? 2.f : 6.f), UY + 32.f, 15.f, bSel ? HC::Ink : (Lv >= 3 ? HC::Green : HC::Paper), 5, 2);
		}
	}
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(RX, RY, RW - 14.f, 5.f, HC::Orange);
	P.Text(FFuelLoc::T(Sp.Name), RX + 25.f, RY + 20.f, 38.f, HC::Paper, 5, 0, 1.5f, 0.4f);
	P.Text(FFuelLoc::T(Sp.ClassLabel), RX + 28.f, RY + 68.f, 16.f, HC::Orange, 6, 0, 1.f, 0.35f);

	struct FStatRow { const TCHAR* Label; float Val; float MinV; float MaxV; FString Txt; };
	const FStatRow Rows[5] =
	{
		{ TEXT("ENGINE"), Sp.EngineAccel, 9.0f, 14.0f, FFuelLoc::Tf(TEXT("%.1f M/S2"), Sp.EngineAccel) },
		{ TEXT("NITRO"), Sp.BoostAccel, 5.5f, 9.5f, FFuelLoc::Tf(TEXT("%.1f M/S2"), Sp.BoostAccel) },
		{ TEXT("TOP SPEED"), Sp.TopSpeed, 76.f, 90.f, FFuelLoc::Tf(TEXT("%.0f KM/H"), Sp.TopSpeed * 3.6f) },
		{ TEXT("GRIP"), Sp.Grip, 0.90f, 1.18f, FString::Printf(TEXT("%.2f"), Sp.Grip) },
		{ TEXT("HANDLING"), Sp.Handling, 0.80f, 1.20f, FString::Printf(TEXT("%.2f"), Sp.Handling) }
	};
	// ── 右侧车辆统计面板：5 项扁平属性条（暗轨道 + 橙→金渐变实心填充 + 头部 3px 亮边）+ 右侧窄体数值 ──
	const float BarX = RX + 190.f, BarW = 200.f;
	for (int32 r = 0; r < 5; ++r)
	{
		const float Y = RY + 114.f + r * 52.f;
		const float T = FMath::Clamp((Rows[r].Val - Rows[r].MinV) / (Rows[r].MaxV - Rows[r].MinV), 0.05f, 1.f);
		P.Text(Tracked(FFuelLoc::T(Rows[r].Label)), RX + 28.f, Y + 4.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
		P.Tile(BarX, Y + 8.f, BarW, 10.f, WithA(HC::Paper, 0.11f));
		P.Tile(BarX, Y + 8.f, BarW * T, 10.f, LerpC(HC::Orange, HC::Gold, T * 0.55f));
		P.Tile(BarX + BarW * T - 3.f, Y + 8.f, 3.f, 10.f, WithA(HC::Paper, 0.85f));
		P.Text(Rows[r].Txt, RX + RW - 24.f, Y + 2.f, 18.f, HC::Paper, 5, 2);
	}

	// Bottom prompt
	// ── 车库底部按键图例（手柄：D-PAD/LB-RB/X/A/B；键鼠：W/S/A/D/Q/E/U/T/P/ENTER）与展厅旋转预览提示 ──
	const float BY = P.DH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 96.f, BY, { { TEXT("D-PAD"), TEXT("VEHICLE / PAINT") }, { TEXT("LB/RB"), TEXT("PART") }, { TEXT("X"), TEXT("UPGRADE") }, { TEXT("A"), TEXT("SAVE & BACK") }, { TEXT("B"), TEXT("SAVE & BACK") } }, true);
	}
	else
	{
		DrawLegend(P, 96.f, BY, { { TEXT("W/S"), TEXT("VEHICLE") }, { TEXT("A/D"), TEXT("PAINT") }, { TEXT("Q/E"), TEXT("PART") }, { TEXT("U"), TEXT("UPGRADE") }, { TEXT("T"), TEXT("TUNE") }, { TEXT("P"), TEXT("PARTS") }, { TEXT("ENTER"), TEXT("SAVE & BACK") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("LIVE SHOWROOM  //  ROTATING PREVIEW")), P.DW - 96.f, BY + 7.f, 13.f, WithA(HC::Paper, 0.45f), 6, 2);
}


// =====================================================================================================================
// P16: garage tuning workshop / parts bin / pre-event environment setup screens
// =====================================================================================================================
// ----------------------------------------------------------------------------
// 函数：DrawTune —— P16 调校工坊（详见文件头）：读取当前车(GarageVehicle)的调校快照，MatchPreset 判断是否匹配某个预设；
//   左列车辆卡 + 激活预设条 + 9 项派生性能摘要（前 8 项带条形图）；右列 BALANCE SHEET 面板绘制 FuelTune::NumSliders 根滑杆，
//   TuneSlider 为当前选中行。底部按键图例（手柄 D-PAD/Y/X/B；键鼠 W/S/A/D/TAB/R/ENTER）与实时保存提示。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawTune(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	DrawBrand(P);
	DrawProfile(P, GM);

	const int32 V = FMath::Clamp(GM->GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const FVehicleSpec& Sp = FFuelVehicles::Get(V);
	const FVehicleTuning Tn = GM->GetTuningFor(V);
	const int32 PresetIdx = FuelTune::MatchPreset(&GM->Save->VehicleTune[V * FuelTune::NumSliders]);
	const int32 Sel = FMath::Clamp(GM->TuneSlider, 0, FuelTune::NumSliders - 1);

	// ── P59 调校页标题区：双橙色斜切块 + GARAGE // CHASSIS SETUP 小标题 + 窄体 TUNING WORKSHOP 大字 + 操作提示 ──
	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Orange);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("GARAGE  //  CHASSIS SETUP")), 124.f, 96.f, 14.f, HC::Orange, 6, 0, 1.2f, 0.5f);
	P.Text(FFuelLoc::T(TEXT("TUNING WORKSHOP")), 122.f, 118.f, 62.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN SLIDER   D-PAD LEFT/RIGHT ADJUST   Y PRESET   X STOCK   B BACK") : TEXT("W/S SLIDER   A/D ADJUST   TAB PRESET   R STOCK   ENTER BACK")), 126.f, 194.f, 16.f, HC::Dim, 6);

	// ---- left: vehicle card + derived setup summary ----
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	// ── 左侧车辆卡：切角深墨板 + 左侧橙条；编号/名称（窄体）/级别；激活预设条（扁平暗带 + 左色条：匹配预设青，自定义金）──
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.2f, 4.f, HC::Orange);
	P.Text(FString::Printf(TEXT("0%d"), V + 1), LX + 28.f, LY + 22.f, 14.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(Sp.Name), LX + 25.f, LY + 40.f, 44.f, HC::Paper, 5, 0, 2.f, 0.45f);
	P.Text(FFuelLoc::T(Sp.ClassLabel), LX + 28.f, LY + 102.f, 17.f, HC::Orange, 6, 0, 1.f, 0.35f);
	{
		const FString PresetStr = PresetIdx >= 0 ? FuelTune::PresetName(PresetIdx) : FFuelLoc::T(TEXT("CUSTOM SETUP"));
		const FLinearColor PC = PresetIdx >= 0 ? HC::Cyan : HC::Gold;
		P.ChamferFill(LX + 26.f, LY + 140.f, LW - 52.f, 44.f, 10.f, 0, WithA(PC, 0.16f), WithA(PC, 0.06f), true);
		P.Tile(LX + 26.f, LY + 140.f, 4.f, 44.f, PC);
		P.Text(Tracked(FFuelLoc::T(TEXT("ACTIVE PRESET"))), LX + 44.f, LY + 155.f, 10.f, WithA(PC, 0.90f), 6);
		P.Text(PresetStr, LX + LW - 30.f, LY + 146.f, 24.f, PC, 5, 2, 1.5f, 0.4f);
	}
	struct FSumRow { FString Label; FString Val; float Frac; };
	TArray<FSumRow> Sum;
	const float MassKg = Sp.Mass * Tn.MassScale;
	Sum.Add({ FFuelLoc::T(TEXT("POWER")), FString::Printf(TEXT("x%.2f"), Tn.Power), FMath::Clamp((Tn.Power - 0.85f) / 0.30f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("TOP SPEED")), FString::Printf(TEXT("%.0f KM/H"), Sp.TopSpeed * Tn.TopSpeed * 3.6f), FMath::Clamp((Tn.TopSpeed - 0.92f) / 0.16f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("GRIP")), FString::Printf(TEXT("x%.2f"), Tn.Grip), FMath::Clamp((Tn.Grip - 0.85f) / 0.30f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("STEERING")), FString::Printf(TEXT("x%.2f"), Tn.Steering), FMath::Clamp((Tn.Steering - 0.85f) / 0.30f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("RIDE HEIGHT")), FuelTune::FormatNorm(FuelTune::RideHeight, 0.5f + Tn.RideHeightCm / 6.f), FMath::Clamp(0.5f + Tn.RideHeightCm / 6.f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("SPRINGS")), FString::Printf(TEXT("x%.2f"), Tn.SpringRate), FMath::Clamp((Tn.SpringRate - 0.80f) / 0.50f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("ANTI-ROLL")), FString::Printf(TEXT("x%.2f"), Tn.AntiRoll), FMath::Clamp((Tn.AntiRoll - 0.70f) / 0.70f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("NITRO")), FString::Printf(TEXT("x%.2f"), Tn.Boost), FMath::Clamp((Tn.Boost - 0.85f) / 0.30f, 0.f, 1.f) });
	Sum.Add({ FFuelLoc::T(TEXT("MASS")), FString::Printf(TEXT("%.0f KG"), MassKg), Tn.MassScale < 0.999f ? 0.35f : 0.5f });
	{
		// ── 性能摘要列表：每行 56 高（标签 + 300 宽条形图 + 右侧数值），由调校系数换算归一化比例（前 8 项画条，质量只显示数值）──
		const float SY = LY + 206.f;
		for (int32 i = 0; i < Sum.Num(); ++i)
		{
			const float Y = SY + i * 56.f;
			P.Text(Tracked(Sum[i].Label), LX + 28.f, Y + 2.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
			P.Tile(LX + 28.f, Y + 24.f, 300.f, 8.f, WithA(HC::Paper, 0.11f));
			if (i < 8) P.Tile(LX + 28.f, Y + 24.f, 300.f * FMath::Clamp(Sum[i].Frac, 0.02f, 1.f), 8.f, LerpC(HC::Orange, HC::Gold, 0.35f));
			P.Text(Sum[i].Val, LX + LW - 28.f, Y, 19.f, HC::Paper, 5, 2);
		}
	}

	// ---- right: the 8 sliders ----
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(RX, RY, RW - 14.f, 5.f, HC::Orange);
	// ── 右侧 BALANCE SHEET 面板：顶部标题、0.5=原厂规格/0.0 与 1.0=极限 的说明行，下面逐根滑杆 ──
	P.Text(Tracked(FFuelLoc::T(TEXT("BALANCE SHEET"))), RX + 32.f, RY + 24.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::T(TEXT("0.5 = FACTORY SPEC    0.0 / 1.0 = LIMIT")), RX + RW - 32.f, RY + 24.f, 12.f, HC::Faint, 6, 2);

	// ── 滑杆行循环（每行 78 高）：选中行 = 整行实心品牌橙斜切块 + 深墨反白文字；中间围绕原厂中点绘制向上(橙金)/向下(青)扁平偏差条（选中行改深墨）+ 中点刻线；
	//    斜切方形滑块；右侧窄体大号当前值与 ±% 标签 ──
	const float RowH = 78.f, Top = RY + 66.f;
	const float BarX = RX + 300.f, BarW = 620.f;
	for (int32 i = 0; i < FuelTune::NumSliders; ++i)
	{
		const float Y = Top + i * RowH;
		const bool bSel = (i == Sel);
		const float Norm = FMath::Clamp(GM->Save->VehicleTune[V * FuelTune::NumSliders + i], 0.f, 1.f);
		const float Delta = FuelTune::DeltaFromNorm(i, Norm);
		if (bSel)
		{
			P.Parallelogram(RX + 14.f, Y - 4.f, RW - 28.f, RowH - 10.f, 16.f, WithA(HC::Orange, 0.96f));
		}
		P.Text(FuelTune::SliderName(i), RX + 42.f, Y + 14.f, 24.f, bSel ? HC::Ink : WithA(HC::Paper, 0.78f), bSel ? 5 : 2);
		P.Text(FString::Printf(TEXT("0%d"), i + 1), RX + 42.f, Y + 1.f, 11.f, bSel ? WithA(HC::Ink, 0.75f) : HC::Faint, 6);

		// flat track + fill around the stock centre
		const float BY = Y + 32.f;
		P.Tile(BarX, BY, BarW, 14.f, bSel ? WithA(HC::Ink, 0.24f) : WithA(HC::Paper, 0.10f));
		const float MidX = BarX + BarW * 0.5f;
		if (Delta >= 0.f)
		{
			P.Tile(MidX, BY, FMath::Max(8.f, BarW * 0.5f * Delta), 14.f, bSel ? HC::Ink : LerpC(HC::Orange, HC::Gold, 0.45f));
		}
		else
		{
			P.Tile(MidX - FMath::Max(8.f, -BarW * 0.5f * Delta), BY, FMath::Max(8.f, -BarW * 0.5f * Delta), 14.f, bSel ? WithA(HC::Ink, 0.80f) : HC::Cyan);
		}
		P.Line(MidX, BY - 5.f, MidX, BY + 19.f, bSel ? WithA(HC::Ink, 0.65f) : WithA(HC::Paper, 0.55f), 1.6f);
		// ── 滑块：斜切方块（选中行 = 深墨斜块 + 橙色中心条；未选中 = 纸白斜块 + 墨色中心条）位置 = BarX + BarW*Norm ──
		const float ThumbX = BarX + BarW * Norm;
		P.Parallelogram(ThumbX - 13.f, BY - 5.f, 14.f, 24.f, 6.f, bSel ? HC::Ink : HC::Paper);
		P.Parallelogram(ThumbX - 6.f, BY + 1.f, 3.f, 12.f, 1.5f, bSel ? HC::Orange : HC::Ink);

		const FString ValStr = FuelTune::FormatNorm(i, Norm);
		P.Text(ValStr, RX + RW - 34.f, Y + 10.f, 28.f, bSel ? HC::Ink : WithA(HC::Paper, 0.82f), 5, 2);
		// +/- delta against the stock value, colour-coded
		const FString DeltaStr = FMath::Abs(Delta) < 0.005f ? FFuelLoc::T(TEXT("STOCK")) : FString::Printf(TEXT("%s%.0f%%"), Delta > 0.f ? TEXT("+") : TEXT(""), Delta * 100.f);
		P.Text(DeltaStr, RX + RW - 34.f, Y + 45.f, 12.f, bSel ? (FMath::Abs(Delta) < 0.005f ? WithA(HC::Ink, 0.60f) : HC::Ink) : (FMath::Abs(Delta) < 0.005f ? HC::Faint : (Delta > 0.f ? HC::Gold : HC::Cyan)), 6, 2);
	}

	// bottom prompt
	const float BY2 = P.DH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("D-PAD"), TEXT("SELECT / ADJUST") }, { TEXT("Y"), TEXT("NEXT PRESET") }, { TEXT("X"), TEXT("STOCK TUNING") }, { TEXT("B"), TEXT("BACK") } }, true);
	}
	else
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("W/S"), TEXT("SELECT") }, { TEXT("A/D"), TEXT("ADJUST") }, { TEXT("TAB"), TEXT("NEXT PRESET") }, { TEXT("R"), TEXT("STOCK TUNING") }, { TEXT("ENTER"), TEXT("BACK") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("CHANGES ARE LIVE  //  SAVED TO YOUR PROFILE")), P.DW - 96.f, BY2 + 7.f, 13.f, WithA(HC::Paper, 0.45f), 6, 2);
}

// ----------------------------------------------------------------------------
// 函数：DrawParts —— P16 模块化零件箱界面（详见文件头）：左列车辆摘要 + 组装模块在线状态（FuelParts::MeshSlotCount 个槽位）+
//   当前空气动力套件与质量倍率 + 积分；右列 FuelParts::Count 个零件槽卡片（2 列网格，PartsSlot 为当前选中槽），
//   可升级槽显示 3 级金块与下一级价格（积分不足显示红色），可选槽显示 OPTION n/m。底部按键图例与“未来零件可直接落入”提示。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawParts(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	DrawBrand(P);
	DrawProfile(P, GM);

	const int32 V = FMath::Clamp(GM->GarageVehicle, 0, FFuelVehicles::Count() - 1);
	const FVehicleSpec& Sp = FFuelVehicles::Get(V);
	const int32 Sel = FMath::Clamp(GM->PartsSlot, 0, FuelParts::Count - 1);

	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Cyan);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Cyan);
	P.Text(FFuelLoc::T(TEXT("GARAGE  //  MODULAR ASSEMBLY")), 124.f, 96.f, 14.f, HC::Cyan, 6, 0, 1.2f, 0.5f);
	// ── P59 零件箱标题区：双青色斜切块 + 小标题 + 窄体 PARTS BIN 大字 + 操作提示 ──
	P.Text(FFuelLoc::T(TEXT("PARTS BIN")), 122.f, 118.f, 62.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN SLOT   D-PAD LEFT/RIGHT OPTION   A EQUIP / BUY   B BACK") : TEXT("W/S SLOT   A/D OPTION   ENTER EQUIP / BUY   ESC BACK")), 126.f, 194.f, 16.f, HC::Dim, 6);

	// left summary card
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.2f, 4.f, HC::Cyan);
	P.Text(FString::Printf(TEXT("0%d"), V + 1), LX + 28.f, LY + 22.f, 14.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(Sp.Name), LX + 25.f, LY + 40.f, 44.f, HC::Paper, 5, 0, 2.f, 0.45f);
	P.Text(FFuelLoc::T(Sp.ClassLabel), LX + 28.f, LY + 102.f, 17.f, HC::Cyan, 6, 0, 1.f, 0.35f);
	P.Text(FFuelLoc::T(Sp.Tagline), LX + 28.f, LY + 130.f, 14.f, HC::Dim, 2);
	{
		// ── 组装状态：若玩家车辆由零件组装（IsPartAssembled）显示在线模块数（绿色），否则显示 REFERENCE MESH；逐槽位画在线(绿点)/离线(灰点) ──
		const int32 Assembled = (GM->Player && GM->Player->IsPartAssembled()) ? GM->Player->GetPartComponentCount() : 0;
		P.Text(FFuelLoc::T(TEXT("ASSEMBLED FROM PARTS")), LX + 28.f, LY + 186.f, 13.f, HC::Dim, 6);
		P.Text(Assembled > 0 ? FFuelLoc::Tf(TEXT("%d MODULES ONLINE"), Assembled) : FFuelLoc::T(TEXT("REFERENCE MESH")), LX + 28.f, LY + 208.f, 22.f, Assembled > 0 ? HC::Green : HC::Faint, 3);
		for (int32 S = 0; S < FuelParts::MeshSlotCount(); ++S)
		{
			const float SX = LX + 28.f + (S % 2) * 236.f;
			const float SY = LY + 256.f + (S / 2) * 34.f;
			const bool bOn = Assembled > S;
			P.Disc(SX + 7.f, SY + 9.f, 4.5f, bOn ? HC::Green : WithA(HC::Paper, 0.18f));
			P.Text(FuelParts::MeshSlotName(S), SX + 20.f, SY, 15.f, bOn ? WithA(HC::Paper, 0.85f) : HC::Faint, 6);
		}
	}
	{
		const float CX = LX + 26.f, CY = LY + 420.f, CW = LW - 52.f, CH = 62.f;
		// ── 当前空气动力套件栏（青色高亮）：套件名 + 该套件对应的调校质量倍率 × 质量标签 ──
		const int32 Aero = GM->GetPartOption(V, FuelParts::AeroKit);
		P.ChamferFill(CX, CY, CW, CH, 10.f, 0, WithA(HC::Cyan, 0.16f), WithA(HC::Cyan, 0.06f), true);
		P.Tile(CX, CY, 4.f, CH, HC::Cyan);
		P.Text(Tracked(FFuelLoc::T(TEXT("ACTIVE AERO PACK"))), CX + 20.f, CY + 13.f, 10.f, WithA(HC::Cyan, 0.90f), 6);
		P.Text(FuelParts::OptionName(FuelParts::AeroKit, Aero), CX + 20.f, CY + 28.f, 22.f, HC::Paper, 5);
		P.Text(FString::Printf(TEXT("%.3f x %s"), FuelTune::DecodeTuning(&GM->Save->VehicleTune[V * FuelTune::NumSliders], Aero).MassScale, *FFuelLoc::T(TEXT("MASS"))), CX + CW - 18.f, CY + 34.f, 14.f, HC::Dim, 6, 2);
	}
	P.Text(Tracked(FFuelLoc::T(TEXT("CREDITS"))), LX + 28.f, LY + LH - 70.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FormatInt(GM->Save->Credits), LX + 28.f, LY + LH - 52.f, 34.f, HC::Gold, 5);

	// right: part slot cards (2 columns x 3 rows)
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(RX, RY, RW - 14.f, 5.f, HC::Cyan);
	// ── P59 零件槽网格：2 列 × Rows 行等分面板；选中卡 = 整卡实心青色（深墨反白字，类 Forza 青色 tile），未选中 = 深墨 56% ──
	const int32 Cols = 2, Rows = (FuelParts::Count + 1) / 2;
	const float Gap = 14.f;
	const float CardW = (RW - 2 * 24.f - Gap) / Cols;
	const float CardH = (RH - 2 * 24.f - (Rows - 1) * Gap) / Rows;
	for (int32 Slot = 0; Slot < FuelParts::Count; ++Slot)
	{
		const int32 C = Slot % Cols, R = Slot / Cols;
		const float X = RX + 24.f + C * (CardW + Gap);
		const float Y = RY + 24.f + R * (CardH + Gap);
		const bool bSel = (Slot == Sel);
		const int32 Opt = GM->GetPartOption(V, Slot);
		const int32 Track = FuelParts::UpgradeTrackForSlot(Slot);
		const int32 Lv = Track >= 0 ? GM->GetUpgradeLevel(V, Track) : 0;
		P.Panel(X, Y, CardW, CardH, bSel ? WithA(HC::Cyan, 0.94f) : WithA(HC::Ink, 0.56f), bSel ? FLinearColor::Transparent : WithA(HC::Paper, 0.12f), 1.1f, 0.f, FLinearColor::Transparent);
		P.Text(FString::Printf(TEXT("SLOT 0%d"), Slot + 1), X + 24.f, Y + 18.f, 12.f, bSel ? WithA(HC::Ink, 0.72f) : HC::Faint, 6);
		P.Text(FuelParts::SlotName(Slot), X + 23.f, Y + 38.f, 30.f, bSel ? HC::Ink : WithA(HC::Paper, 0.78f), 5);
		P.Text(FuelParts::OptionName(Slot, Opt), X + 24.f, Y + 84.f, 20.f, bSel ? WithA(HC::Ink, 0.88f) : WithA(HC::Paper, 0.70f), bSel ? 5 : 2);
		P.Text(FuelParts::OptionDesc(Slot, Opt), X + 24.f, Y + 118.f, 14.f, bSel ? WithA(HC::Ink, 0.74f) : HC::Dim, 2);
		if (Track >= 0)
		{
			for (int32 K = 0; K < 3; ++K) P.Tile(X + 24.f + K * 30.f, Y + CardH - 38.f, 24.f, 9.f, K < Lv ? (bSel ? HC::Ink : HC::Gold) : (bSel ? WithA(HC::Ink, 0.24f) : WithA(HC::Paper, 0.16f)));
			const FString Cost = Lv >= 3 ? FFuelLoc::T(TEXT("MAX LEVEL")) : FFuelLoc::Tf(TEXT("NEXT LEVEL  %d CR"), GM->GetUpgradeCost(Lv));
			P.Text(Cost, X + CardW - 24.f, Y + CardH - 44.f, 15.f, bSel ? HC::Ink : (Lv >= 3 ? HC::Green : (GM->Save->Credits >= GM->GetUpgradeCost(Lv) ? HC::Paper : HC::Red)), 6, 2);
		}
		else
		{
			const int32 Opts = FMath::Max(1, FuelParts::OptionCount(Slot));
			P.Text(FFuelLoc::Tf(TEXT("OPTION %d / %d"), Opt + 1, Opts), X + 24.f, Y + CardH - 44.f, 14.f, bSel ? WithA(HC::Ink, 0.78f) : (Opts > 1 ? HC::Cyan : HC::Faint), 6);
			if (bSel && Opts > 1) P.Text(FFuelLoc::T(TEXT("A/D  SWITCH PACK")), X + CardW - 24.f, Y + CardH - 44.f, 13.f, WithA(HC::Ink, 0.72f), 6, 2);
		}
	}

	const float BY2 = P.DH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("D-PAD"), TEXT("SLOT / OPTION") }, { TEXT("A"), TEXT("EQUIP / BUY") }, { TEXT("Y"), TEXT("NEXT OPTION") }, { TEXT("B"), TEXT("BACK") } }, true);
	}
	else
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("W/S"), TEXT("SLOT") }, { TEXT("A/D"), TEXT("OPTION") }, { TEXT("ENTER"), TEXT("EQUIP / BUY") }, { TEXT("TAB"), TEXT("NEXT OPTION") }, { TEXT("ESC"), TEXT("BACK") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("FUTURE PARTS DROP INTO THESE SLOTS")), P.DW - 96.f, BY2 + 7.f, 13.f, WithA(HC::Paper, 0.45f), 6, 2);
}

// ----------------------------------------------------------------------------
// 函数：DrawEventEnv —— P16/P28 赛前赛事环境设置页（详见文件头）：BuildEventEnv() 得到最终将生效的环境（自定义或赛事签名）；
//   左列赛事卡（签名时间/天气、自定义覆盖状态条、发车线预览读数）；右列 8 行设置行（时段、天气、云量、风力、龙卷风、时间流速、
//   重置环境、开始比赛），EnvRow 为当前选中行，行右侧显示当前值与操作提示。底部按键图例与“赛事开始时生效”提示。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawEventEnv(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->Save) return;
	DrawBrand(P);
	DrawProfile(P, GM);

	const int32 EI = FMath::Clamp(GM->EventIndex, 0, FFuelEvents::Count() - 1);
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	const FFuelEventEnv Env = GM->BuildEventEnv();
	const int32 Sel = FMath::Clamp(GM->EnvRow, 0, AFuelGameMode::EnvRowCount() - 1);

	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Gold);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Gold);
	P.Text(FFuelLoc::T(TEXT("EVENT  //  BEFORE THE GREEN LIGHT")), 124.f, 96.f, 14.f, HC::Gold, 6, 0, 1.2f, 0.5f);
	// ── P59 环境设置页标题区：双金色斜切块 + 小标题 + 窄体 EVENT SETUP 大字 + 操作提示 ──
	P.Text(FFuelLoc::T(TEXT("EVENT SETUP")), 122.f, 118.f, 62.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN ROW   D-PAD LEFT/RIGHT ADJUST   A CYCLE / CONFIRM   X RESET   B BACK") : TEXT("W/S ROW   A/D ADJUST   ENTER CYCLE / CONFIRM   R RESET   ESC BACK")), 126.f, 194.f, 16.f, HC::Dim, 6);

	// left: event card
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.2f, 4.f, Def.Accent);
	P.Text(FFuelLoc::Tf(TEXT("EVENT %02d / %02d"), EI + 1, FFuelEvents::Count()), LX + 28.f, LY + 22.f, 12.f, WithA(Def.Accent, 0.95f), 6, 0, 1.2f, 0.4f);
	P.Text(FFuelLoc::T(Def.Name), LX + 25.f, LY + 40.f, 42.f, HC::Paper, 5, 0, 2.f, 0.45f);
	P.Text(FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle)), LX + 28.f, LY + 102.f, 16.f, Def.Accent, 6, 0, 1.f, 0.35f);
	{
		// ── 赛事签名区块：赛事默认时间（格式化小时 + 时段名）与签名天气 ──
		const EFuelWeather SigW = Def.Weather;
		P.Text(Tracked(FFuelLoc::T(TEXT("EVENT SIGNATURE"))), LX + 28.f, LY + 156.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
		P.Text(FuelEnv::FormatHour(GM->GetEventDefaultHour(EI)) + TEXT("  ·  ") + FuelEnv::PhaseName(GM->GetEventDefaultHour(EI)), LX + 28.f, LY + 178.f, 26.f, HC::Paper, 5);
		P.Text(FFuelText::WeatherName(SigW), LX + 28.f, LY + 216.f, 20.f, WithA(Def.Accent, 0.95f), 6);
	}
	// live status chip: custom override vs signature
	{
		// ── 状态条：自定义覆盖生效时为金色，遵循赛事签名时为绿色（扁平斜切暗带 + 左色条）──
		const FLinearColor SC = Env.bCustom ? HC::Gold : HC::Green;
		P.ChamferFill(LX + 26.f, LY + 276.f, LW - 52.f, 54.f, 12.f, 0, WithA(SC, 0.16f), WithA(SC, 0.06f), true);
		P.Tile(LX + 26.f, LY + 276.f, 4.f, 54.f, SC);
		P.Text(Env.bCustom ? FFuelLoc::T(TEXT("CUSTOM OVERRIDE ACTIVE")) : FFuelLoc::T(TEXT("FOLLOWING EVENT SIGNATURE")), LX + 46.f, LY + 292.f, 20.f, SC, 5);
		P.Text(Env.bCustom ? FFuelLoc::T(TEXT("EDITED ON THIS SCREEN")) : FFuelLoc::T(TEXT("EDIT ANY ROW TO CUSTOMISE")), LX + LW - 28.f, LY + 296.f, 12.f, WithA(SC, 0.8f), 6, 2);
	}
	// preview readout: what the stage will look like
	{
		// ── 发车线预览：显示起跑时将采用的时间/时段/天气/云量偏差/风力倍率/龙卷风模式/时间流速 ──
		const float SY = LY + 362.f;
		P.Text(Tracked(FFuelLoc::T(TEXT("AT THE START LINE"))), LX + 28.f, SY, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
		const float HourNow = Env.bCustom ? Env.Hour : GM->GetEventDefaultHour(EI);
		const EFuelWeather WNow = Env.bCustom ? Env.Weather : Def.Weather;
		P.Text(FuelEnv::FormatHour(HourNow), LX + 28.f, SY + 22.f, 46.f, HC::Paper, 5);
		P.Text(FuelEnv::PhaseName(HourNow), LX + 200.f, SY + 42.f, 20.f, HC::Gold, 6);
		P.Text(FFuelText::WeatherName(WNow), LX + 28.f, SY + 94.f, 24.f, HC::Paper, 5);
		P.Text(FFuelLoc::Tf(TEXT("CLOUDS %+.0f%%   WIND %d%%"), Env.CloudBias * 100.f, FMath::RoundToInt(Env.WindScale * 100.f)), LX + 28.f, SY + 136.f, 15.f, HC::Dim, 6);
		P.Text(FFuelLoc::Tf(TEXT("TORNADO  %s"), *FuelEnv::TornadoModeName(Env.Tornado)), LX + 28.f, SY + 164.f, 15.f, Env.Tornado == 0 ? HC::Faint : HC::Orange, 6);
		P.Text(FFuelLoc::Tf(TEXT("TIME SPEED  %s"), *FuelEnv::TimeScaleName(Env.bCustom ? Env.TimeScale : 1.f)), LX + 28.f, SY + 190.f, 15.f, HC::Dim, 6);
		// ── P78：发车位预览（与右侧 GRID ORDER 行一致）──
		const int32 GridSel = FMath::Clamp(GM->Save->PlayerGridSlot, -1, GM->GetDriversTotal() - 1);
		P.Text(GridSel < 0 ? FFuelLoc::T(TEXT("GRID  RANDOM")) : FFuelLoc::Tf(TEXT("GRID  P%d / %d"), GridSel + 1, GM->GetDriversTotal()), LX + 28.f, SY + 220.f, 15.f, WithA(HC::Paper, 0.78f), 6);
	}

	// right: setup rows
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(RX, RY, RW - 14.f, 5.f, HC::Gold);
	struct FEnvRowDef { const TCHAR* Label; FString Value; FString Hint; bool bAction; };
	const float HourV = Env.bCustom ? Env.Hour : GM->GetEventDefaultHour(EI);
	const EFuelWeather WeatherV = Env.bCustom ? Env.Weather : Def.Weather;
	// ── 构造 10 行设置数据（标签/当前值/操作提示/是否为动作行）：时段、天气、云量、风力、龙卷风、时间流速（P28：暂停/1x..32x）、车手数量、发车顺序、重置环境、开始比赛 ──
	TArray<FEnvRowDef> Rows;
	Rows.Add({ TEXT("TIME OF DAY"), FuelEnv::FormatHour(HourV) + TEXT("  ·  ") + FuelEnv::PhaseName(HourV), FFuelLoc::T(TEXT("A/D  -/+ 15 MIN")), false });
	Rows.Add({ TEXT("WEATHER"), FFuelText::WeatherName(WeatherV), FFuelLoc::T(TEXT("A/D  SWITCH FRONT")), false });
	Rows.Add({ TEXT("CLOUD COVER"), FString::Printf(TEXT("%+.0f%%"), Env.CloudBias * 100.f), FFuelLoc::T(TEXT("A/D  THIN / THICKEN DECK")), false });
	Rows.Add({ TEXT("WIND"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Env.WindScale * 100.f)), FFuelLoc::T(TEXT("A/D  CALM / GALE")), false });
	Rows.Add({ TEXT("TORNADO"), FuelEnv::TornadoModeName(Env.Tornado), FFuelLoc::T(TEXT("A/D  OFF / STANDARD / STRONG")), false });
	// P28 (user: "环境菜单支持调整时间流速"): day-cycle speed — PAUSED / 1x / 2x / 4x / 8x / 16x / 32x
	const float TimeScaleV = Env.bCustom ? Env.TimeScale : 1.f;
	Rows.Add({ TEXT("TIME SPEED"), FuelEnv::TimeScaleName(TimeScaleV), FFuelLoc::T(TEXT("A/D  PAUSE - SLOW - FAST")), false });
	// ── P72：车手数量行（总车手 2..16，1 玩家 + N-1 AI）──
	Rows.Add({ TEXT("DRIVERS"), FFuelLoc::Tf(TEXT("%d / %d"), GM->GetDriversTotal(), FuelConst::MaxDrivers), FFuelLoc::T(TEXT("A/D  GRID SIZE")), false });
	// ── P78：发车顺序行（随机 / P1..PN 可选）──
	{
		const int32 Total = GM->GetDriversTotal();
		const int32 SlotSel = FMath::Clamp(GM->Save->PlayerGridSlot, -1, Total - 1);
		const FString GridVal = SlotSel < 0 ? FFuelLoc::T(TEXT("RANDOM")) : FFuelLoc::Tf(TEXT("P%d / %d"), SlotSel + 1, Total);
		Rows.Add({ TEXT("GRID ORDER"), GridVal, FFuelLoc::T(TEXT("A/D  START POSITION")), false });
	}
	Rows.Add({ TEXT("RESET ENVIRONMENT"), Env.bCustom ? FFuelLoc::T(TEXT("BACK TO EVENT SIGNATURE")) : FFuelLoc::T(TEXT("ALREADY ON EVENT SIGNATURE")), FFuelLoc::T(TEXT("ENTER  RESET")), false });
	Rows.Add({ TEXT("START RACE"), FFuelLoc::T(TEXT("CONFIRM & LAUNCH")), FFuelLoc::T(TEXT("ENTER  START")), true });

	// ── P78 设置行循环（10 行自适应压缩至每行 69，仍留在 720 高面板内）：选中行 = 实心强调色斜切块（开始比赛绿 / 重置行银 / 其余金）+ 深墨反白文字 ──
	const float Top = RY + 18.f;
	const float RowH = FMath::Min(82.f, (RH - 36.f) / FMath::Max(1, Rows.Num()));
	for (int32 r = 0; r < Rows.Num(); ++r)
	{
		const float Y = Top + r * RowH;
		const bool bSel = (r == Sel);
		const bool bAction = Rows[r].bAction;
		const FLinearColor Accent = bAction ? HC::Green : (r == Rows.Num() - 2 ? HC::Silver : HC::Gold);
		if (bSel)
		{
			P.Parallelogram(RX + 14.f, Y, RW - 28.f, RowH - 8.f, 16.f, WithA(Accent, 0.96f));
		}
		else if (r > 0)
		{
			P.Line(RX + 34.f, Y - 4.f, RX + RW - 34.f, Y - 4.f, WithA(HC::Paper, 0.08f), 1.2f);
		}
		P.Text(FFuelLoc::T(Rows[r].Label), RX + 46.f, Y + (bAction ? 17.f : 11.f), bAction ? 27.f : 21.f, bSel ? HC::Ink : WithA(HC::Paper, 0.80f), bSel ? 5 : 2);
		P.Text(Rows[r].Value, RX + RW - 46.f, Y + (bAction ? 15.f : 8.f), bAction ? 26.f : 23.f, bSel ? HC::Ink : WithA(Accent, 0.92f), bSel ? 5 : 4, 2);
		P.Text(Rows[r].Hint, RX + RW - 46.f, Y + (bAction ? 45.f : 40.f), 11.5f, bSel ? WithA(HC::Ink, 0.68f) : HC::Faint, 6, 2);
	}

	const float BY2 = P.DH - 66.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("D-PAD"), TEXT("SELECT / ADJUST") }, { TEXT("A"), TEXT("CYCLE / CONFIRM") }, { TEXT("X"), TEXT("RESET") }, { TEXT("B"), TEXT("BACK") } }, true);
	}
	else
	{
		DrawLegend(P, 96.f, BY2, { { TEXT("W/S"), TEXT("SELECT") }, { TEXT("A/D"), TEXT("ADJUST") }, { TEXT("ENTER"), TEXT("CYCLE / CONFIRM") }, { TEXT("R"), TEXT("RESET") }, { TEXT("ESC"), TEXT("BACK") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("APPLIES WHEN THE EVENT STARTS")), P.DW - 96.f, BY2 + 7.f, 13.f, WithA(HC::Paper, 0.45f), 6, 2);
}

// ----------------------------------------------------------------------------
// 函数：DrawOptions —— 选项界面（详见文件头）：左列图形设置滚动列表（FFuelGraphics::RowCount 行、可见 12 行、每行 50 高），
//   选中行有高亮条/左侧强调竖条/顶边线（重置金色、高级渲染青色、其余随预设色）；每行绘制序号、标题、提示、能量条(若 RowMeter>=0)、
//   当前值与选中时的左右箭头；滚动窗口越界时自动修正 OptionsScroll；底部行范围读数与比例滚动条；
//   右列实时渲染遥测：预设名与说明、FRAME RATE/FRAME TIME/OUTPUT 三项实时读数、10 项活动渲染特性开关灯（GI/反射/VSM/TSR 等）、
//   8 个引擎实时控制台变量读数；底部按键图例与当前输入设备标识。
// ----------------------------------------------------------------------------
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

	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Orange);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("OPTIONS")), 122.f, 96.f, 68.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("GRAPHICS & DISPLAY  //  EVERY CHANGE APPLIES TO THE LIVE RENDERER INSTANTLY AND SAVES TO YOUR PROFILE")), 126.f, 178.f, 16.f, HC::Dim, 6);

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
	// ── 左侧设置列表面板（964×708）：左侧竖条随当前预设着色；PresetColor 把 LOW/MEDIUM/HIGH/ULTRA/CUSTOM 映射为灰/青/绿/金/橙 ──
	const float LX = 72.f, LY = 216.f, LW = 964.f, LH = 708.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(LX, LY, 5.f, LH, Accent);

	// 18 rows share the panel through a scrolling window: 12 rows visible at once
	// (6 px top inset + 11 * 50 px pitch + 45 px row = 601 px) + a 107 px footer with scroll position.
	// ── 列表滚动窗口：Visible=12 行一次显示，FirstRow 为窗口首行；若选中项滚出窗口则修正 OptionsScroll 保证选中项始终可见 ──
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
		// P59：选中行 = 整行实心行强调色斜切块 + 深墨反白文字（Forza 设置列表选中样式）；未选中 = 纸白 70% 常规体
		if (bSel)
		{
			P.Parallelogram(LX + 10.f, Top, LW - 20.f, 45.f, 12.f, bReset || bAdv ? RowAccent : (Preset == 0 ? HC::Paper : RowAccent));
		}
		const FLinearColor LabelCol = bSel ? HC::Ink : WithA(HC::Paper, 0.70f);
		const FLinearColor HintCol = bSel ? WithA(HC::Ink, 0.68f) : HC::Faint;
		P.Text(FString::Printf(TEXT("%02d"), i + 1), LX + 24.f, Top + 15.f, 12.f, bSel ? WithA(HC::Ink, 0.72f) : HC::Faint, 6);
		P.Text(FFuelGraphics::RowLabel(i), LX + 56.f, Top + 1.f, 21.f, LabelCol, bSel ? 5 : 2);
		P.Text(FFuelGraphics::RowHint(i), LX + 57.f, Top + 24.f, 11.5f, HintCol, 6);

		// meter
		// ── 行内能量条（若该行有）：400 宽 3 高，填充比例 RowMeter（选中行改深墨填充）──
		const float Meter = FFuelGraphics::RowMeter(S, i);
		if (Meter >= 0.f)
		{
			const float MX0 = LX + 56.f, MW = 400.f, MY = Top + 38.f;
			P.Tile(MX0, MY, MW, 3.f, bSel ? WithA(HC::Ink, 0.25f) : WithA(HC::Paper, 0.10f));
			P.Tile(MX0, MY, MW * FMath::Clamp(Meter, 0.f, 1.f), 3.f, bSel ? WithA(HC::Ink, 0.88f) : WithA(RowAccent, 0.60f));
		}

		// value + arrows
		// ── 右侧当前值与箭头：选中行 = 深墨窄体数值 + 深墨左右箭头（重置行 ">>"），未选中 = 强调色/纸白数值 ──
		const FString Val = FFuelGraphics::RowValue(S, i);
		const float ValuePx = 22.f;
		const float VW = P.TextW(Val, ValuePx, 4);
		const float RB = LX + LW - 46.f;
		const FLinearColor ValCol = bSel ? HC::Ink : (bReset ? HC::Gold : WithA(HC::Paper, 0.84f));
		P.Text(Val, RB, Top + 5.f, ValuePx, ValCol, bSel ? 5 : 4, 2);
		if (bSel && !bReset)
		{
			const float ArrowY = Top + 5.f;
			P.Text(TEXT("<"), RB - VW - 34.f, ArrowY, 23.f, HC::Ink, 5, 1);
			P.Text(TEXT(">"), RB + 6.f, ArrowY, 23.f, HC::Ink, 5, 0);
		}
		else if (bSel && bReset)
		{
			P.Text(TEXT(">>"), RB + 14.f, Top + 8.f, 21.f, HC::Ink, 5, 0);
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
		// ── 滚动页脚：行范围读数(ROWS xx-yy OF zz)、向下滚动提示、面板右缘的细轨道与按可见比例计算的滑块及上下指示符 ──
		const float TrackX = LX + LW - 16.f, TrackY = LY + 12.f, TrackH = LH - 24.f;
		const float ThumbH = FMath::Max(46.f, TrackH * (float)Visible / (float)Rows);
		const float ThumbY = TrackY + (TrackH - ThumbH) * ((float)FirstRow / (float)FMath::Max(1, Rows - Visible));
		P.Tile(TrackX, TrackY, 3.f, TrackH, WithA(HC::Paper, 0.12f));
		P.Tile(TrackX - 1.f, ThumbY, 5.f, ThumbH, WithA(Accent, 0.95f));
		P.Text(TEXT("^"), TrackX - 5.f, TrackY - 4.f, 12.f, FirstRow > 0 ? WithA(HC::Paper, 0.75f) : WithA(HC::Paper, 0.16f), 3, 1);
		P.Text(TEXT("v"), TrackX - 5.f, TrackY + TrackH - 10.f, 12.f, FirstRow + Visible < Rows ? WithA(HC::Paper, 0.75f) : WithA(HC::Paper, 0.16f), 3, 1);
	}

	// ------------------------------------------------ Right: live renderer telemetry ------------------------------------------------
	// ── 右侧实时渲染遥测面板（788×708）：预设名大字 + 预设说明 + 分隔线 + 三项实时统计 + 活动渲染特性 + 引擎实时 CVar ──
	const float RX = 1060.f, RY = 216.f, RW = 788.f, RH = 708.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(RX, RY, RW - 14.f, 5.f, Accent);
	P.Text(Tracked(FFuelLoc::T(TEXT("LIVE RENDER TELEMETRY"))), RX + 30.f, RY + 22.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::T(TEXT("AUTO-SAVED  //  PROFILE")), RX + RW - 30.f, RY + 22.f, 12.f, HC::Faint, 6, 2);

	P.Text(FFuelGraphics::PresetName(Preset), RX + 26.f, RY + 42.f, 68.f, HC::Paper, 5, 0, 3.f, 0.55f);
	P.Text(FFuelGraphics::PresetDesc(Preset), RX + 32.f, RY + 126.f, 13.5f, Accent, 6);
	P.Line(RX + 30.f, RY + 158.f, RX + RW - 30.f, RY + 158.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Live stats
	// ── 实时统计三项：FRAME RATE（平滑 FPS）、FRAME TIME（平滑帧耗时毫秒）、RENDER（内部 3D 渲染像素尺寸 = 输出像素 × 生效 r.ScreenPercentage）──
	//    P80：之前这里直接显示输出视口尺寸（无边框全屏在 4K 桌面上恒为 3840×2160），玩家选了 1080p 渲染分辨率后仍看到 4K，容易误以为“选 1080p 却渲染 4K”。
	//    现在主读数改为实际内部 3D 渲染分辨率，下方小字同时标明输出分辨率与 TSR 超分比例。
	const int32 OutW = FMath::RoundToInt(P.DW * P.S);
	const int32 OutH = FMath::RoundToInt(P.DH * P.S);
	const float ActivePct = FFuelGraphics::GetActiveScreenPercentage();
	const int32 RenW = FMath::Max(1, FMath::RoundToInt(OutW * ActivePct / 100.f));
	const int32 RenH = FMath::Max(1, FMath::RoundToInt(OutH * ActivePct / 100.f));
	struct FStat { const TCHAR* Label; FString Value; FLinearColor Col; };
	const FStat Stats[3] =
	{
		{ TEXT("FRAME RATE"), FFuelLoc::Tf(TEXT("%d FPS"), FMath::RoundToInt(SmoothedFPS)), HC::Paper },
		{ TEXT("FRAME TIME"), FFuelLoc::Tf(TEXT("%.1f MS"), SmoothedFrameMs), HC::Paper },
		{ TEXT("RENDER"), FString::Printf(TEXT("%d x %d"), RenW, RenH), Accent }
	};
	for (int32 i = 0; i < 3; ++i)
	{
		const float SX = RX + 32.f + i * 248.f;
		P.Parallelogram(SX, RY + 178.f, 5.f, 10.f, 3.f, Stats[i].Col.A < 0.99f ? Accent : HC::Orange);
		P.Text(Tracked(FFuelLoc::T(Stats[i].Label)), SX + 13.f, RY + 176.f, 10.f, WithA(HC::Paper, 0.55f), 6);
		P.Text(Stats[i].Value, SX - 2.f, RY + 194.f, 36.f, Stats[i].Col, 5);
	}
	P.Text(FFuelLoc::Tf(TEXT("OUTPUT %d x %d  //  TSR %.0f%%"), OutW, OutH, ActivePct), RX + 32.f, RY + 242.f, 10.5f, WithA(HC::Paper, 0.48f), 6, 0);
	P.Line(RX + 30.f, RY + 262.f, RX + RW - 30.f, RY + 262.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Active render features (mirrors the 4 advanced rows: GI / reflections / VSM / TSR can each be switched OFF)
	P.Text(Tracked(FFuelLoc::T(TEXT("ACTIVE RENDER FEATURES"))), RX + 30.f, RY + 276.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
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
	// ── 活动渲染特性列表（10 项，两列五行）：Lumen GI、Lumen 反射、虚拟阴影、TSR 抗锯齿、TSR 升采样、视距缩放、后处理、特效、动态模糊、贴图清晰度；开启绿色灯，关闭灰灯 ──
	const FFeat Feats[10] =
	{
		{ TEXT("LUMEN GLOBAL ILLUMINATION"), AdvName(GIQ), GIQ > 0 },
		{ TEXT("LUMEN REFLECTIONS"), AdvName(ReflQ), ReflQ > 0 },
		{ TEXT("VIRTUAL SHADOW MAPS"), VSM ? FFuelLoc::T(TEXT("ON")) : FFuelLoc::T(TEXT("OFF")), VSM != 0 },
		{ TEXT("ANTI-ALIASING (TSR)"), AdvName(AAQ), AAQ > 0 },
		{ TEXT("TSR UPSCALING"), AAQ > 0 ? FFuelLoc::Tf(TEXT("%d%% SCREEN"), FMath::RoundToInt(ActivePct)) : FFuelLoc::T(TEXT("OFF")), AAQ > 0 },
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
		P.Parallelogram(ColX, RowY + 4.f, 10.f, 12.f, 4.f, DotCol);
		if (Feats[i].bOn) P.Tile(ColX, RowY + 19.f, 10.f, 2.f, WithA(DotCol, 0.55f));
		P.Text(FFuelLoc::T(Feats[i].Name), ColX + 22.f, RowY + 2.f, 13.f, WithA(HC::Paper, 0.72f), 6);
		P.Text(Feats[i].Value, ColX + 352.f, RowY - 1.f, 17.f, Feats[i].bOn ? HC::Paper : HC::Faint, 5, 2);
		P.Tile(ColX, RowY + 30.f, 352.f, 1.f, WithA(HC::Paper, 0.08f));
	}
	P.Line(RX + 30.f, RY + 499.f, RX + RW - 30.f, RY + 499.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Live console variables straight from the engine (proves the values are really in effect)
	P.Text(Tracked(FFuelLoc::T(TEXT("ENGINE STATE  //  LIVE CONSOLE VARIABLES"))), RX + 30.f, RY + 510.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	auto CVarVal = [](const TCHAR* Name) -> FString
	{
		if (const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) return V->GetString();
		return FString(TEXT("-"));
	};
	// ── 引擎实时控制台变量读数（8 项，两列四行，直接从 IConsoleManager 读取）：证明设置确实落入引擎 ──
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
	// ── 选项页底部按键图例（手柄/键鼠）与右下角当前输入设备标识（XINPUT 手柄绿色点 / 键鼠青色点）──
	const float CY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 92.f, CY, { { TEXT("D-PAD U/D"), TEXT("NAVIGATE") }, { TEXT("D-PAD L/R"), TEXT("ADJUST") }, { TEXT("A"), TEXT("TOGGLE / RESET") }, { TEXT("B"), TEXT("SAVE & BACK") } });
	}
	else
	{
		DrawLegend(P, 92.f, CY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("ADJUST") }, { TEXT("D"), TEXT("ADJUST") }, { TEXT("ENTER"), TEXT("TOGGLE / RESET") }, { TEXT("ESC"), TEXT("SAVE & BACK") } });
	}
	P.Parallelogram(P.DW - 96.f - P.TextW(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), 13.f, 6) - 26.f, CY + 8.f, 9.f, 11.f, 4.f, bUsingGamepad ? HC::Green : HC::Cyan);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), P.DW - 96.f, CY + 7.f, 13.f, WithA(HC::Paper, 0.65f), 6, 2);
}
