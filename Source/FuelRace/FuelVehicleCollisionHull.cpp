// ============================================================================
// 文件：FuelVehicleCollisionHull.cpp
// 所属模块：车辆 / 物理（P75 车辆轮廓低多边形碰撞体构建）
// 文件职责：
//   - AFuelVehicle::BuildCollisionHull()：
//       1) 读取当前车身网格（Spec.BodyAsset / BodyMesh 的 LOD0 PositionVertexBuffer）全部顶点；
//       2) 过滤明显离群点（超出 前后轴 ± 最大悬长 / 半轮距 + 余量）后投影到本地 XY 平面；
//       3) Andrew monotone chain 求二维凸包（CCW），再迭代删去面积贡献最小的顶点简化到 ≤ 12 个顶点的低多边形轮廓；
//       4) 相同网格路径的结果缓存到静态表（3 种车型各只算一次；网格缺失/无 CPU 顶点数据时回退到包围盒切角八边形）；
//       5) 写日志 [FR-HULL] vehicle / verts / hull / bounds，供 QA 核对碰撞体与真实轮廓一致。
//   - AFuelVehicle::GetCollisionHullWorld2D()：把本地凸包按底盘位置/朝向变换到世界 XY（cm），供场景碰撞与车车碰撞使用。
//   - AFuelVehicle::GetCollisionHullRadiusCm()：本地凸包相对质心的最大半径（cm），用于碰撞粗筛。
// ============================================================================

#include "FuelVehicle.h"
#include "FuelCollision2D.h"
#include "Components/StaticMeshComponent.h"
#include "Algo/Reverse.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Logging/LogMacros.h"

