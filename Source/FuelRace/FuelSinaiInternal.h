// ============================================================================
// 文件：FuelSinaiInternal.h
// 所属模块：西奈地图（Sinai Map，内部公共工具）
// 文件职责：
//   被西奈地图相关 .cpp 共用的内部常量、数学工具与地形高度查询工具：
//   - OrangeNeon：全图统一使用的橙色霓虹强调色；
//   - SS：smoothstep 平滑插值（A 到 B 之间按 X 平滑过渡）；
//   - MeshPath：按名称拼出 /Game/FuelRace/Meshes/<Name>.<Name> 资源路径并缓存；
//   - SinaiCoarseMeshZCm：按渲染用粗网格（2049 顶点基准地形）的三角面插值高度；
//   - SinaiSheetZCm：道路带/路肩等“薄片”顶点防穿地的高度包络查询（取足迹内最高点）。
// 备注：
//   地形的解析高度（FFuelTerrain::SinaiMeshHeightCm / HeightCm）是更高精度的 4097² 高度场，
//   而屏幕上渲染的基准地形每 19.5 m 才有一个顶点；薄片必须按“渲染出来的三角面”抬高才不会被戳穿。
// ============================================================================

#pragma once

namespace FuelSinaiLocal
{
	// 全西奈地图统一的橙色霓虹主色（UI/HUD/灯光点缀共用）
	const FLinearColor OrangeNeon(1.f, 0.22f, 0.02f, 1.f);

