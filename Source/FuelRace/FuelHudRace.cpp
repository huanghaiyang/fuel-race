// ============================================================================
// 文件：FuelHudRace.cpp
// 所属模块：HUD（实机驾驶阶段）/ 暂停 / 结算
// 文件职责：
//   实现 AFuelPlayerController 的赛时 HUD 绘制函数，全部通过 FFuelHudPainter 以 1920×1080 设计坐标直接画到 UCanvas（无贴图 UI）：
//   - DrawMinimap：左下角玻璃小地图：卡片内细线内框与点阵底纹，把赛道采样点包围盒（自由模式含 12 个燃料缓存）等比映射进卡片，
//     留 7% 呼吸边距；路线先画墨色粗描边再画路况（已行驶为赛事强调色、未行驶为暗纸白）；比赛模式标出下一个检查点脉冲菱形、
//     各 AI 车辆按车漆独立着色的位置/朝向箭头（P72）与起点菱形；自由模式标出已收集(绿)/未收集(橙脉冲)燃料缓存及最近缓存高亮；玩家为带方向箭头，
//     右上角有指北菱形；
//   - DrawSpeedo：右下角速度仪表盘玻璃卡：顶部地面材质标签 + 可选 FPS/帧耗时读数；270° 圆形表盘（0..300 km/h，每 10 刻度、
//     每 20 主刻度、每 60 标数字、外侧 86%+ 红色危险区）、渐变值弧与发光指针头、大号数字速度与 KM/H、档位数字(倒车显示 R)与当前档位
//     转速条、氮气胶囊条（含量百分比，<25% 变红）、可选车损条、氮气加速时的青色发光边框与 NITRO 标签；加速/超速时强调色在青/红/橙间切换；
//   - DrawCountdown：开赛倒计时：居中玻璃圆盘 + 环形轨道 + 强调色扫掠弧(带发光头) + "GET READY" 胶囊 + 按 1/2/3 逐秒弹出的巨大数字，
//     下方显示赛事名与副标题（赛段数/圈数/AI 数）；
//   - DrawBanner：顶部横幅提示（如检查点、圈数、事件通知）：淡入淡出玻璃条 + 强调色上下细线、两侧竖条与菱形、标题与副标题；
//   - DrawRaceHud：比赛 HUD 总装：检查点通过时屏幕四边强调色闪光、顶部赛段进度轨（胶囊条 + 菱形节点，已完成节点放大变色）、
//     左上名次与赛段玻璃卡（P1..P4、赛事编号与名称、赛段/圈数、检查点进度、地面材质 + 下方腾空/漂移状态胶囊）、中上用时卡（已用时间、
//     最佳与金牌目标）、右上天气卡、左下小地图、右下速度表、底部按键图例胶囊（键鼠/手柄自动切换）、倒计时/比赛中的逆行警示卡（闪烁）；
//   - DrawFreeRideHud：自由驾驶 HUD：左上标题区（天气决定强调色）、燃料缓存追踪卡（12 格进度点、最近缓存距离或全部收集提示）、
//     90 秒冲刺面板（剩余时间/收集数/最佳纪录与进度条，否则提示按键）、天气卡与天气切换提示、小地图(自由模式)、速度表、按键图例、
//     腾空时间胶囊；
//   - DrawPause：暂停菜单：全屏压暗 + 玻璃面板 + 赛事信息与用时/名次 + 4 个菜单项（选中项高亮条/描边/强调竖条/菱形）+ 底部按键图例；
//   - DrawResults：赛事结算大面板：左侧完赛时间大号字、奖牌胶囊（金/银/铜/无奖牌 + 新纪录徽标 + 历史最佳说明）、名次、金银铜目标阈值列表
//     （是否达成与 EARNED/TARGET 标签）、奖金面板（本场奖金与账户余额）；右侧最终排名列表（4 名车手：名次颜色、车手名、车辆、完赛时间或
//     ON TRACK）、运行遥测面板（通过检查点、重置次数、车辆、天气、最佳圈、终点地面材质）；底部按键提示与“存档已保存”标识。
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
#include "FuelCopilot.h"

// ============================================================================
// P44 领航系统（路书）HUD 辅助：强度配色 + 弯道箭头图标（供小地图标记与 DrawCopilotPanel 共用）
// ============================================================================
// 辅助函数：CopilotSevColor —— 路书强度 1..6 对应的提示色：1-2 青(高速弯)、3 金、4 橙、5-6 红(发夹弯)
static FLinearColor CopilotSevColor(int32 Sev)
{
	if (Sev <= 2) return HC::Cyan;
	if (Sev == 3) return HC::Gold;
	if (Sev == 4) return HC::Orange;
	return HC::Red;
}

// ----------------------------------------------------------------------------
// 辅助函数：CopilotSurfaceColor（P45）—— 路面类型对应的提示色（路面条圆点 / 变化提示文字用）：
//   柏油=灰蓝、砾石=沙褐、沙地=暖沙黄、泥地=深褐、盐壳=灰白、碎石=石灰、岩石=赭红、
//   雪地=雪白蓝；预留：冰面=浅青、涉水=蓝、草地=绿，非法值=纸白。
// ----------------------------------------------------------------------------
static FLinearColor CopilotSurfaceColor(uint8 Surface)
{
	switch ((EFuelPaceSurface)Surface)
	{
	case EFuelPaceSurface::Tarmac: return FLinearColor(0.56f, 0.60f, 0.66f, 1.f);
	case EFuelPaceSurface::Gravel: return FLinearColor(0.80f, 0.64f, 0.42f, 1.f);
	case EFuelPaceSurface::Sand:   return FLinearColor(0.93f, 0.78f, 0.45f, 1.f);
	case EFuelPaceSurface::Mud:    return FLinearColor(0.58f, 0.42f, 0.28f, 1.f);
	case EFuelPaceSurface::Salt:   return FLinearColor(0.92f, 0.92f, 0.88f, 1.f);
	case EFuelPaceSurface::Rubble: return FLinearColor(0.64f, 0.60f, 0.56f, 1.f);
	case EFuelPaceSurface::Rock:   return FLinearColor(0.80f, 0.48f, 0.34f, 1.f);
	case EFuelPaceSurface::Snow:   return FLinearColor(0.82f, 0.91f, 1.00f, 1.f);
	case EFuelPaceSurface::Ice:    return FLinearColor(0.55f, 0.86f, 1.00f, 1.f);
	case EFuelPaceSurface::Water:  return FLinearColor(0.35f, 0.62f, 0.95f, 1.f);
	case EFuelPaceSurface::Grass:  return FLinearColor(0.50f, 0.76f, 0.40f, 1.f);
	default: return HC::Paper;
	}
}

// ----------------------------------------------------------------------------
// 辅助函数：DrawPaceTurnArrow —— 画弯道箭头图标（方向 + 弯折幅度）：
//   参数：cx 竖直导入线 X，yBase 箭头底部起点 Y，R 转弯圆弧半径，Dir=+1 右弯 / -1 左弯 / 0 直行，
//         SweepDeg 弯折扫掠角（°），Col 颜色，Thick 线宽；
//   几何：先沿竖直线从 (cx,yBase) 向上到 (cx,Cy0)，再沿圆弧 P(a)=(cx+Dir*R*(1-cos a), Cy0-R*sin a)
//         扫过 SweepDeg；圆弧末端切线 T=(Dir*sin a, -cos a)，沿切线画三角箭头；起点画小圆点。
// ----------------------------------------------------------------------------
static void DrawPaceTurnArrow(const FFuelHudPainter& P, float cx, float yBase, float R, int32 Dir, float SweepDeg, const FLinearColor& Col, float Thick)
{
	if (Dir == 0)
	{
		// 直行箭头：竖直粗线 + 顶部三角箭头
		const float TipY = yBase - R * 2.f - 6.f;
		P.Line(cx, yBase, cx, TipY + 9.f, Col, Thick);
		TArray<FVector2D> Head;
		Head.Add(FVector2D(cx, TipY));
		Head.Add(FVector2D(cx + 8.5f, TipY + 13.f));
		Head.Add(FVector2D(cx - 8.5f, TipY + 13.f));
		P.Poly(Head, Col);
		P.Disc(cx, yBase, Thick * 0.62f, Col, 10);
		return;
	}
	const float Cy0 = yBase - 6.f;
	const float Sweep = FMath::DegreesToRadians(FMath::Clamp(SweepDeg, 14.f, 168.f));
	TArray<FVector2D> Pts;
	const int32 Segs = 22;
	Pts.Reserve(Segs + 2);
	Pts.Add(FVector2D(cx, yBase));
	Pts.Add(FVector2D(cx, Cy0));
	for (int32 i = 1; i <= Segs; ++i)
	{
		const float A = Sweep * (float)i / (float)Segs;
		Pts.Add(FVector2D(cx + Dir * R * (1.f - FMath::Cos(A)), Cy0 - R * FMath::Sin(A)));
	}
	for (int32 i = 1; i < Pts.Num(); ++i)
	{
		P.Line(Pts[i - 1].X, Pts[i - 1].Y, Pts[i].X, Pts[i].Y, Col, Thick);
	}
	// 末端箭头（沿切线朝前）
	const FVector2D E = Pts.Last();
	const FVector2D Tg(Dir * FMath::Sin(Sweep), -FMath::Cos(Sweep));
	const FVector2D Nr(-Tg.Y, Tg.X);
	const float Hd = FMath::Max(7.5f, R * 0.42f);
	const float Hw = FMath::Max(5.0f, R * 0.27f);
	TArray<FVector2D> Head;
	Head.Add(E + Tg * (Hd * 1.25f));
	Head.Add(E - Tg * 1.5f + Nr * Hw);
	Head.Add(E - Tg * 1.5f - Nr * Hw);
	P.Poly(Head, Col);
	P.Disc(cx, yBase, Thick * 0.62f, Col, 10);
}

