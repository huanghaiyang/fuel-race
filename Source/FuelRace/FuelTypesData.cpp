// ============================================================================
// 文件：FuelTypesData.cpp
// 所属模块：基础类型 / 静态数据与赛道采样（FFuelTracks / FFuelEvents / FFuelVehicles / FFuelText）
// 文件职责：
//   1. FFuelTracks::EnsureInit：把各赛事控制点（米）用 Catmull-Rom 样条加密成 16 段/控制点
//      的采样路径，采样地形高度并做 3 遍滑动平均平滑，最后计算累计里程与切向；
//      支持闭合环道与开放点对点赛事（西奈拉力赛）。
//   2. 赛事/车辆数据表由 FuelTypesInternal.h 中的 BuildEvents()/BuildVehicles() 生成（静态缓存）。
//   3. 文本工具：天气名、时间格式化、赛段名。
// 备注：
//   - GActiveSinaiEvent 记录当前激活的赛事（用于西奈几何查询），仅允许西奈类赛事（0/3/4/5）。
// ============================================================================

#include "FuelTypes.h"
#include "FuelLoc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuelTypesInternal.h"

namespace FFuelTracks
{
	// ----------------------------------------------------------------------------
	// 函数：FFuelTracks::EnsureInit
	// 作用：惰性初始化全部赛事的 FTrackData（只在第一次调用时执行，后续由 S.bReady 短路）。
	// 流程（对每个赛事）：
	//   1. 确定采样总数：开放赛 (N-1)×16+1（起点→终点），闭合环 N×16；
	//   2. 每两个控制点之间用 Catmull-Rom 样条加密 16 个采样点（坐标米→厘米），并记录
	//      控制点对应的采样下标 T.ControlToSample；
	//   3. 采样每个点的地形原始高度 RawZ 后，做 3 遍窗口 ±5 的滑动平均（开放赛端点夹取、
	//      环道首尾环绕），得到平顺、可驾驶的纵向坡度；
	//   4. 生成 Samples（含高度）、SampleDistances（累计米）、LengthMeters、SampleDirs（XY 单位切向）。
	// ----------------------------------------------------------------------------
	void EnsureInit()
	{
		FTrackStore& S = Store();
		if (S.bReady) return;

		const TArray<FFuelEventDef>& Events = FFuelEvents::All();
		S.Tracks.SetNum(Events.Num());

		for (int32 EIdx = 0; EIdx < Events.Num(); ++EIdx)
		{
			const FFuelEventDef& Def = Events[EIdx];
			const TArray<FVector2D>& C = Def.ControlMeters;
			const int32 N = C.Num();
			const int32 Steps = 16;
			const bool bOpen = Def.bOpen && N >= 2;
			FTrackData& T = S.Tracks[EIdx];
			T.ControlToSample.SetNum(N);
			const int32 Total = bOpen ? ((N - 1) * Steps + 1) : (N * Steps);
			TArray<FVector2D> Pts;
			Pts.Reserve(Total);
			TArray<float> RawZ;
			RawZ.Reserve(Total);

			// ── 开放赛（点对点）：控制点 0 为发车点、最后一个控制点为终点线；越界下标用 Clamp 夹住 ──
			if (bOpen)
			{
				// Point-to-point route: plain Catmull-Rom chain from the start grid (control 0) to the finish line (last control).
				for (int32 I = 0; I < N - 1; ++I)
				{
					T.ControlToSample[I] = I * Steps;
					const FVector2D P0 = C[FMath::Max(I - 1, 0)];
					const FVector2D P1 = C[I];
					const FVector2D P2 = C[I + 1];
					const FVector2D P3 = C[FMath::Min(I + 2, N - 1)];
					for (int32 K = 0; K < Steps; ++K)
					{
						const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
						const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
						Pts.Add(P);
						RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
					}
				}
				T.ControlToSample[N - 1] = Total - 1;
				const FVector2D PE = C[N - 1] * 100.f;
				Pts.Add(PE);
				RawZ.Add(FFuelTerrain::RawHeightCm(PE.X, PE.Y));
			}
			else
			{
				for (int32 I = 0; I < N; ++I)
				{
					T.ControlToSample[I] = I * Steps;
					const FVector2D& P0 = C[(I - 1 + N) % N];
					const FVector2D& P1 = C[I];
					const FVector2D& P2 = C[(I + 1) % N];
					const FVector2D& P3 = C[(I + 2) % N];
					for (int32 K = 0; K < Steps; ++K)
					{
						const float Tt = static_cast<float>(K) / static_cast<float>(Steps);
						const FVector2D P = CatmullRom(P0, P1, P2, P3, Tt) * 100.f;
						Pts.Add(P);
						RawZ.Add(FFuelTerrain::RawHeightCm(P.X, P.Y));
					}
				}
			}

			// Double moving-average smoothing gives each route a constant, drivable grade.
			TArray<float> Z = RawZ;
			// ── 高度平滑：3 遍窗口 ±5 的滑动平均（第一遍去掉高频抖动，后两遍让坡度连续）──
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				TArray<float> Next = Z;
				const int32 Win = 5;
				for (int32 I = 0; I < Total; ++I)
				{
					float Sum = 0.f;
					for (int32 J = -Win; J <= Win; ++J)
					{
						const int32 JI = bOpen ? FMath::Clamp(I + J, 0, Total - 1) : (I + J + Total) % Total;
						Sum += Z[JI];
					}
					Next[I] = Sum / static_cast<float>(Win * 2 + 1);
				}
				Z = Next;
			}

			T.Samples.Reserve(Total);
			float DistM = 0.f;
			T.SampleDistances.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				T.Samples.Add(FVector(Pts[I].X, Pts[I].Y, Z[I]));
				T.SampleDistances.Add(DistM);
				const int32 Next = bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total;
				DistM += FVector2D::Distance(Pts[I], Pts[Next]) * 0.01f;
			}
			T.LengthMeters = DistM;
			// ── 切向：用前后相邻采样点的 XY 差求单位向量（开放赛端点取相邻点，环道首尾环绕）──
			T.SampleDirs.Reserve(Total);
			for (int32 I = 0; I < Total; ++I)
			{
				const FVector& A = T.Samples[bOpen ? FMath::Max(I - 1, 0) : (I - 1 + Total) % Total];
				const FVector& B = T.Samples[bOpen ? FMath::Min(I + 1, Total - 1) : (I + 1) % Total];
				T.SampleDirs.Add(FVector(B.X - A.X, B.Y - A.Y, 0.f).GetSafeNormal());
			}
		}

		S.bReady = true;
	}

	// 当前激活的西奈赛事索引（默认 0 = 西奈拉力赛 Event 0）；由 AFuelGameMode::StartEvent 通过 SetActiveEvent 设置
	static int32 GActiveSinaiEvent = 0;

	// 判断赛事是否为西奈地图类赛事：Event 0（西奈拉力赛）+ 3/4/5（西奈自由探索/时间挑战等变体）
	bool IsSinaiEvent(int32 EventIdx)
	{
		return EventIdx == 0 || EventIdx == 3 || EventIdx == 4 || EventIdx == 5;
	}

	// 设置当前激活赛事；非西奈赛事归一化为 0，保证西奈几何查询始终有合法数据
	void SetActiveEvent(int32 EventIdx)
	{
		GActiveSinaiEvent = IsSinaiEvent(EventIdx) ? EventIdx : 0;
	}

	// 读取当前激活的西奈赛事索引
	int32 GetActiveEvent()
	{
		return GActiveSinaiEvent;
	}

	// 获取指定赛事（下标自动夹到合法范围）的赛道采样数据（首次调用会触发 EnsureInit）
	const FTrackData& Get(int32 EventIdx)
	{
		EnsureInit();
		return Store().Tracks[FMath::Clamp(EventIdx, 0, Store().Tracks.Num() - 1)];
	}

	// 返回距位置 Pos 最近的赛道采样点下标（线性扫描全部采样点，采样数约 200 级，开销可忽略）
	int32 NearestSampleIndex(int32 EventIdx, const FVector& Pos)
	{
		const FTrackData& T = Get(EventIdx);
		// Coarse-to-fine scan around the start hub: a linear scan over ~200 samples is still trivial.
		float Best = TNumericLimits<float>::Max();
		int32 BestIdx = 0;
		for (int32 I = 0; I < T.Samples.Num(); ++I)
		{
			const float DX = T.Samples[I].X - Pos.X;
			const float DY = T.Samples[I].Y - Pos.Y;
			const float D2 = DX * DX + DY * DY;
			if (D2 < Best)
			{
				Best = D2;
				BestIdx = I;
			}
		}
		return BestIdx;
	}

	// 返回控制点的世界坐标（厘米，Z 取最终地形高度）；开放赛夹取下标、环道按 N 取模环绕
	FVector ControlPosCm(int32 EventIdx, int32 ControlIdx)
	{
		EnsureInit();
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		const int32 I = Def.bOpen ? FMath::Clamp(ControlIdx, 0, N - 1) : ((ControlIdx % N) + N) % N;
		const FVector2D P = C[I] * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	// 返回控制点处的前进方向：用控制点指向其样条 8% 处的向量在 XY 平面归一化；退化时返回 +X 方向
	FVector ControlDir(int32 EventIdx, int32 ControlIdx)
	{
		const FVector P = ControlPosCm(EventIdx, ControlIdx);
		const FVector Q = RoutePointCm(EventIdx, ControlIdx, 0.08f);
		FVector D(Q.X - P.X, Q.Y - P.Y, 0.f);
		if (!D.Normalize()) return FVector::ForwardVector;
		return D;
	}

	// 返回某控制点之后 Fraction（0..1）处的样条插值点（厘米，Z 取最终地形高度）；
	// 开放赛与环道分别按边界夹取/取模构造 Catmull-Rom 的 P0..P3
	FVector RoutePointCm(int32 EventIdx, int32 ControlIdx, float Fraction)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const TArray<FVector2D>& C = Def.ControlMeters;
		const int32 N = C.Num();
		FVector2D P0, P1, P2, P3;
		if (Def.bOpen)
		{
			const int32 I = FMath::Clamp(ControlIdx, 0, N - 1);
			P0 = C[FMath::Max(I - 1, 0)];
			P1 = C[I];
			P2 = C[FMath::Min(I + 1, N - 1)];
			P3 = C[FMath::Min(I + 2, N - 1)];
		}
		else
		{
			const int32 I = ((ControlIdx % N) + N) % N;
			P0 = C[(I - 1 + N) % N];
			P1 = C[I];
			P2 = C[(I + 1) % N];
			P3 = C[(I + 2) % N];
		}
		const FVector2D P = CatmullRom(P0, P1, P2, P3, FMath::Clamp(Fraction, 0.f, 1.f)) * 100.f;
		return FVector(P.X, P.Y, FFuelTerrain::HeightCm(P.X, P.Y));
	}

	// 是否为开放点对点赛事（bOpen 且有门定义）
	bool IsOpen(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		return Def.bOpen && Def.GateControls.Num() > 0;
	}

	// 门（检查点/终点线）数量：开放赛取 GateControls 数量；环道取 控制点数-1
	int32 GateCount(int32 EventIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls.Num();
		return FMath::Max(0, Def.ControlMeters.Num() - 1);
	}

	// Control index that ends the segment with the given 0-based gate ordinal (last = finish line).
	// 第 GateIdx 个门对应的控制点下标：开放赛直接查 GateControls（夹取范围）；环道为 (GateIdx+1) % N。
	// 说明：门按行进顺序排列，最后一个门即终点线。
	int32 GateControl(int32 EventIdx, int32 GateIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		if (Def.bOpen) return Def.GateControls[FMath::Clamp(GateIdx, 0, Def.GateControls.Num() - 1)];
		const int32 N = FMath::Max(1, Def.ControlMeters.Num());
		return (GateIdx + 1) % N;
	}

	// ----------------------------------------------------------------------------
	// 函数（内部）：SampleAtDistance —— 在赛道采样折线上按累计里程（米）线性插值出位置（XY，厘米）与单位切向（XY）
	// ----------------------------------------------------------------------------
	static void SampleAtDistance(const FTrackData& T, float DistM, FVector& OutPos, FVector& OutDir)
	{
		const int32 Num = T.SampleDistances.Num();
		if (Num < 2 || T.Samples.Num() < Num || T.SampleDirs.Num() < Num)
		{
			OutPos = FVector::ZeroVector; OutDir = FVector::ForwardVector;
			return;
		}
		const float D = FMath::Clamp(DistM, 0.f, T.SampleDistances[Num - 1]);
		int32 Lo = 0, Hi = Num - 1;
		while (Hi - Lo > 1)
		{
			const int32 Mid = (Lo + Hi) / 2;
			if (T.SampleDistances[Mid] <= D) Lo = Mid; else Hi = Mid;
		}
		const float Seg = T.SampleDistances[Hi] - T.SampleDistances[Lo];
		const float A = Seg > KINDA_SMALL_NUMBER ? FMath::Clamp((D - T.SampleDistances[Lo]) / Seg, 0.f, 1.f) : 0.f;
		const FVector& P0 = T.Samples[Lo];
		const FVector& P1 = T.Samples[Hi];
		OutPos = FVector(FMath::Lerp(P0.X, P1.X, A), FMath::Lerp(P0.Y, P1.Y, A), 0.f);
		const FVector Dir = FMath::Lerp(T.SampleDirs[Lo], T.SampleDirs[Hi], A).GetSafeNormal2D();
		OutDir = Dir.IsNearlyZero() ? FVector::ForwardVector : Dir;
	}

	// ----------------------------------------------------------------------------
	// 函数：FFuelTracks::GateAnchor（P56）—— 为检查点拱门在门控制点附近挑一块“能立门”的地：平地优先、坡顶加成、避开斜坡腰
	// 做法：以门控制点里程 D0 为中心，沿路线每 2m 取一个候选点（±120m 内，且不越过相邻门 / 起点只允许 −8..+12m / 终点只向前 +4m），
	//   对每个候选点用地形渲染高度 SinaiMeshHeightCm 量三件事：
	//     Glon   纵向坡度 = |h(前 7m) − h(后 7m)| / 14m（%）
	//     Gcross 横向坡度 = |h(右 8.5m) − h(左 8.5m)| / 17m（%）
	//     Gap    立柱处地面与路心的最大高差（米）
	//   并判 bCrest（中心比前后 ±4m 都高且至少 15cm = 坡顶）。
	//   平地标准：Glon ≤ 2.5% 且 Gcross ≤ 3.0% 且 Gap ≤ 0.45m。惩罚 = max(Glon,Gcross) + 0.35×(Glon+Gcross) + 0.02×|Ds| − 坡顶 1.5。
	//   选取顺序：① ±30m 内的平地 ② 整个搜索窗内的平地 ③ 全窗惩罚最小（极端地形下的最佳折中：纵坡≈0 或横坡最小）。
	// 结果按 (赛事, 控制点) 缓存并打印一行 [FR-GATE] 日志（tier / 偏移 / 坡度 / 坡顶 / 坐标）。
	// ----------------------------------------------------------------------------
	const FGateAnchor& GateAnchor(int32 EventIdx, int32 ControlIdx)
	{
		static TMap<uint64, FGateAnchor> Cache;
		const uint64 Key = (static_cast<uint64>(static_cast<uint32>(EventIdx)) << 32) | static_cast<uint32>(ControlIdx);
		if (const FGateAnchor* Hit = Cache.Find(Key)) return *Hit;

		EnsureInit();
		FGateAnchor Out;
		const FTrackData& T = Get(EventIdx);
		const FFuelEventDef& Def = FFuelEvents::Get(EventIdx);
		const int32 NumCtrl = FMath::Max(1, Def.ControlMeters.Num());
		const int32 Ctrl = Def.bOpen ? FMath::Clamp(ControlIdx, 0, NumCtrl - 1) : ((ControlIdx % NumCtrl) + NumCtrl) % NumCtrl;
		const int32 NumSamples = T.SampleDistances.Num();
		Out.PosCm = ControlPosCm(EventIdx, ControlIdx);
		Out.Dir = ControlDir(EventIdx, ControlIdx);
		Out.bValid = true;
		if (NumSamples < 2 || T.ControlToSample.Num() < NumCtrl)
		{
			Cache.Add(Key, Out);
			return Cache[Key];
		}

		const float Total = T.SampleDistances[NumSamples - 1];
		const float D0 = T.SampleDistances[T.ControlToSample[Ctrl]];
		const bool bOpenEv = Def.bOpen && Def.GateControls.Num() > 0;
		const bool bStart = (Ctrl == 0);
		const bool bFinish = bOpenEv && (Ctrl == Def.GateControls.Last());
		// ── 搜索窗：起点固定在发车格 ±8/+12m；普通门 ±120m，且不超过到前后相邻门距离的 45%；
		//    终点只允许向前 +4m，向后回退窗口放宽到 450m —— 各赛事终点 DEM 均为陡坡（E0 沙姆山坡横坡 26%），
		//    需要沿路线往回多找一段才能把终点门架落到平地（E3 −410m / E4 −262m 实测为平；E0/E5 为较缓折中）──
		static constexpr float WMaxM = 120.f;
		static constexpr float WFinishBackM = 450.f;
		float LoM = -WMaxM, HiM = WMaxM;
		if (bStart)
		{
			LoM = -8.f; HiM = 12.f;
		}
		else if (bOpenEv)
		{
			int32 GI = INDEX_NONE;
			for (int32 K = 0; K < Def.GateControls.Num(); ++K)
			{
				if (Def.GateControls[K] == Ctrl) { GI = K; break; }
			}
			float HalfBack = WMaxM, HalfFwd = WMaxM;
			if (GI > 0)
			{
				const float PrevD = T.SampleDistances[T.ControlToSample[Def.GateControls[GI - 1]]];
				HalfBack = FMath::Min(bFinish ? WFinishBackM : WMaxM, 0.45f * FMath::Max(0.f, D0 - PrevD));
			}
			if (GI >= 0 && GI + 1 < Def.GateControls.Num())
			{
				const float NextD = T.SampleDistances[T.ControlToSample[Def.GateControls[GI + 1]]];
				HalfFwd = FMath::Min(WMaxM, 0.45f * FMath::Max(0.f, NextD - D0));
			}
			LoM = -HalfBack;
			HiM = bFinish ? FMath::Min(HalfFwd, 4.f) : HalfFwd;
		}

		// ── 候选点评分（步长 2m）──
		struct FCand { float Ds = 0.f; float X = 0.f; float Y = 0.f; float Tx = 1.f; float Ty = 0.f; float H0 = 0.f; float HL = 0.f; float HR = 0.f; float Glon = 0.f; float Gx = 0.f; float Gap = 0.f; float Pen = 0.f; bool bCrest = false; bool bGood = false; };
		TArray<FCand> Cands;
		const int32 K0 = FMath::RoundToInt(LoM / 2.f);
		const int32 K1 = FMath::RoundToInt(HiM / 2.f);
		Cands.Reserve(K1 - K0 + 1);
		for (int32 K = K0; K <= K1; ++K)
		{
			const float Ds = static_cast<float>(K) * 2.f;
			const float D = FMath::Clamp(D0 + Ds, 0.f, Total);
			FVector Pos, Dir;
			SampleAtDistance(T, D, Pos, Dir);
			const float Tx = Dir.X, Ty = Dir.Y;
			const float Rx = -Ty, Ry = Tx;
			// 西奈地图：门架落地与坡度都按渲染高度（SinaiMeshHeightCm == HeightCm）计算，与实际地形网格一致
			const float H0 = FFuelTerrain::SinaiMeshHeightCm(Pos.X, Pos.Y);
			const float HL = FFuelTerrain::SinaiMeshHeightCm(Pos.X - Rx * 850.f, Pos.Y - Ry * 850.f);
			const float HR = FFuelTerrain::SinaiMeshHeightCm(Pos.X + Rx * 850.f, Pos.Y + Ry * 850.f);
			const float HB = FFuelTerrain::SinaiMeshHeightCm(Pos.X - Tx * 700.f, Pos.Y - Ty * 700.f);
			const float HF = FFuelTerrain::SinaiMeshHeightCm(Pos.X + Tx * 700.f, Pos.Y + Ty * 700.f);
			FCand C;
			C.Ds = D - D0;
			C.X = Pos.X; C.Y = Pos.Y; C.Tx = Tx; C.Ty = Ty;
			C.H0 = H0; C.HL = HL; C.HR = HR;
			C.Glon = FMath::Abs(HF - HB) / 1400.f * 100.f;
			C.Gx = FMath::Abs(HR - HL) / 1700.f * 100.f;
			C.Gap = FMath::Max(FMath::Abs(H0 - HL), FMath::Abs(H0 - HR)) * 0.01f;
			Cands.Add(C);
		}
		if (Cands.Num() == 0)
		{
			Cache.Add(Key, Out);
			return Cache[Key];
		}

		// ── 坡顶判定（与前后 4m 的候选点比较）+ 平地判定 + 惩罚（越小越好）──
		for (int32 I = 0; I < Cands.Num(); ++I)
		{
			FCand& C = Cands[I];
			if (I >= 2 && I + 2 < Cands.Num())
			{
				const float HA = Cands[I - 2].H0;
				const float HB = Cands[I + 2].H0;
				C.bCrest = (C.H0 >= HA - 3.f) && (C.H0 >= HB - 3.f) && (C.H0 - FMath::Max(HA, HB) >= 15.f);
			}
			C.bGood = (C.Glon <= 2.5f) && (C.Gx <= 3.0f) && (C.Gap <= 0.45f);
			C.Pen = FMath::Max(C.Glon, C.Gx) + 0.35f * (C.Glon + C.Gx) + 0.02f * FMath::Abs(C.Ds) - (C.bCrest ? 1.5f : 0.f);
		}

		const FCand* BestNear = nullptr;   // tier 0：±30m 内平地
		const FCand* BestGood = nullptr;   // tier 1：全窗平地
		const FCand* BestAny = nullptr;    // tier 2：全窗最小惩罚
		for (const FCand& C : Cands)
		{
			if (!BestAny || C.Pen < BestAny->Pen) BestAny = &C;
			if (C.bGood)
			{
				if (!BestGood || C.Pen < BestGood->Pen) BestGood = &C;
				if (FMath::Abs(C.Ds) <= 30.01f && (!BestNear || C.Pen < BestNear->Pen)) BestNear = &C;
			}
		}
		const FCand* Pick = BestNear ? BestNear : (BestGood ? BestGood : BestAny);
		Out.Tier = BestNear ? 0 : (BestGood ? 1 : 2);
		Out.PosCm = FVector(Pick->X, Pick->Y, 0.5f * (Pick->HL + Pick->HR));
		Out.Dir = FVector(Pick->Tx, Pick->Ty, 0.f);
		Out.GlonPct = Pick->Glon;
		Out.GcrossPct = Pick->Gx;
		Out.LegGapM = Pick->Gap;
		Out.DsM = Pick->Ds;
		Out.bCrest = Pick->bCrest;
		Out.RollDeg = -FMath::RadiansToDegrees(FMath::Atan2(Pick->HR - Pick->HL, 1700.f));
		Out.bValid = true;
		Cache.Add(Key, Out);
		UE_LOG(LogTemp, Log, TEXT("[FR-GATE] anchor E%d ctrl=%d tier=%d ds=%+.0fm glon=%.1f%% gcross=%.1f%% gap=%.2fm crest=%d pos=(%.0f,%.0f,%.0f) yaw=%.1f"),
			EventIdx, Ctrl, Out.Tier, Out.DsM, Out.GlonPct, Out.GcrossPct, Out.LegGapM, Out.bCrest ? 1 : 0, Out.PosCm.X, Out.PosCm.Y, Out.PosCm.Z, FMath::RadiansToDegrees(FMath::Atan2(Out.Dir.Y, Out.Dir.X)));
		return Cache[Key];
	}

	// P56：检查点拱门锚点位置（XY 在路线上，Z = 两立柱中点地面高度）
	FVector GateAnchorPosCm(int32 EventIdx, int32 ControlIdx)
	{
		return GateAnchor(EventIdx, ControlIdx).PosCm;
	}

	// P56：检查点拱门锚点处的路线单位切向（XY）
	FVector GateAnchorDir(int32 EventIdx, int32 ControlIdx)
	{
		return GateAnchor(EventIdx, ControlIdx).Dir;
	}
}

