// ============================================================================
// 文件：FuelCollision2D.h
// 所属模块：物理/碰撞（P75 车辆轮廓低多边形碰撞）
// 文件职责：
//   - 提供 2D 凸多边形碰撞工具（引擎无关、头文件内联，零堆分配使用 TInlineAllocator）：
//       * FPoly                    : 最多 16 顶点的凸多边形（世界 cm，XY 平面）
//       * MakeBoxPoly              : 由中心 / 半长 / 半宽 / 偏航角构造 OBB 的 4 顶点凸多边形
//       * ConvexOverlap            : 凸多边形 vs 凸多边形 SAT（分离轴）求最小穿透轴、穿透深度与接触点
//       * PolyVsCircle             : 凸多边形 vs 圆的最近点检测（圆心在内部时走最近边推出）
//   - 被 AFuelWorld::ResolveVehicleCollisions（车 vs 场景碰撞体）与 AFuelGameMode::UpdateRace（车 vs 车）共用。
//   - 约定：输入多边形为逆时针（CCW，与 BuildCollisionHull 输出的凸包一致），法向 N 为“把 A 推离 B”的方向。
// ============================================================================
#pragma once

#include "CoreMinimal.h"

namespace FuelCollision2D
{
	using FPoly = TArray<FVector2D, TInlineAllocator<16>>;

	// 构造 OBB 的 4 顶点凸多边形（CCW）。与碰撞体本地→世界约定一致：X_w = LX*c - LY*s, Y_w = LX*s + LY*c
	inline void MakeBoxPoly(const FVector2D& Center, float HalfX, float HalfY, float YawRad, FPoly& Out)
	{
		Out.Reset();
		const float c = FMath::Cos(YawRad);
		const float s = FMath::Sin(YawRad);
		const FVector2D Ex(c, s);
		const FVector2D Ey(-s, c);
		Out.Add(Center + Ex * HalfX + Ey * HalfY);
		Out.Add(Center - Ex * HalfX + Ey * HalfY);
		Out.Add(Center - Ex * HalfX - Ey * HalfY);
		Out.Add(Center + Ex * HalfX - Ey * HalfY);
	}

	// 凸多边形 A vs B 的 SAT 检测：返回是否相交，输出“把 A 推离 B”的单位法向、穿透深度（cm）与接触点（cm）
	inline bool ConvexOverlap(const FPoly& A, const FPoly& B, FVector2D& OutNormal, float& OutPen, FVector2D& OutContact)
	{
		const int32 NA = A.Num();
		const int32 NB = B.Num();
		if (NA < 3 || NB < 3) return false;
		FVector2D CA(0.f, 0.f), CB(0.f, 0.f);
		for (int32 I = 0; I < NA; ++I) CA += A[I];
		for (int32 I = 0; I < NB; ++I) CB += B[I];
		CA /= (float)NA;
		CB /= (float)NB;
		float BestOverlap = TNumericLimits<float>::Max();
		FVector2D BestAxis(1.f, 0.f);
		auto TestAxes = [&](const FPoly& Poly) -> bool
		{
			const int32 N = Poly.Num();
			for (int32 I = 0; I < N; ++I)
			{
				const FVector2D E = Poly[(I + 1) % N] - Poly[I];
				FVector2D Axis(-E.Y, E.X);
				const float L = Axis.Size();
				if (L < 1e-4f) continue;
				Axis /= L;
				float MinA = TNumericLimits<float>::Max(), MaxA = -TNumericLimits<float>::Max();
				float MinB = TNumericLimits<float>::Max(), MaxB = -TNumericLimits<float>::Max();
				for (int32 K = 0; K < NA; ++K)
				{
					const float D = FVector2D::DotProduct(A[K], Axis);
					MinA = FMath::Min(MinA, D); MaxA = FMath::Max(MaxA, D);
				}
				for (int32 K = 0; K < NB; ++K)
				{
					const float D = FVector2D::DotProduct(B[K], Axis);
					MinB = FMath::Min(MinB, D); MaxB = FMath::Max(MaxB, D);
				}
				const float Overlap = FMath::Min(MaxA, MaxB) - FMath::Max(MinA, MinB);
				if (Overlap <= 0.f) return false;
				if (Overlap < BestOverlap)
				{
					BestOverlap = Overlap;
					// 法向取向：沿该轴从 B 指向 A（移动 A 沿 +N 分离）
					BestAxis = (FVector2D::DotProduct(CA - CB, Axis) >= 0.f) ? Axis : -Axis;
				}
			}
			return true;
		};
		if (!TestAxes(A)) return false;
		if (!TestAxes(B)) return false;
		OutNormal = BestAxis;
		OutPen = BestOverlap;
		auto Support = [](const FPoly& P, const FVector2D& Dir) -> FVector2D
		{
			float Best = -TNumericLimits<float>::Max();
			FVector2D BP = P[0];
			for (int32 I = 0; I < P.Num(); ++I)
			{
				const float D = FVector2D::DotProduct(P[I], Dir);
				if (D > Best) { Best = D; BP = P[I]; }
			}
			return BP;
		};
		OutContact = (Support(A, BestAxis) + Support(B, -BestAxis)) * 0.5f;
		return true;
	}

	// 凸多边形（CCW）vs 圆：返回是否相交，输出“把多边形推离圆”的单位法向、穿透深度（cm）与接触点（cm）
	inline bool PolyVsCircle(const FPoly& Poly, const FVector2D& C, float R, FVector2D& OutNormal, float& OutPen, FVector2D& OutContact)
	{
		const int32 N = Poly.Num();
		if (N < 3) return false;
		bool bInside = true;
		float BestD2 = TNumericLimits<float>::Max();
		FVector2D BestQ(0.f, 0.f);
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D P0 = Poly[I];
			const FVector2D E = Poly[(I + 1) % N] - P0;
			const float L2 = FMath::Max(1e-4f, E.SizeSquared());
			const float T = FMath::Clamp(FVector2D::DotProduct(C - P0, E) / L2, 0.f, 1.f);
			const FVector2D Q = P0 + E * T;
			const float D2 = FVector2D::DistSquared(C, Q);
			if (D2 < BestD2) { BestD2 = D2; BestQ = Q; }
			// CCW 多边形内侧 = 每条有向边左侧（cross >= 0）
			if (E.X * (C.Y - P0.Y) - E.Y * (C.X - P0.X) < 0.f) bInside = false;
		}
		const float D = FMath::Sqrt(BestD2);
		const FVector2D Dir = D > 1e-3f ? (BestQ - C) / D : FVector2D(1.f, 0.f);
		if (bInside)
		{
			OutNormal = Dir;
			OutPen = R + D;
			OutContact = BestQ;
			return true;
		}
		if (D >= R) return false;
		OutNormal = Dir;
		OutPen = R - D;
		OutContact = BestQ;
		return true;
	}
}
