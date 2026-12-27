// ============================================================================
// 文件：FuelSandboxTornado.cpp
// 所属模块：沙盒/沙暴引擎 —— 龙卷风的调度、生命周期、漫游、尺寸、解析流场与细丝粒子平流
// 文件职责：
//   - InitTornadoSchedule(CamLoc, FwdFlat)：P14 用户要求“龙卷风不要在车辆近处生成，最少 1km 远”+“在地图游走，不要刻意出现在
//     车辆附近”。每次会话只生成一个：随机种子（平台时钟周期 ^ 生成计数），在可玩区域（西奈地图边界内缩 700m）选点——前 12 次
//     在行进方向前方 ±72° 宽锥内 1.3..2.2km 随机（可见远方地平线漏斗），之后全图随机；硬性条件：距相机≥1.05km、地形高度≥90cm
//     （不在海里）；失败则退到正前方 1.4km 并夹入地图。记录到相机的距离/方位，出生角与保持角相同（原地长成后全图游走），
//     状态 0（长成阶段持续 TornadoBirthDur=18s，hold/recede 设极大永不进入），随机漫游朝向/摆动种子/相位/速度（650..950cm/s
//     约 23..34km/h），记录 ProdSide，并输出生成日志。
//   - SetTornadoMode(Mode)：P16 赛前环境选项 0 关闭 / 1 标准 / 2 强（1.3 倍宽高、1.7 倍环量：Γ×Mul²）。关闭：状态置 3（Done）、
//     SetTornadoSize(0.05) 缩没；从关闭重新武装且已有相机时按当前相机重新 InitTornadoSchedule；其余仅记录模式并输出日志。
//   - SetTornadoSize(S)：把生长系数 C 夹 0.05..1.15 写入 TornadoGrow，并按 C 从基线重算特征半径 R0=C、高度 = 基线×(0.30+0.70C)、
//     涡核 = 基线×(0.55+0.45C)、环量 = 基线×(0.25+0.75C)。
//   - UpdateProdFollow(Dt)：龙卷风跟随/生命周期/漫游主循环（每帧）：
//     * 状态≥3 Done：只记录相机并返回；否则累加存活/生成/状态计时；
//     * 状态 0 长成：C 从 0.22 按 SmoothStep 升到 1.0（TornadoBirthDur 秒），完成后切到状态 1 并输出日志；
//     * P14 全图漫游转向（状态≥1）：可游走区 = 地图内缩 900m，接近边界给向内斥力；车距 <950m 时按 (950-距离)/250×2.2 的权重
//       给“远离车辆”的斥力（700m 时达满强度）——没有任何吸引子，越靠近车越会被推开；漫游朝向 += 两个不可公约正弦项慢摆
//       (0.30sin(0.061t)+0.16sin(0.017t))×Dt，再以最多 0.42rad/s 限速转向斥力方向；
//     * 速度 = 漫游速度×(0.86+0.14sin(0.19t)) 沿朝向移动并夹在地图外扩 200m 内；状态 1 时尺寸 C=1+0.035sin(0.9t) 轻微呼吸；
//       还在长成（状态 0）时以 30% 速度沿漫游朝向缓慢漂移保持“活着”；
//     * SetTornadoSize(C)；TornadoBaseZ 以 3/s 指数平滑贴到该点地形高度（≥60cm）；按龙卷风相对相机的左右侧更新 ProdSide；
//     * 正式模式下更新 72m 跃移沙床补丁中心（相机前方 50m；龙卷风漂入补丁 42m 内时把补丁中心向它偏移一半），偏离当前补丁
//       中心 >20m 则 RollSandTo 滚动沙床。
//   - TornadoAxisAt(T, OutX, OutY)：漏斗轴在高度占比 T 处的水平弯曲（T^1.75 慢摆 + T 线性扭曲波动，多组正弦/余弦），
//     粒子、壳网格、尘绳、流场共用此轴使整体同步倾斜。
//   - UpdateTwisterAxis(Dt)：推进 TornadoPhase；按 Filaments 个高度节点算漏斗轴 + 0.18Rw 的螺旋摆动（相位含 TornadoSpinScale
//     半速）与各节点半径，供 TwisterFlowAt 等使用。
//   - TwisterFlowAt(P, OutR, OutRw)：解析龙卷风速度场（cm/s，与可见漏斗同轴、同半径剖面）：
//     * 相对高度 T（夹 0..1.6）、壁半径 Rw(T)、轴弯曲量、到轴距离 R；
//     * 切向：Lamb-Oseen 涡（ThirdParty/StableFluids.h 的 FFuelAero::LambOseenVt，Γ×2π）×TornadoSpinScale（P14 切向半速）；
//     * 径向：壁外为指向壁的吸力（1.35×(R-Rw)，上限 2400）；壁内近地(ZRel<550)为 260×(1-R/Rw) 的弱向外飞溅，其余为弱向内
//       卷吸；总夹 -2600..700；
//     * 垂直：壁内侧上升带 Belt=0.72Rw 的高斯上升流 2500×exp(-((R-Belt)/BeltW)²)×(1-0.45T)×底部平滑启动；核心下沉 =
//       -520×高斯(R/0.55Rc) + Burgers-Rott 核心下沉（FFuelAero::BurgersRottW，下限 -1500），从 300..2600cm 高度渐入；顶面上方
//       线性衰减到 0；
//     * 外部环境风（950,260）×Outer 渐入 + 130 量级的时空正弦扰动（R/2500 渐入）。
//   - StepTwister(Dt)：细丝/薄纱/碎屑裙粒子平流与公告板变换：
//     1) 平流：每粒子按高度算壁半径 Rw 与 Rankine 角速度 Ω=Γ/(Rw²+Rc²)（夹 5.2..9.5）×SpinScale（高度分层剪切让臂自动扭成
//        螺旋）：Kind2 碎屑裙相位 += 8.6×(0.75+0.5Seed)×SpinScale，上升 430+300Seed cm/s，超过 Tp=0.085 回收到 0.004..0.014；
//        Kind1 外包围层 Ω×0.82 较慢、上升约 2450±520cm/s，Tp 取模 1 并重随机种子（形成连续环流）；Kind0 核心壁 Ω 全速、上升
//        约 3800±800cm/s，回绕时种子重随并换一条臂；
//     2) 公告板：按 Kind 计算半径/角度/高度偏移/尺寸/横向拉伸：
//        * Kind0 核心壁：5 臂螺旋（1.35 圈底到顶，角=Tp+Strand×2π/5+Tc×14.5），半径 Rw×摆动(0.3..1.1)，端点渐隐×脉冲，尺寸
//          130→430cm×Seed 因子；横向拉伸 1.15+0.55×min(1,ΩR/2400)；
//        * Kind1 外纱：1.12..1.75 倍壁半径、3 臂松散步进、高度 ×1.04、尺寸 240→640cm、横向 1.05+0.35×min(1,ΩR/2600)；
//        * Kind2 地面裙：1.15..2.1 倍半径低位贴地（ZOff 40+Sk×…+正弦），高度压扁 VertScale=0.55、横向 1.35+0.35×(1-Sk)；
//        位置（含轴弯曲）、面朝相机（Facing/Right/Up 构成旋转矩阵）→ 变换缩放 (Size/100×Stretch, Size/100×VertScale, 1) →
//        写入 TwisterXf（核心）或 VeilXf（薄纱/碎屑裙），并回写 P.Size 供诊断平均尺寸。
// ============================================================================

