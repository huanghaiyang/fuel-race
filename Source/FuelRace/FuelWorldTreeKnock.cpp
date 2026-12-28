// ============================================================================
// 文件：FuelWorldTreeKnock.cpp
// 所属模块：世界（World P26 可撞断流式树 + 转弯碾飞碎石）
// 文件职责：
//   一、可撞断的流式散布树（TreeKnocks，最多 512 条记录，槽位可回收复用）：
//     - RegisterScatterTree：登记一棵树的 ISM、实例号、静息变换、树根位置、树高与地面高度，返回树索引；
//     - TryKnockTree：碰撞求解调用——撞击速度达到“撞断阈值”（5 + 0.5×树高米，夹在 6..28m/s）才连根撞断：
//       禁用树碰撞体，倒向取车速水平方向（无车速用推出法向），绕“上方向×倒向”轴倾倒，倾倒角速度按树尖速度约
//       1.2×撞击速度换算（0.40..4.5rad/s），树根获得部分车速 + 向上弹跳（越高越重弹得越低），并在撞击点喷出尘土；
//     - UpdateTreeKnocks：每帧推进被撞倒的树：倾倒角加速度 ∝ sin(倾角)（越过平衡点后加速倒下）直到 90°；
//       树根被拖行、受重力与空气阻力、落回地形并弹跳（冲击 >160cm/s 反弹 28% 并在地面扬起尘土）；
//       树冠触地时做一次阻尼反弹（TiltRate × -0.20）并沿倒向扬起大团尘烟；树根落地、水平速度 <45cm/s、角速度 <0.22rad/s
//       后彻底躺稳（bSettled=true，残骸保留到 cell 流式卸载）；最后写回实例变换（倾倒旋转 × 静息旋转）。
//   二、被侧滑轮胎踢飞的碎石（FlyingRocks，最多 128 条，由 ResolveCrushables 中的 FlingCrushableRock 触发）：
//     - FlingCrushableRock：从空闲槽或追加新记录，以碎石静息位置 + 半高为几何中心，记录抛射速度、翻滚轴/角速度、
//       半径、半高与地形高度，并节流打印 [P26QA] RockFling 日志；
//     - UpdateFlyingRocks：每帧推进：重力、位移、四元数自转累积；以“地形高度 + 0.85×半高”为触地高度，最多一次反弹
//       （入射 >240cm/s 时竖直反弹 34%、水平与自转 ×0.55），否则停住；网格轴心在底部，故枢轴 = 中心 - 旋转后 (0,0,半高)；
//       存活超过 5 秒或静止超过 0.5 秒后回收。
// ============================================================================

// P26: uprootable streamed scatter trees + pebbles flicked sideways when cornering.
// Kept in its own translation unit so the collision resolver (FuelWorldCollision.cpp) stays readable.
#include "FuelWorld.h"
#include "FuelSinaiMap.h"
#include "FuelPrimeMap.h"
#include "FuelVehicle.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "FuelWorldInternal.h"

