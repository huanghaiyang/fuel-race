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
void AFuelPlayerController::DrawGarage(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Text(FFuelLoc::T(TEXT("GARAGE")), 92.f, 96.f, 66.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("CHOOSE YOUR MACHINE  //  D-PAD UP/DOWN VEHICLE   D-PAD LEFT/RIGHT PAINT   A SAVE") : TEXT("CHOOSE YOUR MACHINE  //  W/S VEHICLE   A/D PAINT   ENTER SAVE")), 96.f, 176.f, 18.f, HC::Dim, 0);

	const int32 VC = FFuelVehicles::Count();
	// ── 左侧车辆列表：每车一张 540×152 卡片纵向排布（编号、名称、级别、标语，选中车高亮并加深橙底边与右侧橙色竖条）──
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
	// ── 左下 LIVERY 涂装面板：当前涂装名大字 + 最多 8 个颜色圆点（4 列两行），选中色有纸白底光与圆环 ──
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
		// ── P1：统计面板上方的升级条（ENGINE/TYRES/NITRO 三栏）：每栏显示名称、3 格等级金块、下一级价格（满级绿色 MAX），选中栏橙色高亮 ──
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
		{ TEXT("TOP SPEED"), Sp.TopSpeed, 76.f, 90.f, FFuelLoc::Tf(TEXT("%.0f KM/H"), Sp.TopSpeed * 3.6f) },
		{ TEXT("GRIP"), Sp.Grip, 0.90f, 1.18f, FString::Printf(TEXT("%.2f"), Sp.Grip) },
		{ TEXT("HANDLING"), Sp.Handling, 0.80f, 1.20f, FString::Printf(TEXT("%.2f"), Sp.Handling) }
	};
	// ── 右侧车辆统计面板：名称/级别 + 5 项属性条（数值按 MinV..MaxV 归一化，条色由橙渐变到金，右侧显示格式化数值）──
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

	// ── 调校页标题区：橙色竖条 + GARAGE // CHASSIS SETUP 小标题 + TUNING WORKSHOP 大字 + 操作提示 ──
	P.Tile(94.f, 104.f, 6.f, 84.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("GARAGE  //  CHASSIS SETUP")), 116.f, 100.f, 15.f, HC::Orange, 6);
	P.Text(FFuelLoc::T(TEXT("TUNING WORKSHOP")), 114.f, 120.f, 58.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN SLIDER   D-PAD LEFT/RIGHT ADJUST   Y PRESET   X STOCK   B BACK") : TEXT("W/S SLIDER   A/D ADJUST   TAB PRESET   R STOCK   ENTER BACK")), 118.f, 194.f, 17.f, HC::Dim, 0);

	// ---- left: vehicle card + derived setup summary ----
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	// ── 左侧车辆卡：编号/名称/级别；激活预设条（匹配预设为青色，自定义为金色）──
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.16f), 1.5f, 4.f, HC::Orange);
	P.Text(FString::Printf(TEXT("0%d"), V + 1), LX + 28.f, LY + 22.f, 14.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(Sp.Name), LX + 26.f, LY + 42.f, 42.f, HC::Paper, 4);
	P.Text(FFuelLoc::T(Sp.ClassLabel), LX + 28.f, LY + 102.f, 17.f, HC::Orange, 2);
	{
		const FString PresetStr = PresetIdx >= 0 ? FuelTune::PresetName(PresetIdx) : FFuelLoc::T(TEXT("CUSTOM SETUP"));
		const FLinearColor PC = PresetIdx >= 0 ? HC::Cyan : HC::Gold;
		P.Tile(LX + 26.f, LY + 140.f, LW - 52.f, 44.f, WithA(PC, 0.14f));
		P.Tile(LX + 26.f, LY + 140.f, 4.f, 44.f, PC);
		P.Text(FFuelLoc::T(TEXT("ACTIVE PRESET")), LX + 44.f, LY + 154.f, 12.f, WithA(PC, 0.85f), 6);
		P.Text(PresetStr, LX + LW - 30.f, LY + 147.f, 22.f, PC, 3, 2);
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
			P.Text(Sum[i].Label, LX + 28.f, Y + 2.f, 14.f, HC::Dim, 6);
			P.Tile(LX + 28.f, Y + 26.f, 300.f, 6.f, WithA(HC::Paper, 0.12f));
			if (i < 8) P.Tile(LX + 28.f, Y + 26.f, 300.f * FMath::Clamp(Sum[i].Frac, 0.02f, 1.f), 6.f, LerpC(HC::Orange, HC::Gold, 0.35f));
			P.Text(Sum[i].Val, LX + LW - 28.f, Y, 18.f, HC::Paper, 3, 2);
		}
	}

	// ---- right: the 8 sliders ----
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, HC::Orange);
	// ── 右侧 BALANCE SHEET 面板：顶部标题、0.5=原厂规格/0.0 与 1.0=极限 的说明行，下面逐根滑杆 ──
	P.Text(FFuelLoc::T(TEXT("BALANCE SHEET")), RX + 32.f, RY + 24.f, 14.f, HC::Dim, 6);
	P.Text(FFuelLoc::T(TEXT("0.5 = FACTORY SPEC    0.0 / 1.0 = LIMIT")), RX + RW - 32.f, RY + 24.f, 13.f, HC::Faint, 6, 2);

	// ── 滑杆行循环（每行 78 高）：选中行橙底描边；左侧序号+滑杆名；中间胶囊轨道围绕原厂中点绘制向上(橙金)/向下(青)的偏差条与中点刻线；右侧数值与 ±% 标签 ──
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
			P.RoundFill(RX + 16.f, Y - 4.f, RW - 32.f, RowH - 10.f, 8.f, WithA(HC::Orange, 0.20f), WithA(HC::Orange, 0.05f));
			P.RoundStroke(RX + 16.f, Y - 4.f, RW - 32.f, RowH - 10.f, 8.f, 1.8f, WithA(HC::Orange, 0.95f), WithA(HC::Orange, 0.45f));
		}
		P.Text(FuelTune::SliderName(i), RX + 40.f, Y + 16.f, 21.f, bSel ? HC::Paper : WithA(HC::Paper, 0.78f), bSel ? 3 : 2);
		P.Text(FString::Printf(TEXT("0%d"), i + 1), RX + 40.f, Y + 2.f, 11.f, bSel ? HC::Orange : HC::Faint, 6);

		// capsule track + fill around the stock centre
		const float BY = Y + 32.f;
		P.RoundFill(BarX, BY, BarW, 14.f, 7.f, WithA(HC::Paper, 0.10f), WithA(HC::Paper, 0.10f), false);
		const float MidX = BarX + BarW * 0.5f;
		if (Delta >= 0.f)
		{
			P.RoundFill(MidX, BY, FMath::Max(8.f, BarW * 0.5f * Delta), 14.f, 7.f, LerpC(HC::Orange, HC::Gold, 0.45f), LerpC(HC::Orange, HC::Gold, 0.2f), false);
		}
		else
		{
			P.RoundFill(MidX + BarW * 0.5f * Delta, BY, FMath::Max(8.f, -BarW * 0.5f * Delta), 14.f, 7.f, LerpC(HC::Cyan, HC::Cyan, 0.f), WithA(HC::Cyan, 0.55f), false);
		}
		P.Line(MidX, BY - 5.f, MidX, BY + 19.f, WithA(HC::Paper, 0.55f), 1.6f);
		// ── 滑块（墨色外圈 + 纸白内芯）位置 = BarX + BarW*Norm；右侧大字为格式化当前值，下方为相对原厂的 ±% 或 STOCK 标签（正金负青）──
		const float ThumbX = BarX + BarW * Norm;
		P.Disc(ThumbX, BY + 7.f, 11.f, HC::Ink);
		P.Disc(ThumbX, BY + 7.f, 8.5f, bSel ? HC::Paper : WithA(HC::Paper, 0.85f));

		const FString ValStr = FuelTune::FormatNorm(i, Norm);
		P.Text(ValStr, RX + RW - 34.f, Y + 12.f, 26.f, bSel ? HC::Paper : WithA(HC::Paper, 0.8f), 4, 2);
		// +/- delta against the stock value, colour-coded
		const FString DeltaStr = FMath::Abs(Delta) < 0.005f ? FFuelLoc::T(TEXT("STOCK")) : FString::Printf(TEXT("%s%.0f%%"), Delta > 0.f ? TEXT("+") : TEXT(""), Delta * 100.f);
		P.Text(DeltaStr, RX + RW - 34.f, Y + 44.f, 12.f, FMath::Abs(Delta) < 0.005f ? HC::Faint : (Delta > 0.f ? HC::Gold : HC::Cyan), 6, 2);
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

	P.Tile(94.f, 104.f, 6.f, 84.f, HC::Cyan);
	P.Text(FFuelLoc::T(TEXT("GARAGE  //  MODULAR ASSEMBLY")), 116.f, 100.f, 15.f, HC::Cyan, 6);
	// ── 零件箱标题区：青色竖条 + GARAGE // MODULAR ASSEMBLY 小标题 + PARTS BIN 大字 + 操作提示 ──
	P.Text(FFuelLoc::T(TEXT("PARTS BIN")), 114.f, 120.f, 58.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN SLOT   D-PAD LEFT/RIGHT OPTION   A EQUIP / BUY   B BACK") : TEXT("W/S SLOT   A/D OPTION   ENTER EQUIP / BUY   ESC BACK")), 118.f, 194.f, 17.f, HC::Dim, 0);

	// left summary card
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.16f), 1.5f, 4.f, HC::Cyan);
	P.Text(FString::Printf(TEXT("0%d"), V + 1), LX + 28.f, LY + 22.f, 14.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(Sp.Name), LX + 26.f, LY + 42.f, 42.f, HC::Paper, 4);
	P.Text(FFuelLoc::T(Sp.ClassLabel), LX + 28.f, LY + 102.f, 17.f, HC::Cyan, 2);
	P.Text(FFuelLoc::T(Sp.Tagline), LX + 28.f, LY + 130.f, 14.f, HC::Dim, 0);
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
		P.Tile(CX, CY, CW, CH, WithA(HC::Cyan, 0.10f));
		P.Tile(CX, CY, 4.f, CH, HC::Cyan);
		P.Text(FFuelLoc::T(TEXT("ACTIVE AERO PACK")), CX + 20.f, CY + 12.f, 12.f, WithA(HC::Cyan, 0.85f), 6);
		P.Text(FuelParts::OptionName(FuelParts::AeroKit, Aero), CX + 20.f, CY + 30.f, 20.f, HC::Paper, 3);
		P.Text(FString::Printf(TEXT("%.3f x %s"), FuelTune::DecodeTuning(&GM->Save->VehicleTune[V * FuelTune::NumSliders], Aero).MassScale, *FFuelLoc::T(TEXT("MASS"))), CX + CW - 18.f, CY + 34.f, 14.f, HC::Dim, 6, 2);
	}
	P.Text(FFuelLoc::T(TEXT("CREDITS")), LX + 28.f, LY + LH - 70.f, 12.f, HC::Dim, 6);
	P.Text(FString::Printf(TEXT("%d"), GM->Save->Credits), LX + 28.f, LY + LH - 50.f, 30.f, HC::Gold, 4);

	// right: part slot cards (2 columns x 3 rows)
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, HC::Cyan);
	// ── 右侧零件槽网格：2 列 × Rows 行等分面板，卡片含 SLOT 编号、槽位名、当前选项名与描述、底部升级级别/价格或可切换选项计数，选中卡青色高亮 ──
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
		P.Panel(X, Y, CardW, CardH, bSel ? WithA(HC::Ink, 0.94f) : WithA(HC::Ink, 0.55f), bSel ? WithA(HC::Cyan, 0.95f) : WithA(HC::Paper, 0.12f), bSel ? 2.2f : 1.2f, bSel ? 6.f : 0.f, HC::Cyan);
		P.Text(FString::Printf(TEXT("SLOT 0%d"), Slot + 1), X + 24.f, Y + 18.f, 12.f, bSel ? HC::Cyan : HC::Faint, 6);
		P.Text(FuelParts::SlotName(Slot), X + 24.f, Y + 40.f, 28.f, bSel ? HC::Paper : WithA(HC::Paper, 0.78f), 4);
		P.Text(FuelParts::OptionName(Slot, Opt), X + 24.f, Y + 84.f, 19.f, bSel ? HC::Gold : WithA(HC::Paper, 0.7f), 3);
		P.Text(FuelParts::OptionDesc(Slot, Opt), X + 24.f, Y + 118.f, 14.f, HC::Dim, 0);
		if (Track >= 0)
		{
			for (int32 K = 0; K < 3; ++K) P.Tile(X + 24.f + K * 30.f, Y + CardH - 38.f, 24.f, 9.f, K < Lv ? HC::Gold : WithA(HC::Paper, 0.16f));
			const FString Cost = Lv >= 3 ? FFuelLoc::T(TEXT("MAX LEVEL")) : FFuelLoc::Tf(TEXT("NEXT LEVEL  %d CR"), GM->GetUpgradeCost(Lv));
			P.Text(Cost, X + CardW - 24.f, Y + CardH - 44.f, 15.f, Lv >= 3 ? HC::Green : (GM->Save->Credits >= GM->GetUpgradeCost(Lv) ? HC::Paper : HC::Red), 6, 2);
		}
		else
		{
			const int32 Opts = FMath::Max(1, FuelParts::OptionCount(Slot));
			P.Text(FFuelLoc::Tf(TEXT("OPTION %d / %d"), Opt + 1, Opts), X + 24.f, Y + CardH - 44.f, 14.f, Opts > 1 ? HC::Cyan : HC::Faint, 6);
			if (bSel && Opts > 1) P.Text(FFuelLoc::T(TEXT("A/D  SWITCH PACK")), X + CardW - 24.f, Y + CardH - 44.f, 13.f, HC::Dim, 6, 2);
		}
		if (bSel) P.Tile(X, Y, CardW, 3.f, HC::Cyan);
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

	P.Tile(94.f, 104.f, 6.f, 84.f, HC::Gold);
	P.Text(FFuelLoc::T(TEXT("EVENT  //  BEFORE THE GREEN LIGHT")), 116.f, 100.f, 15.f, HC::Gold, 6);
	// ── 环境设置页标题区：金色竖条 + EVENT // BEFORE THE GREEN LIGHT 小标题 + EVENT SETUP 大字 + 操作提示 ──
	P.Text(FFuelLoc::T(TEXT("EVENT SETUP")), 114.f, 120.f, 58.f, HC::Paper, 4, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("D-PAD UP/DOWN ROW   D-PAD LEFT/RIGHT ADJUST   A CYCLE / CONFIRM   X RESET   B BACK") : TEXT("W/S ROW   A/D ADJUST   ENTER CYCLE / CONFIRM   R RESET   ESC BACK")), 118.f, 194.f, 17.f, HC::Dim, 0);

	// left: event card
	const float LX = 84.f, LY = 232.f, LW = 520.f, LH = 720.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.16f), 1.5f, 4.f, Def.Accent);
	P.Text(FFuelLoc::Tf(TEXT("EVENT %02d / %02d"), EI + 1, FFuelEvents::Count()), LX + 28.f, LY + 22.f, 12.f, WithA(Def.Accent, 0.95f), 6);
	P.Text(FFuelLoc::T(Def.Name), LX + 26.f, LY + 42.f, 40.f, HC::Paper, 4);
	P.Text(FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle)), LX + 28.f, LY + 102.f, 16.f, Def.Accent, 2);
	{
		// ── 赛事签名区块：赛事默认时间（格式化小时 + 时段名）与签名天气 ──
		const EFuelWeather SigW = Def.Weather;
		P.Text(FFuelLoc::T(TEXT("EVENT SIGNATURE")), LX + 28.f, LY + 156.f, 12.f, HC::Dim, 6);
		P.Text(FuelEnv::FormatHour(GM->GetEventDefaultHour(EI)) + TEXT("  ·  ") + FuelEnv::PhaseName(GM->GetEventDefaultHour(EI)), LX + 28.f, LY + 178.f, 24.f, HC::Paper, 3);
		P.Text(FFuelText::WeatherName(SigW), LX + 28.f, LY + 216.f, 20.f, WithA(Def.Accent, 0.95f), 2);
	}
	// live status chip: custom override vs signature
	{
		// ── 状态条：自定义覆盖生效时为金色，遵循赛事签名时为绿色 ──
		const FLinearColor SC = Env.bCustom ? HC::Gold : HC::Green;
		P.Tile(LX + 26.f, LY + 276.f, LW - 52.f, 54.f, WithA(SC, 0.13f));
		P.Tile(LX + 26.f, LY + 276.f, 4.f, 54.f, SC);
		P.Text(Env.bCustom ? FFuelLoc::T(TEXT("CUSTOM OVERRIDE ACTIVE")) : FFuelLoc::T(TEXT("FOLLOWING EVENT SIGNATURE")), LX + 46.f, LY + 292.f, 19.f, SC, 3);
		P.Text(Env.bCustom ? FFuelLoc::T(TEXT("EDITED ON THIS SCREEN")) : FFuelLoc::T(TEXT("EDIT ANY ROW TO CUSTOMISE")), LX + LW - 28.f, LY + 296.f, 12.f, WithA(SC, 0.8f), 6, 2);
	}
	// preview readout: what the stage will look like
	{
		// ── 发车线预览：显示起跑时将采用的时间/时段/天气/云量偏差/风力倍率/龙卷风模式/时间流速 ──
		const float SY = LY + 362.f;
		P.Text(FFuelLoc::T(TEXT("AT THE START LINE")), LX + 28.f, SY, 12.f, HC::Dim, 6);
		const float HourNow = Env.bCustom ? Env.Hour : GM->GetEventDefaultHour(EI);
		const EFuelWeather WNow = Env.bCustom ? Env.Weather : Def.Weather;
		P.Text(FuelEnv::FormatHour(HourNow), LX + 28.f, SY + 22.f, 46.f, HC::Paper, 4);
		P.Text(FuelEnv::PhaseName(HourNow), LX + 200.f, SY + 40.f, 20.f, HC::Gold, 2);
		P.Text(FFuelText::WeatherName(WNow), LX + 28.f, SY + 94.f, 24.f, HC::Paper, 3);
		P.Text(FFuelLoc::Tf(TEXT("CLOUDS %+.0f%%   WIND %d%%"), Env.CloudBias * 100.f, FMath::RoundToInt(Env.WindScale * 100.f)), LX + 28.f, SY + 136.f, 15.f, HC::Dim, 6);
		P.Text(FFuelLoc::Tf(TEXT("TORNADO  %s"), *FuelEnv::TornadoModeName(Env.Tornado)), LX + 28.f, SY + 164.f, 15.f, Env.Tornado == 0 ? HC::Faint : HC::Orange, 6);
		P.Text(FFuelLoc::Tf(TEXT("TIME SPEED  %s"), *FuelEnv::TimeScaleName(Env.bCustom ? Env.TimeScale : 1.f)), LX + 28.f, SY + 190.f, 15.f, HC::Dim, 6);
	}

	// right: setup rows
	const float RX = 634.f, RY = 232.f, RW = 1202.f, RH = 720.f;
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, HC::Gold);
	struct FEnvRowDef { const TCHAR* Label; FString Value; FString Hint; bool bAction; };
	const float HourV = Env.bCustom ? Env.Hour : GM->GetEventDefaultHour(EI);
	const EFuelWeather WeatherV = Env.bCustom ? Env.Weather : Def.Weather;
	// ── 构造 8 行设置数据（标签/当前值/操作提示/是否为动作行）：时段、天气、云量、风力、龙卷风、时间流速（P28：暂停/1x..32x）、重置环境、开始比赛 ──
	TArray<FEnvRowDef> Rows;
	Rows.Add({ TEXT("TIME OF DAY"), FuelEnv::FormatHour(HourV) + TEXT("  ·  ") + FuelEnv::PhaseName(HourV), FFuelLoc::T(TEXT("A/D  -/+ 15 MIN")), false });
	Rows.Add({ TEXT("WEATHER"), FFuelText::WeatherName(WeatherV), FFuelLoc::T(TEXT("A/D  SWITCH FRONT")), false });
	Rows.Add({ TEXT("CLOUD COVER"), FString::Printf(TEXT("%+.0f%%"), Env.CloudBias * 100.f), FFuelLoc::T(TEXT("A/D  THIN / THICKEN DECK")), false });
	Rows.Add({ TEXT("WIND"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Env.WindScale * 100.f)), FFuelLoc::T(TEXT("A/D  CALM / GALE")), false });
	Rows.Add({ TEXT("TORNADO"), FuelEnv::TornadoModeName(Env.Tornado), FFuelLoc::T(TEXT("A/D  OFF / STANDARD / STRONG")), false });
	// P28 (user: "环境菜单支持调整时间流速"): day-cycle speed — PAUSED / 1x / 2x / 4x / 8x / 16x / 32x
	const float TimeScaleV = Env.bCustom ? Env.TimeScale : 1.f;
	Rows.Add({ TEXT("TIME SPEED"), FuelEnv::TimeScaleName(TimeScaleV), FFuelLoc::T(TEXT("A/D  PAUSE - SLOW - FAST")), false });
	Rows.Add({ TEXT("RESET ENVIRONMENT"), Env.bCustom ? FFuelLoc::T(TEXT("BACK TO EVENT SIGNATURE")) : FFuelLoc::T(TEXT("ALREADY ON EVENT SIGNATURE")), FFuelLoc::T(TEXT("ENTER  RESET")), false });
	Rows.Add({ TEXT("START RACE"), FFuelLoc::T(TEXT("CONFIRM & LAUNCH")), FFuelLoc::T(TEXT("ENTER  START")), true });

	// ── 设置行循环（每行高 82）：选中行高亮（开始比赛绿色 30%、其余金色 20%，重置行灰色）、行间细分隔线；左侧标签，右侧当前值与提示 ──
	const float Top = RY + 26.f;
	const float RowH = 82.f;
	for (int32 r = 0; r < Rows.Num(); ++r)
	{
		const float Y = Top + r * RowH;
		const bool bSel = (r == Sel);
		const bool bAction = Rows[r].bAction;
		const FLinearColor Accent = bAction ? HC::Green : (r == 6 ? HC::Dim : HC::Gold);
		if (bSel)
		{
			P.RoundFill(RX + 16.f, Y, RW - 32.f, RowH - 10.f, 8.f, WithA(Accent, bAction ? 0.30f : 0.20f), WithA(Accent, 0.05f));
			P.RoundStroke(RX + 16.f, Y, RW - 32.f, RowH - 10.f, 8.f, 1.8f, WithA(Accent, 0.95f), WithA(Accent, 0.45f));
		}
		else if (r > 0)
		{
			P.Line(RX + 34.f, Y - 5.f, RX + RW - 34.f, Y - 5.f, WithA(HC::Paper, 0.07f), 1.2f);
		}
		P.Text(FFuelLoc::T(Rows[r].Label), RX + 44.f, Y + (bAction ? 26.f : 16.f), bAction ? 26.f : 22.f, bSel ? HC::Paper : WithA(HC::Paper, 0.8f), bSel ? 4 : 2);
		P.Text(Rows[r].Value, RX + RW - 44.f, Y + (bAction ? 22.f : 10.f), bAction ? 26.f : 24.f, bSel ? Accent : WithA(Accent, 0.9f), 4, 2);
		P.Text(Rows[r].Hint, RX + RW - 44.f, Y + (bAction ? 54.f : 42.f), 12.f, HC::Faint, 6, 2);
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
	// ── 左侧设置列表面板（964×708）：左侧竖条随当前预设着色；PresetColor 把 LOW/MEDIUM/HIGH/ULTRA/CUSTOM 映射为灰/青/绿/金/橙 ──
	const float LX = 72.f, LY = 216.f, LW = 964.f, LH = 708.f;
	P.Panel(LX, LY, LW, LH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(LX, LY, 6.f, LH, Accent);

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
		// ── 行内能量条（若该行有）：400 宽 3 高，填充比例 RowMeter（选中时更亮）──
		const float Meter = FFuelGraphics::RowMeter(S, i);
		if (Meter >= 0.f)
		{
			const float MX0 = LX + 52.f, MW = 400.f, MY = Top + 39.f;
			P.Tile(MX0, MY, MW, 3.f, WithA(HC::Paper, 0.10f));
			P.Tile(MX0, MY, MW * FMath::Clamp(Meter, 0.f, 1.f), 3.f, WithA(RowAccent, bSel ? 0.95f : 0.55f));
		}

		// value + arrows
		// ── 右侧当前值与箭头：选中且非重置行显示橙色左右箭头 "<" ">"，选中重置行显示金色 ">>" 提示确认──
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
	P.Panel(RX, RY, RW, RH, WithA(HC::Ink, 0.84f), WithA(HC::Paper, 0.16f), 1.5f, 0.f);
	P.Tile(RX, RY, RW, 4.f, Accent);
	P.Text(FFuelLoc::T(TEXT("LIVE RENDER TELEMETRY")), RX + 30.f, RY + 22.f, 13.f, HC::Dim, 6);
	P.Text(FFuelLoc::T(TEXT("AUTO-SAVED  //  PROFILE")), RX + RW - 30.f, RY + 22.f, 12.f, HC::Faint, 6, 2);

	P.Text(FFuelGraphics::PresetName(Preset), RX + 26.f, RY + 44.f, 66.f, HC::Paper, 4, 0, 3.f, 0.55f);
	P.Text(FFuelGraphics::PresetDesc(Preset), RX + 32.f, RY + 126.f, 13.5f, Accent, 2);
	P.Line(RX + 30.f, RY + 158.f, RX + RW - 30.f, RY + 158.f, WithA(HC::Paper, 0.12f), 1.2f);

	// Live stats
	// ── 实时统计三项：FRAME RATE（平滑 FPS）、FRAME TIME（平滑帧耗时毫秒）、OUTPUT（实际输出宽 x 高）──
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
	// ── 活动渲染特性列表（10 项，两列五行）：Lumen GI、Lumen 反射、虚拟阴影、TSR 抗锯齿、TSR 升采样、视距缩放、后处理、特效、动态模糊、贴图清晰度；开启绿色灯，关闭灰灯 ──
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
	P.Disc(P.DW - 96.f - P.TextW(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), 13.f, 6) - 14.f, CY + 13.f, 5.f, bUsingGamepad ? HC::Green : HC::Cyan);
	P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD") : TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE")), P.DW - 96.f, CY + 7.f, 13.f, WithA(HC::Paper, 0.65f), 6, 2);
}
