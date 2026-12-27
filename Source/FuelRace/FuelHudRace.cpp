// ============================================================================
// 文件：FuelHudRace.cpp
// 所属模块：HUD（实机驾驶阶段）/ 暂停 / 结算
// 文件职责：
//   实现 AFuelPlayerController 的赛时 HUD 绘制函数，全部通过 FFuelHudPainter 以 1920×1080 设计坐标直接画到 UCanvas（无贴图 UI）：
//   - DrawMinimap：左下角玻璃小地图：卡片内细线内框与点阵底纹，把赛道采样点包围盒（自由模式含 12 个燃料缓存）等比映射进卡片，
//     留 7% 呼吸边距；路线先画墨色粗描边再画路况（已行驶为赛事强调色、未行驶为暗纸白）；比赛模式标出下一个检查点脉冲菱形、
//     三名 AI 车辆彩点（青/金/红）与起点菱形；自由模式标出已收集(绿)/未收集(橙脉冲)燃料缓存及最近缓存高亮；玩家为带方向箭头，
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
	P.GlassCard(X, Y, Size, Size, 24.f, 1.f, FLinearColor::Transparent, 0.9f);
	const float Inset = 22.f;
	const float MX = X + Inset, MY = Y + Inset, MW = Size - Inset * 2.f, MH = Size - Inset * 2.f;
	// inner hairline + dot grid
	P.RoundStroke(X + 7.f, Y + 7.f, Size - 14.f, Size - 14.f, 18.f, 1.f, WithA(HC::Paper, 0.08f), WithA(HC::Paper, 0.03f));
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

		// AI dots with a thin white ring
		const FLinearColor AICols[3] = { HC::Cyan, HC::Gold, HC::Red };
		// ── 比赛模式：下一个检查点（开放赛段按 GetNextControlForSeq 取门序号）以强调色脉冲菱形+光晕标示；AI 车辆为青/金/红圆点；起点为纸白菱形 ──
		for (int32 i = 0; i < GM->AIVehicles.Num() && i < 3; ++i)
		{
			if (!GM->AIVehicles[i]) continue;
			const FVector2D P2 = MP(GM->AIVehicles[i]->GetActorLocation());
			P.Disc(P2.X, P2.Y, 5.4f, WithA(HC::Ink, 0.85f), 16);
			P.Disc(P2.X, P2.Y, 4.0f, AICols[i], 14);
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
void AFuelPlayerController::DrawCopilotPanel(FFuelHudPainter& P, AFuelGameMode* GM, float TopY)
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

	// P45：地形/环境特征后缀（按优先级最多取 MaxN 个：跳坡 > 坡顶 > 凹谷 > 颠簸 > 陡上坡 > 陡下坡 > 预留项），
	//      词条来自 FFuelCopilot::FlagLocKey（预留特征位同样可显示）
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

	// ── 卡片外框（左侧强调条：弯道为强度色，直道为青色）──
	const float W = 464.f, H = 136.f;
	const float X0 = P.DW * 0.5f - W * 0.5f, Y0 = TopY;
	P.GlassCard(X0, Y0, W, H, 20.f, 1.f, SevCol, 0.9f);

	// ── 标题行：CO-DRIVER // PACE NOTES（左） + 路线进度 km（右）──
	P.Text(Tracked(FFuelLoc::T(TEXT("CO-DRIVER // PACE NOTES"))), X0 + 24.f, Y0 + 10.f, 9.5f, WithA(HC::Paper, 0.50f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%.1f / %.1f km"), GM->Copilot.ProgressM * 0.001f, Rt->LengthM * 0.001f), X0 + W - 24.f, Y0 + 10.f, 9.5f, WithA(HC::Paper, 0.42f), 6, 2, 0.f);

	// ── 左侧转向箭头图标：接近弯道时背后出现强度色光晕 ──
	const float IcX = X0 + 64.f;
	const float IcBase = Y0 + 80.f;
	const float Near = bHasCorner ? FMath::Clamp(1.f - Q.CurDistM / 140.f, 0.f, 1.f) : 0.f;
	if (bHasCorner && Near > 0.05f)
	{
		P.Glow(IcX + Dir * 12.f, Y0 + 54.f, 30.f + 10.f * Near, SevCol, 0.10f + 0.22f * Near);
	}
	DrawPaceTurnArrow(P, IcX, IcBase, 21.f, Dir, SweepDeg, SevCol, 5.0f);

	// 竖分隔线（图标列 | 文字列）
	P.Tile(X0 + 122.f, Y0 + 28.f, 1.f, 46.f, WithA(HC::Paper, 0.12f));

	// ── 中部：方向 + 强度 / 特征行（几何修饰 + P45 地形特征）──
	const float TX = X0 + 140.f;
	if (bHasCorner)
	{
		const FString Main = FFuelLoc::Tf(Nt->AngleDeg > 0.f ? TEXT("RIGHT %d") : TEXT("LEFT %d"), Nt->Severity);
		P.Text(Main, TX, Y0 + 25.f, 31.f, HC::Paper, 4, 0, 2.f, 0.55f);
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
		P.Text(Sub, TX, Y0 + 63.f, 12.f, WithA(SevCol, 0.92f), 6, 0, 1.f, 0.45f);
	}
	else
	{
		// 直道项或无路书：直行大字 + 副标题（直道项显示该分段长度 + 地形特征；无路书时为全油门直道）
		P.Text(FFuelLoc::T(TEXT("STRAIGHT")), TX, Y0 + 25.f, 31.f, HC::Paper, 4, 0, 2.f, 0.55f);
		FString Sub = bStraightNow
			? FFuelLoc::Tf(TEXT("STRAIGHT SPLIT  %d m"), FMath::Max(1, FMath::RoundToInt(Nt->LengthM)))
			: FFuelLoc::T(TEXT("OPEN ROAD  //  FLAT OUT"));
		if (bStraightNow) Sub += FlagsSuffix(Nt->Flags, 1);
		P.Text(Sub, TX, Y0 + 63.f, 12.f, WithA(HC::Cyan, 0.88f), 6, 0, 1.f, 0.45f);
	}

	// ── 右侧：距目标点距离 / 脉冲 "进弯" / 终点剩余 ──
	const float RX = X0 + W - 24.f;
	if (bHasCorner || bStraightNow)
	{
		if (bHasCorner && (Q.bInCorner || Q.CurDistM < 10.f))
		{
			const float Pulse = 0.72f + 0.28f * FMath::Abs(FMath::Sin(Now * 9.f));
			P.Text(FFuelLoc::T(TEXT("NOW")), RX, Y0 + 28.f, 34.f, WithA(SevCol, Pulse), 4, 2, 2.f, 0.55f);
		}
		else
		{
			const int32 Rounded = (Q.CurDistM >= 100.f) ? (FMath::RoundToInt(Q.CurDistM / 5.f) * 5) : FMath::RoundToInt(Q.CurDistM);
			const FString NumStr = FString::FromInt(FMath::Max(1, Rounded));
			const FString UnitStr = TEXT(" m");
			const float WNum = P.TextW(NumStr, 40.f, 4);
			const float WUnit = P.TextW(UnitStr, 16.f, 6);
			const bool bHot = Q.CurDistM <= 40.f;
			const float NX = RX - WNum - WUnit - 2.f;
			P.Text(NumStr, NX, Y0 + 22.f, 40.f, bHot ? SevCol : HC::Paper, 4, 0, 2.f, 0.55f);
			P.Text(UnitStr, NX + WNum + 2.f, Y0 + 48.f, 16.f, WithA(HC::Paper, 0.62f), 6, 0, 1.f, 0.45f);
		}
	}
	else if (Q.bRouteDone)
	{
		const float Rem = FMath::Max(0.f, Rt->LengthM - GM->Copilot.ProgressM);
		P.Text(FFuelLoc::T(TEXT("FINISH")), RX, Y0 + 30.f, 20.f, WithA(HC::Paper, 0.86f), 4, 2, 1.5f, 0.5f);
		P.Text(FFuelLoc::Tf(TEXT("%d m"), FMath::RoundToInt(Rem)), RX, Y0 + 56.f, 15.f, WithA(HC::Cyan, 0.92f), 6, 2, 1.f, 0.45f);
	}

	// ── P45 路面条：当前位置路面（色点 + 名称 + 松软） | 右侧：下一次路面变化倒计时（近 120m 变金色脉冲）──
	{
		const float SY = Y0 + 83.f;
		const float SW = W - 40.f;
		P.RoundFill(X0 + 20.f, SY, SW, 20.f, 10.f, WithA(HC::Paper, 0.075f), WithA(HC::Paper, 0.03f), true);
		const FLinearColor SurfCol = CopilotSurfaceColor(Q.Surface);
		P.Disc(X0 + 34.f, SY + 10.f, 3.4f, SurfCol, 12);
		FString SurfStr = FFuelLoc::T(TEXT("SURFACE")) + TEXT("  ") + FFuelLoc::T(FFuelCopilot::SurfaceLocKey(Q.Surface));
		if (Q.bSurfaceLoose) SurfStr += TEXT("  ·  ") + FFuelLoc::T(TEXT("FLAG LOOSE"));
		P.Text(SurfStr, X0 + 42.f, SY + 4.f, 11.5f, WithA(HC::Paper, 0.90f), 5, 0, 1.f, 0.4f);
		if (Q.NextSurfaceDistM >= 0.f && Q.NextSurface != (uint8)EFuelPaceSurface::Unknown)
		{
			const FLinearColor ChgCol = CopilotSurfaceColor(Q.NextSurface);
			const FString ChgStr = FFuelLoc::Tf(TEXT("%d m  >>  %s"), FMath::RoundToInt(Q.NextSurfaceDistM), *FFuelLoc::T(FFuelCopilot::SurfaceLocKey(Q.NextSurface)));
			const bool bNear = Q.NextSurfaceDistM <= 120.f;
			const float Blink = bNear ? (0.72f + 0.28f * FMath::Abs(FMath::Sin(Now * 8.f))) : 1.f;
			P.Text(ChgStr, X0 + W - 28.f, SY + 4.f, 11.f, WithA(LerpC(ChgCol, HC::Orange, bNear ? 0.45f : 0.f), 0.90f * Blink), 6, 2, 1.f, 0.4f);
		}
	}

	// ── 底部：细分割线 + "接着" + 最多 3 个后续路书项胶囊（后续项均为弯道；直道分支保留以兼容旧数据）──
	P.Tile(X0 + 20.f, Y0 + 108.f, W - 40.f, 1.f, WithA(HC::Paper, 0.10f));
	P.Text(Tracked(FFuelLoc::T(TEXT("THEN"))), X0 + 24.f, Y0 + 115.f, 9.5f, WithA(HC::Paper, 0.42f), 6, 0, 0.f);
	float ChipX = X0 + 76.f;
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
		const float TW = P.TextW(Str, 12.5f, 5) + 27.f;
		P.RoundFill(ChipX, Y0 + 111.f, TW, 16.f, 8.f, WithA(Cc, 0.22f), WithA(Cc, 0.10f), true);
		P.Disc(ChipX + 10.f, Y0 + 119.f, 3.0f, Cc, 12);
		P.Text(Str, ChipX + 17.f, Y0 + 111.5f, 12.5f, WithA(HC::Paper, 0.86f), 5, 0, 1.f, 0.4f);
		ChipX += TW + 8.f;
		if (ChipX > X0 + W - 30.f) break;
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawSpeedo —— 右下角速度仪表盘（详见文件头）：
//   速度 Kmh 夹到 0..330，进度 Frac=Kmh/300，表盘从 135° 起扫 270°（Ang lambda）；加速时青色、超速(Frac>0.86)红色、其余橙色。
//   卡片高度随是否显示车损自适应（378 或 414）；依次绘制：顶部地面材质胶囊与 FPS 读数、表盘底圆与外圈、270° 刻度轨道与红色危险区、
//   渐变数值弧+发光头、0..300 刻度线与每 60 的数字、指针与轴心、大号数字速度与 KM/H、档位数字/倒车 R 与转速条、氮气胶囊条、
//   可选车损条、氮气加速标签。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawSpeedo(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const bool bShowFps = GM->Save && GM->Save->ShowFPS;
	const float Dmg = Pl->GetDamage();
	const bool bDmg = Dmg > 0.01f;
	const float CW = 372.f;
	const float CH = bDmg ? 414.f : 378.f;
	const float X = P.DW - 36.f - CW;
	const float Y = P.DH - 22.f - CH;
	const float CX = X + CW * 0.5f;
	const float CY = Y + 184.f;
	const float R = 112.f;
	// ── 速度映射与强调色：Kmh 夹 0..330，Frac = Kmh/300 对应 270° 表盘；加速=青、超速(>86%)=红、常规=橙 ──
	const float Kmh = FMath::Clamp(FMath::Abs(Pl->GetSpeedKmh()), 0.f, 330.f);
	const float Frac = FMath::Clamp(Kmh / 300.f, 0.f, 1.f);
	const float A0 = FMath::DegreesToRadians(135.f);
	const float Sweep = FMath::DegreesToRadians(270.f);
	auto Ang = [&](float F) { return A0 + Sweep * F; };
	const bool bBoost = Pl->IsBoostingNow();
	const bool bHot = Frac > 0.86f;
	const FLinearColor Acc = bBoost ? HC::Cyan : (bHot ? HC::Red : HC::Orange);

	if (bBoost) P.Glow(CX, CY + 4.f, R + 86.f, HC::Cyan, 0.24f);
	P.GlassCard(X, Y, CW, CH, 26.f, 1.f, FLinearColor::Transparent, 1.0f);
	if (bBoost) P.RoundStroke(X + 1.6f, Y + 1.6f, CW - 3.2f, CH - 3.2f, 25.f, 2.2f, WithA(HC::Cyan, 0.85f), WithA(HC::Cyan, 0.18f));

	// --- top row: surface chip (left) + optional FPS readout (right) ---
	{
		// ── 顶部一行：左侧地面材质胶囊（SurfaceName + 圆点）；若存档开启 ShowFPS，右侧显示平滑后的 FPS 与帧耗时毫秒 ──
		const float SurfW = P.TextW(Pl->SurfaceName, 12.f, 6) + 32.f;
		P.RoundFill(X + 20.f, Y + 16.f, SurfW, 24.f, 12.f, WithA(Acc, 0.26f), WithA(Acc, 0.08f), true);
		P.RoundStroke(X + 20.f, Y + 16.f, SurfW, 24.f, 12.f, 1.f, WithA(Acc, 0.62f), WithA(Acc, 0.28f));
		P.Disc(X + 33.f, Y + 28.f, 3.2f, Acc, 12);
		P.Text(Pl->SurfaceName, X + 42.f, Y + 21.f, 12.f, HC::Paper, 6, 0, 0.f);
		if (bShowFps)
		{
			P.Text(FString::Printf(TEXT("%.0f FPS  %.1f MS"), SmoothedFPS, SmoothedFrameMs), X + CW - 20.f, Y + 22.f, 11.f, WithA(HC::Paper, 0.55f), 6, 2, 0.f);
		}
	}

	// --- gauge backdrop + arcs ---
	// ── 表盘弧线：墨色底盘 + 外圈细线；半径 R、厚 11 的 270° 暗色轨道（两端圆帽）；外缘 86%..100% 红色危险区弧；按 Frac 画渐变数值弧与发光头 ──
	P.Disc(CX, CY, R + 17.f, WithA(HC::Ink, 0.50f), 72);
	P.ArcBand(CX, CY, R + 17.f, 1.4f, 0.f, PI * 2.f, WithA(HC::Paper, 0.10f), WithA(HC::Paper, 0.10f), 72);
	P.ArcBand(CX, CY, R, 11.f, Ang(0.f), Ang(1.f), FLinearColor(0.22f, 0.25f, 0.30f, 0.55f), FLinearColor(0.10f, 0.12f, 0.155f, 0.55f), 72, true, true);
	// hot zone mark on the outer rim
	P.ArcBand(CX, CY, R + 12.f, 3.f, Ang(0.86f), Ang(1.f), WithA(HC::Red, 0.88f), WithA(HC::Red, 0.88f), 18);
	// value arc
	if (Frac > 0.004f)
	{
		const int32 SegN = FMath::Clamp(FMath::CeilToInt(Frac * 72.f) + 2, 4, 74);
		P.ArcBand(CX, CY, R, 11.f, Ang(0.f), Ang(Frac), WithA(LerpC(Acc, HC::Ink, 0.45f), 0.90f), Acc, SegN, true, true);
		const float Ah = Ang(Frac);
		const float Hx = CX + FMath::Cos(Ah) * R, Hy = CY + FMath::Sin(Ah) * R;
		P.Glow(Hx, Hy, 14.f, Acc, 0.75f);
		P.Disc(Hx, Hy, 4.6f, HC::Paper, 18);
	}
	// ticks + numerals (P23: 0..300 km/h dial)
	// ── P23：0..300 km/h 刻度（每 10 一格，每 20 主刻度更长更亮，每 60 标数字）──
	for (int32 V = 0; V <= 300; V += 10)
	{
		const float F = V / 300.f;
		const float A = Ang(F);
		const bool bMajor = (V % 20 == 0);
		const float R1 = R - (bMajor ? 13.f : 7.f), R2 = R - (bMajor ? 22.f : 15.f);
		P.Line(CX + FMath::Cos(A) * R1, CY + FMath::Sin(A) * R1, CX + FMath::Cos(A) * R2, CY + FMath::Sin(A) * R2, WithA(HC::Paper, bMajor ? 0.72f : 0.26f), bMajor ? 2.f : 1.2f);
		if (V % 60 == 0)
		{
			const float RL = R - 36.f;
			P.Text(FString::Printf(TEXT("%d"), V), CX + FMath::Cos(A) * RL, CY + FMath::Sin(A) * RL - 7.f, 12.f, WithA(HC::Paper, 0.55f), 6, 1, 0.f);
		}
	}
	// needle (under the digits) + hub
	{
		const float AN = Ang(Frac);
		P.Line(CX - FMath::Cos(AN) * 10.f, CY - FMath::Sin(AN) * 10.f, CX + FMath::Cos(AN) * (R - 26.f), CY + FMath::Sin(AN) * (R - 26.f), WithA(HC::Paper, 0.90f), 2.4f);
		P.Disc(CX, CY, 8.6f, HC::Paper, 24);
		P.Disc(CX, CY, 4.2f, HC::Ink, 20);
	}
	// digital speed + unit
	P.Text(FString::Printf(TEXT("%.0f"), Kmh), CX, CY - 64.f, 60.f, HC::Paper, 4, 1, 2.f, 0.55f);
	P.Text(FFuelLoc::T(TEXT("KM/H")), CX, CY + 22.f, 12.f, WithA(HC::Paper, 0.58f), 6, 1, 0.f);

	// --- P23: gear indicator + in-gear rpm bar (right of the needle rest position, inside the dial's bottom gap) ---
	{
		// ── P23：档位显示（倒车速度<-0.8 时显示青色 R）与当前档位转速比例条（>86% 变红）──
		const int32 G = FMath::Clamp(Pl->GetGear(), 1, 6);
		const bool bRev = Pl->GetForwardSpeed() < -0.8f;
		const FString GearTxt = bRev ? FString(TEXT("R")) : FString::Printf(TEXT("%d"), G);
		const float GY = CY + 42.f;
		P.Text(Tracked(FFuelLoc::T(TEXT("GEAR"))), CX - 30.f, GY + 5.f, 9.f, WithA(HC::Paper, 0.55f), 6, 0, 2);
		P.Text(GearTxt, CX + 2.f, GY - 2.f, 24.f, bRev ? HC::Cyan : HC::Paper, 4, 0, 1.f, 0.4f);
		const float RR = FMath::Clamp(Pl->GetGearRatio(), 0.f, 1.f);
		P.Tile(CX - 30.f, GY + 25.f, 46.f, 5.f, WithA(HC::Paper, 0.16f));
		P.Tile(CX - 30.f, GY + 25.f, 46.f * RR, 5.f, RR > 0.86f ? HC::Red : HC::Orange);
	}

	// --- nitro ---
	// ── 底部胶囊条：氮气 NITRO（百分比，>25% 青色否则红色，低于 25% 读数变红）；若车辆受损>1% 追加 DAMAGE 车损条（>60% 变红）──
	const float BarX = X + 24.f, BarW = CW - 48.f;
	const float NY = Y + 322.f;
	const float BF = FMath::Clamp(Pl->GetBoostFraction(), 0.f, 1.f);
	P.Text(Tracked(FFuelLoc::T(TEXT("NITRO"))), BarX, NY, 10.5f, WithA(HC::Paper, 0.62f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(BF * 100.f)), BarX + BarW, NY - 3.f, 15.f, BF > 0.25f ? HC::Paper : HC::Red, 4, 2, 1.f, 0.4f);
	{
		const FLinearColor NC0 = BF > 0.25f ? FLinearColor(0.10f, 0.42f, 0.60f, 1.f) : FLinearColor(0.45f, 0.08f, 0.05f, 1.f);
		const FLinearColor NC1 = BF > 0.25f ? HC::Cyan : HC::Red;
		P.CapsuleBar(BarX, NY + 20.f, BarW, 10.f, BF, NC0, NC1);
	}

	// --- damage ---
	if (bDmg)
	{
		const float DY = NY + 44.f;
		P.Text(Tracked(FFuelLoc::Tf(TEXT("DAMAGE %d%%"), FMath::RoundToInt(Dmg * 100.f))), BarX, DY, 10.5f, Dmg > 0.6f ? HC::Red : WithA(HC::Paper, 0.62f), 6, 0, 0.f);
		P.CapsuleBar(BarX, DY + 20.f, BarW, 8.f, FMath::Clamp(Dmg, 0.f, 1.f), Dmg > 0.6f ? FLinearColor(0.55f, 0.10f, 0.06f, 1.f) : FLinearColor(0.55f, 0.22f, 0.05f, 1.f), Dmg > 0.6f ? HC::Red : HC::Orange);
	}

	// --- boost tag ---
	if (bBoost)
	{
		const float TW = 96.f;
		P.RoundFill(CX - TW * 0.5f, Y + 52.f, TW, 22.f, 11.f, WithA(HC::Cyan, 0.92f), WithA(HC::Cyan, 0.62f));
		P.Text(FFuelLoc::T(TEXT("NITRO")), CX, Y + 56.f, 11.f, HC::Ink, 4, 1, 0.f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawCountdown —— 开赛倒计时视觉：Frac = CountdownTime/3.9 驱动外圈强调色扫掠进度（带发光头），CellFrac 为当前秒内小数用于数字
//   弹出缩放(Pop=1+0.10*CellFrac)；内容：柔影+墨色玻璃圆盘、环形轨道、扫掠弧与光晕、GET READY 胶囊（两侧菱形）、巨大数字 1..3、
//   赛事名与副标题（开放=赛段数+AI 数；闭环=圈数+AI 数，区分中英文）。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawCountdown(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const float CX = P.DW * 0.5f, CY = P.DH * 0.47f;
	const float Frac = FMath::Clamp(GM->CountdownTime / 3.9f, 0.f, 1.f);
	const float CellFrac = FMath::Clamp(GM->CountdownTime - FMath::FloorToFloat(GM->CountdownTime), 0.f, 1.f);
	const int32 Digit = FMath::Clamp(GM->CountdownInt, 1, 3);
	const FLinearColor Accent = Def.Accent;

	// glass disc + recessed ring track
	// ── 倒计时玻璃圆盘：柔和投影 + 墨色圆底 + 半径 172 的环形轨道；起点在正上方(-90°)，随 Frac 顺时针扫掠 ──
	P.SoftShadow(CX - 172.f, CY - 172.f, 344.f, 344.f, 172.f, 28.f, 0.55f);
	P.Disc(CX, CY, 172.f, WithA(HC::Ink, 0.58f), 72);
	P.ArcBand(CX, CY, 172.f, 9.f, 0.f, PI * 2.f, WithA(HC::Paper, 0.11f), WithA(HC::Paper, 0.11f), 72);
	// accent sweep, rounded head + glow
	const float StartA = -PI * 0.5f;
	if (Frac > 0.002f)
	{
		P.ArcBand(CX, CY, 172.f, 9.f, StartA, StartA + Frac * PI * 2.f, WithA(Accent, 0.38f), Accent, 72, true, false);
		const float Ah = StartA + Frac * PI * 2.f;
		P.Glow(CX + FMath::Cos(Ah) * 172.f, CY + FMath::Sin(Ah) * 172.f, 24.f, Accent, 0.75f);
	}
	P.ArcBand(CX, CY, 172.f, 1.4f, 0.f, PI * 2.f, WithA(HC::Paper, 0.22f), WithA(HC::Paper, 0.08f), 72);
	P.Ring(CX, CY, 150.f, WithA(HC::Paper, 0.09f), 1.4f, 72);

	// "GET READY" pill
	{
		// ── "GET READY" 深色玻璃胶囊（强调色描边+左右菱形点缀），在亮沙背景上也能清晰可读 ──
		const FString Ready = Tracked(FFuelLoc::T(TEXT("GET READY")));
		const float RW = P.TextW(Ready, 12.f, 6) + 46.f;
		// dark glass pill with an accent rim so it reads on bright dunes
		P.SoftShadow(CX - RW * 0.5f, CY - 252.f, RW, 32.f, 16.f, 10.f, 0.45f);
		P.RoundFill(CX - RW * 0.5f, CY - 253.f, RW, 32.f, 16.f, FLinearColor(0.085f, 0.10f, 0.14f, 0.86f), FLinearColor(0.015f, 0.02f, 0.03f, 0.92f), true);
		P.RoundStroke(CX - RW * 0.5f, CY - 253.f, RW, 32.f, 16.f, 1.4f, WithA(Accent, 0.90f), WithA(Accent, 0.35f));
		P.Diamond(CX - RW * 0.5f + 18.f, CY - 237.f, 3.6f, Accent);
		P.Diamond(CX + RW * 0.5f - 18.f, CY - 237.f, 3.6f, Accent);
		P.Text(Ready, CX, CY - 245.f, 12.f, HC::Paper, 6, 1, 1.f, 0.5f);
	}

	// digit with pop
	// ── 倒计时大号数字（每秒内逐渐放大弹出）+ 赛事名 + 深色细条副标题 ──
	const float Pop = 1.f + 0.10f * CellFrac;
	P.Glow(CX, CY, 128.f * Pop, Accent, 0.28f);
	P.Text(FString::Printf(TEXT("%d"), Digit), CX, CY - 108.f * Pop, 186.f * Pop, HC::Paper, 4, 1, 4.f, 0.55f);
	P.Text(FFuelLoc::T(Def.Name), CX, CY + 204.f, 34.f, HC::Paper, 4, 1, 2.5f, 0.80f);
	FString SubLine;
	if (Def.bOpen) SubLine = FFuelLoc::Tf(TEXT("%s  //  %d STAGES  //  %d AI RIVALS"), *FFuelLoc::T(Def.Subtitle), Def.GateControls.Num(), 3);
	else if (FFuelLoc::IsZh()) SubLine = FFuelLoc::Tf(TEXT("%s  //  %d 圈  //  %d 名 AI 对手"), *FFuelLoc::T(Def.Subtitle), Def.Laps, 3);
	else SubLine = FString::Printf(TEXT("%s  //  %d LAPS  //  %d AI RIVALS"), *Def.Subtitle, Def.Laps, 3);
	// dark hairline + paper-white text so the sub-line survives on bright sand
	{
		const float SW = P.TextW(SubLine, 15.f, 6) + 44.f;
		P.RoundFill(CX - SW * 0.5f, CY + 247.f, SW, 30.f, 15.f, FLinearColor(0.06f, 0.075f, 0.10f, 0.62f), FLinearColor(0.015f, 0.02f, 0.03f, 0.70f), true);
		P.Text(SubLine, CX, CY + 253.f, 15.f, HC::Paper, 6, 1, 1.5f, 0.7f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawBanner —— 顶部中央横幅：BannerTime/BannerDuration 计算渐显渐隐透明度 A（首尾各约 0.2s 过渡），卡片宽取标题/副标题最大宽+150
//   且至少 520，位于屏幕中央 y=130 处并随 A 轻微上滑；玻璃卡 + 强调色顶部细线、两侧竖条、左右菱形 + 标题(提亮强调色)与副标题(纸白)。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawBanner(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (GM->BannerTime <= 0.f || GM->BannerDuration <= 0.f) return;
	const float T = GM->BannerDuration - GM->BannerTime;
	const float A = FMath::Clamp(FMath::Min(T * 5.f, GM->BannerTime * 5.f), 0.f, 1.f);
	if (A <= 0.01f) return;
	const float TW = P.TextW(GM->BannerTitle, 36.f, 4);
	const float SW = GM->BannerSub.IsEmpty() ? 0.f : P.TextW(GM->BannerSub, 15.f, 1);
	const float W = FMath::Max(520.f, FMath::Max(TW, SW) + 150.f);
	const float H = GM->BannerSub.IsEmpty() ? 82.f : 114.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = 130.f + (1.f - A) * 14.f;
	const FLinearColor BC = GM->BannerColor;

	P.GlassCard(X, Y, W, H, 20.f, A, FLinearColor::Transparent, 1.1f);
	// accent top hairline + side notches
	P.RoundFill(X + 26.f, Y + 0.8f, W - 52.f, 3.f, 1.5f, WithA(BC, 0.25f * A), WithA(BC, 0.98f * A), false);
	P.RoundFill(X + 1.2f, Y + 20.f, 4.f, H - 40.f, 2.f, WithA(BC, 0.98f * A), WithA(BC, 0.45f * A), true);
	P.RoundFill(X + W - 5.2f, Y + 20.f, 4.f, H - 40.f, 2.f, WithA(BC, 0.98f * A), WithA(BC, 0.45f * A), true);
	P.Diamond(X + 38.f, Y + H * 0.5f, 5.5f, WithA(BC, A));
	P.Diamond(X + W - 38.f, Y + H * 0.5f, 5.5f, WithA(BC, A));
	const FLinearColor TitleCol = LerpC(BC, FLinearColor::White, 0.62f);
	P.Text(GM->BannerTitle, P.DW * 0.5f, Y + (GM->BannerSub.IsEmpty() ? 21.f : 16.f), 36.f, WithA(TitleCol, A), 4, 1, 2.f, 0.5f);
	if (!GM->BannerSub.IsEmpty())
	{
		P.Text(GM->BannerSub, P.DW * 0.5f, Y + 72.f, 15.f, WithA(HC::Paper, 0.88f * A), 1, 1, 1.f, 0.4f);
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

	// ---- top progress rail: capsule track + diamond stage markers ----
	{
		// ── 顶部进度轨：胶囊条填充 RaceSeq/Stages，叠加 0..Stages 的菱形节点（已通过的节点更大且为强调色）──
		const int32 Stages = FMath::Max(1, Def.GateControls.Num());
		const float RFrac = bCountdown ? 0.f : FMath::Clamp((float)Pl->RaceSeq / (float)Stages, 0.f, 1.f);
		const float RY = 15.f, RX0 = 44.f, RX1 = P.DW - 44.f;
		P.CapsuleBar(RX0, RY, RX1 - RX0, 6.f, RFrac, WithA(Accent, 0.55f), LerpC(Accent, HC::Gold, 0.45f));
		for (int32 Sg = 0; Sg <= Stages; ++Sg)
		{
			const float SXp = RX0 + (RX1 - RX0) * ((float)Sg / (float)Stages);
			const bool bDone = (Sg <= Pl->RaceSeq && !bCountdown);
			P.Disc(SXp, RY + 3.f, bDone ? 8.5f : 6.5f, WithA(HC::Ink, 0.92f), 14);
			P.Diamond(SXp, RY + 3.f, bDone ? 5.6f : 3.8f, bDone ? Accent : WithA(HC::Paper, 0.62f));
		}
	}

	// ---- top-left: position + stage glass card ----
	{
		// ── 左上名次/赛段卡：倒计时期间名次固定显示 P3 预排；宽按名次字宽 + 赛事文本最大宽度动态计算，左缘带强调色竖条 ──
		const float X0 = 36.f, Y0 = 32.f, H0 = 100.f;
		const int32 Place = bCountdown ? 3 : GM->GetPlayerPlace();
		const FString PlaceStr = FString::Printf(TEXT("P%d"), Place);
		const float PlaceW = P.TextW(PlaceStr, 62.f, 4);
		const float RankW = FMath::Max(136.f, PlaceW + 54.f);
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
		const float BlockW = FMath::Max3(P.TextW(EvLine, 11.f, 6), P.TextW(BigLine, 27.f, 4), P.TextW(Row3, 12.5f, 6));
		const float CardW = 24.f + RankW + 20.f + 18.f + BlockW + 28.f;
		P.GlassCard(X0, Y0, CardW, H0, 20.f, 1.f, Accent, 0.9f);
		// rank
		P.Text(PlaceStr, X0 + 24.f, Y0 + 10.f, 62.f, HC::Paper, 4, 0, 2.5f, 0.55f);
		P.Text(TEXT("/ 4"), X0 + 24.f + PlaceW + 8.f, Y0 + 46.f, 19.f, WithA(HC::Paper, 0.55f), 2, 0, 1.5f, 0.5f);
		P.Text(Tracked(FFuelLoc::T(TEXT("POSITION"))), X0 + 26.f, Y0 + 80.f, 9.5f, WithA(HC::Paper, 0.45f), 6, 0, 0.f);
		// divider
		const float DX = X0 + 24.f + RankW + 18.f;
		P.Tile(DX, Y0 + 18.f, 1.f, H0 - 36.f, WithA(HC::Paper, 0.13f));
		// event / stage block
		const float TX = DX + 18.f;
		P.Text(EvLine, TX, Y0 + 12.f, 11.f, Accent, 6, 0, 1.f, 0.4f);
		P.Text(BigLine, TX - 1.f, Y0 + 27.f, 27.f, HC::Paper, 4, 0, 2.f, 0.5f);
		P.Text(Row3, TX, Y0 + 66.f, 12.5f, WithA(HC::Paper, 0.62f), 6, 0, 1.f, 0.45f);

		// status pill under the card (airborne / drifting)
		if (bRacing && (Pl->AirTime > 0.28f || Pl->SlipAmount > 0.55f))
		{
			const bool bAir = Pl->AirTime > 0.28f;
			const FString Txt = bAir ? FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime) : FFuelLoc::T(TEXT("DRIFTING"));
			const FLinearColor Tc = bAir ? HC::Cyan : HC::Gold;
			const float TW = P.TextW(Txt, 13.5f, 6) + 50.f;
			P.RoundFill(40.f, Y0 + H0 + 12.f, TW, 30.f, 15.f, WithA(Tc, 0.26f), WithA(Tc, 0.08f), true);
			P.RoundStroke(40.f, Y0 + H0 + 12.f, TW, 30.f, 15.f, 1.2f, WithA(Tc, 0.80f), WithA(Tc, 0.32f));
			P.Diamond(56.f, Y0 + H0 + 27.f, 4.6f, Tc);
			P.Text(Txt, 68.f, Y0 + H0 + 19.f, 13.5f, HC::Paper, 6, 0, 1.f, 0.45f);
		}
	}

	// ---- top-centre: stage clock card ----
	{
		// ── 中上用时卡：ELAPSED 小标题、RaceTime 大号计时、BEST 最佳与 GOLD 金牌目标时间 ──
		const float CW = 392.f, CH = 92.f;
		const float CX = P.DW * 0.5f, X = CX - CW * 0.5f, Y = 34.f;
		P.GlassCard(X, Y, CW, CH, 24.f, 1.f, FLinearColor::Transparent, 0.9f);
		P.Text(Tracked(FFuelLoc::T(TEXT("ELAPSED"))), CX, Y + 9.f, 10.5f, WithA(HC::Paper, 0.52f), 6, 1, 0.f);
		P.Text(FFuelText::FormatTime(GM->RaceTime), CX, Y + 19.f, 46.f, HC::Paper, 4, 1, 2.5f, 0.55f);
		const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(GM->SelectedEvent)) ? GM->Save->BestTimes[GM->SelectedEvent] : -1.f;
		P.Text(FFuelLoc::Tf(TEXT("BEST %s   //   GOLD %s"), Best > 0.f ? *FFuelText::FormatTime(Best) : TEXT("--:--.--"), *FFuelText::FormatTime(Def.ParGold)), CX, Y + 68.f, 11.5f, WithA(HC::Paper, 0.56f), 6, 1, 1.f, 0.4f);
		P.RoundFill(CX - 28.f, Y + CH - 1.6f, 56.f, 3.f, 1.5f, WithA(Accent, 0.30f), Accent, false);
	}

	// P44：中上领航路书面板（用时卡正下方 Y=138，随赛程实时更新当前弯/距离/后续弯）
	DrawCopilotPanel(P, GM, 138.f);

	// Weather chip top-right
	// ── 右上天气卡 + 左下小地图（284×284）+ 右下速度表 + 底部按键图例（据 bUsingGamepad 显示 RT/LT/LS/A/X/Y/B/START 或 W/S/A/D/SPACE/SHIFT/C/R/ESC）──
	DrawWeatherChip(P, GM, P.DW - 36.f - 304.f, 32.f, 304.f, 86.f, Accent);

	// Left-bottom minimap, right-bottom speedometer cluster
	DrawMinimap(P, GM, 40.f, P.DH - 26.f - 284.f, 284.f, false);
	DrawSpeedo(P, GM);

	// Bottom control legend pill
	{
		TArray<FLegendEntry> Legend;
		if (bUsingGamepad)
		{
			Legend.Add({ TEXT("RT"), TEXT("THROTTLE") }); Legend.Add({ TEXT("LT"), TEXT("BRAKE") }); Legend.Add({ TEXT("LS"), TEXT("STEER") });
			Legend.Add({ TEXT("A"), TEXT("DRIFT") }); Legend.Add({ TEXT("X"), TEXT("NITRO") }); Legend.Add({ TEXT("Y"), TEXT("CAMERA") });
			Legend.Add({ TEXT("B"), TEXT("RECOVER") }); Legend.Add({ TEXT("START"), TEXT("PAUSE") });
		}
		else
		{
			Legend.Add({ TEXT("W/S"), TEXT("THROTTLE") }); Legend.Add({ TEXT("A/D"), TEXT("STEER") }); Legend.Add({ TEXT("SPACE"), TEXT("DRIFT") });
			Legend.Add({ TEXT("SHIFT"), TEXT("NITRO") }); Legend.Add({ TEXT("C"), TEXT("CAMERA") }); Legend.Add({ TEXT("R"), TEXT("RECOVER") });
			Legend.Add({ TEXT("ESC"), TEXT("PAUSE") });
		}
		DrawLegend(P, P.DW * 0.5f - LegendWidth(P, Legend) * 0.5f, P.DH - 44.f, Legend, true);
	}

	// Wrong way alert card
	// ── 逆行警示卡：闪烁红框玻璃卡 + 红色三角感叹号 + WRONG WAY 大字 + 复位按键提示（手柄 B / 键盘 R）──
	if (!bCountdown && Pl->bWrongWay && GM->WrongWayTime > 0.35f && bRacing)
	{
		const float Blink = 0.55f + 0.45f * FMath::Abs(FMath::Sin((float)FPlatformTime::Seconds() * 8.f));
		const float CW = 620.f, CH = 128.f, X = P.DW * 0.5f - CW * 0.5f, Y = 288.f; // P45：领航面板加高到 136（138..274），警示卡随之下移到 288
		P.GlassCard(X, Y, CW, CH, 22.f, 1.f, FLinearColor::Transparent, 1.0f);
		P.RoundStroke(X + 1.2f, Y + 1.2f, CW - 2.4f, CH - 2.4f, 21.f, 2.2f, WithA(HC::Red, 0.92f * Blink), WithA(HC::Red, 0.34f * Blink));
		{
			const float Tx = X + 62.f, Ty = Y + CH * 0.5f + 2.f;
			P.Glow(Tx, Ty, 34.f, HC::Red, 0.30f + 0.35f * Blink);
			TArray<FVector2D> Tri;
			Tri.Add(FVector2D(Tx, Ty - 21.f)); Tri.Add(FVector2D(Tx + 23.f, Ty + 17.f)); Tri.Add(FVector2D(Tx - 23.f, Ty + 17.f));
			P.Poly(Tri, WithA(HC::Red, 0.92f));
			P.Text(TEXT("!"), Tx, Ty - 13.f, 25.f, HC::Ink, 4, 1, 0.f);
		}
		P.Text(FFuelLoc::T(TEXT("WRONG WAY")), P.DW * 0.5f + 18.f, Y + 14.f, 50.f, WithA(LerpC(HC::Red, FLinearColor::White, 0.25f), 0.80f + 0.20f * Blink), 4, 1, 2.5f, 0.5f);
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("TURN AROUND  //  PRESS B TO RECOVER") : TEXT("TURN AROUND  //  PRESS R TO RECOVER")), P.DW * 0.5f + 18.f, Y + 82.f, 15.f, WithA(HC::Paper, 0.85f), 6, 1, 1.f, 0.45f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawFreeRideHud —— 自由驾驶模式 HUD（详见文件头）：
//   强调色按天气取（雷暴/暴雪用青色，其余橙色）；左上标题区（FREE RIDE // PRIME RIDGE、OPEN WORLD、当前地形区与天气）；
//   燃料缓存卡（12 格进度点、NEAREST CACHE 距离或全部收集提示）；90 秒冲刺面板或按键提示；天气卡带“切换天气”附注；小地图(自由模式)、
//   速度表、底部图例、腾空>0.28s 时的 AIRBORNE 胶囊。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawFreeRideHud(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl || !GM->World) return;
	const EFuelWeather Wx = GM->World->GetWeather();
	const FLinearColor Accent = (Wx == EFuelWeather::Thunder || Wx == EFuelWeather::Blizzard) ? HC::Cyan : HC::Orange;

	// P44：自由驾驶也显示领航路书面板（顶部居中 Y=32；偏离路线 >90m 时自动隐藏）
	DrawCopilotPanel(P, GM, 32.f);

	// top-left title cluster
	// ── 左上标题区：强调色竖条 + 小标题 + OPEN WORLD 大字 + 当前区域与天气行 ──
	P.RoundFill(40.f, 32.f, 4.f, 66.f, 2.f, Accent, WithA(Accent, 0.45f), true);
	P.Text(FFuelLoc::T(TEXT("FREE RIDE // PRIME RIDGE")), 58.f, 28.f, 11.f, Accent, 6, 0, 1.2f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("OPEN WORLD")), 56.f, 44.f, 50.f, HC::Paper, 4, 0, 2.5f, 0.55f);
	P.Text(FString::Printf(TEXT("%s  //  %s"), *Pl->CurrentZone, *FFuelText::WeatherName(Wx)), 58.f, 106.f, 17.f, WithA(HC::Paper, 0.74f), 2, 0, 1.5f, 0.6f);

	// cache tracker glass card
	// ── 燃料缓存追踪卡：标题 FUEL CACHES、n/12 计数、12 个圆角进度点（已收集橙色带高光）；下方最近缓存距离(青色)或全部收集(绿色) ──
	const float CX = 40.f, CY = 148.f, CW = 400.f, CH = 128.f;
	P.GlassCard(CX, CY, CW, CH, 20.f, 1.f, Accent, 0.9f);
	P.Text(Tracked(FFuelLoc::T(TEXT("FUEL CACHES"))), CX + 24.f, CY + 14.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("%d / 12"), GM->FreeRideCaches), CX + CW - 22.f, CY + 8.f, 26.f, HC::Paper, 4, 2);
	const int32 CacheMask = GM->Save ? GM->Save->CollectedMask : 0;
	for (int32 i = 0; i < 12; ++i)
	{
		const float PipX = CX + 24.f + i * 29.5f;
		const bool bGot = (CacheMask & (1 << i)) != 0;
		P.RoundFill(PipX, CY + 54.f, 23.f, 8.f, 4.f, bGot ? HC::Orange : FLinearColor(0.11f, 0.13f, 0.17f, 0.85f), bGot ? WithA(HC::Orange, 0.55f) : FLinearColor(0.04f, 0.05f, 0.07f, 0.85f), true);
		if (bGot) P.Disc(PipX + 11.5f, CY + 58.f, 2.f, WithA(FLinearColor::White, 0.45f), 8);
	}
	FVector Nearest; float NDist = 0.f;
	if (GM->GetNearestCacheInfo(Nearest, NDist))
	{
		P.Diamond(CX + 30.f, CY + 96.f, 4.6f, HC::Cyan);
		P.Text(FFuelLoc::Tf(TEXT("NEAREST CACHE  %d m"), FMath::RoundToInt(NDist)), CX + 44.f, CY + 86.f, 14.f, HC::Cyan, 6, 0, 1.f, 0.4f);
	}
	else
	{
		P.Diamond(CX + 30.f, CY + 96.f, 4.6f, HC::Green);
		P.Text(FFuelLoc::T(TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE")), CX + 44.f, CY + 87.f, 13.f, HC::Green, 6, 0, 1.f, 0.4f);
	}

	// 90 s free-ride sprint panel
	// ── 90 秒自由冲刺面板：剩余秒数 / 期间收集数 / 历史最佳，底部剩余时间进度条；未激活时显示启动按键提示（手柄 X / 键盘 T）──
	if (GM->bSprintActive)
	{
		const float SY = CY + CH + 10.f;
		P.GlassCard(CX, SY, CW, 70.f, 18.f, 1.f, HC::Orange, 0.9f);
		P.Text(Tracked(FFuelLoc::T(TEXT("90s SPRINT"))), CX + 24.f, SY + 10.f, 10.5f, HC::Orange, 6, 0, 0.f);
		P.Text(FFuelLoc::Tf(TEXT("%.0f s   //   %d CACHES   //   BEST %d"), FMath::Max(0.f, GM->SprintTimeLeft), FMath::Max(0, GM->FreeRideCaches - GM->SprintStartCaches), GM->Save ? GM->Save->FreeRideSprintBest : 0), CX + 24.f, SY + 27.f, 16.f, HC::Paper, 2);
		P.CapsuleBar(CX + 24.f, SY + 56.f, CW - 48.f, 4.f, FMath::Clamp(GM->SprintTimeLeft / 90.f, 0.f, 1.f), WithA(HC::Orange, 0.45f), HC::Orange);
	}
	else
	{
		P.Text(FFuelLoc::T(bUsingGamepad ? TEXT("X  START 90s SPRINT") : TEXT("T  START 90s SPRINT")), CX + 8.f, CY + CH + 12.f, 13.f, WithA(HC::Paper, 0.62f), 6, 0, 1.f, 0.5f);
	}

	// ── 右上天气卡（附注切换天气按键）+ 左下小地图(自由模式含缓存点) + 右下速度表 + 底部图例 ──
	DrawWeatherChip(P, GM, P.DW - 36.f - 304.f, 32.f, 304.f, 86.f, Accent, FFuelLoc::T(bUsingGamepad ? TEXT("VIEW / RB  CYCLE WEATHER") : TEXT("V  CYCLE WEATHER")));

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

	// ── 腾空提示胶囊（青色）：AIRBORNE 及滞空秒数 ──
	if (Pl->AirTime > 0.28f)
	{
		const FString Txt = FFuelLoc::Tf(TEXT("AIRBORNE  %.1fs"), Pl->AirTime);
		const float TW = P.TextW(Txt, 13.5f, 6) + 50.f;
		P.RoundFill(48.f, 302.f, TW, 30.f, 15.f, WithA(HC::Cyan, 0.26f), WithA(HC::Cyan, 0.08f), true);
		P.RoundStroke(48.f, 302.f, TW, 30.f, 15.f, 1.2f, WithA(HC::Cyan, 0.80f), WithA(HC::Cyan, 0.32f));
		P.Diamond(64.f, 317.f, 4.6f, HC::Cyan);
		P.Text(Txt, 76.f, 309.f, 13.5f, HC::Paper, 6, 0, 1.f, 0.45f);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawPause —— 暂停菜单：全屏 66% 墨色压暗；中央 680×640 玻璃面板（赛事强调色竖条与顶部细线）；
//   标题 PAUSED、赛事名/天气/赛段进度、比赛用时与名次；分隔线后 4 个菜单项（01..04 序号 + GetPauseLabel，选中项有高亮底/描边/强调竖条/右侧菱形）；
//   底部根据输入设备画 D-PAD/A/START 或 W/S/ENTER/ESC 图例。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawPause(FFuelHudPainter& P, AFuelGameMode* GM)
{
	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.66f));
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	// ── 暂停面板尺寸与居中定位；背景压暗后铺玻璃卡，顶部加强调色渐变细线 ──
	const float W = 680.f, H = 640.f;
	const float X = P.DW * 0.5f - W * 0.5f;
	const float Y = P.DH * 0.5f - H * 0.5f;
	P.GlassCard(X, Y, W, H, 28.f, 1.f, Def.Accent, 1.1f);
	P.RoundFill(X + 30.f, Y + 0.8f, W - 60.f, 3.f, 1.5f, WithA(Def.Accent, 0.25f), Def.Accent, false);
	P.Text(FFuelLoc::T(TEXT("PAUSED")), P.DW * 0.5f, Y + 30.f, 72.f, HC::Paper, 4, 1, 2.5f, 0.5f);
	P.Text(FFuelLoc::Tf(TEXT("%s  //  %s  //  STAGE %d / %d"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), FMath::Clamp(GM->Player ? GM->Player->RaceSeq : 0, 0, Def.GateControls.Num()), Def.GateControls.Num()), P.DW * 0.5f, Y + 124.f, 18.f, Def.Accent, 2, 1, 1.5f, 0.5f);
	P.Text(FFuelLoc::Tf(TEXT("RACE TIME  %s   //   POSITION  P%d"), *FFuelText::FormatTime(GM->RaceTime), GM->GetPlayerPlace()), P.DW * 0.5f, Y + 158.f, 13.f, WithA(HC::Paper, 0.58f), 6, 1, 1.f, 0.4f);
	P.Tile(X + 70.f, Y + 198.f, W - 140.f, 1.f, WithA(HC::Paper, 0.12f));

	// ── 4 个菜单项：PauseIndex 为当前选中项，选中项以高亮底 + 描边 + 左侧强调竖条 + 右侧菱形标示 ──
	for (int32 i = 0; i < 4; ++i)
	{
		const float RY = Y + 228.f + i * 68.f;
		const bool bSel = (GM->PauseIndex == i);
		if (bSel)
		{
			P.RoundFill(X + 56.f, RY - 8.f, W - 112.f, 56.f, 14.f, WithA(HC::Paper, 0.11f), WithA(HC::Paper, 0.04f), true);
			P.RoundStroke(X + 56.f, RY - 8.f, W - 112.f, 56.f, 14.f, 1.2f, WithA(HC::Paper, 0.22f), WithA(HC::Paper, 0.06f));
			P.RoundFill(X + 56.f, RY - 2.f, 4.f, 44.f, 2.f, Def.Accent, WithA(Def.Accent, 0.5f), true);
		}
		P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 84.f, RY + 8.f, 15.f, bSel ? Def.Accent : HC::Faint, 6);
		P.Text(GM->GetPauseLabel(i), X + 130.f, RY, 29.f, bSel ? HC::Paper : WithA(HC::Paper, 0.62f), bSel ? 4 : 2);
		if (bSel)
		{
			P.Diamond(X + W - 88.f, RY + 20.f, 6.5f, Def.Accent);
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
void AFuelPlayerController::DrawResults(FFuelHudPainter& P, AFuelGameMode* GM)
{
	AFuelVehicle* Pl = GM->Player;
	if (!Pl) return;
	const FFuelEventDef& Def = FFuelEvents::Get(GM->SelectedEvent);
	const FLinearColor Accent = Def.Accent;

	P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.66f));
	// ── 结算大面板：全屏压暗 + 1600×980 居中玻璃卡 + 顶部强调色渐变细线 + 标题/副标题/分隔线 ──
	const float PW = 1600.f, PH = 980.f;
	const float PX = P.DW * 0.5f - PW * 0.5f, PY = P.DH * 0.5f - PH * 0.5f;
	P.GlassCard(PX, PY, PW, PH, 30.f, 1.f, Accent, 1.2f);
	P.RoundFill(PX + 40.f, PY + 0.8f, PW - 80.f, 4.f, 2.f, WithA(Accent, 0.25f), Accent, false);

	P.Text(FFuelLoc::T(TEXT("EVENT COMPLETE")), P.DW * 0.5f, PY + 24.f, 60.f, HC::Paper, 4, 1, 2.5f, 0.5f);
	FString ResultSub;
	if (Def.bOpen) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d STAGES"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.GateControls.Num());
	else if (FFuelLoc::IsZh()) ResultSub = FFuelLoc::Tf(TEXT("%s  //  %s  //  %d 圈"), *FFuelLoc::T(Def.Name), *FFuelLoc::T(Def.WeatherName), Def.Laps);
	else ResultSub = FString::Printf(TEXT("%s  //  %s  //  %d LAP%s"), *Def.Name, *Def.WeatherName, Def.Laps, Def.Laps > 1 ? TEXT("S") : TEXT(""));
	P.Text(ResultSub, P.DW * 0.5f, PY + 96.f, 21.f, Accent, 2, 1, 1.5f, 0.5f);
	P.Tile(PX + 56.f, PY + 138.f, PW - 112.f, 1.f, WithA(HC::Paper, 0.12f));

	// ----- left column -----
	// ── 左列（宽 680）：完赛时间大字 + 奖牌胶囊（New Personal Best 徽标）+ 历史最佳说明 + 名次 + 左侧三档奖牌目标 ──
	const float LX = PX + 56.f, LW = 680.f;
	P.Text(Tracked(FFuelLoc::T(TEXT("FINISH TIME"))), LX, PY + 154.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelText::FormatTime(GM->LastResultTime), LX - 4.f, PY + 168.f, 96.f, HC::Paper, 4, 0, 3.f, 0.55f);

	const FLinearColor MC = MedalColor(GM->LastResultMedal);
	P.RoundFill(LX, PY + 294.f, LW, 58.f, 16.f, WithA(MC, 0.22f), WithA(MC, 0.07f), true);
	P.RoundStroke(LX, PY + 294.f, LW, 58.f, 16.f, 1.4f, WithA(MC, 0.65f), WithA(MC, 0.22f));
	P.Glow(LX + 38.f, PY + 323.f, 22.f, MC, 0.55f);
	P.Disc(LX + 38.f, PY + 323.f, 10.f, MC, 20);
	P.Text(MedalName(GM->LastResultMedal), LX + 64.f, PY + 306.f, 28.f, MC, 4);
	if (GM->bLastNewBest)
	{
		const float NBW = P.TextW(FFuelLoc::T(TEXT("NEW PERSONAL BEST")), 12.f, 6) + 26.f;
		P.RoundFill(LX + LW - 16.f - NBW, PY + 310.f, NBW, 26.f, 13.f, WithA(HC::Cyan, 0.30f), WithA(HC::Cyan, 0.10f), true);
		P.RoundStroke(LX + LW - 16.f - NBW, PY + 310.f, NBW, 26.f, 13.f, 1.f, WithA(HC::Cyan, 0.8f), WithA(HC::Cyan, 0.35f));
		P.Text(FFuelLoc::T(TEXT("NEW PERSONAL BEST")), LX + LW - 16.f - NBW * 0.5f, PY + 316.f, 12.f, HC::Cyan, 6, 1, 0.f);
	}
	const float PrevBest = GM->LastResultPrevBest;
	P.Text(PrevBest > 0.f ? FFuelLoc::Tf(TEXT("PREVIOUS BEST  %s"), *FFuelText::FormatTime(PrevBest)) : FFuelLoc::T(TEXT("FIRST RECORDED RUN ON THIS ROUTE")), LX + 2.f, PY + 366.f, 13.f, WithA(HC::Paper, 0.58f), 6, 0, 1.f, 0.4f);

	// position + medal thresholds side by side
	P.Text(Tracked(FFuelLoc::T(TEXT("POSITION"))), LX, PY + 410.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FString::Printf(TEXT("P%d / %d"), GM->LastResultPlace, 4), LX - 2.f, PY + 426.f, 48.f, Accent, 4);
	P.Text(FFuelLoc::T(TEXT("CHEQUERED FLAG")), LX + 2.f, PY + 486.f, 11.f, WithA(HC::Paper, 0.42f), 6, 0, 0.f);

	// ── 金/银/铜三档目标时间行：达成(bGot)以奖牌色点亮并显示 EARNED，否则灰色显示 TARGET ──
	const float TX = LX + 270.f, TW = 410.f;
	const float Pars[3] = { Def.ParGold, Def.ParSilver, Def.ParBronze };
	for (int32 m = 0; m < 3; ++m)
	{
		const int32 Level = 3 - m;
		const FLinearColor Col = MedalColor(Level);
		const bool bGot = GM->LastResultTime <= Pars[m];
		const float RY = PY + 410.f + m * 50.f;
		P.RoundFill(TX, RY, TW, 42.f, 12.f, bGot ? WithA(Col, 0.20f) : WithA(HC::Paper, 0.05f), bGot ? WithA(Col, 0.06f) : WithA(HC::Paper, 0.02f), true);
		P.RoundStroke(TX, RY, TW, 42.f, 12.f, 1.1f, WithA(Col, bGot ? 0.65f : 0.16f), WithA(Col, bGot ? 0.22f : 0.06f));
		P.Disc(TX + 20.f, RY + 21.f, 8.5f, bGot ? Col : WithA(HC::Paper, 0.14f), 20);
		P.Text(FFuelLoc::T(Level == 3 ? TEXT("GOLD") : (Level == 2 ? TEXT("SILVER") : TEXT("BRONZE"))), TX + 40.f, RY + 9.f, 19.f, bGot ? Col : HC::Dim, 3);
		P.Text(FFuelText::FormatTime(Pars[m]), TX + 188.f, RY + 9.f, 19.f, bGot ? HC::Paper : HC::Dim, 2);
		P.Text(FFuelLoc::T(bGot ? TEXT("EARNED") : TEXT("TARGET")), TX + TW - 12.f, RY + 13.f, 11.f, bGot ? Col : HC::Faint, 6, 2);
	}

	// Prize panel
	// ── 奖金面板：PURSE AWARDED、本场奖励 +N CREDITS 大字、账户余额 CREDIT BALANCE ──
	const float PY2 = PY + 764.f, PH2 = 144.f;
	P.RoundFill(LX, PY2, LW, PH2, 18.f, WithA(HC::Orange, 0.20f), WithA(HC::Orange, 0.06f), true);
	P.RoundStroke(LX, PY2, LW, PH2, 18.f, 1.4f, WithA(HC::Orange, 0.62f), WithA(HC::Orange, 0.22f));
	P.RoundFill(LX + 1.f, PY2 + 18.f, 4.f, PH2 - 36.f, 2.f, HC::Orange, WithA(HC::Orange, 0.45f), true);
	P.Text(Tracked(FFuelLoc::T(TEXT("PURSE AWARDED"))), LX + 28.f, PY2 + 15.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::Tf(TEXT("+%s CREDITS"), *FormatInt(FMath::RoundToInt(GM->LastResultReward))), LX + 26.f, PY2 + 34.f, 46.f, HC::Paper, 4);
	P.Text(FFuelLoc::Tf(TEXT("CREDIT BALANCE  %s"), GM->Save ? *FormatInt(GM->Save->Credits) : TEXT("0")), LX + 30.f, PY2 + 102.f, 13.f, WithA(HC::Paper, 0.58f), 6, 0, 1.f, 0.4f);

	// ----- right column: standings -----
	// ── 右列：最终排名表（POS/DRIVER/VEHICLE/TIME 表头 + 4 行，Gold/Silver/Bronze 名次色；玩家行强调色高亮；未完赛显示 ON TRACK）──
	const float RX = PX + 800.f, RW = PW - 800.f - 56.f;
	P.Text(Tracked(FFuelLoc::T(TEXT("STANDINGS"))), RX, PY + 154.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::T(TEXT("FINAL CLASSIFICATION")), RX + RW, PY + 155.f, 11.f, WithA(HC::Paper, 0.42f), 6, 2, 0.f);
	const float HY = PY + 194.f;
	P.Text(FFuelLoc::T(TEXT("POS")), RX + 16.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("DRIVER")), RX + 86.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("VEHICLE")), RX + 398.f, HY, 11.f, HC::Faint, 6);
	P.Text(FFuelLoc::T(TEXT("TIME")), RX + RW - 14.f, HY, 11.f, HC::Faint, 6, 2);
	P.Tile(RX, HY + 26.f, RW, 1.f, WithA(HC::Paper, 0.14f));

	for (int32 i = 0; i < GM->ResultNames.Num() && i < 4; ++i)
	{
		const float RY = HY + 38.f + i * 70.f;
		const bool bMe = GM->ResultIsPlayer.IsValidIndex(i) && GM->ResultIsPlayer[i] != 0;
		if (bMe)
		{
			P.RoundFill(RX, RY, RW, 62.f, 14.f, WithA(Accent, 0.26f), WithA(Accent, 0.07f), true);
			P.RoundStroke(RX, RY, RW, 62.f, 14.f, 1.2f, WithA(Accent, 0.60f), WithA(Accent, 0.20f));
			P.RoundFill(RX + 0.8f, RY + 14.f, 4.f, 34.f, 2.f, Accent, WithA(Accent, 0.45f), true);
		}
		else
		{
			P.RoundFill(RX, RY, RW, 62.f, 14.f, WithA(HC::Paper, 0.06f), WithA(HC::Paper, 0.025f), true);
			P.RoundStroke(RX, RY, RW, 62.f, 14.f, 1.f, WithA(HC::Paper, 0.10f), WithA(HC::Paper, 0.04f));
		}
		const FLinearColor PosCol = i == 0 ? HC::Gold : (i == 1 ? HC::Silver : (i == 2 ? HC::Bronze : HC::Dim));
		P.Text(FString::Printf(TEXT("P%d"), i + 1), RX + 18.f, RY + 15.f, 27.f, PosCol, 4);
		const FString Driver = FFuelLoc::T(GM->ResultNames[i]);
		P.Text(Driver, RX + 86.f, RY + 17.f, 23.f, bMe ? HC::Paper : WithA(HC::Paper, 0.84f), bMe ? 4 : 3);
		const int32 VT = GM->ResultVehicles.IsValidIndex(i) ? FMath::Clamp(GM->ResultVehicles[i], 0, FFuelVehicles::Count() - 1) : 0;
		P.Text(FFuelLoc::T(FFuelVehicles::Get(VT).Name), RX + 398.f, RY + 21.f, 15.f, WithA(HC::Paper, 0.58f), 2);
		const bool bFin = GM->ResultFinished.IsValidIndex(i) && GM->ResultFinished[i];
		if (bFin && GM->ResultTimes.IsValidIndex(i))
		{
			P.Text(FFuelText::FormatTime(GM->ResultTimes[i]), RX + RW - 16.f, RY + 18.f, 22.f, HC::Paper, 3, 2);
		}
		else
		{
			P.Text(FFuelLoc::T(TEXT("ON TRACK")), RX + RW - 16.f, RY + 22.f, 14.f, HC::Faint, 6, 2);
		}
	}

	// Telemetry panel
	// ── 运行遥测面板（RUN TELEMETRY）：两列三行六个数据项（检查点/重置/车辆/天气/最佳圈/终点地面材质）──
	const float TY2 = PY + 552.f, TH2 = 260.f;
	P.RoundFill(RX, TY2, RW, TH2, 18.f, WithA(HC::Paper, 0.065f), WithA(HC::Paper, 0.025f), true);
	P.RoundStroke(RX, TY2, RW, TH2, 18.f, 1.1f, WithA(HC::Paper, 0.18f), WithA(HC::Paper, 0.06f));
	P.Text(Tracked(FFuelLoc::T(TEXT("RUN TELEMETRY"))), RX + 24.f, TY2 + 16.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Tile(RX + 24.f, TY2 + 42.f, RW - 48.f, 1.f, WithA(HC::Paper, 0.10f));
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
		const float CX = RX + 24.f + Col * 356.f;
		const float CY = TY2 + 58.f + Row * 62.f;
		P.Text(Tel[i].Label, CX, CY, 11.f, WithA(HC::Paper, 0.50f), 6);
		P.Text(Tel[i].Value, CX, CY + 18.f, 22.f, HC::Paper, 3);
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