// =================================================================================================
// Trees
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::RegisterScatterTree
// 作用：为一棵流式散布树登记可撞断记录：优先复用已空闲的槽位（未激活、未躺稳且 ISM 为空），没有则追加（总数上限 512，
//   超限返回 -1 表示该树不可撞断）；填入 ISM/实例号、静息变换、树根 Pivot、树高（至少 200cm）、默认倾倒轴/倒向，
//   并查询树根处地形高度 GroundZ。返回树索引（碰撞体槽的 TreeIdx 会回指它）。
// ----------------------------------------------------------------------------
int32 AFuelWorld::RegisterScatterTree(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& Xf, float HeightCm)
{
	int32 Idx = -1;
	// ── P43 性能：记录池变大（最多 4096）后每次从头线性找空槽会退化为 O(N²)，这里从上次命中位置之后开始扫（环形兜底一圈）──
	static int32 ScanHint = 0;
	const int32 N = TreeKnocks.Num();
	if (ScanHint >= N) ScanHint = 0;
	for (int32 K = 0; K < N; ++K)
	{
		const int32 I = (ScanHint + K) % N;
		if (!TreeKnocks[I].bActive && !TreeKnocks[I].bSettled && TreeKnocks[I].ISM == nullptr) { Idx = I; break; }
	}
	if (Idx < 0)
	{
		// ── 记录上限 4096（P43：木质植物/大灌木也纳入可撞断记录后 512 不够用，调高到 4096；槽位随 cell 卸载回收复用）──
		if (TreeKnocks.Num() >= 4096) return -1;
		Idx = TreeKnocks.AddDefaulted();
	}
	ScanHint = (Idx + 1) % FMath::Max(1, TreeKnocks.Num());
	FFuelTreeKnock& K = TreeKnocks[Idx];
	K.ISM = ISM;
	K.InstanceIdx = InstanceIdx;
	K.ColliderIdx = -1;
	K.RestXf = Xf;
	K.Pivot = Xf.GetLocation();
	K.LinVel = FVector::ZeroVector;
	K.HeightCm = FMath::Max(HeightCm, 200.f);
	K.Tilt = 0.f;
	K.TiltRate = 0.f;
	K.TiltAxis = FVector::RightVector;
	K.FallDir = FVector::ForwardVector;
	// ── P43 性能：登记阶段不再采样地形高度（每株植物都要一次 SinaiMeshHeightCm 开销很大）——
	//    TryKnockTree 真正被撞倒时会重新采样 GroundZ；未倒的树不会用到该值，这里先记实例原点的 Z ──
	const FVector P = Xf.GetLocation();
	K.GroundZ = P.Z;
	K.bActive = false;
	K.bSettled = false;
	return Idx;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::TryKnockTree
// 作用：车辆撞击树碰撞体时判断能否把树撞断。条件：记录有效、未在倒/未躺稳、ISM 有效，且撞击速度 ImpactMps 达到撞断阈值
//   NeedMps（随树木体量增大：5 + 0.50×树高(米)，夹在 6..28m/s；例如 6m 灌木约 8m/s、40m 巨树约 26m/s）。
// 撞断后：禁用碰撞体并解除 TreeIdx 关联；倒向 = 车速水平方向（车速 <0.8m/s 时用推出法向 Normal 兜底）；
//   倾倒轴 = 上方向 × 倒向；倾倒角速度 = 撞击速度/树高 × 1.2 并夹在 0.40..4.5rad/s；
//   树根初速度 = 车速×0.35 + 向上弹跳（√撞击速度×70，夹 120..520cm/s，再按 14/树高 缩放 0.22..1 使大树几乎不离地）；
//   刷新树根地形高度；在撞击点喷 4 团沿倒向的尘土；打印 [P26QA] TreeUprooted 日志并返回 true。
// ----------------------------------------------------------------------------
bool AFuelWorld::TryKnockTree(int32 TreeIdx, const FVector& Normal, float ImpactMps, const FVector& VehicleVelCmS, const FVector& HitPosCm)
{
	if (!TreeKnocks.IsValidIndex(TreeIdx)) return false;
	FFuelTreeKnock& K = TreeKnocks[TreeIdx];
	if (K.bActive || K.bSettled || !K.ISM) return false;
	const float Hm = FMath::Max(K.HeightCm, 150.f) * 0.01f;
	// break threshold scales with the tree's bulk: a 3 m shrub goes down at ~3.5 m/s, a 24 m palm needs ~10 m/s
	// ── P43 撞断阈值下调（用户要求“树木可被撞击撞断撞飞”）：Need = 2.5 + 0.25×树高(米)，夹在 3.5..20 m/s；
	//    旧值 5 + 0.50×树高 夹 6..28 太高（10–17 m/s）导致正常车速撞树几乎从不触发，树只是硬墙 ──
	const float NeedMps = FMath::Clamp(2.5f + Hm * 0.25f, 3.5f, 20.f);
	if (ImpactMps < NeedMps) return false;

	K.bActive = true;
	if (Colliders.IsValidIndex(K.ColliderIdx))
	{
		// ── P43：撞倒后只禁用碰撞体，保留 TreeIdx 关联不变——等该 cell 卸载时由 ReleaseDynamicColliders 统一退休这条树记录
		//    （若这里就把 TreeIdx 清成 -1，release 时会被“已回收”快速路径跳过，导致树记录槽位泄漏）──
		Colliders[K.ColliderIdx].bEnabled = false;
	}
	// fall direction = horizontal car velocity (the tree is pushed the way the car was going); push-out normal as fallback
	// ── 倒向：车辆水平速度方向（车把树往行进方向推）；车速过低时用推出法向兜底 ──
	FVector Dir(VehicleVelCmS.X, VehicleVelCmS.Y, 0.f);
	if (Dir.SizeSquared() < 80.f * 80.f) Dir = FVector(Normal.X, Normal.Y, 0.f);
	Dir = Dir.GetSafeNormal();
	if (Dir.IsNearlyZero()) Dir = FVector(1.f, 0.f, 0.f);
	// ── P66（用户："根据撞击位置，决定树木的倒向，不要都向前倒，允许一定的角度变化"）：
	//    偏置角 = 撞击点相对树干的横向偏置。Contact = 树心 + 推出法向 N×R（见 ResolveVehicleCollisions 圆柱分支），
	//    所以 Off = HitPos − Pivot 的方向就是“车撞在树的哪一侧”。撞在行进方向左侧（Side<0）→ 树被推得向右侧倒（+Yaw），
	//    撞右侧 → 向左倒；正中撞击 Side≈0 → 只沿行进方向倒。再叠加 ±(5°..16°) 的随机角度，避免多棵树倒向完全一致。──
	{
		const FVector Off(HitPosCm.X - K.Pivot.X, HitPosCm.Y - K.Pivot.Y, 0.f);
		const FVector Right(-Dir.Y, Dir.X, 0.f); // 行进方向右手侧
		float Side = 0.f;
		if (Off.SizeSquared() > 4.f * 4.f)
		{
			Side = FMath::Clamp(FVector::DotProduct(Off.GetSafeNormal(), Right), -1.f, 1.f);
		}
		else
		{
			Side = FMath::Clamp(FVector::DotProduct(FVector(Normal.X, Normal.Y, 0.f), Right), -1.f, 1.f);
		}
		const float SideYawDeg = -Side * FMath::FRandRange(22.f, 42.f);     // 撞侧偏移越多，倒向越偏离正前方
		const float RandYawDeg = FMath::FRandRange(-14.f, 14.f);            // 随机角度变化
		const float YawRad = FMath::DegreesToRadians(SideYawDeg + RandYawDeg);
		const float Cs = FMath::Cos(YawRad), Sn = FMath::Sin(YawRad);
		// UE 左手系：绕 Z 轴 +Yaw 把 +X 转向 +Y
		Dir = FVector(Dir.X * Cs - Dir.Y * Sn, Dir.X * Sn + Dir.Y * Cs, 0.f).GetSafeNormal();
	}
	K.FallDir = Dir;
	K.TiltAxis = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	K.Tilt = 0.f;
	// angular rate = tip speed / height: the top of the tree leaves at ~1.2x the impact speed, capped for very tall trunks
	// ── 倾倒角速度 = 树尖线速度 / 树高：树尖以约 1.2×撞击速度飞出，极高树干做上限钳制 ──
	K.TiltRate = FMath::Clamp((ImpactMps * 100.f) / FMath::Max(K.HeightCm, 500.f) * 1.2f, 0.40f, 4.5f);
	// the trunk is dragged with the hit and kicked up; heavy tall trees barely leave the ground, shrubs fly
	// ── P43 树根弹跳与飞行：√撞击速度×90（150..620cm/s），体量系数 16/树高（0.25..1）；继承车速 40%——
	//    较矮的枯树/灌木/树墩会被明显撞飞，高大的棕榈只倾倒并轻微离地 ──
	const float Hop = FMath::Clamp(FMath::Sqrt(ImpactMps) * 90.f, 150.f, 620.f) * FMath::Clamp(16.f / Hm, 0.25f, 1.f);
	K.LinVel = VehicleVelCmS * 0.40f + FVector(0.f, 0.f, Hop);
	K.GroundZ = FFuelTerrain::IsSinaiX(K.Pivot.X) ? FFuelTerrain::SinaiMeshHeightCm(K.Pivot.X, K.Pivot.Y) : FFuelTerrain::HeightCm(K.Pivot.X, K.Pivot.Y);

	// a burst of dust + bark at the impact point sells the break
	for (int32 I = 0; I < 4; ++I)
	{
		SpawnDustPuff(HitPosCm + FVector(FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(-40.f, 40.f), FMath::FRandRange(10.f, 90.f)),
			Dir * FMath::FRandRange(120.f, 380.f) + FVector(0.f, 0.f, FMath::FRandRange(120.f, 320.f)), FMath::FRandRange(0.7f, 1.3f), 40.f, FMath::FRandRange(210.f, 340.f));
	}
	UE_LOG(LogTemp, Display, TEXT("[P26QA] TreeUprooted idx=%d H=%.1fm need=%.1f impact=%.1f tiltRate=%.2f pos=(%.0f,%.0f)"), TreeIdx, Hm, NeedMps, ImpactMps, K.TiltRate, K.Pivot.X, K.Pivot.Y);
	return true;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateTreeKnocks
// 作用：每帧推进所有被撞断的树（重力 G=981cm/s²）。对每棵激活树：
//   1) ISM 或实例失效（cell 卸载）时直接取消激活；
//   2) 倾倒：TiltRate += (G/树高)×1.35×sin(Tilt)×Dt（越过平衡点后加速倒下），Tilt 积分并钳制在 [0, π/2]；
//   3) 树根：位置积分、重力、水平空气阻力 exp(-1.15Dt)，刷新地形高度；落到地面时钳位，向下速度 >160cm/s 则
//      反弹 28% 并衰减水平速度到 55%，同时在地面喷 3 团“根部重击尘”；否则竖直速度清零；
//   4) 树冠触地（Tilt≈π/2）：若 TiltRate>0.5 则反向 ×0.20 做一次阻尼反弹并定位到 π/2-0.015，沿倒向 55% 树高处喷 4 团
//      大尘烟；否则 TiltRate 清零；当树根已落地、水平速度 <45cm/s、|TiltRate|<0.22 时彻底躺稳（bSettled=true）；
//   5) 写回实例变换：旋转 = 倾倒四元数(轴,倾角) × 静息旋转，位置 = 树根 Pivot（绕树根倾倒），缩放保持静息缩放。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateTreeKnocks(float Dt)
{
	if (TreeKnocks.Num() == 0 || Dt <= 0.f) return;
	const float G = 981.f;
	for (FFuelTreeKnock& K : TreeKnocks)
	{
		if (!K.bActive && !K.bSettled) continue;
		if (K.bSettled) continue;
		if (!K.ISM || !K.ISM->IsValidInstance(K.InstanceIdx))
		{
			K.bActive = false; K.ISM = nullptr;
			continue;
		}
		// topple: a falling trunk starts slow and accelerates once it passes the balance point (sin of the tilt)
		// ── 倾倒动力学：倒下的树干先慢后快，过平衡点后按 sin(倾角) 加速 ──
		K.TiltRate += (G / FMath::Max(K.HeightCm, 300.f)) * 1.35f * FMath::Sin(K.Tilt) * Dt;
		K.Tilt += K.TiltRate * Dt;
		if (K.Tilt >= PI * 0.5f) { K.Tilt = PI * 0.5f; }
		else if (K.Tilt < 0.f) { K.Tilt = 0.f; if (K.TiltRate < 0.f) K.TiltRate = 0.f; }

		// trunk base: dragged, airborne (gravity), lands on the terrain
		// ── 树根平动：重力 + 水平拖行阻力，落地检测与反弹（冲击 >160cm/s 时反弹 28% 并扬尘）──
		K.Pivot += K.LinVel * Dt;
		K.LinVel.Z -= G * Dt;
		const float Drag = FMath::Exp(-1.15f * Dt);
		K.LinVel.X *= Drag; K.LinVel.Y *= Drag;
		const float X = K.Pivot.X, Y = K.Pivot.Y;
		K.GroundZ = FFuelTerrain::IsSinaiX(X) ? FFuelTerrain::SinaiMeshHeightCm(X, Y) : FFuelTerrain::HeightCm(X, Y);
		if (K.Pivot.Z <= K.GroundZ)
		{
			K.Pivot.Z = K.GroundZ;
			if (K.LinVel.Z < -160.f)
			{
				K.LinVel.Z *= -0.28f;
				K.LinVel.X *= 0.55f; K.LinVel.Y *= 0.55f;
				// base thump dust
				for (int32 I = 0; I < 3; ++I)
				{
					SpawnDustPuff(FVector(X + FMath::FRandRange(-70.f, 70.f), Y + FMath::FRandRange(-70.f, 70.f), K.GroundZ + 15.f),
						FVector(FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(80.f, 240.f)), FMath::FRandRange(0.6f, 1.1f), 40.f, FMath::FRandRange(180.f, 300.f));
				}
			}
			else if (K.LinVel.Z < 0.f)
			{
				K.LinVel.Z = 0.f;
			}
		}

		// crown hits the ground: one damped bounce, then everything goes still
		if (K.Tilt >= PI * 0.5f - 1e-4f)
		{
			const float BaseSpeed2D = FVector2D(K.LinVel.X, K.LinVel.Y).Size();
			// ── 树冠砸地：一次阻尼反弹（角速度反向 20%），并在沿倒向 55% 树高处扬起大团烟尘 ──
			if (K.TiltRate > 0.5f)
			{
				K.TiltRate = -K.TiltRate * 0.20f; // rebound (still nearly flat -> tiny lift, reads as impact)
				K.Tilt = PI * 0.5f - 0.015f;
				for (int32 I = 0; I < 4; ++I)
				{
					SpawnDustPuff(FVector(X + K.FallDir.X * K.HeightCm * 0.55f, Y + K.FallDir.Y * K.HeightCm * 0.55f, K.GroundZ + 40.f) + FVector(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(0.f, 60.f)),
						FVector(K.FallDir.X * FMath::FRandRange(120.f, 340.f), K.FallDir.Y * FMath::FRandRange(120.f, 340.f), FMath::FRandRange(90.f, 300.f)), FMath::FRandRange(0.8f, 1.4f), 50.f, FMath::FRandRange(240.f, 380.f));
				}
			}
			else
			{
				K.TiltRate = 0.f;
			}
			// ── 静止判定：树根落地、水平速度 <45cm/s、角速度 <0.22rad/s 后彻底躺平，残骸保留到 cell 卸载 ──
			const bool bBaseDown = K.Pivot.Z <= K.GroundZ + 1.f;
			if (bBaseDown && BaseSpeed2D < 45.f && FMath::Abs(K.TiltRate) < 0.22f)
			{
				K.Tilt = PI * 0.5f;
				K.TiltRate = 0.f;
				K.LinVel = FVector::ZeroVector;
				K.bActive = false;
				K.bSettled = true; // debris stays where it fell until the cell streams out
			}
		}

		// ── 写回实例：绕树根倾倒（旋转 = 倾倒 × 静息，位置 = 树根，缩放不变）──
		const FQuat Q = FQuat(K.TiltAxis, K.Tilt) * K.RestXf.GetRotation();
		K.ISM->UpdateInstanceTransform(K.InstanceIdx, FTransform(Q, K.Pivot, K.RestXf.GetScale3D()), true, true, true);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::FindNearestTreeCollider（P43 QA 用）
// 作用：在全部启用的碰撞体里找水平距离 FromCm 最近（≤ MaxDistCm）、仍关联着“未倒且未躺稳”树木记录的圆柱碰撞体，
//   返回 Colliders 下标（找不到返回 -1），并输出其圆心/半径/Z 范围，供自动巡游把玩家摆到树前方正对冲刺。
// ----------------------------------------------------------------------------
int32 AFuelWorld::FindNearestTreeCollider(const FVector& FromCm, float MaxDistCm, FVector& OutCenterCm, float& OutRadiusCm, float& OutZMinCm, float& OutZMaxCm) const
{
	int32 BestI = -1;
	float BestD2 = MaxDistCm * MaxDistCm;
	for (int32 CI = 0; CI < Colliders.Num(); ++CI)
	{
		const FFuelCollider& C = Colliders[CI];
		if (!C.bEnabled || C.TreeIdx < 0 || !TreeKnocks.IsValidIndex(C.TreeIdx)) continue;
		const FFuelTreeKnock& K = TreeKnocks[C.TreeIdx];
		if (!K.ISM || K.bActive || K.bSettled) continue;
		const float DX = C.Center.X - FromCm.X, DY = C.Center.Y - FromCm.Y;
		const float D2 = DX * DX + DY * DY;
		if (D2 >= BestD2) continue;
		BestD2 = D2; BestI = CI;
		OutCenterCm = C.Center; OutRadiusCm = C.HalfExt.X; OutZMinCm = C.ZMin; OutZMaxCm = C.ZMax;
	}
	return BestI;
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::GetTreeKnockStats（P43 QA 用）
// 作用：统计可撞断记录池：总数 / 仍直立（未倒、未躺稳且 ISM 有效）/ 正在倒（bActive）/ 已躺稳（bSettled）。
// ----------------------------------------------------------------------------
void AFuelWorld::GetTreeKnockStats(int32& OutTotal, int32& OutStanding, int32& OutActive, int32& OutSettled) const
{
	OutTotal = TreeKnocks.Num(); OutStanding = OutActive = OutSettled = 0;
	for (const FFuelTreeKnock& K : TreeKnocks)
	{
		if (K.bActive) ++OutActive;
		else if (K.bSettled) ++OutSettled;
		else if (K.ISM) ++OutStanding;
	}
}

// =================================================================================================
// Pebbles flicked sideways while the car corners
// =================================================================================================
// ----------------------------------------------------------------------------
// 函数：AFuelWorld::FlingCrushableRock
// 作用：把一颗可碾压的碎石/砾石实例从静息姿态弹出为抛体：复用空闲记录或追加（上限 128 条），几何中心 = 静息位置 + 半高，
//   记录初速度、翻滚轴（退化时取右向量）、角速度、半径、半高与当前地形高度，重置年龄与反弹次数；
//   节流打印 [P26QA] RockFling 日志（前 2 次及每 50 次一次）。由 ResolveCrushables 在转弯侧滑时调用。
// ----------------------------------------------------------------------------
void AFuelWorld::FlingCrushableRock(UInstancedStaticMeshComponent* ISM, int32 InstanceIdx, const FTransform& RestXf, float RadiusCm, float HalfHeightCm, const FVector& Vel, const FVector& AngAxis, float AngSpeed)
{
	if (!ISM || FlyingRocks.Num() >= 128) return;
	FFuelFlyingRock* R = nullptr;
	for (FFuelFlyingRock& F : FlyingRocks) { if (!F.bActive) { R = &F; break; } }
	if (!R) R = &FlyingRocks.AddDefaulted_GetRef();
	R->ISM = ISM;
	R->InstanceIdx = InstanceIdx;
	R->RestXf = RestXf;
	R->CenterCm = RestXf.GetLocation() + FVector(0.f, 0.f, HalfHeightCm);
	R->Vel = Vel;
	R->AngAxis = AngAxis.IsNearlyZero() ? FVector::RightVector : AngAxis.GetSafeNormal();
	R->AngSpeed = AngSpeed;
	R->Spin = FQuat::Identity;
	R->RadiusCm = RadiusCm;
	R->HalfHeightCm = HalfHeightCm;
	R->GroundZ = FFuelTerrain::IsSinaiX(R->CenterCm.X) ? FFuelTerrain::SinaiMeshHeightCm(R->CenterCm.X, R->CenterCm.Y) : FFuelTerrain::HeightCm(R->CenterCm.X, R->CenterCm.Y);
	R->Age = 0.f;
	R->Bounces = 0;
	R->bActive = true;
	{
		static int32 FlingsSeen = 0;
		++FlingsSeen;
		if (FlingsSeen <= 2 || (FlingsSeen % 50) == 0) UE_LOG(LogTemp, Display, TEXT("[P26QA] RockFling n=%d R=%.0f vel=(%.0f,%.0f,%.0f)"), FlingsSeen, RadiusCm, Vel.X, Vel.Y, Vel.Z);
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelWorld::UpdateFlyingRocks
// 作用：每帧推进被踢飞的碎石：ISM/实例失效则回收；年龄累加、重力 981cm/s²、位置积分、四元数自转累积（轴×角速度×Dt）；
//   触地高度 = 地形高度 + 0.85×半高：触地且向下运动时钳位高度，若尚未反弹且入射速度 >240cm/s 则竖直反弹 34%、
//   水平速度与角速度 ×0.55（最多一次），否则停住（速度与自转清零）；网格轴心位于实例底部，因此枢轴 = 几何中心
//   - 旋转后 (0,0,半高)，再乘静息旋转与缩放写回实例；存活超过 5 秒，或静止超过 0.5 秒后回收。
// ----------------------------------------------------------------------------
void AFuelWorld::UpdateFlyingRocks(float Dt)
{
	if (FlyingRocks.Num() == 0 || Dt <= 0.f) return;
	const float G = 981.f;
	for (FFuelFlyingRock& R : FlyingRocks)
	{
		if (!R.bActive) continue;
		if (!R.ISM || !R.ISM->IsValidInstance(R.InstanceIdx)) { R.bActive = false; R.ISM = nullptr; continue; }
		R.Age += Dt;
		// ── 重力、位置积分与自转累积 ──
		R.Vel.Z -= G * Dt;
		R.CenterCm += R.Vel * Dt;
		R.Spin = (FQuat(R.AngAxis, R.AngSpeed * Dt) * R.Spin).GetNormalized();
		const float GZ = (FFuelTerrain::IsSinaiX(R.CenterCm.X) ? FFuelTerrain::SinaiMeshHeightCm(R.CenterCm.X, R.CenterCm.Y) : FFuelTerrain::HeightCm(R.CenterCm.X, R.CenterCm.Y)) + R.HalfHeightCm * 0.85f;
		if (R.CenterCm.Z <= GZ && R.Vel.Z < 0.f)
		{
			R.CenterCm.Z = GZ;
			// ── 触地：最多一次反弹（入射 >240cm/s 时竖直反弹 34%，水平与自转 ×0.55），否则停住 ──
			if (R.Bounces < 1 && R.Vel.Z < -240.f)
			{
				R.Vel.Z *= -0.34f; R.Vel.X *= 0.55f; R.Vel.Y *= 0.55f; R.AngSpeed *= 0.55f;
				++R.Bounces;
			}
			else
			{
				R.Vel = FVector::ZeroVector;
				R.AngSpeed = 0.f;
				R.GroundZ = GZ;
			}
		}
		const FQuat Q = R.Spin * R.RestXf.GetRotation();
		// mesh pivot sits at the instance's base: the pivot trails the geometric centre by half the height along rotated up
		// ── 网格轴心在实例底部：枢轴 = 几何中心 - 旋转后的 (0,0,半高) ──
		const FVector PivotPos = R.CenterCm - Q.RotateVector(FVector(0.f, 0.f, R.HalfHeightCm));
		R.ISM->UpdateInstanceTransform(R.InstanceIdx, FTransform(Q, PivotPos, R.RestXf.GetScale3D()), true, true, true);
		// ── 回收：存活超 5 秒，或静止超过 0.5 秒 ──
		if (R.Age > 5.f || (R.Vel.IsNearlyZero() && R.AngSpeed < 0.05f && R.Age > 0.5f)) R.bActive = false;
	}
}