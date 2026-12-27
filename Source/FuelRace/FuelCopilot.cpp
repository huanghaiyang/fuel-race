// ============================================================================
// 文件：FuelCopilot.cpp
// 所属模块：领航系统（Co-driver / Pace Notes，P44）
// 文件职责：
//   实现 FuelCopilot.h 中的路书构建与查询算法（纯数据计算，无渲染依赖）：
//   - BuildRoute（P44b 加密版）：路线每 2m 重采样 → 带符号曲率（±6m 平滑）→ 同号连续段聚成弯道
//     （半径 ≤1200m、转角 ≥7° 即记）→ 计算转角/最小半径/强度/长短/收紧放开修饰 → 弯间 ≥110m 的直道间隔
//     按 ≤400m 等分补成“直道”分段项 → 写入 Notes；环道从曲率最小点旋转起点；全程约 170+ 条路书、间隔 ≤410m；
//   - GetRoute：按赛事缓存 FFuelPaceRoute（首次调用时构建，打印 [P44QA] PaceRoute 统计日志）；
//   - Update：用玩家位置更新 FFuelCopilotState（局部窗口最近点 + 丢线全局兜底 + 线段投影）；
//   - Query：按进度生成当前路书项/距目标点距离/是否弯中/后续 3 项（弯道看入口 StartM，直道看终点 EndM）。
// 说明：完整算法口径见 FuelCopilot.h 文件头注释。
// ============================================================================

#include "FuelCopilot.h"

// ── 路书缓存：每个赛事一条 FFuelPaceRoute，GBuilt 标记是否已构建 ──
namespace
{
	TArray<FFuelPaceRoute> GRoutes;
	TArray<uint8> GBuilt;

	// 把角度归一化到 (-π, π]
	FORCEINLINE float WrapPi(float A)
	{
		while (A > PI) A -= 2.f * PI;
		while (A <= -PI) A += 2.f * PI;
		return A;
	}

	// ----------------------------------------------------------------------------
	// 函数：ComputeKinematics
	// 作用：由 2m 等距折线 P 计算每个点的顶点航向 Psi（rad）与平滑带符号曲率 Ks（rad/m，正 = 向右转）。
	//   1) 顶点航向 Psi[i] = atan2(方向)，方向取 P[i+2]-P[i-2]（8m 弦）；环道下标按 M 取模，开放路线夹取端点；
	//   2) 原始曲率 RawK[i] = WrapPi(Psi[i+2]-Psi[i-2]) / (4*Step)（即 8m 跨度的航向变化率）；
	//   3) Ks[i] = RawK 在 ±3 点（±6m）窗口内的均值，滤掉 Catmull-Rom 控制点造成的细小抖动。
	// ----------------------------------------------------------------------------
	void ComputeKinematics(const TArray<FVector2D>& P, bool bLoop, float Step, TArray<float>& Psi, TArray<float>& Ks)
	{
		const int32 M = P.Num();
		Psi.SetNumUninitialized(M);
		Ks.SetNumUninitialized(M);
		// 下标索引：环道取模环绕，开放路线夹取
		auto Ix = [&](int32 i) -> int32
		{
			return bLoop ? (((i % M) + M) % M) : FMath::Clamp(i, 0, M - 1);
		};
		// 1) 顶点航向（8m 弦）
		for (int32 i = 0; i < M; ++i)
		{
			const FVector2D D = P[Ix(i + 2)] - P[Ix(i - 2)];
			Psi[i] = (D.SizeSquared() > 1e-6f) ? FMath::Atan2(D.Y, D.X) : (i > 0 ? Psi[i - 1] : 0.f);
		}
		// 2) 原始曲率
		TArray<float> RawK;
		RawK.SetNumUninitialized(M);
		for (int32 i = 0; i < M; ++i)
		{
			const float Dpsi = WrapPi(Psi[Ix(i + 2)] - Psi[Ix(i - 2)]);
			RawK[i] = Dpsi / (4.f * Step);
		}
		// 3) ±3 点均值平滑
		for (int32 i = 0; i < M; ++i)
		{
			float Sum = 0.f;
			int32 Cnt = 0;
			for (int32 j = -3; j <= 3; ++j)
			{
				if (!bLoop && (i + j < 0 || i + j >= M)) continue;
				Sum += RawK[Ix(i + j)];
				++Cnt;
			}
			Ks[i] = (Cnt > 0) ? (Sum / (float)Cnt) : 0.f;
		}
	}