namespace FFuelEvents
{
	// 返回全部赛事定义（函数内静态变量，首次调用时由 BuildEvents() 构造并缓存）
	const TArray<FFuelEventDef>& All()
	{
		static const TArray<FFuelEventDef> E = BuildEvents();
		return E;
	}

	// 按索引取赛事定义（下标自动夹取到合法范围）
	const FFuelEventDef& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FFuelVehicles
{
	// 返回全部车辆规格（函数内静态变量，首次调用时由 BuildVehicles() 构造并缓存）
	const TArray<FVehicleSpec>& All()
	{
		static const TArray<FVehicleSpec> V = BuildVehicles();
		return V;
	}

	// 按索引取车辆规格（下标自动夹取）
	const FVehicleSpec& Get(int32 Index)
	{
		return All()[FMath::Clamp(Index, 0, All().Num() - 1)];
	}

	int32 Count()
	{
		return All().Num();
	}
}

namespace FuelPaint
{
	// ── P72 质感表：0 原厂金属 / 1 哑光 / 2 清漆 / 3 珠光 / 4 霓虹 / 5 缎面 ──
	// P85 重新标定：P80 的“高金属 0.88 + 极低粗糙 0.18”在车房强光下变成镜面液态金属/铬（假且过曝）。
	// 真实金属车漆是“金属底色 + 粗糙清漆散射”：金属度中等（~0.45-0.55）、粗糙度 0.34 左右，高光宽而有层次；
	// 珠光用中等金属 + 微自发光；清漆走非金属深色漆底 + 中等光泽；哑光/缎面保持高粗糙。
	static const FFinishEntry Finishes[] =
	{
		{ TEXT("METALLIC"),   0.50f, 0.48f, 0.58f, 0.28f, 0.58f, 0.26f, 0.02f }, // 0 原厂金属：中等金属 + 0.34 粗糙，拒绝镜面铬
		{ TEXT("MATTE"),      0.20f, 0.00f, 1.15f, 0.60f, 0.10f, 0.78f, 0.00f }, // 1 哑光：零金属、高粗糙
		{ TEXT("CLEARCOAT"),  0.35f, 0.06f, 0.36f, 0.20f, 0.55f, 0.12f, 0.00f }, // 2 清漆：非金属漆底 + 中等光泽
		{ TEXT("PEARL"),      0.55f, 0.32f, 0.50f, 0.24f, 0.45f, 0.30f, 0.06f }, // 3 珠光：中等金属 + 微自发光
		{ TEXT("NEON"),       0.30f, 0.05f, 0.60f, 0.18f, 0.05f, 0.35f, 1.60f }, // 4 霓虹：强自发光（兜底路径）＋轻金属底
		{ TEXT("SATIN"),      0.55f, 0.20f, 0.82f, 0.36f, 0.35f, 0.45f, 0.00f }, // 5 缎面：低金属半哑光
	};