	// 作用：smoothstep —— 把 X 在区间 [A,B] 上映射为 0..1 的平滑过渡（导数为 0，无硬边）。
	// 说明：A≈B 时退化为阶跃（X>=B 返回 1，否则 0），避免除零。
	inline float SS(float A, float B, float X)
	{
		if (FMath::IsNearlyEqual(A, B)) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	// 作用：按模型名生成 UE 资源对象路径 /Game/FuelRace/Meshes/<Name>.<Name>。
	// 说明：内部用静态 TMap 缓存 FString，返回稳定指针，避免每帧拼字符串带来的分配开销。
	inline const TCHAR* MeshPath(const TCHAR* Name)
	{
		static TMap<FString, FString> Cache;
		const FString N(Name);
		if (const FString* Found = Cache.Find(N)) return **Found;
		const FString P = FString::Printf(TEXT("/Game/FuelRace/Meshes/%s.%s"), Name, Name);
		FString& Stored = Cache.Add(N, P);
		return *Stored;
	}
}


// -------------------------------------------------------------------------------------------------
// Near-route detail mesh: 2.5 m along the ribbon, 2.5 m lateral within +-40 m and 5 m lateral out to 100 m.
// It samples the exact 4097^2 height field (FFuelTerrain::SinaiMeshHeightCm), so the road ribbon and
// ground strips still sit on the same surface, while the 19.5 m base mesh no longer shows triangles or
// stair-step ridges at ground level. Outer column sinks 40 cm to bury the seam under the base terrain.
// Height of the *rendered* 2049-vertex base terrain triangle at (X,Y): bilinear interpolation of the coarse grid
// samples. Ribbons / detail meshes must clear this, not the finer analytic height, or the coarse mesh pokes through.
// 作用：返回“实际渲染的基准地形网格”在 (X,Y) 处的高度（厘米）。
// 原理：渲染网格是 FuelConst::SinaiTerrainCells 格 × 每格固定边长的规则网格，
//       每格沿 B(IX+1,IY)—C(IX,IY+1) 对角线切成两个三角形，先求 (X,Y) 落在哪个三角形，
//       再用该三角形的三个顶点高度做线性插值（与 BuildTerrain() 的三角剖分一致）。
// 用途：道路带、路肩、贴地薄片要高于这个高度，否则粗网格的棱脊会从薄片中间戳出来。
inline float SinaiCoarseMeshZCm(float X, float Y)
{
	const float Half = FuelConst::SinaiHalfCm;
	const float OX = FuelConst::SinaiOriginXCm;
	const float Step = (Half * 2.f) / static_cast<float>(FuelConst::SinaiTerrainCells);
	const float FX = FMath::Clamp((X - (OX - Half)) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const float FY = FMath::Clamp((Y + Half) / Step, 0.f, static_cast<float>(FuelConst::SinaiTerrainCells) - 0.001f);
	const int32 IX = FMath::FloorToInt(FX), IY = FMath::FloorToInt(FY);
	const float TX = FX - IX, TY = FY - IY;
	const float X0 = OX - Half + IX * Step, X1 = X0 + Step;
	const float Y0 = -Half + IY * Step, Y1 = Y0 + Step;
	const float Z00 = FFuelTerrain::HeightCm(X0, Y0), Z10 = FFuelTerrain::HeightCm(X1, Y0);
	const float Z01 = FFuelTerrain::HeightCm(X0, Y1), Z11 = FFuelTerrain::HeightCm(X1, Y1);
	// Match BuildTerrain() exactly: diagonal B(IX+1,IY) -> C(IX,IY+1).
	if (TX + TY <= 1.f) return Z00 + (Z10 - Z00) * TX + (Z01 - Z00) * TY;
	return Z11 + (Z01 - Z11) * (1.f - TX) + (Z10 - Z11) * (1.f - TY);
}


// P1 ridge guard: highest rendered-terrain height over the quad cell around Q (half sizes AH along-track, AW across-track).
// Ground sheets (road ribbon, verge strips, apron) are triangles spanning up to 2.5 m between vertices; the rendered
// terrain is a 19.5 m triangulated surface with sharp ridges on the diagonals, so a sheet vertex sitting exactly on the
// surface height still lets the ridge poke through the middle of a sheet triangle. Lifting each vertex to the max of the
// 9 samples (centre, 4 edge midpoints, 4 corners = its own bilinear cell) keeps the whole sheet triangle above terrain:
// no poke-through, and no sinking columns (which used to render as black bands).
// 作用：求贴地薄片在 (X,Y) 处应取的顶点高度——在整个足迹（沿 D 方向 ±AH、沿 R 方向 ±AW）
//       内做自适应密度的最大高度采样，取最高点，保证薄片整个三角面位于渲染地形之上。
// 参数：D 沿路方向单位向量、R 横向单位向量、AH 沿路半长、AW 横向半宽（厘米）。
// 说明：采样间距 ≤ 1.25 m（1..4 段自适应），避免旧版固定 3×3 采样在山坡上漏掉 19.5 m 三角面棱脊
//       导致薄片被戳穿；同时不会把顶点压到地形以下（压下去会渲染成黑色条带）。
inline float SinaiSheetZCm(float X, float Y, const FVector& D, const FVector& R, float AH, float AW)
{
	// P79：可见近景地形始终是 P71 细网格；BuildOverlays 早于 patch 激活，不能走会回退粗网格的 SinaiMeshHeightCm，
	// 否则发车区铺装垫/引导线等会被细面戳穿/埋没成大面积贴图碎块。
	float Z = FFuelTerrain::SinaiFineHeightCm(X, Y);
	// P3: adaptive stencil (<= 1.25 m spacing) covering the whole +-AH / +-AW footprint. The old fixed 3x3 only sampled
	// +-125 cm along and +-AW across, so on hillsides the 19.5 m terrain triangles kinked between samples and poked
	// through the sheets; now every footprint up to +-5 m is max-queried on a dense grid.
	const int32 ND = FMath::Clamp(FMath::CeilToInt(AH / 125.f), 1, 4);
	const int32 NR = FMath::Clamp(FMath::CeilToInt(AW / 125.f), 1, 4);
	for (int32 ID = -ND; ID <= ND; ++ID)
	{
		for (int32 IR = -NR; IR <= NR; ++IR)
		{
			if (ID == 0 && IR == 0) continue;
			const float PX = X + D.X * (AH * ID / ND) + R.X * (AW * IR / NR);
			const float PY = Y + D.Y * (AH * ID / ND) + R.Y * (AW * IR / NR);
			Z = FMath::Max(Z, FFuelTerrain::SinaiFineHeightCm(PX, PY));
		}
	}
	return Z;
}