#include "FuelSandbox.h"
#include "FuelTypes.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "FuelSandboxInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitTornadoSchedule
// 作用：为本次会话挑一个离相机≥1.05km 的生成点并初始化单次龙卷风生命周期/漫游参数（详见文件头）。
// 参数：CamLoc —— 相机世界位置（cm）；FwdFlat —— 相机/行进方向水平单位向量
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitTornadoSchedule(const FVector& CamLoc, const FVector& FwdFlat)
{
	// P14 (user): "龙卷风不要在车辆近处生成，最少1km远" + "另龙卷风在地图游走，不要刻意出现在车辆附近".
	// The single tornado of the session forms somewhere on the playable map at least ~1 km away from the car
	// (first half of the attempts: in a wide cone ahead of the driving direction so it reads as a funnel on the
	// horizon) and then lives out the whole session roaming the desert on its own heading.  Nothing pulls it toward
	// the vehicle; when the car does come close it veers away.
	// ── 每次生成不同种子（平台时钟周期 ^ (生成计数×7919+13)），保证每局生成位置不同 ──
	FRandomStream Rng(static_cast<int32>(FPlatformTime::Cycles64() & 0x7fffffff) ^ ((++TornadoAnchorCounter) * 7919 + 13));
	const float MapMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 70000.f;
	const float MapMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 70000.f;
	const float MapMinY = -FuelConst::SinaiPlayHalfCm + 70000.f;
	const float MapMaxY = FuelConst::SinaiPlayHalfCm - 70000.f;
	const float BaseAng = FMath::Atan2(FwdFlat.Y, FwdFlat.X);
	const float Side = (Rng.RandRange(0, 1) == 0) ? -1.f : 1.f;
	FVector2D Pick(CamLoc.X, CamLoc.Y);
	bool bFound = false;
	for (int32 Try = 0; Try < 28 && !bFound; ++Try)
	{
		// ── 前 12 次尝试：在行进方向前方 ±72°（±1.26rad）宽锥内 1.3..2.2km 随机，读作地平线远处的漏斗；之后全图内缩 700m 区域随机 ──
		if (Try < 12)
		{
			// wide cone ahead of the car: bearing within +-72 deg of the driving direction, 1.3 .. 2.2 km out
			const float Ang = BaseAng + Rng.FRandRange(-1.26f, 1.26f);
			const float Dist = Rng.FRandRange(130000.f, 220000.f);
			Pick = FVector2D(CamLoc.X + FMath::Cos(Ang) * Dist, CamLoc.Y + FMath::Sin(Ang) * Dist);
		}
		else
		{
			Pick = FVector2D(Rng.FRandRange(MapMinX, MapMaxX), Rng.FRandRange(MapMinY, MapMaxY));
		}
		if (Pick.X < MapMinX || Pick.X > MapMaxX || Pick.Y < MapMinY || Pick.Y > MapMaxY) continue;
		// ── 硬性条件：离相机≥1.05km（P14“最少 1km 远”留 50m 余量）、不在地图外、地形高度≥90cm（不在海面生成）──
		if (FVector2D::Distance(Pick, FVector2D(CamLoc.X, CamLoc.Y)) < 105000.f) continue; // hard >= 1.05 km floor
		if (FFuelTerrain::SinaiMeshHeightCm(Pick.X, Pick.Y) < 90.f) continue;                // never born in the sea
		bFound = true;
	}
	if (!bFound)
	{
		Pick = FVector2D(CamLoc.X + FMath::Cos(BaseAng) * 140000.f, CamLoc.Y + FMath::Sin(BaseAng) * 140000.f);
		Pick.X = FMath::Clamp(Pick.X, MapMinX, MapMaxX); Pick.Y = FMath::Clamp(Pick.Y, MapMinY, MapMaxY);
	}
	TornadoXY = Pick;
	TornadoSpawnDist = FVector2D::Distance(TornadoXY, FVector2D(CamLoc.X, CamLoc.Y));
	// ── 单次会话龙卷风：原地长成（出生角=保持角、距离不变）后永驻全图游走（Approach/Hold/Recede 时长：18s / ∞ / ∞）──
	TornadoAngStart = FMath::Atan2(TornadoXY.Y - CamLoc.Y, TornadoXY.X - CamLoc.X) - BaseAng;
	TornadoAngHold = TornadoAngStart;
	TornadoHoldDist = TornadoSpawnDist;
	TornadoApproachDur = TornadoBirthDur; TornadoHoldDur = 1.e9f; TornadoRecedeDur = 1.e9f;
	TornadoBaseZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
	TornadoState = 0; TornadoStateT = 0.f; bTornadoDone = false;
	TornadoRoamYaw = Rng.FRandRange(0.f, 2.f * PI);
	TornadoHeading = TornadoRoamYaw;
	TornadoWanderSeed = Rng.FRandRange(0.f, 100.f);
	TornadoPhase = Rng.FRandRange(0.f, 6.28f);
	TornadoLife = 0.f; TornadoSpawnAge = 0.f;
	TornadoLifeSpan = 1.e9f; // single tornado per session: it stays for the whole session
	// ── 漫游地面速度 650..950cm/s（约 23..34km/h）；记录 ProdSide 与有效锚点并输出 [FR-SANDBOX] 生成日志（距离、朝向、转速倍率、漫游速度）──
	TornadoSpeed = Rng.FRandRange(650.f, 950.f); // roaming ground speed cm/s (~23-34 km/h)
	ProdSide = Side;
	bTornadoAnchorValid = true;
	// P52: start the funnel at the tiny birth size (TornadoBirthC0) so the very first rendered frame is already consistent.
	// ── P52：排程即把尺寸设为出生初始值（极小尘柱 C0），保证粒子/漏斗网格初始化时尺度一致，随后在 UpdateProdFollow 中逐帧长大 ──
	SetTornadoSize(TornadoBirthC0);
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado #%d forms %.0f m from camera (>=1 km), heading %.0f deg, spin x%.2f, free roam speed %.0f cm/s, full size H=%.0fm R0=%.0fm core=%.0fm (birth C=%.2f over %.0fs)"),
		TornadoAnchorCounter, TornadoSpawnDist * 0.01f, FMath::RadiansToDegrees(TornadoRoamYaw), TornadoSpinScale, TornadoSpeed,
		TornadoHeightBase * 0.01f, TornadoR0Base * 0.01f, TornadoCoreBase * 0.01f, TornadoBirthC0, TornadoBirthDur);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::SetTornadoMode