	int32 FinishCount() { return sizeof(Finishes) / sizeof(Finishes[0]); }

	int32 ClampFinish(int32 Index)
	{
		return FMath::Clamp(Index, 0, FinishCount() - 1);
	}

	const FFinishEntry& GetFinish(int32 Index)
	{
		return Finishes[ClampFinish(Index)];
	}

	FString FinishName(int32 Index)
	{
		return FFuelLoc::T(GetFinish(Index).Name);
	}
}

namespace FFuelText
{
	// 天气的本地化显示名（晴天/沙尘暴/雷雨/暴风雪）
	FString WeatherName(EFuelWeather Weather)
	{
		switch (Weather)
		{
		case EFuelWeather::Clear: return FFuelLoc::T(TEXT("CLEAR SKIES"));
		case EFuelWeather::Sandstorm: return FFuelLoc::T(TEXT("SANDSTORM"));
		case EFuelWeather::Thunder: return FFuelLoc::T(TEXT("THUNDERSTORM"));
		case EFuelWeather::Blizzard: return FFuelLoc::T(TEXT("BLIZZARD"));
		default: return FFuelLoc::T(TEXT("UNKNOWN"));
		}
	}

	// 把用时（秒）格式化为 "MM:SS.mmm"；非法/超出 5999 秒显示 "--:--.---"
	FString FormatTime(float Seconds)
	{
		if (Seconds < 0.f || Seconds > 5999.f) return TEXT("--:--.---");
		const int32 Mins = FMath::FloorToInt(Seconds / 60.f);
		const float Rem = Seconds - Mins * 60.f;
		const int32 Secs = FMath::FloorToInt(Rem);
		const int32 Millis = FMath::FloorToInt((Rem - Secs) * 1000.f);
		return FString::Printf(TEXT("%02d:%02d.%03d"), Mins, Secs, Millis);
	}

	// 西奈赛段显示名（如 "SS3 · 岩石峡谷"）：从 Event 0 的 StageNames 取本地化文案，缺省回退 "SSx"
	FString StageName(int32 StageIdx)
	{
		const FFuelEventDef& Def = FFuelEvents::Get(0);
		const int32 K = FMath::Clamp(StageIdx, 0, Def.StageNames.Num() - 1);
		if (Def.StageNames.IsValidIndex(K)) return FFuelLoc::T(Def.StageNames[K]);
		return FString::Printf(TEXT("SS%d"), K + 1);
	}
}