namespace FuelVehicleHullLocal
{
	inline float Cross2D(const FVector2D& O, const FVector2D& A, const FVector2D& B)
	{
		return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X);
	}

	// 二维凸包（Andrew monotone chain）：输出逆时针（CCW）、无共线冗余点；输入会按 X/Y 排序
	void BuildConvexHullCCW(TArray<FVector2D>& Pts, TArray<FVector2D>& Out)
	{
		Out.Reset();
		if (Pts.Num() < 3) return;
		Pts.Sort([](const FVector2D& A, const FVector2D& B)
		{
			return A.X != B.X ? A.X < B.X : A.Y < B.Y;
		});
		// 去重（0.5cm 内视为同一点，避免共线零边）
		TArray<FVector2D> Q;
		Q.Reserve(Pts.Num());
		for (const FVector2D& P : Pts)
		{
			if (Q.Num() == 0 || FVector2D::DistSquared(Q.Last(), P) > 0.25f) Q.Add(P);
		}
		if (Q.Num() < 3) return;
		TArray<FVector2D> H;
		H.Reserve(Q.Num() * 2);
		for (int32 I = 0; I < Q.Num(); ++I)
		{
			while (H.Num() >= 2 && Cross2D(H[H.Num() - 2], H[H.Num() - 1], Q[I]) <= 0.f) H.Pop();
			H.Add(Q[I]);
		}
		const int32 Lower = H.Num() + 1;
		for (int32 I = Q.Num() - 2; I >= 0; --I)
		{
			while (H.Num() >= Lower && Cross2D(H[H.Num() - 2], H[H.Num() - 1], Q[I]) <= 0.f) H.Pop();
			H.Add(Q[I]);
		}
		if (H.Num() > 1) H.Pop(); // 去掉重复的起点
		// 统一为 CCW：鞋带面积为负则反转
		float Area2 = 0.f;
		for (int32 I = 0; I < H.Num(); ++I)
		{
			const FVector2D& A = H[I];
			const FVector2D& B = H[(I + 1) % H.Num()];
			Area2 += A.X * B.Y - B.X * A.Y;
		}
		if (Area2 < 0.f) Algo::Reverse(H);
		Out = MoveTemp(H);
	}

	// 把凸包简化到 ≤ MaxVerts：每轮删掉“删了对轮廓面积影响最小”的顶点（凸包删点仍为凸包且保持 CCW）
	void SimplifyConvex2D(TArray<FVector2D>& Hull, int32 MaxVerts)
	{
		while (Hull.Num() > MaxVerts && Hull.Num() > 4)
		{
			int32 BestIdx = -1;
			float BestArea = TNumericLimits<float>::Max();
			const int32 N = Hull.Num();
			for (int32 I = 0; I < N; ++I)
			{
				const FVector2D& P = Hull[(I + N - 1) % N];
				const FVector2D& C = Hull[I];
				const FVector2D& Q = Hull[(I + 1) % N];
				const float Tri = FMath::Abs(Cross2D(P, C, Q)) * 0.5f;
				if (Tri < BestArea) { BestArea = Tri; BestIdx = I; }
			}
			if (BestIdx < 0) break;
			Hull.RemoveAt(BestIdx);
		}
	}

	// 回退：由包围盒构造切角八边形（CCW）
	void MakeChamferOctagon(float HalfX, float HalfY, TArray<FVector2D>& Out)
	{
		Out.Reset();
		const float Cx = FMath::Min(HalfX, HalfY) * 0.38f;
		const float X = FMath::Max(40.f, HalfX), Y = FMath::Max(30.f, HalfY);
		Out.Add(FVector2D(-X + Cx, -Y));
		Out.Add(FVector2D(X - Cx, -Y));
		Out.Add(FVector2D(X, -Y + Cx));
		Out.Add(FVector2D(X, Y - Cx));
		Out.Add(FVector2D(X - Cx, Y));
		Out.Add(FVector2D(-X + Cx, Y));
		Out.Add(FVector2D(-X, Y - Cx));
		Out.Add(FVector2D(-X, -Y + Cx));
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::BuildCollisionHull
// 作用：在 ApplyAppearance 设定车身网格后调用一次（同网格缓存），按真实车身网格轮廓生成低多边形碰撞凸包。
// ----------------------------------------------------------------------------
void AFuelVehicle::BuildCollisionHull()
{
	using namespace FuelVehicleHullLocal;
	CollisionHullLocalCm.Reset();
	const FVehicleSpec& Spec = GetSpec();
	UStaticMesh* SM = BodyMesh ? BodyMesh->GetStaticMesh() : nullptr;
	const bool bFallbackMesh = !SM || SM->GetPathName().Contains(TEXT("/Engine/"));
	const FString CacheKey = SM ? SM->GetPathName() + FString::Printf(TEXT("|%.0f_%.0f_%.0f"), Spec.FrontAxle * 100.f, Spec.RearAxle * 100.f, Spec.TrackHalf * 100.f) : FString(TEXT("fallback"));
	static TMap<FString, TArray<FVector2D>> GHullCache;
	static TMap<FString, TArray<FVector>> GProbeCache;
	const FString ProbeKey = CacheKey + TEXT("|bottomprobeP95");
	if (const TArray<FVector>* CachedProbes = GProbeCache.Find(ProbeKey))
	{
		TerrainProbeLocalCm = *CachedProbes;
	}
	else
	{
		// ── P84：把真实车身网格底部按栅格化，取每个 XY 栅格里的最低顶点作为地形探针（含侧裙/保险杠/轮拱底）──
		// ── P95：9×5（格宽 45×54cm）太粗——格子里“最低顶点”常是内侧底板，外侧侧裙/轮拱下沿在同格被吞掉，
		//    陡坡上（>20°）地形在格子内抬高几厘米就会切进可见车身。加密到 15×9（格宽 ~27×30cm），并把
		//    可见的模块化零件（PartMeshes：前杠/侧踏板/轮眉/备胎架等）一并并进同一张最低面栅格。──
		const int32 NX = 15, NY = 9;
		const float X0 = Spec.RearAxle * 100.f - 105.f, X1 = Spec.FrontAxle * 100.f + 105.f;
		const float Y1 = Spec.TrackHalf * 100.f + 42.f;
		TArray<float> BestZ; BestZ.Init(1e9f, NX * NY);
		TArray<FVector> BestP; BestP.Init(FVector::ZeroVector, NX * NY);
		auto GatherProbes = [&](UStaticMeshComponent* Comp)
		{
			if (!Comp) return;
			UStaticMesh* MSM = Comp->GetStaticMesh();
			const FStaticMeshRenderData* MRD = (MSM && !MSM->GetPathName().Contains(TEXT("/Engine/"))) ? MSM->GetRenderData() : nullptr;
			const FPositionVertexBuffer* MPB = (MRD && MRD->LODResources.Num() > 0) ? &MRD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
			if (!MPB || !MPB->GetVertexData()) return;
			// ── P85：探针改存 BodyRoot 本地坐标（网格原点=轮心平面）；物理步进时再叠加当前 BodyRoot 视觉高度，
			//    这样车身静态压缩补偿/动态防穿抬升后探针会跟着真实车身移动，不再用旧的固定 -43cm 偏移误判穿地。──
			const FTransform ToLocal = Comp->GetRelativeTransform();
			const uint32 MNV = MPB->GetNumVertices();
			for (uint32 I = 0; I < MNV; ++I)
			{
				const FVector3f V = MPB->VertexPosition(I);
				const FVector L = ToLocal.TransformPosition(FVector(V));
				if (L.X < X0 || L.X > X1 || FMath::Abs(L.Y) > Y1) continue;
				if (L.Z < -180.0 || L.Z > 60.0) continue; // 只看底盘/车身下沿，忽略车顶与离群点
				const int32 IX = FMath::Clamp(FMath::FloorToInt((L.X - X0) / FMath::Max(1.f, X1 - X0) * NX), 0, NX - 1);
				const int32 IY = FMath::Clamp(FMath::FloorToInt((L.Y + Y1) / FMath::Max(1.f, 2.f * Y1) * NY), 0, NY - 1);
				const int32 Idx = IX * NY + IY;
				if (L.Z < BestZ[Idx]) { BestZ[Idx] = L.Z; BestP[Idx] = L; }
			}
		};
		GatherProbes(BodyMesh);
		// P95：合并车身是仅投影代理（主通道关闭），真正可见的是 PartMeshes；把零件也并入探针栅格，保证探针 = 可见外壳的最低面
		for (UStaticMeshComponent* PC : PartMeshes) GatherProbes(PC);
		{
			bool bAnyProbe = false;
			for (float BZ : BestZ) { if (BZ < 1e8f) { bAnyProbe = true; break; } }
			if (!bAnyProbe && PartMeshes.Num() > 0)
			{
				for (UStaticMeshComponent* PC : PartMeshes) GatherProbes(PC);
			}
		}
		for (int32 I = 0; I < BestZ.Num(); ++I)
		{
			if (BestZ[I] < 1e8f)
			{
				FVector P = BestP[I];
				P.Z += 1.0; // 1cm 安全余量，避免贴面闪烁/穿入
				TerrainProbeLocalCm.Add(P);
			}
		}
		if (TerrainProbeLocalCm.Num() == 0)
		{
			// 兜底：网格顶点不可用时沿底盘外廓生成密集探针（BodyRoot 本地 cm：轮心平面为 0，轮底 -WheelRadius）
			const float Z = -Spec.WheelRadius * 100.f - 2.f;
			for (int32 I = 0; I <= 6; ++I)
			{
				const float X = FMath::Lerp(X0 + 20.f, X1 - 20.f, I / 6.f);
				TerrainProbeLocalCm.Add(FVector(X, -Y1 * 0.80f, Z));
				TerrainProbeLocalCm.Add(FVector(X, 0.f, Z));
				TerrainProbeLocalCm.Add(FVector(X, Y1 * 0.80f, Z));
			}
		}
		GProbeCache.Add(ProbeKey, TerrainProbeLocalCm);
	}
	// ── P85：静态离地补偿——按最低探针（BodyRoot 本地 cm，已含 +1cm 余量）保证静止时车身探针距地 4cm：
	//    Dune 轮半径 46 + 探针 -40.8 = 5.2cm → 0；Ridge 50 - 49.4 = 0.6cm → 抬 3.4cm（修复其底盘网格低于轮底导致贴地钳制顶车/轮胎卸荷）；
	//    Viper 44 - 29 = 15cm → 0。只在行驶姿态生效，展厅仍按建模原始对齐。──
	{
		float MinProbeZ = 1e9f;
		for (const FVector& P : TerrainProbeLocalCm) MinProbeZ = FMath::Min(MinProbeZ, (float)P.Z);
		TerrainProbeStaticLiftCm = (MinProbeZ < 1e8f) ? FMath::Clamp(4.0f - (Spec.WheelRadius * 100.f + MinProbeZ), 0.f, 12.f) : 0.f;
	}
	if (const TArray<FVector2D>* Cached = GHullCache.Find(CacheKey))
	{
		CollisionHullLocalCm = *Cached;
		float R2 = 0.f;
		for (const FVector2D& P : CollisionHullLocalCm) R2 = FMath::Max(R2, (float)P.SizeSquared());
		CollisionHullRadiusCm = FMath::Sqrt(R2);
		return;
	}

	// 合理的车身范围（cm）：前后轴外扩 115cm、半轮距外扩 45cm（覆盖后视镜/宽体轮眉）；超出者视为装饰/离群顶点剔除
	const float XMin = Spec.RearAxle * 100.f - 115.f;
	const float XMax = Spec.FrontAxle * 100.f + 115.f;
	const float YMax = Spec.TrackHalf * 100.f + 45.f;
	int32 UsedVerts = 0;
	FVector2D MinP(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
	FVector2D MaxP(-TNumericLimits<float>::Max(), -TNumericLimits<float>::Max());

	if (!bFallbackMesh)
	{
		const FStaticMeshRenderData* RD = SM->GetRenderData();
		const FPositionVertexBuffer* PB = (RD && RD->LODResources.Num() > 0) ? &RD->LODResources[0].VertexBuffers.PositionVertexBuffer : nullptr;
		// Cooked Shipping 构建默认剥离 CPU 顶点数据（NumVertices>0 但 Data=null）：此时回退到包围盒切角轮廓
		if (PB && PB->GetVertexData())
		{
			const uint32 NV = PB->GetNumVertices();
			TArray<FVector2D> Pts;
			Pts.Reserve(NV);
			for (uint32 I = 0; I < NV; ++I)
			{
				const FVector3f V = PB->VertexPosition(I);
				if (V.X < XMin || V.X > XMax || FMath::Abs(V.Y) > YMax) continue;
				Pts.Emplace(V.X, V.Y);
				MinP.X = FMath::Min(MinP.X, V.X); MinP.Y = FMath::Min(MinP.Y, V.Y);
				MaxP.X = FMath::Max(MaxP.X, V.X); MaxP.Y = FMath::Max(MaxP.Y, V.Y);
			}
			UsedVerts = Pts.Num();
			BuildConvexHullCCW(Pts, CollisionHullLocalCm);
			// P100 item 2: simpler collision polygon (<= 8 vertices) — fewer SAT edges / circle tests, still hugs the shell.
			SimplifyConvex2D(CollisionHullLocalCm, 8);
		}
	}

	// 回退/兜底：包围盒切角八边形（优先用网格包围盒，否则按轴距/轮距推算）
	if (CollisionHullLocalCm.Num() < 3)
	{
		float HX = (XMax - XMin) * 0.5f;
		float HY = YMax * 0.92f;
		if (SM)
		{
			const FBoxSphereBounds LB = SM->GetBounds();
			HX = FMath::Clamp(LB.BoxExtent.X, 150.f, 320.f);
			HY = FMath::Clamp(LB.BoxExtent.Y, 70.f, 140.f);
		}
		MakeChamferOctagon(HX, HY, CollisionHullLocalCm);
		UE_LOG(LogTemp, Warning, TEXT("[FR-HULL] %s: mesh vertex buffer unavailable (verts=%d), fallback octagon half=%.0fx%.0f hull=%d"),
			*Spec.Name, UsedVerts, HX, HY, CollisionHullLocalCm.Num());
	}

	GHullCache.Add(CacheKey, CollisionHullLocalCm);
	// P79：同步缓存凸包半径，供车车碰撞粗筛 O(1) 读取
	{
		float R2 = 0.f;
		for (const FVector2D& P : CollisionHullLocalCm) R2 = FMath::Max(R2, (float)P.SizeSquared());
		CollisionHullRadiusCm = FMath::Sqrt(R2);
	}
	// 轮廓范围日志（本地 cm）：核对碰撞体是否贴合真实车身
	FVector2D HMin(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
	FVector2D HMax(-TNumericLimits<float>::Max(), -TNumericLimits<float>::Max());
	for (const FVector2D& P : CollisionHullLocalCm)
	{
		HMin.X = FMath::Min(HMin.X, P.X); HMin.Y = FMath::Min(HMin.Y, P.Y);
		HMax.X = FMath::Max(HMax.X, P.X); HMax.Y = FMath::Max(HMax.Y, P.Y);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-HULL] %s: mesh=%s verts=%d hull=%d X=[%.0f,%.0f] Y=[%.0f,%.0f] R=%.0fcm"),
		*Spec.Name, SM ? *SM->GetName() : TEXT("none"), UsedVerts, CollisionHullLocalCm.Num(),
		HMin.X, HMax.X, HMin.Y, HMax.Y, GetCollisionHullRadiusCm());
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::GetCollisionHullWorld2D
// 作用：本地凸包 → 世界 XY 多边形（cm，CCW）。Fwd 为水平前向，Right = Up × Fwd（本地 +Y 方向）。
// ----------------------------------------------------------------------------
void AFuelVehicle::GetCollisionHullWorld2D(const FVector& PosCm, const FQuat& InRotQ, FuelCollision2D::FPoly& Out) const
{
	Out.Reset();
	if (CollisionHullLocalCm.Num() < 3) return;
	FVector Fwd = InRotQ.GetForwardVector();
	Fwd.Z = 0.f;
	if (!Fwd.Normalize()) Fwd = FVector::ForwardVector;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
	for (const FVector2D& L : CollisionHullLocalCm)
	{
		Out.Add(FVector2D(PosCm.X + Fwd.X * L.X + Right.X * L.Y, PosCm.Y + Fwd.Y * L.X + Right.Y * L.Y));
	}
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::GetCollisionHullRadiusCm
// 作用：本地凸包相对质心的最大距离（cm），用于车辆碰撞粗筛（P79：直接返回 BuildCollisionHull 缓存值）。
// ----------------------------------------------------------------------------
float AFuelVehicle::GetCollisionHullRadiusCm() const
{
	if (CollisionHullRadiusCm > 0.f) return CollisionHullRadiusCm;
	// 兼容路径：若尚未走 BuildCollisionHull（例如测试/外部直接注入凸包），按需计算一次并缓存（需要 mutable 或 const_cast）
	float R2 = 0.f;
	for (const FVector2D& P : CollisionHullLocalCm) R2 = FMath::Max(R2, (float)P.SizeSquared());
	CollisionHullRadiusCm = FMath::Sqrt(R2);
	return CollisionHullRadiusCm;
}

// ----------------------------------------------------------------------------
// 函数：AFuelVehicle::QaLogMeshPenetration
// 作用：P95 车体陷入地面专项诊断——不依赖物理探针，直接把当前“可见的”车身网格 / 模块化零件 / 四个车轮的 LOD0 顶点
//   变换到世界坐标，与渲染同一高度函数的 FFuelTerrain::HeightCm(X,Y) 比较：顶点高度低于地面即记为穿地（pen>0）；
//   输出最深顶点（所在组件/本地坐标）、穿地 >1cm/>3cm 的顶点数、车身/零件/车轮各自最深穿地，以及四轮底部离地间隙
//   （负值=轮胎陷进地面）、悬挂长度、接地状态和车下坡度，用于区分“探针漏检 / 轮胎陷地 / 悬挂姿态 / 地形不一致”。
//   仅由 QA 模式调用；正常游玩不执行，不影响任何逻辑。
// ----------------------------------------------------------------------------
void AFuelVehicle::QaLogMeshPenetration(const FString& Tag) const
{
	float WorstPen = -1e9f;
	float WorstBodyPen = -1e9f;
	float WorstPartPen = -1e9f;
	float WorstWheelPen = -1e9f;
	FString WorstComp = TEXT("-");
	FVector WorstLocal = FVector::ZeroVector;
	int32 Verts = 0, Below1 = 0, Below3 = 0;

	auto EvalComp = [&](const UStaticMeshComponent* Comp, const FString& Label, float& GroupWorst)
	{
		if (!Comp || !Comp->IsVisible()) return;
		const UStaticMesh* SM = Comp->GetStaticMesh();
		if (!SM) return;
		const FStaticMeshRenderData* RD = SM->GetRenderData();
		if (!RD || !RD->LODResources.IsValidIndex(0)) return;
		const FPositionVertexBuffer& PB = RD->LODResources[0].VertexBuffers.PositionVertexBuffer;
		if (!PB.GetVertexData() || PB.GetNumVertices() == 0) return;
		const FTransform Xf = Comp->GetComponentTransform();
		const uint32 NV = PB.GetNumVertices();
		for (uint32 I = 0; I < NV; ++I)
		{
			const FVector L(PB.VertexPosition(I));
			const FVector W = Xf.TransformPosition(L);
			const float Pen = FFuelTerrain::HeightCm(W.X, W.Y) - W.Z; // >0 = 在地面以下
			++Verts;
			if (Pen > 1.f) ++Below1;
			if (Pen > 3.f) ++Below3;
			GroupWorst = FMath::Max(GroupWorst, Pen);
			if (Pen > WorstPen)
			{
				WorstPen = Pen;
				WorstComp = Label;
				WorstLocal = L;
			}
		}
	};

	EvalComp(BodyMesh, TEXT("Body"), WorstBodyPen);
	for (int32 I = 0; I < PartMeshes.Num(); ++I)
	{
		EvalComp(PartMeshes[I], FString::Printf(TEXT("Part%d"), I), WorstPartPen);
	}
	for (int32 I = 0; I < WheelMeshes.Num() && I < 4; ++I)
	{
		EvalComp(WheelMeshes[I], FString::Printf(TEXT("Wheel%d"), I), WorstWheelPen);
	}

	const FVector PX(PosM.X * 100.f, PosM.Y * 100.f, 0.f);
	const FVector GN = FFuelTerrain::NormalAt(PX.X, PX.Y);
	const float SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(GN.Z, -1.f, 1.f)));
	float WheelClr[4] = { 0.f, 0.f, 0.f, 0.f };
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector WCm = GetWheelWorldLocation(I);
		const float GZ = FFuelTerrain::HeightCm(WCm.X, WCm.Y);
		WheelClr[I] = (WCm.Z - GetSpec().WheelRadius * 100.f) - GZ;
	}
	UE_LOG(LogTemp, Display,
		TEXT("[FR-GROUNDQA] %s pos=(%.0f,%.0f,%.0f) yaw=%.0f pitch=%.1f roll=%.1f slope=%.1f gnd=%d susp=[%.2f,%.2f,%.2f,%.2f] contact=%d%d%d%d QaBodyPen=%.2f QaProbeMax=%.2f steps=%d probes=%d | mesh verts=%d below1=%d below3=%d worst=%.2fcm@%s(%.0f,%.0f,%.0f) body=%.2f part=%.2f wheel=%.2f | wheelClr=[%.1f,%.1f,%.1f,%.1f]cm bodyRootZ=%.1fcm"),
		*Tag, PosM.X * 100.f, PosM.Y * 100.f, PosM.Z * 100.f,
		RotQ.Rotator().Yaw, RotQ.Rotator().Pitch, RotQ.Rotator().Roll, SlopeDeg,
		NumGrounded, WheelSusp[0], WheelSusp[1], WheelSusp[2], WheelSusp[3],
		bWheelContact[0] ? 1 : 0, bWheelContact[1] ? 1 : 0, bWheelContact[2] ? 1 : 0, bWheelContact[3] ? 1 : 0,
		QaMaxBodyPenCm, QaProbeMaxPenCm, QaProbeSteps, TerrainProbeLocalCm.Num(),
		Verts, Below1, Below3, WorstPen, *WorstComp, WorstLocal.X, WorstLocal.Y, WorstLocal.Z,
		WorstBodyPen, WorstPartPen, WorstWheelPen,
		WheelClr[0], WheelClr[1], WheelClr[2], WheelClr[3], ComputeBodyRootZCm());
}