	// ----------------------------------------------------------------------------
	// 函数：BuildRoute
	// 作用：构建指定赛事的路书（FFuelPaceRoute）：重采样 → 环道旋转起点 → 曲率 → 弯道聚类 → 弯道参数。
	//   规模：西奈 10 赛段（~35km）约 1.8 万点，单次构建 O(N) 约 1ms；结果缓存在 GRoutes 中。
	// ----------------------------------------------------------------------------
	void BuildRoute(int32 EventIdx, FFuelPaceRoute& R)
	{
		R = FFuelPaceRoute();
		const FTrackData& T = FFuelTracks::Get(EventIdx);
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const int32 N = T.Samples.Num();
		if (N < 3) return;
		const bool bLoop = !Def.bOpen;
		R.bLoop = bLoop;

		// 1) 原始采样点（厘米 → 米）
		TArray<FVector2D> Raw;
		Raw.Reserve(N);
		for (int32 i = 0; i < N; ++i) Raw.Add(FVector2D(T.Samples[i].X * 0.01f, T.Samples[i].Y * 0.01f));

		// 2) 各段长度与总长（环道含末点→首点闭合段）
		const int32 NumSeg = bLoop ? N : N - 1;
		TArray<float> SegLen;
		SegLen.SetNumUninitialized(NumSeg);
		float Total = 0.f;
		for (int32 i = 0; i < NumSeg; ++i)
		{
			const float L = FVector2D::Distance(Raw[i], Raw[(i + 1) % N]);
			SegLen[i] = L;
			Total += L;
		}
		if (Total < 60.f) return;
		R.LengthM = Total;

		// 3) 每 2m 等距重采样（单遍推进段指针；开放路线补一个恰在终点的末点）
		const float Step = 2.f;
		R.StepM = Step;
		auto SampleAt = [&](int32& Seg, float& Base, float D) -> FVector2D
		{
			while (Seg < NumSeg - 1 && Base + SegLen[Seg] < D) { Base += SegLen[Seg]; ++Seg; }
			const float L = SegLen[Seg];
			const float Tt = (L > 1e-3f) ? FMath::Clamp((D - Base) / L, 0.f, 1.f) : 0.f;
			return FMath::Lerp(Raw[Seg], Raw[(Seg + 1) % N], Tt);
		};
		{
			int32 Seg = 0;
			float Base = 0.f;
			if (bLoop)
			{
				for (float D = 0.f; D < Total - 0.5f; D += Step)
				{
					R.PtsM.Add(SampleAt(Seg, Base, D));
					R.DistM.Add(D);
				}
			}
			else
			{
				for (float D = 0.f; ; D += Step)
				{
					const float Dd = FMath::Min(D, Total);
					R.PtsM.Add(SampleAt(Seg, Base, Dd));
					R.DistM.Add(Dd);
					if (Dd >= Total - 1e-3f) break;
				}
			}
		}
		if (R.PtsM.Num() < 8) return;

		// 4) 曲率；环道从最平缓点旋转起点，保证没有弯道跨过 0/总长 边界
		TArray<float> Psi, Ks;
		ComputeKinematics(R.PtsM, bLoop, Step, Psi, Ks);
		if (bLoop)
		{
			int32 Off = 0;
			float BestAbs = 1e9f;
			for (int32 i = 0; i < Ks.Num(); ++i)
			{
				const float A = FMath::Abs(Ks[i]);
				if (A < BestAbs) { BestAbs = A; Off = i; }
			}
			if (Off > 0)
			{
				const int32 M = R.PtsM.Num();
				const float D0 = R.DistM[Off];
				TArray<FVector2D> NP;
				TArray<float> ND;
				NP.SetNumUninitialized(M);
				ND.SetNumUninitialized(M);
				for (int32 k = 0; k < M; ++k)
				{
					const int32 s = (Off + k) % M;
					NP[k] = R.PtsM[s];
					float Dd = R.DistM[s] - D0;
					if (Dd < -1e-3f) Dd += R.LengthM;
					ND[k] = FMath::Max(0.f, Dd);
				}
				R.PtsM = MoveTemp(NP);
				R.DistM = MoveTemp(ND);
				ComputeKinematics(R.PtsM, bLoop, Step, Psi, Ks);
			}
		}

		// 5) 弯道检测（P44b 加密版）：同号且 |κ| ≥ 1/1200（半径 ≤1200m 的缓弯也计入）的连续段，
		//    中间允许 ≤4 点（8m）弱弯/近直间隔；反向强弯立即截断；累计转角 ≥7° 即记为有效路书。
		const float KThresh = 1.f / 1200.f;
		const float MinDeg = 7.f;
		const int32 M = R.PtsM.Num();
		int32 SevCnt[7] = { 0, 0, 0, 0, 0, 0, 0 };
		TArray<FFuelPaceNote> Corners;
		int32 i = 0;
		while (i < M)
		{
			if (FMath::Abs(Ks[i]) < KThresh) { ++i; continue; }
			const float Sign = (Ks[i] > 0.f) ? 1.f : -1.f;
			const int32 s = i;
			int32 e = i, last = i, gap = 0;
			int32 PeakIdx = i;
			float PeakAbs = FMath::Abs(Ks[i]);
			while (e + 1 < M && gap <= 4)
			{
				const float K = Ks[e + 1];
				if (K * Sign >= KThresh)
				{
					// 同向强弯：并入并把间隔清零
					++e; last = e; gap = 0;
					if (FMath::Abs(K) > PeakAbs) { PeakAbs = FMath::Abs(K); PeakIdx = e; }
				}
				else if (K * Sign < -KThresh)
				{
					// 反向强弯：本弯到此为止（下一个弯从 e+1 开始另算）
					break;
				}
				else
				{
					// 同向弱弯或近乎直线：先纳入，若后续 4 点内回到同向强弯则合并，否则尾部会被裁掉
					++e; ++gap;
				}
			}
			e = last;
			float Theta = 0.f;
			for (int32 j = s; j <= e; ++j) Theta += Ks[j] * Step;
			const float Deg = FMath::RadiansToDegrees(Theta);
			if (FMath::Abs(Deg) >= MinDeg && e > s)
			{
				FFuelPaceNote Nt;
				Nt.StartM = R.DistM[s];
				Nt.EndM = R.DistM[e];
				Nt.ApexM = R.DistM[PeakIdx];
				Nt.MidM = 0.5f * (Nt.StartM + Nt.EndM);
				Nt.AngleDeg = Deg;
				Nt.RadiusM = 1.f / FMath::Max(PeakAbs, 1e-4f);
				Nt.LengthM = FMath::Max(0.f, Nt.EndM - Nt.StartM);
				// 强度按最小转弯半径分级（与过弯极限速度 v=sqrt(a·R) 对应）：缓弯也给出 1/2 级提示
				const float Rm = Nt.RadiusM;
				Nt.Severity = (Rm >= 420.f) ? 1 : (Rm >= 220.f) ? 2 : (Rm >= 110.f) ? 3 : (Rm >= 55.f) ? 4 : (Rm >= 26.f) ? 5 : 6;
				if (FMath::Abs(Deg) >= 150.f) Nt.Severity = FMath::Max(Nt.Severity, 5);
				if (FMath::Abs(Deg) >= 200.f) Nt.Severity = 6;
				Nt.bShort = Nt.LengthM < 26.f;
				Nt.bLong = Nt.LengthM > 95.f;
				// 收紧/放开：比较弯前后半段的转角大小
				const int32 Half = (s + e) / 2;
				float T1 = 0.f, T2 = 0.f;
				for (int32 j = s; j <= Half; ++j) T1 += Ks[j] * Step;
				for (int32 j = Half + 1; j <= e; ++j) T2 += Ks[j] * Step;
				const float A1 = FMath::Abs(FMath::RadiansToDegrees(T1));
				const float A2 = FMath::Abs(FMath::RadiansToDegrees(T2));
				if (A2 > A1 * 1.25f + 6.f) Nt.Modifier = 1;      // 收紧
				else if (A1 > A2 * 1.25f + 6.f) Nt.Modifier = 2; // 放开
				SevCnt[FMath::Clamp(Nt.Severity, 1, 6)]++;
				Corners.Add(Nt);
			}
			i = e + 1;
		}

		// 6) 直道补全（P44b）：弯道之间（及起点→首弯、末弯→终点）的纯直道间隔 ≥110m 时，
		//    按每段 ≤400m 等分为若干“直道”路书项（如 3.3km 长直道 → 9 段“直道 ~370m”连续播报）；
		//    环道跨 0/总长 的首尾相接间隔跳过不补（B <= A）。
		const float StraightMinM = 110.f;
		const float StraightChunkM = 400.f;
		auto AppendGap = [&](float A, float B)
		{
			if (bLoop && B <= A + 1.f) return;
			const float Gap = B - A;
			if (Gap < StraightMinM) return;
			const int32 NumChunks = FMath::Max(1, FMath::CeilToInt(Gap / StraightChunkM));
			const float Len = Gap / (float)NumChunks;
			for (int32 k = 0; k < NumChunks; ++k)
			{
				FFuelPaceNote Sn;
				Sn.bStraight = true;
				Sn.Severity = 0;
				Sn.StartM = A + Len * (float)k;
				Sn.EndM = (k == NumChunks - 1) ? B : (A + Len * (float)(k + 1));
				Sn.ApexM = Sn.EndM;
				Sn.MidM = 0.5f * (Sn.StartM + Sn.EndM);
				Sn.LengthM = Sn.EndM - Sn.StartM;
				R.Notes.Add(Sn);
			}
		};
		{
			float CurM = 0.f;
			for (const FFuelPaceNote& Cn : Corners)
			{
				AppendGap(CurM, Cn.StartM);
				R.Notes.Add(Cn);
				CurM = Cn.EndM;
			}
			if (!bLoop) AppendGap(CurM, R.LengthM);
		}

		// 7) 构建统计日志（QA 校验用，每个赛事首次构建时打印一次）：弯道/直道数量、各强度计数、最大相邻路书间隔
		const int32 NumCorners = Corners.Num();
		const int32 NumStraights = R.Notes.Num() - NumCorners;
		float MaxGap = 0.f;
		for (int32 k = 1; k < R.Notes.Num(); ++k) MaxGap = FMath::Max(MaxGap, R.Notes[k].StartM - R.Notes[k - 1].StartM);
		UE_LOG(LogTemp, Log, TEXT("[P44QA] PaceRoute event=%d pts=%d len=%.0fm loop=%d notes=%d corners=%d straights=%d sev=[%d,%d,%d,%d,%d,%d] maxGap=%.0fm"),
			EventIdx, R.PtsM.Num(), R.LengthM, bLoop ? 1 : 0, R.Notes.Num(), NumCorners, NumStraights,
			SevCnt[1], SevCnt[2], SevCnt[3], SevCnt[4], SevCnt[5], SevCnt[6], MaxGap);
	}
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::GetRoute
// 作用：取得指定赛事的路书（首次调用时构建并缓存；赛事下标非法返回 nullptr）。
// ----------------------------------------------------------------------------
const FFuelPaceRoute* FFuelCopilot::GetRoute(int32 EventIdx)
{
	const int32 Num = FFuelEvents::Count();
	if (EventIdx < 0 || EventIdx >= Num) return nullptr;
	if (GRoutes.Num() != Num)
	{
		GRoutes.SetNum(Num);
		GBuilt.SetNumZeroed(Num);
	}
	if (!GBuilt[EventIdx])
	{
		BuildRoute(EventIdx, GRoutes[EventIdx]);
		GBuilt[EventIdx] = 1;
	}
	return &GRoutes[EventIdx];
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::Update
// 作用：用玩家世界位置（厘米）更新领航状态 St：
//   1) 若上一帧状态属于同一赛事，在游标附近 [-20, +40] 点（-40m..+80m）窗口内找最近点；
//   2) 未初始化 / 换赛事 / 窗口内最近点 >60m（起步、传送、冲出路线）→ 全局扫描最近点；
//   3) 把位置投影到最近点两侧的线段上，得到精确里程 ProgressM（环道对总长取模）与
//      带符号横向偏移 LateralM（正 = 路线右侧）。
// ----------------------------------------------------------------------------
void FFuelCopilot::Update(int32 EventIdx, const FVector& PosCm, FFuelCopilotState& St)
{
	if (St.EventIdx != EventIdx) { St.bValid = false; St.EventIdx = EventIdx; St.Cursor = 0; St.ProgressM = 0.f; St.LateralM = 0.f; }
	const FFuelPaceRoute* R = GetRoute(EventIdx);
	if (!R || R->PtsM.Num() < 2) { St.bValid = false; return; }
	const int32 M = R->PtsM.Num();
	const bool bLoop = R->bLoop;
	const FVector2D Pos(PosCm.X * 0.01f, PosCm.Y * 0.01f);

	// 求下标区间内的最近点（环道环绕取模，开放路线越界跳过）
	auto NearestInRange = [&](int32 I0, int32 I1, int32& OutIdx, float& OutD2)
	{
		int32 Best = -1;
		float BestD2 = 1e18f;
		for (int32 k = I0; k <= I1; ++k)
		{
			if (!bLoop && (k < 0 || k >= M)) continue;
			const int32 idx = bLoop ? (((k % M) + M) % M) : k;
			const float D2 = FVector2D::DistSquared(R->PtsM[idx], Pos);
			if (D2 < BestD2) { BestD2 = D2; Best = idx; }
		}
		OutIdx = Best;
		OutD2 = BestD2;
	};

	int32 Best = -1;
	float BestD2 = 1e18f;
	if (St.bValid)
	{
		NearestInRange(St.Cursor - 20, St.Cursor + 40, Best, BestD2);
	}
	if (Best < 0 || BestD2 > (60.f * 60.f))
	{
		// 全局兜底：起步、传送或严重偏离路线
		NearestInRange(0, M - 1, Best, BestD2);
	}
	if (Best < 0) { St.bValid = false; return; }

	// 投影到最近点两侧的两个线段：取投影距离最近的一段
	float BestProg = R->DistM[Best];
	float BestLat = 0.f;
	float BestSeg = 1e18f;
	auto TrySeg = [&](int32 A)
	{
		if (!bLoop && (A < 0 || A + 1 >= M)) return;
		const int32 A0 = bLoop ? (((A % M) + M) % M) : A;
		const int32 B0 = (A0 + 1) % M;
		const FVector2D PA = R->PtsM[A0];
		const FVector2D PB = R->PtsM[B0];
		const FVector2D AB = PB - PA;
		const float L2 = AB.SizeSquared();
		if (L2 < 1e-6f) return;
		const float Tt = FMath::Clamp(FVector2D::DotProduct(Pos - PA, AB) / L2, 0.f, 1.f);
		const FVector2D Q = PA + AB * Tt;
		const float D2 = FVector2D::DistSquared(Q, Pos);
		if (D2 < BestSeg)
		{
			BestSeg = D2;
			const float D0 = R->DistM[A0];
			const float D1 = (A0 + 1 < M) ? R->DistM[A0 + 1] : (R->LengthM + R->DistM[0]);
			float Prog = FMath::Lerp(D0, D1, Tt);
			if (Prog >= R->LengthM) Prog -= R->LengthM;
			BestProg = Prog;
			// 横向符号：cross(AB, AP) > 0 → 玩家在路线左侧 → 记负；右侧记正
			const float Cross = AB.X * (Pos.Y - PA.Y) - AB.Y * (Pos.X - PA.X);
			BestLat = (Cross >= 0.f ? -1.f : 1.f) * FMath::Sqrt(D2);
		}
	};
	TrySeg(Best - 1);
	TrySeg(Best);

	St.Cursor = Best;
	St.ProgressM = BestProg;
	St.LateralM = BestLat;
	St.bValid = true;
}

// ----------------------------------------------------------------------------
// 函数：FFuelCopilot::Query
// 作用：按路线与当前进度生成路书提示（P44b：弯道项与直道项统一口径）：
//   - 目标点 TargetM：弯道项 = 弯入口 StartM；直道项 = 直道终点 EndM（= 下一弯入口/终点），
//     因此面板上的距离始终倒计时“还有多远到下一个动作”；
//   - 开放路线：取第一个“出口里程 > 进度+0.5m”的路书项作为当前项，之后 3 个“弯道”项为后续项
//     （直道分段只作为当前项的倒计时对象，不占后续胶囊名额）；若已无路书项则 bRouteDone=true；
//     距目标点距离 = max(0, TargetM - 进度)；
//     bInCorner 仅在当前项为弯道且进度落在 [StartM-1, EndM] 时为 true。
//   - 环道：对每个路书项计算“绕行到其目标点的距离”（已驶过的项加一圈总长），升序取最近者为当前项，
//     之后取 3 个弯道项为后续项。
// ----------------------------------------------------------------------------
void FFuelCopilot::Query(const FFuelPaceRoute& R, float ProgressM, FFuelPaceQuery& Out)
{
	Out = FFuelPaceQuery();
	const int32 K = R.Notes.Num();
	if (K == 0) { Out.bRouteDone = !R.bLoop; return; }
	// 目标点：直道项看终点 EndM，弯道项看入口 StartM
	auto TargetM = [](const FFuelPaceNote& N) { return N.bStraight ? N.EndM : N.StartM; };

	if (!R.bLoop)
	{
		int32 Cur = -1;
		for (int32 i = 0; i < K; ++i)
		{
			if (R.Notes[i].EndM > ProgressM + 0.5f) { Cur = i; break; }
		}
		if (Cur < 0) { Out.bRouteDone = true; return; }
		const FFuelPaceNote& N0 = R.Notes[Cur];
		Out.CurIndex = Cur;
		Out.CurDistM = FMath::Max(0.f, TargetM(N0) - ProgressM);
		Out.bInCorner = !N0.bStraight && (ProgressM >= N0.StartM - 1.f && ProgressM <= N0.EndM);
		Out.Count = 0;
		// 后续项只列“弯道”（跳过直道分段）：当前大显示已经在倒数直道分段，右侧胶囊留给接下来 3 个真正的弯，
		// 避免出现连续 3 个 “直道 xxx 米” 的低信息量提示。
		for (int32 i = Cur + 1; i < K && Out.Count < 3; ++i)
		{
			if (R.Notes[i].bStraight) continue;
			Out.UpIndex[Out.Count] = i;
			Out.UpDistM[Out.Count] = FMath::Max(0.f, R.Notes[i].StartM - ProgressM);
			++Out.Count;
		}
		return;
	}

	// 环道：对所有路书项计算“绕行到目标点的距离”，按升序排序；最近者为当前项，
	// 之后只取弯道项作为“接着”的后续胶囊（跳过直道分段，避免低信息量重复）。
	struct FCand { int32 Idx; float D; };
	TArray<FCand> Cands;
	Cands.Reserve(K);
	for (int32 i = 0; i < K; ++i)
	{
		float d = TargetM(R.Notes[i]) - ProgressM;
		if (R.Notes[i].EndM <= ProgressM + 0.5f) d += R.LengthM; // 已驶过 → 算作下一圈
		if (d < 0.f) d = 0.f;
		Cands.Add({ i, d });
	}
	Cands.Sort([](const FCand& A, const FCand& B) { return A.D < B.D; });
	if (Cands.Num() == 0) { Out.bRouteDone = true; return; }
	Out.CurIndex = Cands[0].Idx;
	Out.CurDistM = Cands[0].D;
	const FFuelPaceNote& N0 = R.Notes[Out.CurIndex];
	Out.bInCorner = !N0.bStraight && (ProgressM >= N0.StartM - 1.f && ProgressM <= N0.EndM);
	Out.Count = 0;
	for (int32 c = 1; c < Cands.Num() && Out.Count < 3; ++c)
	{
		if (R.Notes[Cands[c].Idx].bStraight) continue;
		Out.UpIndex[Out.Count] = Cands[c].Idx;
		Out.UpDistM[Out.Count] = Cands[c].D;
		++Out.Count;
	}
}