// ----------------------------------------------------------------------------
// 函数：DrawMinimap —— 绘制小地图玻璃卡（详见文件头说明）：
//   1) 卡片内框与 5×5 点阵；2) 计算路线采样点（及自由模式缓存点）包围盒并加 7% 呼吸边距、等比缩放居中映射 MP()；
//   3) 双层描边绘制路线（Pass lambda 按采样步进画折线）：自由模式统一墨边+纸白线；比赛模式将当前最近采样点到终点画暗色，
//      起点到当前点画强调色并加发光“进度明珠”；
//   4) 自由模式画燃料缓存（已收集绿点；未收集橙点带呼吸环，最近缓存加青环）；比赛模式画下一个检查点脉冲菱形、AI 彩点、起点菱形；
//   5) 画玩家位置（墨底橙芯方向箭头 + 脉冲光晕）；右上角指北标记。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawMinimap(FFuelHudPainter& P, AFuelGameMode* GM, float X, float Y, float Size, bool bFreeRide)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl || !GM->World) return;
	const FLinearColor RouteAccent = FFuelEvents::Get(GM->SelectedEvent).Accent;
	// P59：切角硬边深墨平板 + 左侧整高赛事强调色条；内部细框改为直角发丝框
	P.GlassCard(X, Y, Size, Size, 24.f, 1.f, RouteAccent, 0.9f);
	const float Inset = 22.f;
	const float MX = X + Inset, MY = Y + Inset, MW = Size - Inset * 2.f, MH = Size - Inset * 2.f;
	// inner hairline + dot grid
	P.Tile(X + 10.f, Y + 8.f, Size - 18.f, 1.f, WithA(HC::Paper, 0.08f));
	P.Tile(X + 10.f, Y + Size - 9.f, Size - 18.f, 1.f, WithA(HC::Paper, 0.05f));
	for (int32 gy = 1; gy <= 5; ++gy)
	{
		for (int32 gx = 1; gx <= 5; ++gx)
		{
			P.Disc(X + Size * (float)gx / 6.f, Y + Size * (float)gy / 6.f, 1.1f, WithA(HC::Paper, 0.10f), 6);
		}
	}
	// ── 路线几何：扫描采样点求 XY 包围盒（自由模式把 12 个缓存位置也纳入范围）──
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
	// P15: 7% breathing margin so the route never touches the card edge.
	// ── P15：留 7% 呼吸边距，保证路线不贴卡片边缘；MP() 把世界坐标(厘米)等比缩放并翻转 Y 映射到卡片设计坐标 ──
	const float PadX = FMath::Max(70.f, (MaxX - MinX) * 0.07f);
	const float PadY = FMath::Max(70.f, (MaxY - MinY) * 0.07f);
	const float SpanX = FMath::Max(1000.f, MaxX - MinX) + PadX * 2.f;
	const float SpanY = FMath::Max(1000.f, MaxY - MinY) + PadY * 2.f;
	const float Sc = FMath::Min(MW / SpanX, MH / SpanY);
	const float OX = MX + (MW - SpanX * Sc) * 0.5f;
	const float OY = MY + (MH - SpanY * Sc) * 0.5f;
	auto MP = [&](const FVector& P3) -> FVector2D
	{
		return FVector2D(OX + (P3.X - (MinX - PadX)) * Sc, OY + ((MaxY + PadY) - P3.Y) * Sc);
	};

	// route: ink shadow underlay, then remaining (dim) and travelled (accent) passes
	const int32 NumS = Tk.Samples.Num();
	const int32 Step = FMath::Max(2, NumS / 90);
	// 函数（lambda）：Pass —— 按步长 Step 把采样区间 [I0,I1] 画成折线（用于墨色底描边/未行驶段/已行驶段多次叠画）──
	auto Pass = [&](int32 I0, int32 I1, const FLinearColor& C, float Th)
	{
		if (NumS < 2 || I1 <= I0) return;
		I0 = FMath::Clamp(I0, 0, NumS - 1); I1 = FMath::Clamp(I1, 0, NumS - 1);
		FVector2D Prev = MP(Tk.Samples[I0]);
		for (int32 i = I0 + Step; ; i += Step)
		{
			const int32 Idx = FMath::Min(i, I1);
			const FVector2D Cur = MP(Tk.Samples[Idx]);
			P.Line(Prev.X, Prev.Y, Cur.X, Cur.Y, C, Th);
			Prev = Cur;
			if (Idx >= I1) break;
		}
	};
	if (bFreeRide)
	{
		Pass(0, NumS - 1, WithA(HC::Ink, 0.60f), 6.5f);
		Pass(0, NumS - 1, WithA(HC::Paper, 0.46f), 2.6f);
	}
	else
	{
		Pass(0, NumS - 1, WithA(HC::Ink, 0.62f), 7.f);
		const int32 CurIdx = FMath::Clamp(FFuelTracks::NearestSampleIndex(GM->SelectedEvent, Pl->GetActorLocation()), 0, FMath::Max(0, NumS - 1));
		Pass(CurIdx, NumS - 1, WithA(HC::Paper, 0.44f), 2.4f);
		Pass(0, CurIdx, WithA(RouteAccent, 0.96f), 3.2f);
		// progress head pearl
		const FVector2D Cpt = MP(Tk.Samples[CurIdx]);
		P.Glow(Cpt.X, Cpt.Y, 10.f, RouteAccent, 0.55f);
		P.Disc(Cpt.X, Cpt.Y, 3.2f, HC::Paper, 12);
	}

	if (bFreeRide)
	{
		// ── 自由模式：绘制燃料缓存点。CollectedMask 位图判断已收集(绿)；未收集为橙色脉冲圆点，最近缓存额外套青色圆环 ──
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
				P.Disc(Pt.X, Pt.Y, 3.6f, WithA(HC::Green, 0.88f), 12);
			}
			else
			{
				const bool bNear = (Caches[i] - Nearest).SizeSquared2D() < 100.f;
				P.Glow(Pt.X, Pt.Y, 9.f, HC::Orange, 0.45f);
				P.Disc(Pt.X, Pt.Y, 4.6f, HC::Orange, 14);
				P.Ring(Pt.X, Pt.Y, 9.f + Pulse * 4.f, WithA(HC::Orange, 0.45f + 0.35f * (1.f - Pulse)), 1.6f, 18);
				if (bNear) P.Ring(Pt.X, Pt.Y, 14.f, WithA(HC::Cyan, 0.85f), 1.8f, 22);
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
		P.Glow(CPt.X, CPt.Y, 18.f + Pulse * 4.f, Def.Accent, 0.60f);
		P.Ring(CPt.X, CPt.Y, 8.f + Pulse * 4.f, WithA(Def.Accent, 0.90f), 2.2f, 20);
		P.Diamond(CPt.X, CPt.Y, 4.6f, HC::Paper);

		// ── P72：对手车辆标记——每辆一个独立颜色（车漆规格色，越界回退编号色板），圆点 + 沿车头朝向的小箭头；实时位置/朝向 ──
		static const FLinearColor FallbackOppCols[8] = {
			HC::Cyan, HC::Gold, HC::Red, HC::Green,
			FLinearColor(0.62f, 0.45f, 0.95f, 1.f), // 紫
			FLinearColor(1.00f, 0.55f, 0.75f, 1.f), // 粉
			HC::Silver, HC::Orange
		};
		int32 OppIdx = 0;
		for (AFuelVehicle* AI : GM->AIVehicles)
		{
			if (!AI) continue;
			FLinearColor Col = FallbackOppCols[OppIdx % 8];
			const FVehicleSpec& Sp = AI->GetSpec();
			if (Sp.Colors.IsValidIndex(AI->GetColorIndex())) Col = Sp.Colors[AI->GetColorIndex()];
			Col.A = 1.f;
			const FVector2D P2 = MP(AI->GetActorLocation());
			const FVector Fwd = AI->GetForward2D();
			FVector2D Fd(Fwd.X, -Fwd.Y);
			if (!Fd.Normalize()) Fd = FVector2D(1.f, 0.f);
			const FVector2D Rt(-Fd.Y, Fd.X);
			P.Disc(P2.X, P2.Y, 5.4f, WithA(HC::Ink, 0.85f), 16);
			P.Disc(P2.X, P2.Y, 4.0f, Col, 14);
			// ── 车头朝向小三角箭头（与玩家箭头同构，色随车漆）──
			TArray<FVector2D> Arr;
			Arr.Add(P2 + Fd * 7.0f);
			Arr.Add(P2 - Fd * 4.2f + Rt * 3.8f);
			Arr.Add(P2 - Fd * 1.4f);
			Arr.Add(P2 - Fd * 4.2f - Rt * 3.8f);
			P.Poly(Arr, Col);
			++OppIdx;
		}
		// start marker
		const FVector2D S2 = MP(FFuelTracks::ControlPosCm(GM->SelectedEvent, 0));
		P.Diamond(S2.X, S2.Y, 6.5f, WithA(HC::Ink, 0.9f));
		P.Diamond(S2.X, S2.Y, 4.4f, HC::Paper);

		// ── P44 领航：小地图上标出下一个目标弯（弯心位置：强度色脉冲环 + 光晕 + 纸白菱形）──
		if (GM->Copilot.bValid)
		{
			if (const FFuelPaceRoute* PR = FFuelCopilot::GetRoute(GM->SelectedEvent))
			{
				FFuelPaceQuery Qm;
				FFuelCopilot::Query(*PR, GM->Copilot.ProgressM, Qm);
				// P44b：仅当前项为弯道时标记弯心（直道分段项没有具体弯心，不画）；标记用该弯最强点 ApexM
				if (Qm.CurIndex >= 0 && PR->Notes.IsValidIndex(Qm.CurIndex) && !PR->Notes[Qm.CurIndex].bStraight && PR->PtsM.Num() > 0)
				{
					const FFuelPaceNote& Nt = PR->Notes[Qm.CurIndex];
					const int32 ApexIdx = FMath::Clamp(FMath::RoundToInt(Nt.ApexM / FMath::Max(0.01f, PR->StepM)), 0, PR->PtsM.Num() - 1);
					const FVector2D Ap = MP(FVector(PR->PtsM[ApexIdx].X * 100.f, PR->PtsM[ApexIdx].Y * 100.f, 0.f));
					const FLinearColor Cc = CopilotSevColor(Nt.Severity);
					const float PulseN = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 5.5f);
					P.Glow(Ap.X, Ap.Y, 11.f + PulseN * 3.f, Cc, 0.55f);
					P.Ring(Ap.X, Ap.Y, 7.f + PulseN * 3.f, WithA(Cc, 0.92f), 1.8f, 18);
					P.Diamond(Ap.X, Ap.Y, 3.4f, HC::Paper);
				}
			}
		}
	}

	// player arrow
	{
		// ── 玩家自身：在位置点画墨色圆底 + 沿车头朝向(GetForward2D)旋转的纸白外/橙色内双层箭头 + 脉冲橙色光晕 ──
		const FVector2D PP = MP(Pl->GetActorLocation());
		const FVector Fwd3 = Pl->GetForward2D();
		FVector2D Fd(Fwd3.X, -Fwd3.Y);
		if (!Fd.Normalize()) Fd = FVector2D(1.f, 0.f);
		const FVector2D Rt(-Fd.Y, Fd.X);
		const float PulseP = 0.5f + 0.5f * FMath::Sin((float)FPlatformTime::Seconds() * 6.f);
		P.Glow(PP.X, PP.Y, 15.f + PulseP * 5.f, HC::Orange, 0.55f);
		P.Disc(PP.X, PP.Y, 10.5f, WithA(HC::Ink, 0.80f), 20);
		TArray<FVector2D> Arrow;
		Arrow.Add(PP + Fd * 12.5f);
		Arrow.Add(PP - Fd * 7.5f + Rt * 7.6f);
		Arrow.Add(PP - Fd * 2.6f);
		Arrow.Add(PP - Fd * 7.5f - Rt * 7.6f);
		P.Poly(Arrow, HC::Paper);
		TArray<FVector2D> ArrowIn;
		ArrowIn.Add(PP + Fd * 9.2f);
		ArrowIn.Add(PP - Fd * 4.8f + Rt * 4.6f);
		ArrowIn.Add(PP - Fd * 1.2f);
		ArrowIn.Add(PP - Fd * 4.8f - Rt * 4.6f);
		P.Poly(ArrowIn, HC::Orange);
	}

	// compass
	P.Diamond(X + Size - 24.f, Y + 29.f, 3.4f, WithA(HC::Paper, 0.55f));
	P.Text(FFuelLoc::T(TEXT("N")), X + Size - 24.f, Y + 36.f, 11.f, WithA(HC::Paper, 0.62f), 4, 1, 1.f, 0.5f);
}