// 作用：P16 赛前环境选项：0 OFF（本次不生成漏斗：状态置 3、bTornadoDone、缩到 0.05）、1 STANDARD（默认）、2 STRONG（1.3 倍
//   宽高、1.7 倍环量）。尺寸始终由代码基线推导，切换模式结果确定；从 OFF 重新武装且已有相机时按当前相机重新排程。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::SetTornadoMode(int32 Mode)
{
	// P16: pre-event environment option — 0 OFF (no funnel this session), 1 STANDARD, 2 STRONG (1.3x wider / taller,
	// 1.7x circulation). Sizes are derived from the coded base values so toggling always lands on the same numbers.
	const int32 M = FMath::Clamp(Mode, 0, 2);
	const int32 Prev = TornadoMode;
	TornadoMode = M;
	// ── 倍率：强模式 Mul=1.3 → 高度/R0/涡核 ×1.3，环量 Base = GammaBase×Mul²；P52 基线整体放大 1.6 倍（480m / 55m / 17.5m / 6.656e8）──
	const float Mul = (M == 2) ? 1.30f : 1.f;
	TornadoHeightBase = 48000.f * Mul;
	TornadoR0Base = 5500.f * Mul;
	TornadoCoreBase = 1750.f * Mul;
	TornadoGammaBase = 6.656e8f * Mul * Mul;
	// ── OFF：状态置 Done、缩没（0.05）并输出日志；从 OFF 重新启用且已初始化相机时重新 InitTornadoSchedule；其他切换只打印模式变化 ──
	if (M == 0)
	{
		TornadoState = 3;
		bTornadoDone = true;
		SetTornadoSize(0.05f);
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> OFF (no funnel this session)"));
	}
	// ── 从 OFF 重新武装：按当前生产相机重新排一次远离相机的单次龙卷风 ──
	else if (Prev == 0 && bTornadoDone && bProdHasCam)
	{
		// re-armed from OFF: form a fresh far-away cell for the current camera position
		InitTornadoSchedule(ProdCamLoc, ProdCamFwd);
		UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> %s (re-armed)"), M == 2 ? TEXT("STRONG") : TEXT("STANDARD"));
	}
	else
	{
		// P52: base sizes changed -> re-apply the current growth factor so the derived size/wind factors match the new base.
		// ── P52：基线尺寸变化后立刻按当前生长系数重算派生尺寸/环量/风力系数（生长中保持原来的 C，已长成保持 1.0）──
		SetTornadoSize(FMath::Max(TornadoGrow, TornadoBirthC0));
		if (M != Prev) UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado mode -> %s"), M == 2 ? TEXT("STRONG") : TEXT("STANDARD"));
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::SetTornadoSize
// 作用：按生长/呼吸系数 S（夹 0.05..1.15）从基线（Base）重算龙卷风当前尺寸（P52 由小变大）：
//   TornadoGrow=C；R0 = R0Base×C；高度 = HeightBase×(0.10+0.90×C^1.15)；涡核 = CoreBase×(0.35+0.65×C)；
//   环量 = GammaBase×(0.04+0.96×C^1.6)；风力系数 TornadoWindK = clamp((C-0.05)/0.95)^1.35（出生≈0 → 长成 1）。
//   小的时候是一根又细又矮、几乎没风的尘柱，越大越粗越高越强。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::SetTornadoSize(float S)
{
	// ── 夹取生长系数并按 P52 幂律缩放五参数（半径线性、高度/环量/风力带幂次，出生极弱、长成满值）──
	const float C = FMath::Clamp(S, 0.05f, 1.15f);
	TornadoGrow = C;
	TornadoR0Cm = TornadoR0Base * C;
	TornadoHeightCm = TornadoHeightBase * (0.10f + 0.90f * FMath::Pow(C, 1.15f));
	TornadoCoreCm = TornadoCoreBase * (0.35f + 0.65f * C);
	TornadoGamma = TornadoGammaBase * (0.04f + 0.96f * FMath::Pow(C, 1.6f));
	// P52: wind strength ramps from ~0 at birth (C≈0.06) to 1.0 fully grown; drives vehicle suction/swirl/updraft and particle uplift.
	// ── P52 风力系数：出生时 ≈0（几乎不吸不旋不升），随生长平滑增强到 1.0；驱动车辆卷吸/切向/上升、粒子与卷起物的上升与环绕速度 ──
	TornadoWindK = FMath::Pow(FMath::Clamp((C - 0.05f) / 0.95f, 0.f, 1.f), 1.35f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UpdateProdFollow
// 作用：龙卷风生命周期/漫游/沙床补丁跟随的每帧主循环（详见文件头 UpdateProdFollow 各要点）：Done→返回；状态 0 长成 C 0.06→1（P52 幂次缓入）；
//   P14 全图自由漫游（地图边界与车辆靠近均为斥力，无吸引子）；贴地；更新 ProdSide；正式模式下更新/滚动 72m 沙床补丁。
// 参数：Dt —— 帧时长（秒）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UpdateProdFollow(float Dt)
{
	const FVector Cam = ProdCamLoc;
	FVector F = ProdCamFwd; F.Z = 0.f;
	if (!F.Normalize()) F = FVector::ForwardVector;
	if (!bTornadoAnchorValid) InitTornadoSchedule(Cam, F);
	const FVector R = FVector::CrossProduct(FVector::UpVector, F).GetSafeNormal();
	TornadoLife += Dt;
	TornadoSpawnAge += Dt;
	TornadoStateT += Dt;
	float C = TornadoBirthC0;

	// ── 已 Done：不更新龙卷风，只记录相机就绪并返回 ──
	if (TornadoState >= 3)
	{
		bProdHasCam = true;
		ProdCamPrev = Cam;
		return;
	}

	// ── 状态 0 长成（P52 由小变大）：C = C0 + (1-C0)×SmoothStep(P)^1.35，起点是一根极细极矮的尘柱（C0=0.06），
	//    前段慢慢“攒劲”，中段迅速膨胀，尾段平稳收束到全尺寸，持续 TornadoBirthDur(18s) 后在原地长成并切状态 1 输出日志 ──
	if (TornadoState == 0)
	{
		// Birth — condenses where it formed (>= 1 km out) as a tiny dust column and swells into a full funnel.
		// P52: ease-in profile (pow 1.35) so the first seconds read as a thin wisp that winds up, then balloons.
		const float P = FMath::Clamp(TornadoStateT / FMath::Max(1.f, TornadoBirthDur), 0.f, 1.f);
		C = TornadoBirthC0 + (1.f - TornadoBirthC0) * FMath::Pow(FMath::SmoothStep(0.f, 1.f, P), 1.35f);
		if (TornadoStateT >= TornadoBirthDur)
		{
			TornadoState = 1; TornadoStateT = 0.f;
			UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] tornado fully formed at t=%.0fs, %.0f m from where it formed, H=%.0fm R0=%.0fm"), TornadoLife, TornadoSpawnDist * 0.01f, TornadoHeightCm * 0.01f, TornadoR0Cm * 0.01f);
		}
	}

	// Free roam steering (state 1): slow meander + soft repulsors from the map rim and from the car's vicinity.
	// There is no attractor anywhere: the funnel crosses the desert on its own path.
	// ── P14 全图游走：可游走区为地图内缩 900m；接近边界给向内斥力 Steer；车距 <950m 时按 (950-距离)/250×2.2 加“远离车”的斥力（700m 满强度）——只有斥力，没有任何把龙卷风拉向车辆的吸引子 ──
	const float MapMinX = FuelConst::SinaiOriginXCm - FuelConst::SinaiPlayHalfCm + 90000.f;
	const float MapMaxX = FuelConst::SinaiOriginXCm + FuelConst::SinaiPlayHalfCm - 90000.f;
	const float MapMinY = -FuelConst::SinaiPlayHalfCm + 90000.f;
	const float MapMaxY = FuelConst::SinaiPlayHalfCm - 90000.f;
	const float DXc = TornadoXY.X - Cam.X, DYc = TornadoXY.Y - Cam.Y;
	const float DCam = FMath::Sqrt(DXc * DXc + DYc * DYc);
	FVector2D Steer(0.0, 0.0);
	if (TornadoXY.X < MapMinX) Steer.X += 1.0; else if (TornadoXY.X > MapMaxX) Steer.X -= 1.0;
	if (TornadoXY.Y < MapMinY) Steer.Y += 1.0; else if (TornadoXY.Y > MapMaxY) Steer.Y -= 1.0;
	// ── 车辆 950m 内：把漫游朝向往远离车的方向推，越近越强 ──
	if (DCam < 95000.f && DCam > 1.f)
	{
		// car within 950 m: push the heading away, ramping in to full strength at 700 m
		const float W = FMath::Clamp((95000.f - DCam) / 25000.f, 0.f, 1.f) * 2.2f;
		Steer.X += (DXc / DCam) * W; Steer.Y += (DYc / DCam) * W;
	}
	// ── 自由漫游（状态≥1）：朝向 += 两个不可公约正弦项慢摆（0.30sin(0.061t+seed)+0.16sin(0.017t+2.3seed)）×Dt，不重复同一路径；有斥力时以最多 0.42rad/s 限速转向斥力方向；速度 = 漫游速度×(0.86+0.14sin(0.19t))；位置 += 朝向×速度×Dt 并夹在地图外扩 200m 内；尺寸 C=1+0.035sin(0.9t) 呼吸 ──
	if (TornadoState >= 1)
	{
		// free wandering: slow heading meander (two incommensurate sine terms -> never repeats the same loop)
		TornadoRoamYaw += (0.30 * FMath::Sin(SimTime * 0.061f + TornadoWanderSeed) + 0.16 * FMath::Sin(SimTime * 0.017f + TornadoWanderSeed * 2.3f)) * Dt;
		if (Steer.SizeSquared() > 0.04)
		{
			const float Want = FMath::Atan2(Steer.Y, Steer.X);
			const float Delta = FMath::FindDeltaAngleRadians(TornadoRoamYaw, Want);
			const float Rate = 0.42f * FMath::Min(1.f, static_cast<float>(Steer.Size()) / 1.6f);
			TornadoRoamYaw += FMath::Clamp(Delta, -Rate * Dt, Rate * Dt);
		}
		const float SpeedNow = TornadoSpeed * (0.86f + 0.14f * FMath::Sin(SimTime * 0.19f + TornadoWanderSeed * 1.7f));
		TornadoXY += FVector2D(FMath::Cos(TornadoRoamYaw), FMath::Sin(TornadoRoamYaw)) * SpeedNow * Dt;
		TornadoXY.X = FMath::Clamp(TornadoXY.X, MapMinX - 20000.f, MapMaxX + 20000.f);
		TornadoXY.Y = FMath::Clamp(TornadoXY.Y, MapMinY - 20000.f, MapMaxY + 20000.f);
		TornadoHeading = TornadoRoamYaw;
		C = 1.0f + 0.035f * FMath::Sin(SimTime * 0.9f + TornadoPhase);
	}
	else
	{
		// still condensing: drift gently on the roaming heading as well so it is already alive while it grows
		TornadoXY += FVector2D(FMath::Cos(TornadoRoamYaw), FMath::Sin(TornadoRoamYaw)) * (TornadoSpeed * 0.30f) * Dt;
	}

	// ── 应用尺寸；TornadoBaseZ 以 3/s 指数平滑贴到该处地形高度（≥60cm）；按龙卷风在相机左/右侧更新 ProdSide；记录相机就绪 ──
	SetTornadoSize(C);
	const float TargetZ = FMath::Max(60.f, FFuelTerrain::SinaiMeshHeightCm(TornadoXY.X, TornadoXY.Y));
	TornadoBaseZ = FMath::Lerp(TornadoBaseZ, TargetZ, 1.f - FMath::Exp(-Dt * 3.f));

	const float SideDot = (TornadoXY.X - Cam.X) * R.X + (TornadoXY.Y - Cam.Y) * R.Y;
	ProdSide = SideDot >= 0.f ? 1.f : -1.f;
	bProdHasCam = true;
	ProdCamPrev = Cam;

	// The 72 m saltation patch stays around the car (visible roadside sand); it only leans toward the funnel when the
	// tornado actually drifts into it.  A far-away cell no longer drags the patch off the player.
	// ── 正式模式：72m 跃移沙床补丁默认放在相机前方 50m（路边积沙可见）；仅当龙卷风漂到补丁 42m 内时把补丁中心向它偏一半；目标与当前补丁中心距离 >20m 才 RollSandTo 滚动（远龙卷风不再拖走玩家附近沙床）──
	if (bProduction)
	{
		FVector2D PatchTarget(Cam.X + F.X * 5000.f, Cam.Y + F.Y * 5000.f);
		FVector2D ToT(TornadoXY.X - PatchTarget.X, TornadoXY.Y - PatchTarget.Y);
		const float TD = ToT.Size();
		if (TD < 4200.f && TD > 1.f) PatchTarget += ToT * 0.5;
		if (FVector2D::Distance(PatchTarget, ProdPatchCenter) > 2000.f)
		{
			RollSandTo(PatchTarget);
		}
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::TornadoAxisAt
// 作用：返回漏斗轴在高度占比 T（夹 0..1.6）处的水平弯曲偏移（cm）：T^1.75 的慢摆动（X 760sin+260sin、Y 520cos+220sin）
//   + T 线性的小幅扭曲波动（X 310×sin(1.27φ+5.6T)、Y 270×cos(0.93φ+6.4T)）。粒子/壳/尘绳/流场共用，整体同步倾斜。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::TornadoAxisAt(float T, float& OutX, float& OutY) const
{
	const float Tc = FMath::Clamp(T, 0.f, 1.6f);
	// P52: bend scales with the current funnel girth (R0 / 55m) so the thin birth wisp sways a few cm and the full funnel ~1.6x as before.
	// ── P52 轴弯系数 K=R0/5500（夹 0.12..2.5）：细尘柱只轻轻扭，大漏斗按比例摆得更开 ──
	const float K = FMath::Clamp(TornadoR0Cm / 5500.f, 0.12f, 2.5f);
	// ── 轴弯曲包络：底部小、高处大（T^1.75）──
	const float Pw = FMath::Pow(Tc, 1.75f);
	OutX = ((760.f * FMath::Sin(TornadoPhase * 0.47f) + 260.f * FMath::Sin(TornadoPhase * 1.13f + 1.7f)) * Pw + 310.f * Tc * FMath::Sin(TornadoPhase * 1.27f + Tc * 5.6f)) * K;
	OutY = ((520.f * FMath::Cos(TornadoPhase * 0.39f + 0.6f) + 220.f * FMath::Sin(TornadoPhase * 1.51f + 0.4f)) * Pw + 270.f * Tc * FMath::Cos(TornadoPhase * 0.93f + Tc * 6.4f)) * K;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UpdateTwisterAxis
// 作用：推进 TornadoPhase；按 Filaments 个高度节点（T=0..1）计算漏斗轴位置与 0.18×Rw 的螺旋摆动（角度 T×5.5 + 相位×1.6×
//   TornadoSpinScale，半速），写入 FilamentNodes 与各节点壁半径 FilamentRZ，供流场与细丝使用；半径剖面与可见漏斗一致。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UpdateTwisterAxis(float Dt)
{
	TornadoPhase += Dt;
	// Filament helix nodes: gentle lean + breathing wander; the analytical flow below reads Rz from the same profile.
	for (int32 F = 0; F < Filaments; ++F)
	{
		const float T = static_cast<float>(F) / (Filaments - 1);
		const float Z = T * TornadoHeightCm;
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
		float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
		// ── 细丝节点螺旋相位（P14 半速）：T×5.5 基础扭转 + 相位×1.6×0.5；节点位置 = 轴点 + (cos,sin)×Rw×0.18 ──
		const float Ang = T * 5.5f + TornadoPhase * 1.6f * TornadoSpinScale;
		FilamentNodes[F] = FVector(TornadoXY.X + Lean + FMath::Cos(Ang) * Rw * 0.18f, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rw * 0.18f, TornadoBaseZ + Z);
		FilamentRZ[F] = Rw;
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::TwisterFlowAt
// 作用：解析龙卷风速度场（cm/s）：Lamb-Oseen 切向半速 + 壁外吸力/壁内卷吸（底部弱外溅）+ 壁内侧高斯上升带与核心 Burgers-Rott
//   下沉 + 外部环境风与湍流扰动；与可见漏斗同轴（TornadoAxisAt）同半径剖面（详见文件头）。
// 参数：P —— 世界位置（cm）；OutR/OutRw —— 可选输出到轴心距离与壁半径
// ----------------------------------------------------------------------------
FVector AFuelSandboxActor::TwisterFlowAt(const FVector& P, float* OutR, float* OutRw) const
{
	const float ZRel = P.Z - TornadoBaseZ;
	const float T = FMath::Clamp(ZRel / TornadoHeightCm, 0.f, 1.6f);
	const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
	// Lean/sway at this altitude matches the visible particle axis so the flow tilts with the funnel.
	float Lean, Sway; TornadoAxisAt(T, Lean, Sway);
	const float DX = P.X - (TornadoXY.X + Lean), DY = P.Y - (TornadoXY.Y + Sway);
	const float R = FMath::Sqrt(DX * DX + DY * DY) + 1.e-3f;
	if (OutR) *OutR = R;
	if (OutRw) *OutRw = Rw;

	const float Gamma = TornadoGamma, Rc = TornadoCoreCm;
	// P14: tangential speed halved (TornadoSpinScale) -> slower swirl, same funnel size / updraft / suction.
	// P52: the swirl winds up with growth — a barely-formed column turns at ~25% rate, fully grown at 100% (TornadoWindK).
	// ── P14：切向速度用开源 Lamb-Oseen 涡（SPIN 0.5 半速），涡核 Rc 内近似刚体旋转、外按 1/r 衰减；Rx/Ry 为切向单位向量 ──
	// ── P52：切向速度再乘 (0.25+0.75×风力系数)：刚成形的小尘柱只慢慢转，长成后才是全速 ──
	const float WK = TornadoWindK;
	const float Vt = FuelThirdParty::FFuelAero::LambOseenVt(R, Rc, Gamma * 2.f * PI) * TornadoSpinScale * (0.25f + 0.75f * WK); // Lamb-Oseen vortex (ThirdParty/StableFluids.h)
	const float Rx = -DY / R, Ry = DX / R;
	// Radial: suction toward the funnel wall from outside, weak downdraft inside the core, weak outward splash at the very bottom.
	float Vr;
	// ── 径向速度：壁外为指向壁的吸力（1.35×(R-Rw)，上限 2400）；壁内近地（ZRel<550）为 260×(1-R/Rw) 弱向外飞溅（入流撞地扬尘）；其余为弱向内卷吸 -0.55×(Rw-R)×(R/Rc)；总夹 -2600..700，再 ×风力系数 ──
	if (R > Rw) Vr = -FMath::Min(2400.f, 1.35f * (R - Rw));
	else if (ZRel < 550.f) Vr = 260.f * (1.f - R / FMath::Max(Rw, 1.f));
	else Vr = -0.55f * (Rw - R) * (R / FMath::Max(Rc, 1.f));
	Vr = FMath::Clamp(Vr, -2600.f, 700.f) * WK;

	// Updraft belt just inside the wall, downdraft in the very core, capped beyond the top.
	const float Belt = Rw * 0.72f;
	const float BeltW = FMath::Max(Rw * 0.55f, 380.f);
	// ── 上升带：中心在壁内侧 Belt=0.72Rw、宽 BeltW=max(0.55Rw,380cm) 的高斯上升流 2500×…×(1-0.45T)×底部平滑启动 SmoothStep(-200,450,ZRel) ──
	const float Up = 2500.f * FMath::Exp(-FMath::Square((R - Belt) / BeltW)) * (1.f - T * 0.45f) * FMath::SmoothStep(-200.f, 450.f, ZRel);
	// ── 核心下沉：-520×高斯(R/(0.55Rc)) + Burgers-Rott 核心下沉 W(Z)（下限 -1500）；从 300..2600cm 高度 SmoothStep 渐入（地面附近不往下压）──
	const float BR = FMath::Max(-1500.f, FuelThirdParty::FFuelAero::BurgersRottW(ZRel)); // Burgers-Rott core downdraft
	const float Down = (-520.f * FMath::Exp(-FMath::Square(R / (Rc * 0.55f))) + BR) * FMath::SmoothStep(300.f, 2600.f, ZRel);
	// P52: updraft/downdraft ramp with the wind strength as well.
	const float W = (Up + Down) * WK * (T > 1.f ? FMath::Max(0.f, 1.f - (T - 1.f) * 3.f) : 1.f);

	// Ambient wind outside the funnel + inward spiral component so debris converges onto the wall.
	// ── 漏斗外侧的环境风 (950,260)cm/s ×Outer 渐入（向壁方向形成入流螺旋），再叠加 130cm/s 量级的时空正弦扰动（×min(1,R/2500) 轴心附近减弱）──
	const float Outer = Smooth01((R - Rw * 0.85f) / (Rw * 1.6f));
	const float WindX = 950.f * Outer, WindY = 260.f * Outer;
	const float VX = Rx * Vt + (DX / R) * Vr + WindX + 130.f * FMath::Sin(P.Z * 0.004f + P.Y * 0.003f + TornadoPhase * 2.2f) * FMath::Min(1.f, R / 2500.f);
	const float VY = Ry * Vt + (DY / R) * Vr + WindY + 130.f * FMath::Cos(P.Z * 0.0035f + P.X * 0.003f + TornadoPhase * 1.9f) * FMath::Min(1.f, R / 2500.f);
	return FVector(VX, VY, W);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepTwister
// 作用：龙卷风粒子（核心壁/外纱/地面碎屑裙共 TwisterCount 个）的平流与公告板实例变换生成（详见文件头 StepTwister 1)2)）：
//   先按粒子类型推进相位与高度占比 Tp 并回绕重随机，再按类型计算位置/朝向相机矩阵/缩放写入 TwisterXf 或 VeilXf。
// 参数：Dt —— 累计推进时长（秒，可能是 12Hz 节流后的累计值）
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepTwister(float Dt)
{
	const FVector CamLoc = LastCamLoc;
	const float Rc = TornadoCoreCm;
	const float K2PI = 2.f * PI;
	const float H = TornadoHeightCm;
	// P52: WK — wind strength from the growth factor (0 at birth -> 1 grown) scales particle orbit/uplift speed;
	//      SK — particle sprite size relative to the old 34 m funnel so the puffs still wrap the enlarged (55 m) funnel wall.
	// ── P52：WK=风力系数（出生≈0→长成 1，缩放粒子环绕/上升速度）；SK=粒子尺寸倍率（R0/3400，夹 0.2..2.2，放大后的漏斗用同样放大的尘片包裹）──
	const float WK = TornadoWindK;
	const float SK = FMath::Clamp(TornadoR0Cm / 3400.f, 0.2f, 2.2f);

	// 1) Filament-surface advection (TwisterForge analogue). Omega = Gamma / (Rw^2 + Rc^2) is the Rankine angular
	//    velocity at wall radius Rw(z); height-stratified Omega shears the helical arms into spirals by themselves.
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const float Tp = FMath::Clamp(P.Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tp, 0.58f) + 0.8f * FMath::Pow(Tp, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f) * TornadoSpinScale;
		if (P.Kind == 2)
		{
			// Ground debris skirt: fast orbit near the surface; particles recycle inside the low 8.5% band.
			// ── Kind2 地面碎屑裙：近地快速绕行（8.6rad/s×(0.75+0.5Seed)×半速，P52 ×(0.4+0.6WK) 随成形渐强），沿低 8.5% 高度带上升 (430+300Seed)cm/s×(0.3+0.7WK)，超出后回收到 0.4%~1.4% 高度并重随种子 ──
			P.Phase += 8.6f * Dt * (0.75f + 0.5f * P.Seed) * TornadoSpinScale * (0.4f + 0.6f * WK);
			P.Tp += (430.f + 300.f * P.Seed) * (0.3f + 0.7f * WK) * Dt / H;
			if (P.Tp >= 0.085f)
			{
				P.Tp = 0.004f + 0.01f * FMath::Frac(P.Seed * 5.1f + TornadoPhase * 0.13f);
				P.Seed = FMath::Frac(P.Seed * 1.61f + 0.37f + I * 0.0037f);
			}
		}
		else if (P.Kind == 1)
		{
			// Outer envelope: slower updraft, swirls at 0.82x wall rate so the sleeve lags the dense core.
			// ── Kind1 外包围尘纱：以 0.82×壁角速度绕行（落后于致密核心），上升流约 24m/s（2450±520cm/s，P52 ×(0.3+0.7WK)）向上流过整个高度后取模回绕 ──
			P.Phase += Omega * 0.82f * Dt;
			// Strong updraft (~24 m/s) so particles visibly stream UP while orbiting.
			const float Rise = (2450.f + 520.f * FMath::Sin(P.Seed * 11.f + TornadoPhase * 1.1f + P.Strand * 2.0f)) * (0.3f + 0.7f * WK);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.43f + 0.61803f + I * 0.0053f);
			}
		}
		else
		{
			P.Phase += Omega * Dt;
			// Core updraft ~38 m/s: strands climb fast along helices instead of loitering at one height.
			// ── Kind0 核心壁：以 Ω 全速绕行，上升约 38m/s（3800±800cm/s，P52 ×(0.3+0.7WK)），沿螺旋快速爬升而不悬停；回绕时换臂（Strand=(Strand+1+I%4)%5）──
			const float Rise = (3800.f + 800.f * FMath::Sin(P.Seed * 9.f + TornadoPhase * 1.2f + P.Strand * 1.1f)) * (0.3f + 0.7f * WK);
			P.Tp += Rise * Dt / H;
			if (P.Tp >= 1.f)
			{
				P.Tp -= 1.f;
				P.Seed = FMath::Frac(P.Seed * 1.37f + 0.61803f + I * 0.0071f);
				P.Strand = (P.Strand + 1 + (I % 4)) % 5;
			}
		}
	}

	// 2) Billboard transforms (core wall -> TwisterXf, envelope/skirt -> VeilXf).
	for (int32 I = 0; I < TwisterCount; ++I)
	{
		FParticle& P = TwisterParticles[I];
		const bool bVeil = I >= CoreCount;
		const float Tp = P.Tp;
		const float Tc = FMath::Clamp(Tp, 0.f, 1.f);
		const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(Tc, 0.58f) + 0.8f * FMath::Pow(Tc, 6.f));
		const float Omega = FMath::Clamp(TornadoGamma / (Rw * Rw + Rc * Rc), 5.2f, 9.5f) * TornadoSpinScale;
		// Funnel axis bend shared with the fluid forcing (TornadoAxisAt) so everything tilts together.
		float Lean, Sway; TornadoAxisAt(Tc, Lean, Sway);

		float Rad, Ang, ZOff, Size, Stretch, VertScale = 0.95f;
		// ── 公告板——Kind0 核心壁：5 臂螺旋（角=Phase+Strand×2π/5+Tc×14.5），半径 Rw×摆动(0.3..1.1)，高度含 120×正弦摆动，两端渐隐×脉冲(0.86±0.24)，尺寸 130→430cm×(0.6+0.8Seed)，横向拉伸 1.15+0.55×min(1,ΩR/2400) ──
		if (P.Kind == 0)
		{
			// 5-arm helical wall: 1.35 turns base->top, narrow radial band, particles hug the radius profile.
			const float Wob = 1.0f + 0.075f * FMath::Sin(P.Phase * 1.4f + P.Strand * 2.1f) + 0.10f * (P.Seed - 0.5f);
			Rad = Rw * FMath::Max(0.3f, Wob);
			Ang = P.Phase + P.Strand * (K2PI / 5.f) + Tc * 14.5f + 0.12f * (P.Seed - 0.5f);
			ZOff = Tc * H + 120.f * FMath::Sin(P.Phase * 1.2f + P.Strand * 1.7f + P.Seed * 6.28f) * (0.4f + Tc);
			const float EndFade = Smooth01(Tp / 0.025f) * Smooth01((1.f - Tp) / 0.05f);
			const float Pulse = 0.86f + 0.24f * FMath::Sin(P.Phase * 2.1f + P.Seed * 9.f);
			Size = FMath::Max(2.f, FMath::Lerp(130.f, 430.f, Tc) * (0.60f + 0.80f * P.Seed) * EndFade * Pulse * SK);
			Stretch = 1.15f + 0.55f * FMath::Min(1.f, Omega * Rad / 2400.f);
		}
		else if (P.Kind == 1)
		{
			// Outer dust sleeve: 1.12..1.75x wall radius, loose 3-arm phase, large soft puffs.
			const float Wob = (1.12f + 0.62f * P.Seed) * (1.f + 0.12f * FMath::Sin(P.Phase * 0.9f + Tc * 7.f));
			// ── Kind1 外纱：半径 Rw×(1.12..1.74)×轻微摆动，3 臂松散相位（Tc×9.2），高度 ×1.04 加 260 摆动，两端渐隐×脉冲，尺寸 240→640cm×(0.65+0.7Seed)，横向 1.05+0.35×min(1,ΩR/2600) ──
			Rad = Rw * Wob;
			Ang = P.Phase + P.Strand * (K2PI / 3.f) + Tc * 9.2f + 0.55f * (P.Seed - 0.5f);
			ZOff = Tc * H * 1.04f + 260.f * FMath::Sin(P.Phase * 0.9f + P.Strand * 1.3f + P.Seed * 6.28f) * (0.35f + Tc);
			const float EndFade = Smooth01(Tp / 0.055f) * Smooth01((1.f - Tp) / 0.09f);
			const float Pulse = 0.84f + 0.30f * FMath::Sin(P.Phase * 1.3f + P.Seed * 7.f);
			Size = FMath::Max(2.f, FMath::Lerp(240.f, 640.f, Tc) * (0.65f + 0.70f * P.Seed) * EndFade * Pulse * SK);
			Stretch = 1.05f + 0.35f * FMath::Min(1.f, Omega * Rad / 2600.f);
		}
		else
		{
			// Ground skirt: wide low swirling collar (1.15..2.1x local radius), flattened puffs hugging the terrain.
			const float Sk = FMath::Clamp(Tp / 0.085f, 0.f, 1.f);
			// ── Kind2 地面裙：半径 Rw×(1.15..2.1)，低位 ZOff=40+Sk×(140+180Seed)+70×正弦（贴地扁平尘环），尺寸随 Sk 增大后两端渐隐，横向拉伸 1.35+0.35×(1-Sk)，高度压扁 VertScale=0.55 ──
			Rad = Rw * (1.15f + 0.95f * P.Seed + 0.18f * FMath::Sin(P.Phase * 1.6f + P.Seed * 9.f));
			Ang = P.Phase + 0.45f * (P.Seed - 0.5f);
			ZOff = 40.f + Sk * (140.f + 180.f * P.Seed) + 70.f * FMath::Sin(P.Phase * 1.8f + P.Seed * 11.f);
			const float EndFade = Smooth01(Sk / 0.12f) * Smooth01((1.f - Sk) / 0.30f);
			// P52: ground-skirt size is derived from the fixed base Size0 (no per-frame feedback) and scales with the funnel (SK).
			Size = FMath::Max(2.f, P.Size0 * (0.75f + 0.35f * Sk) * EndFade * SK);
			Stretch = 1.35f + 0.35f * (1.f - Sk);
			VertScale = 0.55f;
		}
		const FVector Pos(TornadoXY.X + Lean + FMath::Cos(Ang) * Rad, TornadoXY.Y + Sway + FMath::Sin(Ang) * Rad, TornadoBaseZ + ZOff);
		// ── 公告板面向相机：Facing=Pos→相机，Right=Up×Facing，Up=Facing×Right；组成旋转矩阵并平移到位 ──
		const FVector Facing = (CamLoc - Pos).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Facing).GetSafeNormal();
		const FVector Up = FVector::CrossProduct(Facing, Right);
		const FMatrix M(FPlane(Right, 0.f), FPlane(Up, 0.f), FPlane(Facing, 0.f), FPlane(Pos, 1.f));
		FTransform Xf(M);
		// ── 缩放（平面基础尺寸 100cm → Size/100 米制缩放，横向再乘 Stretch、纵向乘 VertScale）；写回 P.Size（诊断用平均尺寸），按粒子池写入 TwisterXf 或 VeilXf ──
		Xf.SetScale3D(FVector(Size / 100.f * Stretch, Size / 100.f * VertScale, 1.f));
		P.Size = Size;
		if (bVeil) VeilXf[I - CoreCount] = Xf; else TwisterXf[I] = Xf;
	}
}