// ----------------------------------------------------------------------------
// 函数：DrawCopilotPanel —— P44/P45 领航系统（Co-driver / Pace Notes）路书面板，顶部居中玻璃卡（464×136）：
//   1) 先用玩家位置推进 FFuelCopilotState（FFuelCopilot::Update），再按进度查询路书（FFuelCopilot::Query）；
//      仅在倒计时/比赛/自由驾驶流程工作；未定位或横向偏离路线 >90m（自由驾驶离开赛道）时隐藏；
//   2) 标题行：左 "领航员 // 路书"、右 路线进度 "x.x / y.y km"；
//   3) 左侧转向箭头图标：弯道按方向镜像、扫掠角随强度 1..6 从 42° 增至 168°、颜色按强度（青/金/橙/红），
//      距弯越近背后脉冲光晕越亮；直道项/无路书时为青色直行箭头；
//   4) 中部：弯道 = 大字方向+强度（"左 4"/"LEFT 4"）+ 特征行（短弯/长弯 · 收紧/放开 + P45 地形特征 坡顶/跳坡/…，
//      皆无时显示总转角）；直道项 = "直道" + "直道分段 xxx 米"（+ 地形特征）；无路书 = "直道" + "全油门直道"；
//   5) 右侧：距目标点剩余距离（弯道项=弯入口，直道项=直道终点即下一弯入口；≥100m 取整到 5m，
//      弯中或距弯入口 <10m 改为脉冲 "进弯/NOW"，≤40m 数字染强度色）；已无路书时显示 "终点" + 剩余米数；
//   6) P45 路面条（Y0+83 起 20px 胶囊，整宽）：左 = 路面色圆点 + "路面  沙地 · 松软"（当前位置路面）；
//      右 = 下一次路面变化倒计时 "180 米  >>  盐壳"（≤120m 变金色脉冲；无变化不显示）；
//   7) 底部（细分割线下方）："接着" + 最多 3 个后续路书项胶囊（弯道项：强度色圆点 + "右3  180 米"）。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawCopilotPanel —— P44/P45 领航系统（Co-driver / Pace Notes）路书牌（P59 Forza 风格重绘：宽 420×136，位于右侧信息柱 X0/Y0）：
//   1) 先用玩家位置推进 FFuelCopilotState（FFuelCopilot::Update），再按进度查询路书（FFuelCopilot::Query）；
//      仅在倒计时/比赛/自由驾驶流程工作；未定位或横向偏离路线 >90m（自由驾驶离开赛道）时隐藏；
//   2) 外框：右上切角硬边深墨平板 + 左侧整高强度色条（弯道取强度色 青/金/橙/红，直道为青色）；
//   3) 标题行：左 "领航员 // 路书"、右 路线进度 "x.x / y.y km"；
//   4) 左侧转向箭头图标：弯道按方向镜像、扫掠角随强度 1..6 从 42° 增至 168°、颜色按强度，距弯越近背后脉冲光晕越亮；
//   5) 中部：弯道 = 窄体大字方向+强度（"左 4"/"LEFT 4"）+ 特征行（短弯/长弯 · 收紧/放开 + 地形特征 坡顶/跳坡/…，
//      皆无时显示总转角）；直道项 = "直道" + "直道分段 xxx 米"（+ 地形特征）；无路书 = "直道" + "全油门直道"；
//   6) 右侧：距目标点剩余距离（弯道=弯入口，直道=直道终点；≥100m 取整到 5m，弯中或 <10m 改为斜切实心 "进弯/NOW"，
//      ≤40m 数字染强度色）；无路书后显示 "终点" + 剩余米数；
//   7) P45/P59 路面条（Y0+86，高 20 扁平暗带）：左 = 路面色斜块 + "路面  沙地 · 松软"；右 = 下一次路面变化倒计时（≤120m 金橙脉冲）；
//   8) 底部："接着" + 最多 3 个后续路书项（斜切强度色条 + "右3  180 米"，取消旧胶囊）。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawCopilotPanel(FFuelHudPainter& P, AFuelGameMode* GM, float X0, float Y0)
{
	AFuelVehicle* Pl = GM ? GM->Player : nullptr;
	if (!Pl || !GM->World) return;
	// 仅倒计时 / 比赛中 / 自由驾驶时更新与显示（菜单、暂停、结算不显示）
	if (GM->Flow != EFuelFlow::Racing && GM->Flow != EFuelFlow::Countdown && GM->Flow != EFuelFlow::FreeRide) return;
	FFuelCopilot::Update(GM->SelectedEvent, Pl->GetActorLocation(), GM->Copilot);
	const FFuelPaceRoute* Rt = FFuelCopilot::GetRoute(GM->SelectedEvent);
	if (!Rt || Rt->PtsM.Num() < 2) return;
	if (!GM->Copilot.bValid || FMath::Abs(GM->Copilot.LateralM) > 90.f) return;

	FFuelPaceQuery Q;
	FFuelCopilot::Query(*Rt, GM->Copilot.ProgressM, Q);
	const bool bHasNote = (Q.CurIndex >= 0 && Rt->Notes.IsValidIndex(Q.CurIndex));
	const FFuelPaceNote* Nt = bHasNote ? &Rt->Notes[Q.CurIndex] : nullptr;
	const bool bHasCorner = bHasNote && !Nt->bStraight;
	const bool bStraightNow = bHasNote && Nt->bStraight;
	const float Now = (float)FPlatformTime::Seconds();

	// P45：地形/环境特征后缀（按优先级最多取 MaxN 个：跳坡 > 坡顶 > 凹谷 > 颠簸 > 陡上坡 > 陡下坡 > 预留项）
	auto FlagsSuffix = [](uint32 Flags, int32 MaxN) -> FString
	{
		FString Out;
		for (int32 k = 0; k < MaxN; ++k)
		{
			const TCHAR* Key = FFuelCopilot::FlagLocKey(Flags, k);
			if (!Key) break;
			Out += TEXT("  ·  ");
			Out += FFuelLoc::T(Key);
		}
		return Out;
	};

	// 颜色与箭头参数：弯道取强度色（1-2 青 / 3 金 / 4 橙 / 5-6 红）；直道项/无路书用青色直行
	const FLinearColor SevCol = bHasCorner ? CopilotSevColor(Nt->Severity) : HC::Cyan;
	const int32 Dir = bHasCorner ? (Nt->AngleDeg > 0.f ? 1 : -1) : 0;
	const float SweepDeg = bHasCorner ? (16.f + 26.f * (float)Nt->Severity) : 0.f; // 1→42° … 6→172°（内部夹到 168°）

	// ── P59 外框：切角硬边深墨平板 + 左侧整高强度色条 ──
	const float W = 420.f, H = 136.f;
	P.GlassCard(X0, Y0, W, H, 22.f, 1.f, SevCol, 0.9f);

	// ── 标题行：CO-DRIVER // PACE NOTES（左） + 路线进度 km（右）──
	P.Text(Tracked(FFuelLoc::T(TEXT("CO-DRIVER // PACE NOTES"))), X0 + 20.f, Y0 + 9.f, 9.5f, WithA(HC::Paper, 0.50f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%.1f / %.1f km"), GM->Copilot.ProgressM * 0.001f, Rt->LengthM * 0.001f), X0 + W - 20.f, Y0 + 9.f, 9.5f, WithA(HC::Paper, 0.46f), 6, 2, 0.f);

	// ── 左侧转向箭头图标：接近弯道时背后出现强度色光晕 ──
	const float IcX = X0 + 62.f;
	const float IcBase = Y0 + 86.f;
	const float Near = bHasCorner ? FMath::Clamp(1.f - Q.CurDistM / 140.f, 0.f, 1.f) : 0.f;
	if (bHasCorner && Near > 0.05f)
	{
		P.Glow(IcX + Dir * 12.f, Y0 + 58.f, 28.f + 10.f * Near, SevCol, 0.10f + 0.22f * Near);
	}
	DrawPaceTurnArrow(P, IcX, IcBase, 20.f, Dir, SweepDeg, SevCol, 5.0f);

	// 竖分隔线（图标列 | 文字列）
	P.Tile(X0 + 118.f, Y0 + 30.f, 1.f, 48.f, WithA(HC::Paper, 0.12f));

	// ── 中部：方向 + 强度 / 特征行（几何修饰 + P45 地形特征）──
	const float TX = X0 + 134.f;
	if (bHasCorner)
	{
		const FString Main = FFuelLoc::Tf(Nt->AngleDeg > 0.f ? TEXT("RIGHT %d") : TEXT("LEFT %d"), Nt->Severity);
		P.Text(Main, TX, Y0 + 24.f, 34.f, HC::Paper, 5, 0, 2.f, 0.55f);
		// 特征行：短/长弯 + 收紧/放开 + 地形特征（坡顶/跳坡/凹谷/颠簸/陡坡，最多 2 个）；皆无时显示总转角
		TArray<FString> Mods;
		if (Nt->bShort) Mods.Add(FFuelLoc::T(TEXT("SHORT")));
		if (Nt->bLong) Mods.Add(FFuelLoc::T(TEXT("LONG")));
		if (Nt->Modifier == 1) Mods.Add(FFuelLoc::T(TEXT("TIGHTENS")));
		else if (Nt->Modifier == 2) Mods.Add(FFuelLoc::T(TEXT("OPENS")));
		FString Sub;
		if (Mods.Num() > 0)
		{
			Sub = Mods[0];
			for (int32 k = 1; k < Mods.Num(); ++k) Sub += TEXT("  ·  ") + Mods[k];
		}
		else
		{
			Sub = FFuelLoc::Tf(TEXT("%d° TURN"), FMath::Max(1, FMath::RoundToInt(FMath::Abs(Nt->AngleDeg))));
		}
		Sub += FlagsSuffix(Nt->Flags, 2);
		P.Text(Sub, TX, Y0 + 64.f, 12.f, WithA(SevCol, 0.95f), 6, 0, 1.f, 0.45f);
	}
	else
	{
		// 直道项或无路书：直行大字 + 副标题（P93：直道项副标题预告紧接着的弯道方向/强度，右侧数字倒计时到该弯入口；
		// 无路书时为全油门直道）
		P.Text(FFuelLoc::T(TEXT("STRAIGHT")), TX, Y0 + 24.f, 34.f, HC::Paper, 5, 0, 2.f, 0.55f);
		FString Sub = FFuelLoc::T(TEXT("OPEN ROAD  //  FLAT OUT"));
		if (bStraightNow && Q.Count > 0)
		{
			const FFuelPaceNote& Nx = Rt->Notes[Q.UpIndex[0]];
			const FString DirStr = FFuelLoc::Tf(Nx.AngleDeg > 0.f ? TEXT("RIGHT %d") : TEXT("LEFT %d"), Nx.Severity);
			Sub = FFuelLoc::Tf(TEXT("STRAIGHT  //  NEXT  %s"), *DirStr);
		}
		if (bStraightNow) Sub += FlagsSuffix(Nt->Flags, 1);
		P.Text(Sub, TX, Y0 + 64.f, 12.f, WithA(HC::Cyan, 0.90f), 6, 0, 1.f, 0.45f);
	}

	// ── 右侧：距目标点距离 / 脉冲 "进弯" / 终点剩余 ──
	const float RX = X0 + W - 20.f;
	if (bHasCorner || bStraightNow)
	{
		if (bHasCorner && (Q.bInCorner || Q.CurDistM < 10.f))
		{
			const float Pulse = 0.72f + 0.28f * FMath::Abs(FMath::Sin(Now * 9.f));
			P.SkewTag(RX - 84.f, Y0 + 24.f, FFuelLoc::T(TEXT("NOW")), 24.f, 5, WithA(SevCol, Pulse), HC::Ink, 12.f, 38.f);
		}
		else
		{
			const int32 Rounded = (Q.CurDistM >= 100.f) ? (FMath::RoundToInt(Q.CurDistM / 5.f) * 5) : FMath::RoundToInt(Q.CurDistM);
			const FString NumStr = FString::FromInt(FMath::Max(1, Rounded));
			const FString UnitStr = TEXT(" m");
			const float WNum = P.TextW(NumStr, 44.f, 5);
			const float WUnit = P.TextW(UnitStr, 15.f, 6);
			const bool bHot = Q.CurDistM <= 40.f;
			const float NX = RX - WNum - WUnit - 2.f;
			P.Text(NumStr, NX, Y0 + 20.f, 44.f, bHot ? SevCol : HC::Paper, 5, 0, 2.f, 0.55f);
			P.Text(UnitStr, NX + WNum + 2.f, Y0 + 50.f, 15.f, WithA(HC::Paper, 0.62f), 6, 0, 1.f, 0.45f);
		}
	}
	else if (Q.bRouteDone)
	{
		const float Rem = FMath::Max(0.f, Rt->LengthM - GM->Copilot.ProgressM);
		P.Text(FFuelLoc::T(TEXT("FINISH")), RX, Y0 + 28.f, 22.f, WithA(HC::Paper, 0.88f), 5, 2, 1.5f, 0.5f);
		P.Text(FFuelLoc::Tf(TEXT("%d m"), FMath::RoundToInt(Rem)), RX, Y0 + 56.f, 15.f, WithA(HC::Cyan, 0.92f), 6, 2, 1.f, 0.45f);
	}

	// ── P45/P59 路面条（扁平直角暗带，取消旧胶囊）：当前位置路面（色块 + 名称 + 松软） | 右侧：下一次路面变化倒计时 ──
	{
		const float SY = Y0 + 86.f;
		P.Tile(X0 + 14.f, SY, W - 32.f, 20.f, WithA(HC::Paper, 0.07f));
		const FLinearColor SurfCol = CopilotSurfaceColor(Q.Surface);
		P.Parallelogram(X0 + 22.f, SY + 3.f, 5.f, 14.f, 3.f, SurfCol);
		FString SurfStr = FFuelLoc::T(TEXT("SURFACE")) + TEXT("  ") + FFuelLoc::T(FFuelCopilot::SurfaceLocKey(Q.Surface));
		if (Q.bSurfaceLoose) SurfStr += TEXT("  ·  ") + FFuelLoc::T(TEXT("FLAG LOOSE"));
		P.Text(SurfStr, X0 + 38.f, SY + 4.f, 11.5f, WithA(HC::Paper, 0.90f), 5, 0, 1.f, 0.4f);
		if (Q.NextSurfaceDistM >= 0.f && Q.NextSurface != (uint8)EFuelPaceSurface::Unknown)
		{
			const FLinearColor ChgCol = CopilotSurfaceColor(Q.NextSurface);
			const FString ChgStr = FFuelLoc::Tf(TEXT("%d m  >>  %s"), FMath::RoundToInt(Q.NextSurfaceDistM), *FFuelLoc::T(FFuelCopilot::SurfaceLocKey(Q.NextSurface)));
			const bool bNear = Q.NextSurfaceDistM <= 120.f;
			const float Blink = bNear ? (0.72f + 0.28f * FMath::Abs(FMath::Sin(Now * 8.f))) : 1.f;
			P.Text(ChgStr, X0 + W - 22.f, SY + 4.f, 11.f, WithA(LerpC(ChgCol, HC::Orange, bNear ? 0.45f : 0.f), 0.92f * Blink), 6, 2, 1.f, 0.4f);
		}
	}

	// ── 底部："接着" + 最多 3 个后续路书项（斜切强度色条 + 文字，取消旧胶囊）──
	P.Text(Tracked(FFuelLoc::T(TEXT("THEN"))), X0 + 18.f, Y0 + 114.f, 9.5f, WithA(HC::Paper, 0.42f), 6, 0, 0.f);
	float ChipX = X0 + 74.f;
	for (int32 k = 0; k < Q.Count && k < 3; ++k)
	{
		if (!Rt->Notes.IsValidIndex(Q.UpIndex[k])) continue;
		const FFuelPaceNote& Un = Rt->Notes[Q.UpIndex[k]];
		FString Str;
		FLinearColor Cc;
		if (Un.bStraight)
		{
			Str = FFuelLoc::Tf(TEXT("STRAIGHT  %d m"), FMath::RoundToInt(Q.UpDistM[k]));
			Cc = HC::Cyan;
		}
		else
		{
			Str = (Un.AngleDeg > 0.f)
				? FFuelLoc::Tf(TEXT("R%d  %d m"), Un.Severity, FMath::RoundToInt(Q.UpDistM[k]))
				: FFuelLoc::Tf(TEXT("L%d  %d m"), Un.Severity, FMath::RoundToInt(Q.UpDistM[k]));
			Cc = CopilotSevColor(Un.Severity);
		}
		const float TW = P.TextW(Str, 12.5f, 5) + 26.f;
		if (ChipX + TW > X0 + W - 12.f) break;
		P.Parallelogram(ChipX, Y0 + 111.f, 5.f, 16.f, 3.f, Cc);
		P.Text(Str, ChipX + 12.f, Y0 + 113.f, 12.5f, WithA(HC::Paper, 0.88f), 5, 0, 1.f, 0.4f);
		ChipX += TW + 6.f;
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawSpeedo —— 右下角速度仪表盘（详见文件头）：
//   速度 Kmh 夹到 0..330，进度 Frac=Kmh/300，表盘从 135° 起扫 270°（Ang lambda）；加速时青色、超速(Frac>0.86)红色、其余橙色。
//   卡片高度随是否显示车损自适应（378 或 414）；依次绘制：顶部地面材质胶囊与 FPS 读数、表盘底圆与外圈、270° 刻度轨道与红色危险区、
//   渐变数值弧+发光头、0..300 刻度线与每 60 的数字、指针与轴心、大号数字速度与 KM/H、档位数字/倒车 R 与转速条、氮气胶囊条、
//   可选车损条、氮气加速标签。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawSpeedo —— P59 Forza Horizon 风格速度仪表簇（取代旧圆形表盘，右下角 424×(246 或 292 含车损)）：
//   Kmh 夹到 0..330，Frac=Kmh/300；加速时强调色青色、超速(Frac>0.86)红色、其余品牌橙；氮气加速时顶边青色高亮。
//   布局（自上而下）：斜切实心档位块（反白档位/倒车 R）+ 地面材质斜块与文字 + FPS 读数 + 水平转速条（每 1/8 刻度）；
//   发丝分隔线；超大窄体车速数字（右对齐）+ 左侧 KM/H；0..300 水平速度刻度轨（每 20 刻度、每 60 标数字、86%+ 红色危险区）；
//   底部 NITRO 扁平条（<25% 变红）与可选 DAMAGE 车损条（>60% 变红）。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const bool bShowFps = GM->Save && GM->Save->ShowFPS;
	const float Dmg = Pl->GetDamage();
	const bool bDmg = Dmg > 0.01f;
	const float CW = 424.f;
	const float CH = bDmg ? 292.f : 246.f;
	const float X = P.DW - 36.f - CW;
	const float Y = P.DH - 22.f - CH;
	// ── 速度映射与强调色：Kmh 夹 0..330，Frac = Kmh/300；加速=青、超速(>86%)=红、常规=橙 ──
	const float Kmh = FMath::Clamp(FMath::Abs(Pl->GetSpeedKmh()), 0.f, 330.f);
	const float Frac = FMath::Clamp(Kmh / 300.f, 0.f, 1.f);
	const bool bBoost = Pl->IsBoostingNow();
	const bool bHot = Frac > 0.86f;
	const FLinearColor Acc = bBoost ? HC::Cyan : (bHot ? HC::Red : HC::Orange);

	P.GlassCard(X, Y, CW, CH, 26.f, 1.f, bBoost ? HC::Cyan : FLinearColor::Transparent, 1.f);
	if (bBoost) P.Tile(X, Y, CW - 21.f, 3.f, WithA(HC::Cyan, 0.95f));

	const float InX = X + 20.f, InW = CW - 40.f;

	// --- top strip: slanted solid gear block + rpm rail + surface / fps readout ---
	{
		// 斜切档位块：实心强调色平行四边形 + 反白大号档位（倒车 R 用青色）
		const int32 G = FMath::Clamp(Pl->GetGear(), 1, 6);
		const bool bRev = Pl->GetForwardSpeed() < -0.8f;
		const FString GearTxt = bRev ? FString(TEXT("R")) : FString::Printf(TEXT("%d"), G);
		const float Sk = 12.f;
		P.Parallelogram(X + 20.f, Y + 16.f, 46.f, 40.f, Sk, bRev ? HC::Cyan : Acc);
		P.Text(GearTxt, X + 20.f + 23.f + Sk * 0.5f, Y + 19.f, 33.f, HC::Ink, 5, 1, 0.f);

		const float RR = FMath::Clamp(Pl->GetGearRatio(), 0.f, 1.f);
		const float RX0 = InX + 86.f, RW = CW - 20.f - RX0, RY = Y + 36.f, RH = 8.f;
		P.Parallelogram(RX0, Y + 17.f, 5.f, 13.f, 3.f, Acc);
		P.Text(Pl->SurfaceName, RX0 + 12.f, Y + 16.f, 11.5f, WithA(HC::Paper, 0.82f), 6, 0, 1.f, 0.4f);
		if (bShowFps)
		{
			P.Text(FString::Printf(TEXT("%.0f FPS  %.1f MS"), SmoothedFPS, SmoothedFrameMs), X + CW - 20.f, Y + 16.f, 11.f, WithA(HC::Paper, 0.52f), 6, 2, 0.f);
		}
		P.Tile(RX0, RY, RW, RH, FLinearColor(1.f, 1.f, 1.f, 0.13f));
		P.Tile(RX0 + RW * 0.86f, RY, RW * 0.14f, RH, WithA(HC::Red, 0.50f));
		if (RR > 0.005f) P.Tile(RX0, RY, RW * RR, RH, RR > 0.86f ? HC::Red : Acc);
		for (int32 k = 1; k < 8; ++k) P.Tile(RX0 + RW * (float)k / 8.f - 1.f, RY + RH, 2.f, 4.f, WithA(HC::Paper, 0.30f));
	}
	P.Tile(InX, Y + 64.f, InW, 1.f, WithA(HC::Paper, 0.10f));

	// --- giant condensed speed number + unit ---
	{
		const FString SpeedStr = FString::Printf(TEXT("%.0f"), Kmh);
		const float NumPx = 118.f;
		const float NumW = P.TextW(SpeedStr, NumPx, 5);
		const float NumX = X + CW - 18.f;
		P.Text(SpeedStr, NumX, Y + 56.f, NumPx, HC::Paper, 5, 2, 2.5f, 0.5f);
		P.Text(Tracked(FFuelLoc::T(TEXT("KM/H"))), NumX - NumW - 12.f, Y + 140.f, 17.f, WithA(HC::Paper, 0.56f), 6, 2, 1.f, 0.45f);
	}

	// --- flat speed rail 0..300 with ticks & numerals ---
	{
		const float RY = Y + 180.f, RX0 = InX, RW = InW, RH = 6.f;
		P.Tile(RX0, RY, RW, RH, FLinearColor(1.f, 1.f, 1.f, 0.13f));
		P.Tile(RX0 + RW * 0.86f, RY, RW * 0.14f, RH, WithA(HC::Red, 0.28f));
		if (Frac > 0.004f) P.Tile(RX0, RY, RW * Frac, RH, LerpC(Acc, HC::Paper, 0.10f));
		for (int32 V = 0; V <= 300; V += 20)
		{
			const float Tx = RX0 + RW * ((float)V / 300.f);
			const bool bMajor = (V % 60 == 0);
			P.Tile(FMath::Clamp(Tx - 1.f, RX0, RX0 + RW - 2.f), RY + RH, 2.f, bMajor ? 8.f : 4.f, WithA(HC::Paper, bMajor ? 0.62f : 0.26f));
			if (bMajor)
			{
				const int32 Al = (V == 300) ? 2 : (V == 0 ? 0 : 1);
				P.Text(FString::Printf(TEXT("%d"), V), Tx, RY + 13.f, 9.5f, WithA(HC::Paper, 0.50f), 6, Al, 0.f);
			}
		}
	}

	// --- nitro (+ optional damage) flat bars ---
	const float BF = FMath::Clamp(Pl->GetBoostFraction(), 0.f, 1.f);
	{
		const float NY = Y + 206.f;
		P.Text(Tracked(FFuelLoc::T(TEXT("NITRO"))), InX, NY, 9.5f, WithA(HC::Paper, 0.58f), 6, 0, 0.f);
		P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(BF * 100.f)), X + CW - 20.f, NY - 3.f, 14.f, BF > 0.25f ? HC::Paper : HC::Red, 5, 2, 1.f, 0.4f);
		const FLinearColor NC0 = BF > 0.25f ? FLinearColor(0.08f, 0.36f, 0.55f, 1.f) : FLinearColor(0.42f, 0.07f, 0.05f, 1.f);
		const FLinearColor NC1 = BF > 0.25f ? HC::Cyan : HC::Red;
		P.CapsuleBar(InX, NY + 15.f, InW, 7.f, BF, NC0, NC1);
	}
	if (bDmg)
	{
		const float DY = Y + 250.f;
		P.Text(Tracked(FFuelLoc::Tf(TEXT("DAMAGE %d%%"), FMath::RoundToInt(Dmg * 100.f))), InX, DY, 9.5f, Dmg > 0.6f ? HC::Red : WithA(HC::Paper, 0.58f), 6, 0, 0.f);
		P.CapsuleBar(InX, DY + 15.f, InW, 7.f, FMath::Clamp(Dmg, 0.f, 1.f), Dmg > 0.6f ? FLinearColor(0.50f, 0.08f, 0.05f, 1.f) : FLinearColor(0.50f, 0.20f, 0.04f, 1.f), Dmg > 0.6f ? HC::Red : HC::Orange);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawCountdown —— 开赛倒计时视觉：Frac = CountdownTime/3.9 驱动外圈强调色扫掠进度（带发光头），CellFrac 为当前秒内小数用于数字
//   弹出缩放(Pop=1+0.10*CellFrac)；内容：柔影+墨色玻璃圆盘、环形轨道、扫掠弧与光晕、GET READY 胶囊（两侧菱形）、巨大数字 1..3、
//   赛事名与副标题（开放=赛段数+AI 数；闭环=圈数+AI 数，区分中英文）。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawCountdown —— P59 Forza 风格开赛倒计时：横贯全屏的暗色速度带（上下渐隐）+ 左侧实心强调色斜切速度块（双斜条）+
//   超大白字数字（窄体，按秒内小数 Pop 放大）+ 顶部 "GET READY" 斜杠标题 + 底部 420 宽扁平倒计时进度轨（10 等分刻度）+
//   赛事名（窄体大字）与副标题名牌条。Frac = CountdownTime/3.9。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const float CX = P.DW * 0.5f, CY = P.DH * 0.46f;
	const float Frac = FMath::Clamp(GM->CountdownTime / 3.0f, 0.f, 1.f);
	const float CellFrac = FMath::Clamp(GM->CountdownTime - FMath::FloorToFloat(GM->CountdownTime), 0.f, 1.f);
	// P84：数字直接由同一个 CountdownTime 推导（ceil：3.0→3、2.0→2、1.0→1），与语音/蜂鸣的整数秒切换同帧，杜绝数字先跳/语音滞后
	const int32 Digit = FMath::Clamp(FMath::CeilToInt(GM->CountdownTime), 1, 3);
	const FLinearColor Accent = Def.Accent;

	// ── 全屏暗带：中段最深、上下渐隐，保证亮沙背景上数字与标题清晰 ──
	P.GradVertical(0.f, CY - 200.f, P.DW, 200.f, FLinearColor(0.006f, 0.008f, 0.014f, 1.f), 0.0f, 0.74f, 14);
	P.GradVertical(0.f, CY, P.DW, 200.f, FLinearColor(0.006f, 0.008f, 0.014f, 1.f), 0.74f, 0.0f, 14);

	const float Pop = 1.f + 0.08f * CellFrac;
	// 背后的斜切速度条（实心强调色主块 + 同色系细条 + 纸白细线）
	P.Parallelogram(CX - 250.f * Pop, CY - 152.f, 150.f, 304.f, 56.f, WithA(Accent, 0.94f));
	P.Parallelogram(CX - 250.f * Pop + 180.f, CY - 152.f, 18.f, 304.f, 56.f, WithA(Accent, 0.55f));
	P.Parallelogram(CX + 86.f, CY - 152.f, 10.f, 304.f, 56.f, WithA(HC::Paper, 0.22f));
	P.Text(FString::Printf(TEXT("%d"), Digit), CX + 16.f, CY - 120.f * Pop, 204.f * Pop, HC::Paper, 5, 1, 4.f, 0.55f);

	// "GET READY" 标题行（两侧斜杠块）
	{
		const FString Ready = Tracked(FFuelLoc::T(TEXT("GET READY")));
		const float RW = P.TextW(Ready, 15.f, 6);
		P.Parallelogram(CX - RW * 0.5f - 36.f, CY - 222.f, 18.f, 8.f, 5.f, Accent);
		P.Text(Ready, CX, CY - 226.f, 15.f, HC::Paper, 6, 1, 1.5f, 0.5f);
		P.Parallelogram(CX + RW * 0.5f + 20.f, CY - 222.f, 18.f, 8.f, 5.f, Accent);
	}

	// 倒计时进度轨：扁平条 + 10 等分刻度
	const float BarW = 420.f, BX = CX - BarW * 0.5f, BY = CY + 164.f;
	P.CapsuleBar(BX, BY, BarW, 6.f, Frac, WithA(Accent, 0.55f), Accent);
	for (int32 k = 1; k < 10; ++k) P.Tile(BX + BarW * (float)k / 10.f - 1.f, BY + 6.f, 2.f, 6.f, WithA(HC::Paper, 0.30f));

	// 赛事名 + 副标题名牌条（斜切暗条 + 左侧强调色块）
	P.Text(FFuelLoc::T(Def.Name), CX, CY + 190.f, 38.f, HC::Paper, 5, 1, 2.5f, 0.80f);
	FString SubLine;
	if (Def.bOpen) SubLine = FFuelLoc::Tf(TEXT("%s  //  %d STAGES  //  %d AI RIVALS"), *FFuelLoc::T(Def.Subtitle), Def.GateControls.Num(), GM->GetAICount());
	else if (FFuelLoc::IsZh()) SubLine = FFuelLoc::Tf(TEXT("%s  //  %d 圈  //  %d 名 AI 对手"), *FFuelLoc::T(Def.Subtitle), Def.Laps, GM->GetAICount());
	else SubLine = FString::Printf(TEXT("%s  //  %d LAPS  //  %d AI RIVALS"), *Def.Subtitle, Def.Laps, GM->GetAICount());
	{
		const float SW = P.TextW(SubLine, 14.f, 6) + 52.f;
		P.ChamferFill(CX - SW * 0.5f, CY + 244.f, SW, 30.f, 10.f, 0, FLinearColor(0.040f, 0.048f, 0.064f, 0.82f), FLinearColor(0.014f, 0.018f, 0.026f, 0.88f), true);
		P.Tile(CX - SW * 0.5f, CY + 244.f, 4.f, 30.f, Accent);
		P.Text(SubLine, CX + 2.f, CY + 250.f, 14.f, WithA(HC::Paper, 0.90f), 6, 1, 1.5f, 0.6f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawBanner —— 顶部中央横幅：BannerTime/BannerDuration 计算渐显渐隐透明度 A（首尾各约 0.2s 过渡），卡片宽取标题/副标题最大宽+150
//   且至少 520，位于屏幕中央 y=130 处并随 A 轻微上滑；玻璃卡 + 强调色顶部细线、两侧竖条、左右菱形 + 标题(提亮强调色)与副标题(纸白)。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawBanner —— P59 Forza 风格顶部中央横幅：BannerTime/BannerDuration 计算渐显渐隐透明度 A（首尾各约 0.2s 过渡），
//   宽取标题/副标题最大宽+190 且至少 560，位于中上 y=108（领航牌已移至右侧，不再重叠）并随 A 轻微下滑；
//   斜切平行四边形深墨板（顶边右倾 22）+ 左侧两条实心强调色斜杠 + 顶部强调细线 + 窄体白字标题 + 等宽副标题。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (GM->BannerTime <= 0.f || GM->BannerDuration <= 0.f) return;
	const float T = GM->BannerDuration - GM->BannerTime;
	const float A = FMath::Clamp(FMath::Min(T * 5.f, GM->BannerTime * 5.f), 0.f, 1.f);
	if (A <= 0.01f) return;
	const float TW = P.TextW(GM->BannerTitle, 36.f, 5);
	const float SW = GM->BannerSub.IsEmpty() ? 0.f : P.TextW(GM->BannerSub, 14.f, 6);
	const float W = FMath::Max(560.f, FMath::Max(TW, SW) + 190.f);
	const float H = GM->BannerSub.IsEmpty() ? 76.f : 104.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = 184.f + (1.f - A) * 14.f;
	const FLinearColor BC = GM->BannerColor;
	const float Sk = 22.f;

	P.Parallelogram(X, Y, W, H, Sk, FLinearColor(0.022f, 0.028f, 0.040f, 0.88f * A));
	P.Parallelogram(X + 12.f, Y, 10.f, H, Sk, WithA(BC, 0.95f * A));
	P.Parallelogram(X + 28.f, Y, 4.f, H, Sk, WithA(BC, 0.55f * A));
	P.Tile(X + Sk + 46.f, Y, W - 92.f, 2.f, WithA(BC, 0.95f * A));
	P.Text(GM->BannerTitle, P.DW * 0.5f + 18.f, Y + (GM->BannerSub.IsEmpty() ? 17.f : 13.f), 36.f, WithA(HC::Paper, A), 5, 1, 2.f, 0.5f);
	if (!GM->BannerSub.IsEmpty())
	{
		P.Text(GM->BannerSub, P.DW * 0.5f + 18.f, Y + 64.f, 14.f, WithA(LerpC(BC, HC::Paper, 0.35f), 0.92f * A), 6, 1, 1.f, 0.4f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawRaceHud —— 比赛 HUD 总装（详见文件头），各子块依次为：
//   1) 检查点闪光（CheckpointFlash>0.01 且比赛中）：屏幕上下 96px 竖向渐变 + 左右 64px 横向渐变强调色边缘发红光；
//   2) 顶部赛段进度轨：进度 = RaceSeq/总赛段数（倒计时为 0）的胶囊条 + (Stages+1) 个菱形节点（已完成放大并用强调色）；
//   3) 左上名次卡：P1..P4 大字 + /4 + POSITION、分隔线、赛事行(强调色)、赛段/圈数大字、检查点进度行、地面材质；下方腾空(青)/漂移(金)胶囊；
//   4) 中上计时卡：ELAPSED、当前用时大字、BEST 与 GOLD 目标、底部强调色短线；
//   5) 右上天气卡 DrawWeatherChip；左下小地图；右下速度表；底部按键图例（手柄/键鼠两套）；
//   6) 逆行警示：WrongWayTime>0.35s 时中央红色闪烁警示卡（三角感叹号 + WRONG WAY + 复位按键提示）。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawRaceHud —— P59 Forza Horizon 风格比赛 HUD 总装：
//   1) 检查点闪光（CheckpointFlash>0.01 且比赛中）：屏幕四边强调色渐变边缘发光；
//   2) 顶部赛段进度轨：扁平直角轨道 + 强调色填充 + 起点/终点斜切方块与中途细刻度（已通过节点叠强调色菱形）；
//   3) 左上赛事瓦片：左侧实心强调色平行四边形名次块（P# 窄体大白字 + /4 + POSITION）+ 右侧切角深墨板（EVENT 行 / 赛段或圈数窄体大字 /
//      检查点与路面行）；下方 AIRBORNE/DRIFTING 斜切实心标签；
//   4) 中上计时瓦片：切角深墨板 + 底部整宽强调色实心条 + ELAPSED + 窄体计时 + BEST/GOLD 小字；
//   5) 右侧信息柱：右上天气卡（304×86）+ 其下领航路书牌（420×136 @ DW-36-420,130）——不再与横幅重叠；
//   6) 左下小地图、右下 Forza 速度仪表簇、底部按键图例（手柄/键鼠两套）；
//   7) 逆行警示：WrongWayTime>0.35s 时中上 y=132 红色闪烁斜切警示条（左红感叹号块 + WRONG WAY + 复位键提示）。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawRaceHud(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const bool bCountdown = (GM->Flow == EFuelFlow::Countdown);
	const bool bRacing = (GM->Flow == EFuelFlow::Racing);
	const int32 N = FMath::Max(1, Def.ControlMeters.Num());
	const FLinearColor Accent = Def.Accent;

	// checkpoint flash: soft accent glow hugging the screen edges
	// ── 检查点通过闪光：屏幕四边强调色渐变光晕（强度随 CheckpointFlash）──
	if (Pl->CheckpointFlash > 0.01f && bRacing)
	{
		const float FA = FMath::Clamp(Pl->CheckpointFlash, 0.f, 1.f);
		P.GradVertical(0.f, 0.f, P.DW, 96.f, Accent, 0.40f * FA, 0.f);
		P.GradVertical(0.f, P.DH - 96.f, P.DW, 96.f, Accent, 0.f, 0.40f * FA);
		P.GradHorizontal(0.f, 0.f, 64.f, P.DH, WithA(Accent, 0.55f * FA), true);
		P.GradHorizontal(P.DW - 64.f, 0.f, 64.f, P.DH, WithA(Accent, 0.55f * FA), false);
	}

	// ---- top progress rail: flat track + accent fill + tick markers ----
	{
		// ── P59 顶部赛段进度轨：扁平直角轨道 + 强调色填充 + 刻度节点（起终点为斜切方块，已通过节点叠强调色菱形）──
		const int32 Stages = FMath::Max(1, Def.GateControls.Num());
		// ── P72：进度轨 1Hz 缓存：每 1.0s 刷新一次；检查点序号变化或流程切换时立即刷新，保证平滑且准确 ──
		const double NowSec = FPlatformTime::Seconds();
		const int32 CurSeq = bCountdown ? 0 : Pl->RaceSeq;
		const bool bProgressStale = (NowSec - HudRaceProgressStamp >= 1.0) || (CurSeq != HudRaceProgressSeq);
		if (bProgressStale)
		{
			HudRaceProgressStamp = NowSec;
			HudRaceProgressSeq = CurSeq;
			HudRaceProgressFrac = bCountdown ? 0.f : FMath::Clamp((float)CurSeq / (float)Stages, 0.f, 1.f);
		}
		const float RFrac = HudRaceProgressFrac;
		const float RY = 12.f, RX0 = 52.f, RX1 = P.DW - 52.f;
		P.Tile(RX0, RY, RX1 - RX0, 4.f, WithA(HC::Paper, 0.18f));
		P.Tile(RX0, RY, (RX1 - RX0) * RFrac, 4.f, Accent);
		for (int32 Sg = 0; Sg <= Stages; ++Sg)
		{
			const float SXp = RX0 + (RX1 - RX0) * ((float)Sg / (float)Stages);
			const bool bDone = (Sg <= HudRaceProgressSeq && !bCountdown);
			if (Sg == 0 || Sg == Stages)
			{
				P.Parallelogram(SXp - 5.f, RY - 3.f, 10.f, 10.f, 4.f, bDone ? HC::Paper : WithA(HC::Paper, 0.72f));
			}
			else
			{
				P.Tile(SXp - 1.5f, RY - 4.f, 3.f, 12.f, WithA(HC::Paper, 0.55f));
				if (bDone) P.Diamond(SXp, RY + 2.f, 3.6f, Accent);
			}
		}
	}

	// ---- top-left: position block + event/stage tile ----
	{
		// ── P59 左上赛事瓦片：左 = 实心强调色平行四边形名次块（P# 窄体大白字 + /4 + POSITION）；右 = 切角深墨平板显示赛事/赛段/检查点/路面 ──
		const float X0 = 36.f, Y0 = 32.f, H0 = 94.f;
		// ── P78：倒计时期间也显示真实发车顺位（不再硬编码 P3；BuildStandings 按距首目标点距离打破并列）──
		const int32 Place = GM->GetPlayerPlace();
		const FString PlaceStr = FString::Printf(TEXT("P%d"), Place);
		const bool bOpenRace = Def.bOpen && Def.GateControls.Num() > 0;
		const int32 StageN = Def.GateControls.Num();
		const int32 StageNow = FMath::Clamp(Pl->RaceSeq + 1, 1, StageN);
		const FString EvLine = FFuelLoc::Tf(TEXT("EVENT 0%d // %s"), GM->SelectedEvent + 1, *FFuelLoc::T(Def.Name));
		FString BigLine, Row3;
		if (bOpenRace)
		{
			BigLine = FFuelText::StageName(StageNow - 1);
			Row3 = FFuelLoc::Tf(TEXT("STAGE  %d / %d"), StageNow, StageN) + TEXT("   ·   ") + FFuelLoc::Tf(TEXT("CHECKPOINT  %d / %d  ·  %s"), FMath::Min(Pl->RaceSeq, StageN), StageN, *Pl->SurfaceName);
		}
		else
		{
			BigLine = FFuelLoc::T(TEXT("LAP")) + FString::Printf(TEXT("  %d / %d"), FMath::Min(Pl->RaceLap + 1, Def.Laps), Def.Laps);
			Row3 = FFuelLoc::Tf(TEXT("CHECKPOINT  %d / %d  ·  %s"), FMath::Min(Pl->RaceSeq, N - 1), FMath::Max(1, N - 1), *Pl->SurfaceName);
		}
		const float BlockW = FMath::Max3(P.TextW(EvLine, 11.f, 6), P.TextW(BigLine, 27.f, 5), P.TextW(Row3, 12.f, 6));
		const float CardW = 146.f + 20.f + BlockW + 26.f;
		P.GlassCard(X0, Y0, CardW, H0, 22.f, 1.f, FLinearColor::Transparent, 0.9f);
		// 名次块（平行四边形，顶边右倾 18）
		P.Parallelogram(X0, Y0, 130.f, H0, 18.f, WithA(Accent, 0.96f));
		P.Text(PlaceStr, X0 + 18.f, Y0 + 8.f, 58.f, HC::Paper, 5, 0, 2.2f, 0.55f);
		const float PlaceW = P.TextW(PlaceStr, 58.f, 5);
		P.Text(FString::Printf(TEXT("/%d"), GM->GetDriversTotal()), X0 + 18.f + PlaceW + 6.f, Y0 + 42.f, 17.f, WithA(HC::Paper, 0.86f), 3, 0, 1.2f, 0.5f);
		P.Text(Tracked(FFuelLoc::T(TEXT("POSITION"))), X0 + 20.f, Y0 + 72.f, 9.f, WithA(HC::Paper, 0.86f), 6, 0, 1.f, 0.5f);
		// 右侧文字块
		const float TX = X0 + 150.f;
		P.Text(EvLine, TX, Y0 + 11.f, 11.f, Accent, 6, 0, 1.f, 0.4f);
		P.Text(BigLine, TX - 1.f, Y0 + 25.f, 27.f, HC::Paper, 5, 0, 2.f, 0.5f);
		P.Text(Row3, TX, Y0 + 63.f, 12.f, WithA(HC::Paper, 0.64f), 6, 0, 1.f, 0.45f);

		// 「AIRBORNE / DRIFTING」斜切实心标签（取代旧胶囊）
		if (bRacing && (Pl->AirTime > 0.28f || Pl->SlipAmount > 0.55f))
		{
			const bool bAir = Pl->AirTime > 0.28f;
			const FString Txt = bAir ? FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime) : FFuelLoc::T(TEXT("DRIFTING"));
			const FLinearColor Tc = bAir ? HC::Cyan : HC::Gold;
			P.SkewTag(X0, Y0 + H0 + 10.f, Txt, 12.5f, 5, Tc, HC::Ink, 14.f, 28.f);
		}
	}

	// ---- top-centre: stage clock tile ----
	// ── P84：顶部中央让给路书；计时瓦片缩小移到左侧（名次卡正下方），与右侧天气卡对称向两边贴边 ──
	{
		const float CW = 340.f, CH = 88.f;
		const float X = 36.f, CX = X + CW * 0.5f, Y = 136.f;
		P.GlassCard(X, Y, CW, CH, 22.f, 1.f, FLinearColor::Transparent, 0.9f);
		P.Tile(X + 20.f, Y + CH - 3.f, CW - 20.f, 3.f, Accent);
		P.Text(Tracked(FFuelLoc::T(TEXT("ELAPSED"))), CX, Y + 7.f, 9.5f, WithA(HC::Paper, 0.55f), 6, 1, 0.f);
		P.Text(FFuelText::FormatTime(GM->RaceTime), CX, Y + 17.f, 44.f, HC::Paper, 5, 1, 2.2f, 0.55f);
		const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(GM->SelectedEvent)) ? GM->Save->BestTimes[GM->SelectedEvent] : -1.f;
		P.Text(FFuelLoc::Tf(TEXT("BEST %s   //   GOLD %s"), Best > 0.f ? *FFuelText::FormatTime(Best) : TEXT("--:--.--"), *FFuelText::FormatTime(Def.ParGold)), CX, Y + 64.f, 11.f, WithA(HC::Paper, 0.58f), 6, 1, 1.f, 0.4f);
	}

	// P84：顶部中央放置领航路书（用户要求“中间上面放置路书”）；天气卡在右上，计时/名次卡在左上
	DrawCopilotPanel(P, GM, P.DW * 0.5f - 210.f, 32.f);

	// Weather chip top-right
	DrawWeatherChip(P, GM, P.DW - 36.f - 304.f, 32.f, 304.f, 86.f, Accent);

	// Left-bottom minimap, right-bottom speedometer cluster
	DrawMinimap(P, GM, 40.f, P.DH - 26.f - 284.f, 284.f, false);
	DrawSpeedo(P, GM);

	// Bottom control legend strip
	{
		TArray<FLegendEntry> Legend;
		if (bUsingGamepad)
		{
			Legend.Add({ TEXT("RT"), TEXT("THROTTLE") }); Legend.Add({ TEXT("LT"), TEXT("BRAKE") }); Legend.Add({ TEXT("LS"), TEXT("STEER") });
			Legend.Add({ TEXT("A"), TEXT("DRIFT") }); Legend.Add({ TEXT("X"), TEXT("NITRO") }); Legend.Add({ TEXT("Y"), TEXT("CAMERA") });
			Legend.Add({ TEXT("B"), TEXT("RECOVER") }); Legend.Add({ TEXT("L / D-PAD↑"), TEXT("LIGHTS") }); Legend.Add({ TEXT("START"), TEXT("PAUSE") });
		}
		else
		{
			Legend.Add({ TEXT("W/S"), TEXT("THROTTLE") }); Legend.Add({ TEXT("A/D"), TEXT("STEER") }); Legend.Add({ TEXT("SPACE"), TEXT("DRIFT") });
			Legend.Add({ TEXT("SHIFT"), TEXT("NITRO") }); Legend.Add({ TEXT("C"), TEXT("CAMERA") }); Legend.Add({ TEXT("R"), TEXT("RECOVER") }); Legend.Add({ TEXT("L"), TEXT("LIGHTS") });
			Legend.Add({ TEXT("ESC"), TEXT("PAUSE") });
		}
		DrawLegend(P, P.DW * 0.5f - LegendWidth(P, Legend) * 0.5f, P.DH - 44.f, Legend, true);
	}

	// Wrong way alert: red blinking skewed banner under the clock tile
	// ── P59 逆行警示条：斜切深红平板 + 左右实心红斜块 + 红三角感叹号 + WRONG WAY 窄体大字 + 复位按键提示 ──
	if (!bCountdown && Pl->bWrongWay && GM->WrongWayTime > 0.35f && bRacing)
	{
		const float Blink = 0.55f + 0.45f * FMath::Abs(FMath::Sin((float)FPlatformTime::Seconds() * 8.f));
		const float CW = 600.f, CH = 96.f, X = P.DW * 0.5f - CW * 0.5f, Y = 184.f;
		P.Parallelogram(X, Y, CW, CH, 20.f, FLinearColor(0.030f, 0.012f, 0.012f, 0.88f));
		P.Parallelogram(X, Y, 16.f, CH, 20.f, WithA(HC::Red, Blink));
		P.Parallelogram(X + CW - 16.f, Y, 16.f, CH, 20.f, WithA(HC::Red, Blink));
		{
			const float Tx = X + 70.f, Ty = Y + CH * 0.5f + 2.f;
			P.Glow(Tx, Ty, 30.f, HC::Red, 0.28f + 0.30f * Blink);
			TArray<FVector2D> Tri;
			Tri.Add(FVector2D(Tx, Ty - 19.f)); Tri.Add(FVector2D(Tx + 21.f, Ty + 16.f)); Tri.Add(FVector2D(Tx - 21.f, Ty + 16.f));
			P.Poly(Tri, WithA(HC::Red, 0.95f));
			P.Text(TEXT("!"), Tx, Ty - 13.f, 23.f, HC::Ink, 5, 1, 0.f);
		}
		P.Text(FFuelLoc::T(TEXT("WRONG WAY")), P.DW * 0.5f + 22.f, Y + 10.f, 46.f, WithA(LerpC(HC::Red, FLinearColor::White, 0.25f), 0.82f + 0.18f * Blink), 5, 1, 2.2f, 0.5f);
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("TURN AROUND  //  PRESS B TO RECOVER") : TEXT("TURN AROUND  //  PRESS R TO RECOVER")), P.DW * 0.5f + 22.f, Y + 64.f, 14.f, WithA(HC::Paper, 0.86f), 6, 1, 1.f, 0.45f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawFreeRideHud —— 自由驾驶模式 HUD（详见文件头）：
//   强调色按天气取（雷暴/暴雪用青色，其余橙色）；左上标题区（FREE RIDE // PRIME RIDGE、OPEN WORLD、当前地形区与天气）；
//   燃料缓存卡（12 格进度点、NEAREST CACHE 距离或全部收集提示）；90 秒冲刺面板或按键提示；天气卡带“切换天气”附注；小地图(自由模式)、
//   速度表、底部图例、腾空>0.28s 时的 AIRBORNE 胶囊。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawFreeRideHud —— P59 Forza 风格自由驾驶 HUD：
//   强调色按天气取（雷暴/暴雪用青色，其余橙色）；左上标题区（实心斜切竖块 + FREE RIDE // PRIME RIDGE 小标题 + 窄体 OPEN WORLD +
//   当前地形区与天气）；燃料缓存瓦片（12 格直角进度块、NEAREST CACHE 距离或全部收集提示）；90 秒冲刺瓦片或按键提示；
//   右侧信息柱：天气卡（带切换天气附注）+ 其下领航路书牌（Y=152）；左下小地图(自由模式)、右下速度仪表簇、底部图例、
//   腾空>0.28s 时的 AIRBORNE 斜切实心标签。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl || !GM->World) return;
	const EFuelWeather Wx = GM->World->GetWeather();
	const FLinearColor Accent = (Wx == EFuelWeather::Thunder || Wx == EFuelWeather::Blizzard) ? HC::Cyan : HC::Orange;

	// top-left title cluster
	// ── 左上标题区：实心强调色斜切竖块 + 小标题 + 窄体 OPEN WORLD 大字 + 当前区域与天气行 ──
	P.Parallelogram(40.f, 30.f, 6.f, 78.f, 10.f, Accent);
	P.Text(FFuelLoc::T(TEXT("FREE RIDE // PRIME RIDGE")), 62.f, 28.f, 11.f, Accent, 6, 0, 1.2f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("OPEN WORLD")), 60.f, 43.f, 52.f, HC::Paper, 5, 0, 2.5f, 0.55f);
	// P91-3：自由驾驶 HUD 顶部天气行同样区分白昼晴天与晴夜
	const bool bClearNightTitle = (Wx == EFuelWeather::Clear && GM->World->GetSunElevationDeg() < -1.f);
	P.Text(FString::Printf(TEXT("%s  //  %s"), *Pl->CurrentZone, bClearNightTitle ? *FFuelLoc::T(TEXT("CLEAR NIGHT")) : *FFuelText::WeatherName(Wx)), 62.f, 106.f, 16.f, WithA(HC::Paper, 0.76f), 2, 0, 1.5f, 0.6f);

	// cache tracker tile
	// ── 燃料缓存追踪瓦片：切角深墨平板（左侧强调色条）；标题 FUEL CACHES、n/12 窄体计数、12 个直角进度块（已收集为实心橙）；下方最近缓存距离(青)或全部收集(绿) ──
	const float CX = 40.f, CY = 148.f, CW = 400.f, CH = 128.f;
	P.GlassCard(CX, CY, CW, CH, 22.f, 1.f, Accent, 0.9f);
	P.Text(Tracked(FFuelLoc::T(TEXT("FUEL CACHES"))), CX + 22.f, CY + 14.f, 9.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%d / 12"), GM->FreeRideCaches), CX + CW - 20.f, CY + 7.f, 28.f, HC::Paper, 5, 2);
	const int32 CacheMask = GM->Save ? GM->Save->CollectedMask : 0;
	for (int32 i = 0; i < 12; ++i)
	{
		const float PipX = CX + 22.f + i * 29.5f;
		const bool bGot = (CacheMask & (1 << i)) != 0;
		P.Parallelogram(PipX, CY + 52.f, 22.f, 10.f, 4.f, bGot ? HC::Orange : FLinearColor(1.f, 1.f, 1.f, 0.12f));
	}
	FVector Nearest; float NDist = 0.f;
	if (GM->GetNearestCacheInfo(Nearest, NDist))
	{
		P.Parallelogram(CX + 24.f, CY + 92.f, 5.f, 14.f, 3.f, HC::Cyan);
		P.Text(FFuelLoc::Tf(TEXT("NEAREST CACHE  %d m"), FMath::RoundToInt(NDist)), CX + 40.f, CY + 88.f, 14.f, HC::Cyan, 6, 0, 1.f, 0.4f);
	}
	else
	{
		P.Parallelogram(CX + 24.f, CY + 92.f, 5.f, 14.f, 3.f, HC::Green);
		P.Text(FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE")), CX + 40.f, CY + 89.f, 13.f, HC::Green, 6, 0, 1.f, 0.4f);
	}

	// 90 s free-ride sprint tile
	// ── 90 秒自由冲刺瓦片：剩余秒数 / 期间收集数 / 历史最佳，底部剩余时间进度条；未激活时显示启动按键提示（手柄 X / 键盘 T）──
	if (GM->bSprintActive)
	{
		const float SY = CY + CH + 10.f;
		P.GlassCard(CX, SY, CW, 70.f, 20.f, 1.f, HC::Orange, 0.9f);
		P.Text(Tracked(FFuelLoc::T(TEXT("90s SPRINT"))), CX + 22.f, SY + 10.f, 9.5f, HC::Orange, 6, 0, 0.f);
		P.Text(FFuelLoc::Tf(TEXT("%.0f s   //   %d CACHES   //   BEST %d"), FMath::Max(0.f, GM->SprintTimeLeft), FMath::Max(0, GM->FreeRideCaches - GM->SprintStartCaches), GM->Save ? GM->Save->FreeRideSprintBest : 0), CX + 22.f, SY + 27.f, 16.f, HC::Paper, 2);
		P.CapsuleBar(CX + 22.f, SY + 56.f, CW - 42.f, 4.f, FMath::Clamp(GM->SprintTimeLeft / 90.f, 0.f, 1.f), WithA(HC::Orange, 0.50f), HC::Orange);
	}
	else
	{
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("X  START 90s SPRINT") : TEXT("T  START 90s SPRINT")), CX + 8.f, CY + CH + 12.f, 13.f, WithA(HC::Paper, 0.62f), 6, 0, 1.f, 0.5f);
	}

	// ── 右侧信息柱：右上天气卡（附注切换天气按键）+ 其下领航路书牌；左下小地图(自由模式含缓存点) + 右下速度仪表簇 + 底部图例 ──
	DrawWeatherChip(P, GM, P.DW - 36.f - 304.f, 32.f, 304.f, 86.f, Accent, FFuelLoc::T(bUsingGamepad ? TEXT("VIEW / RB  CYCLE WEATHER") : TEXT("V  CYCLE WEATHER")));
	DrawCopilotPanel(P, GM, P.DW * 0.5f - 210.f, 32.f);

	DrawMinimap(P, GM, 40.f, P.DH - 26.f - 284.f, 284.f, true);
	DrawSpeedo(P, GM);

	{
		TArray<FLegendEntry> Legend;
		if (bUsingGamepad)
		{
			Legend.Add({ TEXT("RT"), TEXT("THROTTLE") }); Legend.Add({ TEXT("LT"), TEXT("BRAKE") }); Legend.Add({ TEXT("LS"), TEXT("STEER") });
			Legend.Add({ TEXT("A"), TEXT("DRIFT") }); Legend.Add({ TEXT("X"), TEXT("NITRO") }); Legend.Add({ TEXT("Y"), TEXT("CAMERA") });
			Legend.Add({ TEXT("VIEW"), TEXT("WEATHER") }); Legend.Add({ TEXT("B"), TEXT("RECOVER") }); Legend.Add({ TEXT("START"), TEXT("MENU") });
		}
		else
		{
			Legend.Add({ TEXT("W/S"), TEXT("THROTTLE") }); Legend.Add({ TEXT("A/D"), TEXT("STEER") }); Legend.Add({ TEXT("SPACE"), TEXT("DRIFT") });
			Legend.Add({ TEXT("SHIFT"), TEXT("NITRO") }); Legend.Add({ TEXT("C"), TEXT("CAMERA") }); Legend.Add({ TEXT("V"), TEXT("WEATHER") });
			Legend.Add({ TEXT("R"), TEXT("RECOVER") }); Legend.Add({ TEXT("ESC"), TEXT("MENU") });
		}
		DrawLegend(P, P.DW * 0.5f - LegendWidth(P, Legend) * 0.5f, P.DH - 44.f, Legend, true);
	}

	// ── 腾空提示斜切实心标签（青色底 + 墨字）：AIRBORNE 及滞空秒数 ──
	if (Pl->AirTime > 0.28f)
	{
		const FString Txt = FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime);
		P.SkewTag(48.f, 302.f, Txt, 12.5f, 5, HC::Cyan, HC::Ink, 14.f, 28.f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawPause —— 暂停菜单：全屏 66% 墨色压暗；中央 680×640 玻璃面板（赛事强调色竖条与顶部细线）；
//   标题 PAUSED、赛事名/天气/赛段进度、比赛用时与名次；分隔线后 4 个菜单项（01..04 序号 + GetPauseLabel，选中项有高亮底/描边/强调竖条/右侧菱形）；
//   底部根据输入设备画 D-PAD/A/START 或 W/S/ENTER/ESC 图例。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawPause —— P59 Forza 风格暂停菜单：全屏 74% 墨色压暗；居中 760×660 切角深墨大平板（左侧整高强调色条 + 顶部 5px 实心强调条）；
//   左对齐窄体巨号 PAUSED、赛事名/天气/赛段进度（强调色）、比赛用时与名次；分隔线后 4 个菜单项（01..04 序号 + GetPauseLabel，
//   选中项整行实心强调色斜切块 + 深墨反白文字 + 右侧深墨斜切方块，未选中纸白 74% 中黑体）；底部根据输入设备画图例。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawPause(FFuelHudPainter& P, AFuelGameMode* GM)
{
	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.74f));
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	// ── 暂停大平板：居中定位，切角深墨底 + 左侧整高强调条（GlassCard）+ 顶部整宽实心强调条 ──
	const float W = 760.f, H = 660.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = P.DH * 0.5f - H * 0.5f;
	P.GlassCard(X, Y, W, H, 30.f, 1.f, Def.Accent, 1.f);
	P.Tile(X + 5.f, Y, W - 29.f, 5.f, Def.Accent);
	P.Text(FFuelLoc::T(TEXT("PAUSED")), X + 54.f, Y + 34.f, 78.f, HC::Paper, 5, 0, 2.5f, 0.5f);
	P.Text(FFuelLoc::Tf(TEXT("%s  //  %s  //  STAGE %d / %d"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), FMath::Clamp(GM->Player ? GM->Player->RaceSeq : 0, 0, Def.GateControls.Num()), Def.GateControls.Num()), X + 58.f, Y + 124.f, 18.f, Def.Accent, 3, 0, 1.5f, 0.5f);
	P.Text(FFuelLoc::Tf(TEXT("RACE TIME  %s   //   POSITION  P%d"), *FFuelText::FormatTime(GM->RaceTime), GM->GetPlayerPlace()), X + 58.f, Y + 156.f, 13.f, WithA(HC::Paper, 0.60f), 6, 0, 1.f, 0.4f);
	P.Tile(X + 54.f, Y + 194.f, W - 108.f, 1.f, WithA(HC::Paper, 0.14f));

	// ── 4 个菜单项：选中项整行实心强调色斜切块 + 深墨反白文字（Forza 列表选中样式），未选中项纸白中黑体 ──
	for (int32 i = 0; i < 4; ++i)
	{
		const float RY = Y + 224.f + i * 68.f;
		const bool bSel = (GM->PauseIndex == i);
		if (bSel)
		{
			P.Parallelogram(X + 40.f, RY - 6.f, W - 80.f, 58.f, 12.f, Def.Accent);
		}
		P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 70.f, RY + 8.f, 15.f, bSel ? WithA(HC::Ink, 0.75f) : HC::Faint, 6);
		P.Text(GM->GetPauseLabel(i), X + 116.f, RY + 2.f, 30.f, bSel ? HC::Ink : WithA(HC::Paper, 0.76f), bSel ? 5 : 3, 0, bSel ? 0.f : 1.5f, 0.5f);
		if (bSel)
		{
			P.Parallelogram(X + W - 100.f, RY + 15.f, 12.f, 12.f, 5.f, HC::Ink);
		}
	}
	const float BY = Y + H - 74.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, X + 96.f, BY, { { TEXT("D-PAD"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("START"), TEXT("RESUME") } });
	}
	else
	{
		DrawLegend(P, X + 96.f, BY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("RESUME") } }, true);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawResults —— 结算界面（详见文件头）：1600×980 居中玻璃面板，标题 EVENT COMPLETE 与赛事副标题；
//   左列：FINISH TIME 大号完赛时间、奖牌胶囊（MedalColor/MedalName，新纪录时右侧 NEW PERSONAL BEST 徽标）、历史最佳说明、名次 P#/4、
//     金银铜三档目标时间列表（LastResultTime<=Par 则点亮为 EARNED，否则 TARGET）、奖金面板（本场奖励与账户余额）；
//   右列：STANDINGS 最终排名（4 行：名次色金/银/铜/灰、车手名、车辆名、完赛时间或 ON TRACK，玩家行强调色高亮）、RUN TELEMETRY 遥测
//     （6 项两列：通过检查点、重置次数、车辆、天气、最佳圈、终点地面材质）；底部按键提示与 PROFILE SAVED。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawResults —— P59 Forza Horizon 风格结算页：全屏 78% 墨色压暗 + 1600×980 切角深墨大平板（顶部 6px 实心强调条 + 左侧强调条）；
//   页眉：左对齐窄体巨号 EVENT COMPLETE + 右侧强调色赛事副标题 + 分隔线；
//   左列（680）：FINISH TIME + 116 号窄体完赛时间；奖牌实心条（奖牌色整条填充 + 深墨反白名 + NEW PERSONAL BEST 斜切标签，无奖牌时用暗条）；
//     历史最佳行；POSITION + 名次大字与 CHEQUERED FLAG；右侧金/银/铜三档目标行（达成 = 实心奖牌色整行 + 深墨字 + EARNED，未达成 = 暗行 + 奖牌色字 TARGET）；
//     奖金面板（半透明橙色斜切底板 + 左侧 6px 橙条 + 顶部橙细线）：PURSE AWARDED、+N CREDITS 大号窄体、CREDIT BALANCE；
//   右列（RW=744）：STANDINGS 表头 + 4 行排名（玩家行整行实心强调色斜切块 + 深墨字，其余暗行 + 名次色 P#）；
//     RUN TELEMETRY 切角暗板（2×3 六项：检查点/重试/车辆/天气/最佳圈/终点路面）；
//   页脚：Go/Pad 图例 + 右下绿色 PROFILE SAVED。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawResults(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const FLinearColor Accent = Def.Accent;

	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.78f));
	// ── 结算大平板：切角深墨底 + 顶部 6px 实心强调色条 ──
	const float PW = 1600.f, PH = 980.f;
	const float PX = P.DW * 0.5f - PW * 0.5f, PY = P.DH * 0.5f - PH * 0.5f;
	P.GlassCard(PX, PY, PW, PH, 32.f, 1.f, Accent, 1.f);
	P.Tile(PX + 5.f, PY, PW - 29.f, 6.f, Accent);

	P.Text(FFuelLoc::T(TEXT("EVENT COMPLETE")), PX + 56.f, PY + 28.f, 64.f, HC::Paper, 5, 0, 2.5f, 0.5f);
	FString ResultSub;
	if (Def.bOpen) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d STAGES"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.GateControls.Num());
	else if (FFuelLoc::IsZh()) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d 圈"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.Laps);
	else ResultSub = FString::Printf(TEXT("%s  //  %s  //  %d LAP%s"), *Def.Name, *Def.WeatherName, Def.Laps, Def.Laps > 1 ? TEXT("S") : TEXT(""));
	P.Text(ResultSub, PX + PW - 56.f, PY + 58.f, 19.f, Accent, 6, 2, 1.5f, 0.5f);
	P.Tile(PX + 56.f, PY + 126.f, PW - 112.f, 1.f, WithA(HC::Paper, 0.14f));

	// ----- left column -----
	// ── 左列顶：完赛时间（窄体 112 号大字）──
	const float LX = PX + 56.f, LW = 680.f;
	P.Text(Tracked(FFuelLoc::T(TEXT("FINISH TIME"))), LX, PY + 144.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelText::FormatTime(GM->LastResultTime), LX - 4.f, PY + 158.f, 112.f, HC::Paper, 5, 0, 3.f, 0.55f);

	// ── 奖牌实心条：有奖牌 = 奖牌色整条填充 + 深墨反白名 + 深墨斜块；无奖牌 = 暗条 + 纸白字；新纪录 = 斜切实心标签 ──
	const FLinearColor MC = MedalColor(GM->LastResultMedal);
	const bool bHasMedal = GM->LastResultMedal > 0;
	P.Tile(LX, PY + 298.f, LW, 58.f, bHasMedal ? WithA(MC, 0.94f) : WithA(HC::Paper, 0.12f));
	P.Parallelogram(LX + 16.f, PY + 315.f, 10.f, 24.f, 5.f, bHasMedal ? HC::Ink : WithA(HC::Paper, 0.55f));
	P.Text(MedalName(GM->LastResultMedal), LX + 44.f, PY + 309.f, 31.f, bHasMedal ? HC::Ink : WithA(HC::Paper, 0.82f), 5);
	if (GM->bLastNewBest)
	{
		const FString NB = FFuelLoc::T(TEXT("NEW PERSONAL BEST"));
		const float NBW = P.TextW(NB, 12.f, 5) + 28.f + 10.f;
		P.SkewTag(LX + LW - 14.f - NBW, PY + 313.f, NB, 12.f, 5, bHasMedal ? HC::Ink : HC::Cyan, bHasMedal ? HC::Cyan : HC::Ink, 14.f, 28.f);
	}
	const float PrevBest = GM->LastResultPrevBest;
	P.Text(PrevBest > 0.f ? FFuelLoc::Tf(TEXT("PREVIOUS BEST  %s"), *FFuelText::FormatTime(PrevBest)) : FFuelLoc::T(TEXT("FIRST RECORDED RUN ON THIS ROUTE")), LX + 2.f, PY + 370.f, 13.f, WithA(HC::Paper, 0.58f), 6, 0, 1.f, 0.4f);

	// position + medal thresholds side by side
	// ── 名次（窄体 52 号强调色 P# / 4）+ 右侧金/银/铜三档目标行（达成 = 实心奖牌色整行 + 深墨字；未达成 = 暗行 + 左侧奖牌色细条 + TARGET）──
	P.Text(Tracked(FFuelLoc::T(TEXT("POSITION"))), LX, PY + 412.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("P%d / %d"), GM->LastResultPlace, GM->GetDriversTotal()), LX - 2.f, PY + 428.f, 52.f, Accent, 5);
	P.Text(FFuelLoc::T(TEXT("CHEQUERED FLAG")), LX + 2.f, PY + 492.f, 11.f, WithA(HC::Paper, 0.42f), 6, 0, 0.f);

	const float TX = LX + 270.f, TW = 410.f;
	const float Pars[3] = { Def.ParGold, Def.ParSilver, Def.ParBronze };
	for (int32 m = 0; m < 3; ++m)
	{
		const int32 Level = 3 - m;
		const FLinearColor Col = MedalColor(Level);
		const bool bGot = GM->LastResultTime <= Pars[m];
		const float RY = PY + 410.f + m * 50.f;
		const FString MedalKey = (Level == 3) ? FString(TEXT("GOLD")) : (Level == 2 ? FString(TEXT("SILVER")) : FString(TEXT("BRONZE")));
		if (bGot)
		{
			P.Tile(TX, RY, TW, 42.f, WithA(Col, 0.94f));
			P.Parallelogram(TX + 10.f, RY + 14.f, 6.f, 14.f, 3.f, HC::Ink);
			P.Text(FFuelLoc::T(MedalKey), TX + 28.f, RY + 9.f, 20.f, HC::Ink, 5);
			P.Text(FFuelText::FormatTime(Pars[m]), TX + 176.f, RY + 9.f, 20.f, HC::Ink, 5);
			P.Text(FFuelLoc::T(TEXT("EARNED")), TX + TW - 14.f, RY + 14.f, 11.f, WithA(HC::Ink, 0.78f), 6, 2);
		}
		else
		{
			P.Tile(TX, RY, TW, 42.f, WithA(HC::Paper, 0.06f));
			P.Tile(TX, RY, 4.f, 42.f, WithA(Col, 0.62f));
			P.Text(FFuelLoc::T(MedalKey), TX + 20.f, RY + 9.f, 20.f, WithA(Col, 0.78f), 5);
			P.Text(FFuelText::FormatTime(Pars[m]), TX + 176.f, RY + 9.f, 20.f, HC::Dim, 2);
			P.Text(FFuelLoc::T(TEXT("TARGET")), TX + TW - 14.f, RY + 14.f, 11.f, HC::Faint, 6, 2);
		}
	}

	// Prize panel
	// ── 奖金面板：半透明橙色斜切底板 + 左侧 6px 橙条 + 顶部橙细线；PURSE AWARDED、+N CREDITS 窄体大字、CREDIT BALANCE ──
	const float PY2 = PY + 764.f, PH2 = 144.f;
	P.ChamferFill(LX, PY2, LW, PH2, 16.f, 0, WithA(HC::Orange, 0.17f), WithA(HC::Orange, 0.07f), true);
	P.Tile(LX, PY2, 6.f, PH2, HC::Orange);
	P.Tile(LX, PY2, LW - 16.f, 1.f, WithA(HC::Orange, 0.60f));
	P.Text(Tracked(FFuelLoc::T(TEXT("PURSE AWARDED"))), LX + 30.f, PY2 + 15.f, 10.5f, WithA(HC::Paper, 0.58f), 6, 0, 0.f);
	P.Text(FFuelLoc::Tf(TEXT("+%s CREDITS"), *FormatInt(FMath::RoundToInt(GM->LastResultReward))), LX + 28.f, PY2 + 32.f, 48.f, HC::Paper, 5);
	P.Text(FFuelLoc::Tf(TEXT("CREDIT BALANCE  %s"), GM->Save ? *FormatInt(GM->Save->Credits) : TEXT("0")), LX + 32.f, PY2 + 102.f, 13.f, WithA(HC::Paper, 0.58f), 6, 0, 1.f, 0.4f);

	// ----- right column: standings -----
	// ── 右列：最终排名表（玩家行 = 整行实心强调色斜切块 + 深墨字；其余暗行 + 名次色 P# + 窄体时间；未完赛显示 ON TRACK）──
	const float RX = PX + 800.f, RW = PW - 800.f - 56.f;
	P.Text(Tracked(FFuelLoc::T(TEXT("STANDINGS"))), RX, PY + 144.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::T(TEXT("FINAL CLASSIFICATION")), RX + RW, PY + 145.f, 11.f, WithA(HC::Paper, 0.42f), 6, 2, 0.f);
	const float HY = PY + 180.f;
	P.Text(FFuelLoc::T(TEXT("POS")), RX + 16.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("DRIVER")), RX + 86.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("VEHICLE")), RX + 398.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("TIME")), RX + RW - 14.f, HY, 11.f, HC::Faint, 6, 2);
	P.Tile(RX, HY + 26.f, RW, 1.f, WithA(HC::Paper, 0.14f));

	// P72: 名次表支持 2..16 车手——行高/字号按车手数自适应缩放，全部车手都显示（不再截断到 4 行）
	const int32 StandRows = GM->ResultNames.Num();
	const float StandAvailH = (PY + 548.f) - (HY + 38.f);
	const float StandPitch = StandRows > 6 ? FMath::Max(20.f, StandAvailH / StandRows) : 68.f;
	const float StandRowH = FMath::Min(60.f, StandPitch - 4.f);
	const float StandS = FMath::Clamp(StandRowH / 60.f, 0.40f, 1.f);
	const float StandTy = (StandRowH - 60.f * StandS) * 0.5f;
	for (int32 i = 0; i < StandRows; ++i)
	{
		const float RY = HY + 38.f + i * StandPitch;
		const bool bMe = GM->ResultIsPlayer.IsValidIndex(i) && GM->ResultIsPlayer[i] != 0;
		if (bMe) P.Parallelogram(RX, RY, RW, StandRowH, 10.f * StandS, WithA(Accent, 0.94f));
		else P.Tile(RX, RY, RW, StandRowH, WithA(HC::Paper, 0.065f));
		const FLinearColor PosCol = bMe ? HC::Ink : (i == 0 ? HC::Gold : (i == 1 ? HC::Silver : (i == 2 ? HC::Bronze : HC::Dim)));
		P.Text(FString::Printf(TEXT("P%d"), i + 1), RX + 18.f, RY + StandTy + 13.f * StandS, 28.f * StandS, PosCol, 5);
		const FString Driver = FFuelLoc::T(GM->ResultNames[i]);
		P.Text(Driver, RX + 86.f, RY + StandTy + 15.f * StandS, 24.f * StandS, bMe ? HC::Ink : WithA(HC::Paper, 0.86f), bMe ? 5 : 4);
		const int32 VT = GM->ResultVehicles.IsValidIndex(i) ? FMath::Clamp(GM->ResultVehicles[i], 0, FFuelVehicles::Count() - 1) : 0;
		P.Text(FFuelLoc::T(FFuelVehicles::Get(VT).Name), RX + 398.f, RY + StandTy + 20.f * StandS, 15.f * StandS, bMe ? WithA(HC::Ink, 0.78f) : WithA(HC::Paper, 0.58f), 2);
		const bool bFin = GM->ResultFinished.IsValidIndex(i) && GM->ResultFinished[i];
		if (bFin && GM->ResultTimes.IsValidIndex(i))
		{
			P.Text(FFuelText::FormatTime(GM->ResultTimes[i]), RX + RW - 16.f, RY + StandTy + 15.f * StandS, 24.f * StandS, bMe ? HC::Ink : HC::Paper, 5, 2);
		}
		else
		{
			P.Text(FFuelLoc::T(TEXT("ON TRACK")), RX + RW - 16.f, RY + StandTy + 21.f * StandS, 13.f * StandS, bMe ? WithA(HC::Ink, 0.72f) : HC::Faint, 6, 2);
		}
	}

	// Telemetry panel
	// ── 运行遥测面板（RUN TELEMETRY）：切角暗板 + 左侧细条 + 分隔线；两列三行六项（检查点/重置/车辆/天气/最佳圈/终点地面材质），值用窄体 ──
	const float TY2 = PY + 552.f, TH2 = 260.f;
	P.ChamferFill(RX, TY2, RW, TH2, 20.f, 0, WithA(HC::Paper, 0.075f), WithA(HC::Paper, 0.035f), true);
	P.Tile(RX, TY2, RW - 20.f, 1.f, WithA(HC::Paper, 0.16f));
	P.Tile(RX, TY2, 4.f, TH2, WithA(HC::Paper, 0.30f));
	P.Text(Tracked(FFuelLoc::T(TEXT("RUN TELEMETRY"))), RX + 26.f, TY2 + 16.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Tile(RX + 26.f, TY2 + 42.f, RW - 60.f, 1.f, WithA(HC::Paper, 0.10f));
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
		const float CX = RX + 26.f + Col * 350.f;
		const float CY = TY2 + 58.f + Row * 64.f;
		P.Text(Tel[i].Label, CX, CY, 11.f, WithA(HC::Paper, 0.50f), 6);
		P.Text(Tel[i].Value, CX, CY + 18.f, 24.f, HC::Paper, 5);
	}

	// Footer prompt
	// ── 底部按键提示（手柄 A/B 或 ENTER/ESC）与右下角绿色 PROFILE SAVED 标识 ──
	const float BY = PY + PH - 64.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, PX + 56.f, BY, { { TEXT("A"), TEXT("BACK TO EVENTS") }, { TEXT("B"), TEXT("MAIN MENU") } }, true);
	}
	else
	{
		DrawLegend(P, PX + 56.f, BY, { { TEXT("ENTER"), TEXT("BACK TO EVENTS") }, { TEXT("ESC"), TEXT("MAIN MENU") } }, true);
	}
	P.Text(FFuelLoc::T(TEXT("PROFILE SAVED")), PX + PW - 56.f, BY + 8.f, 11.f, HC::Green, 6, 2);
}