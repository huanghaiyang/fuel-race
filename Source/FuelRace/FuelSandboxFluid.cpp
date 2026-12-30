// ============================================================================
// 文件：FuelSandboxFluid.cpp
// 所属模块：沙盒/沙暴引擎 —— 沙床数据与显示网格、局部 3D 欧拉尘气流体（Stable Fluids）、体积图集与沙床网格上传
// 文件职责：
//   - InitSand()：分配 256×256 沙床数组（SandH 厚度、SandTmp、通量 Qx/Qy、背风影、道路遮罩、背风坡阻尼、风向）；逐格缓存
//     道路遮罩（SinaiTrackMaskAt>0.15 记为 1）并生成初始低矮沙纹（几组定向正弦沙脊×0.55/hash 颗粒×0.5，×3.2cm；靠边 10 格
//     用 Smooth01 淡出、赛道上为 0）；分配 121×121 显示网格缓冲并初始化顶点（基高=SurfaceBaseZ、初始 Z=基高-260 藏在
//     地面以下、UV 按 4600cm 平铺、法线向上、白顶点色、切线沿 X）；按 2 三角/格建索引；创建 ProceduralMesh 段 0；加载
//     M_SinaiGround 建 MID 并绑定沙丘沙贴图（T_PH_DuneSand / _N / _R，缺省不警告），Tint 偏浅 (0.84,0.72,0.55)、UVScale=1；
//     输出沙床初始化日志。
//   - InitFluid()：清零 32×32×16 速度/密度/临时/压力/散度数组；流体原点 = 龙卷风中心下方（X/Y 居中，Z=龙卷风基高-220cm）；
//     建 BGRA8 临时图集贴图（AtlasW×AtlasH，非 sRGB、双线性、Clamp）；体积盒用引擎 Cube 缩放为流体盒范围，
//     建 M_SandVolume MID 设 BoxMin/BoxMax/Color(0.70,0.55,0.40)/AtlasDims/DensityScale=0.045/图集贴图；QA 命令行参数
//     -SbNoVol 隐藏体积盒、-SbNoTwister 隐藏细丝/薄纱/漏斗；输出流体初始化日志。
//   - SampleFluidVel / SampleFluidDensity：在网格坐标（浮点）三线性采样速度矢量 / 尘密度（越界夹到 [0,N-1.001]）。
//   - StepFluid(Dt)：dt 夹 ≤0.09s；局部欧拉 Stable Fluids 一步（Stam 1999 / Fedkiw 2001）：
//     1) 速度半拉格朗日自对流（按本地速度回溯采样，写临时数组后拷回）；
//     2) 强迫项：用解析龙卷风场 TwisterFlowAt 把盒内速度向龙卷风场松弛（耦合强度随高度衰减：底部 100%→顶部 35%，按 dt×2.4
//        限幅）+ 尘密度浮力（260×Dens）+ 湍流阵风泵浦（90×时空正弦余弦乘积）；
//     3) 涡量约束（Fedkiw 2001，ε=2.4）：中心差分求旋度，以“向外径向 + 少量垂直”的代理法线 N 做 ε×(N×curl)×60，单轴夹
//        ±900 后积分，使 32³ 分辨率下仍保持细丝状漩涡；
//     4) 压力投影：中心差分求散度（边界单侧），盒侧与底为固壁、顶开放；Jacobi 迭代 5 次解泊松方程；减去压力梯度；侧壁/底
//        硬设法向速度为 0；
//     5) 尘密度：带沉降速度 Settle=130cm/s 的半拉格朗日对流 + 每步耗散 (1-0.85dt)；底部 K≤2 从地面尘裙/漏斗底部环带
//        （R≈700cm 高斯 Collar 最强，R 中心 3400cm 高斯 Skirt×0.22）发射尘；K=3..12 且离地>200cm 沿漏斗壁上升带
//        （R≈0.78×Rw，Rw 为漏斗半径剖面函数）发射 0.42×Belt×(1-0.4T)；夹 0..1.5，边界格 ×0.5。
//   - UploadVolumeAtlas()：把 16 张 32×32 密度切片按 8×2 排入 BGRA 图集，每轴用 Smooth01 做“软盒壁”衰减（X/Y 6 格、Z 顶 4 层/
//     底 1.5 层），使光线步进体积不出现矩形硬边；UpdateTextureRegions 上传 GPU；统计 FluidMean/FluidMax。
//   - UploadSandMesh()：对 121×121 显示顶点采样沙厚 H：边缘 7 格 Smooth01 淡出、H 经 Smooth01((H-0.25)/3) 映射为可见度 T，
//     赛道上（DispRoad>0.22）或极边缘 T=0；不可见的顶点沉到基高-260cm 且 T=0 时偏移 -7cm，可见时 Z=基高+H×T+Lerp(-7,1.3,T)；
//     法线：不可见顶点用地形法线 NormalAt，可见顶点由相邻高度中心差分得 (-dH/dx,-dH/dy,1) 归一化；最后 UpdateMeshSection 上传。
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
#include "Async/ParallelFor.h"
#include "FuelSandboxInternal.h"

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitSand
// 作用：初始化沙床模拟数组 + 初始沙纹与道路遮罩 + 显示网格缓冲与 ProceduralMesh 段 + 沙面材质（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitSand()
{
	// P66：重初始化时把切片作业复位到 Idle（防止旧的 SandJobPhase/行游标串到新沙床）
	SandJob = ESandJob::Idle; SandJobPhase = 0; SandJobRow = 0; SandJobElapsedMs = 0.f; bSandJobChain = false;
	const int32 N = SandN;
	// ── 沙床数组分配：厚度/临时/通量清 0，背风影与背风阻尼置 1，道路遮罩与风向清 0 ──
	SandH.Init(0.f, N * N);
	SandTmp.Init(0.f, N * N);
	SandQx.Init(0.f, N * N);
	SandQy.Init(0.f, N * N);
	SandShadow.Init(1.f, N * N);
	SandRoad.Init(0.f, N * N);
	SandLee.Init(1.f, N * N);
	SandDirX.Init(0.f, N * N);
	SandDirY.Init(0.f, N * N);

	// Road mask cache + initial low dune ripples (edge-faded so boundaries stay anchored at zero).
	// P66-4：256×256 逐格路面遮罩从串行全量遍历改为按行 ParallelFor（主线程先预热西奈几何与 AABB 缓存）
	{
		int32 S0 = 0; float D0 = 0.f, R0 = 0.f;
		FFuelTerrain::SinaiMeshHeightCm(SandOrigin.X, SandOrigin.Y);
		FFuelTerrain::SinaiNearestAndMask(SandOrigin.X, SandOrigin.Y, S0, D0, R0);
	}
	float* RoadArr = SandRoad.GetData();
	float* SandHArr = SandH.GetData();
	const float Ox = SandOrigin.X, Oy = SandOrigin.Y;
	const float Cell = SandCellCm;
	ParallelFor(N, [N, Ox, Oy, Cell, RoadArr, SandHArr](int32 J)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const float WX = Ox + I * Cell;
			const float WY = Oy + J * Cell;
			const float Road = FFuelTerrain::SinaiTrackMaskAt(WX, WY) > 0.15f ? 1.f : 0.f;
			RoadArr[J * N + I] = Road;
			// ── 道路遮罩缓存（赛道遮罩>0.15 记 1）+ 边缘淡出权重：距边界 10 格内从 0 渐变到 1，且赛道格为 0（不叠沙）──
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, N - 1 - I), FMath::Min(J, N - 1 - J)) / 10.f) * (1.f - Road);
			// Slow dune-swell noise (sum of a few oriented sine ridges + hash grain) as a loose initial sand sheet.
			const float X = I * Cell, Y = J * Cell;
			// ── 初始沙纹噪声：两个交叉定向正弦脊叠加（0.55±0.45）+ hash 颗粒 ±1×0.5，合成 (Ridge×3.2+Grain×0.5)cm × 边缘权重 ──
			const float Ridge = 0.55f + 0.45f * FMath::Sin(X * 0.0019f + FMath::Sin(Y * 0.0011f) * 1.7f) * FMath::Sin(Y * 0.0027f + 0.6f);
			const float Grain = (Hash01(I, J) - 0.5f) * 2.f;
			SandHArr[J * N + I] = (Ridge * 3.2f + Grain * 0.5f) * Edge;
		}
	});

	// Display mesh buffers.
	const int32 VN = DispVertsPerSide;
	// ── 显示网格缓冲（121×121=14641 顶点）：顶点/法线/UV/顶点色/切线/基高/道路遮罩 ──
	DispVerts.SetNum(VN * VN);
	DispNormals.SetNum(VN * VN);
	DispUVs.SetNum(VN * VN);
	DispColors.SetNum(VN * VN);
	DispTangents.SetNum(VN * VN);
	DispBaseZ.SetNum(VN * VN);
	DispRoad.SetNum(VN * VN);
	// ── P66-4：显示网格初始基高/遮罩/顶点同样按行 ParallelFor（西奈几何已在上面预热）──
	{
		float* BaseZ0 = DispBaseZ.GetData();
		float* RoadP0 = DispRoad.GetData();
		FVector* Verts0 = DispVerts.GetData();
		FVector2D* UVs0 = DispUVs.GetData();
		FVector* Norm0 = DispNormals.GetData();
		FLinearColor* Col0 = DispColors.GetData();
		FProcMeshTangent* Tan0 = DispTangents.GetData();
		const float DOx = SandOrigin.X, DOy = SandOrigin.Y;
		ParallelFor(VN, [this, VN, DOx, DOy, BaseZ0, RoadP0, Verts0, UVs0, Norm0, Col0, Tan0](int32 J)
		{
			const float FY = static_cast<float>(J) / DispN;
			const float WY = DOy + FY * SandSpanCm;
			for (int32 I = 0; I < VN; ++I)
			{
				const float FX = static_cast<float>(I) / DispN;
				const float WX = DOx + FX * SandSpanCm;
				const int32 Idx = J * VN + I;
				float Road = 0.f;
				// ── 每顶点缓存地表基高与道路遮罩；初始顶点 Z 沉到基高-260cm（沙厚为 0 时隐藏在地下）；UV 以 4600cm 为一平铺单位 ──
				const float BZ = SurfaceBaseZ(WX, WY, &Road);
				BaseZ0[Idx] = BZ;
				RoadP0[Idx] = Road;
				Verts0[Idx] = FVector(WX, WY, BZ - 260.f);
				Norm0[Idx] = FVector::UpVector;
				UVs0[Idx] = FVector2D(WX / 4600.f, WY / 4600.f);
				Col0[Idx] = FLinearColor::White;
				Tan0[Idx] = FProcMeshTangent(1.f, 0.f, 0.f);
			}
		});
	}
	TArray<int32> Tris;
	Tris.Reserve(DispN * DispN * 6);
	for (int32 J = 0; J < DispN; ++J)
	{
		for (int32 I = 0; I < DispN; ++I)
		{
			const int32 A = J * VN + I, B = A + 1, C = A + VN, D = C + 1;
			// ── 三角化：每格两三角形 (A,C,B) 与 (B,C,D)，逆时针朝上 ~7 万三角形 ──
			Tris.Add(A); Tris.Add(C); Tris.Add(B);
			Tris.Add(B); Tris.Add(C); Tris.Add(D);
		}
	}
	// ── 创建 ProceduralMesh 段 0（不异步烘焙）──
	SandMesh->CreateMeshSection_LinearColor(0, DispVerts, Tris, DispNormals, DispUVs, DispColors, DispTangents, false, false);
	// ── 沙面材质：M_SinaiGround 的 MID，绑定沙丘沙 BaseColor/Normal/Rough 贴图（可选纹理缺失静默跳过）──
	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SinaiGround.M_SinaiGround")))
	{
		SandMID = UMaterialInstanceDynamic::Create(Master, this);
		// P68-4：沙丘基底 T_PH_DuneSand 已替换为 Poly Haven 的 sandy_gravel_02 + aerial_beach_01 + damp_sand 三源混合；
		// 风堆新沉积沙改用独立资产 T_PH_AerialBeach01（平缓海滩细沙）以区分新旧沙面
		if (UTexture* Tex = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_AerialBeach01.T_PH_AerialBeach01"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			SandMID->SetTextureParameterValue(TEXT("Tex"), Tex);
		else if (UTexture* Tex2 = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_DuneSand.T_PH_DuneSand")))
			SandMID->SetTextureParameterValue(TEXT("Tex"), Tex2);
		if (UTexture* Nrm = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_AerialBeach01_N.T_PH_AerialBeach01_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			SandMID->SetTextureParameterValue(TEXT("NormalTex"), Nrm);
		if (UTexture* Rgh = LoadObject<UTexture>(nullptr, TEXT("/Game/FuelRace/Textures/T_PH_AerialBeach01_R.T_PH_AerialBeach01_R"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			SandMID->SetTextureParameterValue(TEXT("RoughTex"), Rgh);
		// Slightly paler tint so fresh deposits read against the amber base sheet.
		// ── 色调略偏浅，让新堆出的沉积沙在琥珀色底沙上可分辨；UVScale=1 ──
		SandMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.84f, 0.72f, 0.55f));
		SandMID->SetScalarParameterValue(TEXT("UVScale"), 1.f);
		SandMesh->SetMaterial(0, SandMID);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] sand grid %dx%d cell=%.2fcm span=%.0fcm origin=(%.0f,%.0f) tornado=(%.0f,%.0f) baseZ=%.0f"),
		N, N, SandCellCm, SandSpanCm, SandOrigin.X, SandOrigin.Y, TornadoXY.X, TornadoXY.Y, TornadoBaseZ);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::InitFluid
// 作用：初始化局部 3D 尘气流体网格、体积图集贴图、体积盒 StaticMesh 及 M_SandVolume 材质参数、QA 命令行开关（详见文件头）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::InitFluid()
{
	// P66：重初始化时把流体切片作业复位到 Idle
	FluidJob = EFluidJob::Idle; FluidPhase = 0; FluidIter = 0; FluidRowIdx = 0; FluidJobElapsedMs = 0.f;
	const int32 Total = FTotal;
	Fu.Init(0.f, Total); Fv.Init(0.f, Total); Fw.Init(0.f, Total); Fd.Init(0.f, Total);
	FuT.Init(0.f, Total); FvT.Init(0.f, Total); FwT.Init(0.f, Total); FdT.Init(0.f, Total);
	Fp.Init(0.f, Total); FpT.Init(0.f, Total); Fdiv.Init(0.f, Total);
	// ── 流体盒世界原点（最小角）：以龙卷风 XY 为中心（48m×48m），底部在龙卷风基高下方 220cm ──
	FluidOrigin = FVector(TornadoXY.X - FNx * FCellCm * 0.5f, TornadoXY.Y - FNy * FCellCm * 0.5f, TornadoBaseZ - 220.f);
	const FVector Ext(FNx * FCellCm, FNy * FCellCm, FNz * FCellZCm);

	AtlasPixels.Init(0, AtlasW * AtlasH * 4);
	AtlasRegion = FUpdateTextureRegion2D(0, 0, 0, 0, AtlasW, AtlasH);
	// ── 体积图集：BGRA8 临时贴图（非 sRGB、双线性、XY 夹紧），每帧由 UploadVolumeAtlas 写入 ──
	VolAtlasTex = UTexture2D::CreateTransient(AtlasW, AtlasH, PF_B8G8R8A8);
	if (VolAtlasTex)
	{
		VolAtlasTex->SRGB = false;
		VolAtlasTex->Filter = TF_Bilinear;
		VolAtlasTex->AddressX = TA_Clamp;
		VolAtlasTex->AddressY = TA_Clamp;
		VolAtlasTex->UpdateResource();
	}
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		VolumeBox->SetStaticMesh(Cube);
		VolumeBox->SetWorldLocation(FluidOrigin + Ext * 0.5f);
		VolumeBox->SetWorldScale3D(Ext / 100.f);
		if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FuelRace/Materials/M_SandVolume.M_SandVolume")))
		{
			VolumeMID = UMaterialInstanceDynamic::Create(Master, this);
			// ── 体积材质参数：盒最小/最大角、尘色 (0.70,0.55,0.40)、图集布局 (列,行,层)、DensityScale=0.045、图集贴图 ──
			VolumeMID->SetVectorParameterValue(TEXT("BoxMin"), FLinearColor(FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, 0.f));
			VolumeMID->SetVectorParameterValue(TEXT("BoxMax"), FLinearColor(FluidOrigin.X + Ext.X, FluidOrigin.Y + Ext.Y, FluidOrigin.Z + Ext.Z, 1.f));
			VolumeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.70f, 0.55f, 0.40f, 1.f));
			VolumeMID->SetVectorParameterValue(TEXT("AtlasDims"), FLinearColor(AtlasCols, AtlasRows, FNz, 0.f));
			VolumeMID->SetScalarParameterValue(TEXT("DensityScale"), 0.045f);
			if (VolAtlasTex) VolumeMID->SetTextureParameterValue(TEXT("AtlasTex"), VolAtlasTex);
			VolumeBox->SetMaterial(0, VolumeMID);
		}
	}
	// ── QA 命令行开关：-SbNoVol 隐藏体积尘盒；-SbNoTwister 隐藏细丝/薄纱/漏斗（用于对照截屏定位来源）──
	if (FParse::Param(FCommandLine::Get(), TEXT("SbNoVol"))) VolumeBox->SetVisibility(false);
	if (FParse::Param(FCommandLine::Get(), TEXT("SbNoTwister")))
	{
		if (TwisterISM) TwisterISM->SetVisibility(false);
		if (VeilISM) VeilISM->SetVisibility(false);
		if (FunnelMesh) FunnelMesh->SetVisibility(false);
	}
	UE_LOG(LogTemp, Display, TEXT("[FR-SANDBOX] fluid %dx%dx%d=%d cells cell=%.0fx%.0fx%.0fcm boxMin=(%.0f,%.0f,%.0f) atlas=%dx%d (rows=%d)"),
		FNx, FNy, FNz, Total, FCellCm, FCellCm, FCellZCm, FluidOrigin.X, FluidOrigin.Y, FluidOrigin.Z, AtlasW, AtlasH, AtlasRows);
}

// 函数：AFuelSandboxActor::SampleFluidVel —— 以网格浮点坐标对速度场 (Fu,Fv,Fw) 做三线性插值；内部 Tri lambda 对任意标量场按 X→Y→Z 依次 Lerp 8 个角点 ──
FVector AFuelSandboxActor::SampleFluidVel(float FX, float FY, float FZ) const
{
	FX = FMath::Clamp(FX, 0.f, FNx - 1.001f);
	FY = FMath::Clamp(FY, 0.f, FNy - 1.001f);
	FZ = FMath::Clamp(FZ, 0.f, FNz - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY), K = static_cast<int32>(FZ);
	const float TX = FX - I, TY = FY - J, TZ = FZ - K;
	const int32 I1 = FMath::Min(I + 1, FNx - 1), J1 = FMath::Min(J + 1, FNy - 1), K1 = FMath::Min(K + 1, FNz - 1);
	// ── Tri：对单个标量场 8 个角点做三线性插值（先 4 条 X 边，再 2 条 Y 边，最后 Z）──
	auto Tri = [&](const TArray<float>& F) -> float
	{
		const float C00 = FMath::Lerp(F[FIdx(I, J, K)], F[FIdx(I1, J, K)], TX);
		const float C01 = FMath::Lerp(F[FIdx(I, J1, K)], F[FIdx(I1, J1, K)], TX);
		const float C10 = FMath::Lerp(F[FIdx(I, J, K1)], F[FIdx(I1, J, K1)], TX);
		const float C11 = FMath::Lerp(F[FIdx(I, J1, K1)], F[FIdx(I1, J1, K1)], TX);
		return FMath::Lerp(FMath::Lerp(C00, C01, TY), FMath::Lerp(C10, C11, TY), TZ);
	};
	return FVector(Tri(Fu), Tri(Fv), Tri(Fw));
}

// 函数：AFuelSandboxActor::SampleFluidDensity —— 以网格浮点坐标对尘密度场 Fd 做三线性插值 ──
float AFuelSandboxActor::SampleFluidDensity(float FX, float FY, float FZ) const
{
	FX = FMath::Clamp(FX, 0.f, FNx - 1.001f);
	FY = FMath::Clamp(FY, 0.f, FNy - 1.001f);
	FZ = FMath::Clamp(FZ, 0.f, FNz - 1.001f);
	const int32 I = static_cast<int32>(FX), J = static_cast<int32>(FY), K = static_cast<int32>(FZ);
	const float TX = FX - I, TY = FY - J, TZ = FZ - K;
	const int32 I1 = FMath::Min(I + 1, FNx - 1), J1 = FMath::Min(J + 1, FNy - 1), K1 = FMath::Min(K + 1, FNz - 1);
	const float C00 = FMath::Lerp(Fd[FIdx(I, J, K)], Fd[FIdx(I1, J, K)], TX);
	const float C01 = FMath::Lerp(Fd[FIdx(I, J1, K)], Fd[FIdx(I1, J1, K)], TX);
	const float C10 = FMath::Lerp(Fd[FIdx(I, J, K1)], Fd[FIdx(I1, J, K1)], TX);
	const float C11 = FMath::Lerp(Fd[FIdx(I, J1, K1)], Fd[FIdx(I1, J1, K1)], TX);
	return FMath::Lerp(FMath::Lerp(C00, C01, TY), FMath::Lerp(C10, C11, TY), TZ);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StartFluidJob / RunFluidJob / StepFluid（P66 分帧预算切片版）
// 作用：32×32×16 3D 欧拉尘气解算原先在一帧内做完（≈11ms，10Hz 一次，日志 EMA fluid=10.8~11.5ms）。P66 拆成 7 个可恢复阶段，
//   每 Tick 由 Tick 用 RunFluidJob(~2ms 预算) 推进；行游标 FluidRowIdx = K*FNy+J（0..FNz*FNy-1 共 512 行）：
//     阶段 0 速度半拉格朗日自对流 → 完成时 Fu/Fv/Fw = FuT/FvT/FwT
//     阶段 1 强迫：解析龙卷风场耦合 + 浮力 + 湍流泵浦
//     阶段 2 涡量约束（Fedkiw 2001，仅内部格 K=1..FNz-2、J=1..FNy-2）
//     阶段 3 速度散度 → Fdiv，清零 Fp
//     阶段 4 Jacobi 泊松 5 次迭代（FluidIter 0..4；每扫完 512 行 Fp = FpT）
//     阶段 5 压力投影（内部格减压力梯度 + 盒壁/底面固壁条件）
//     阶段 6 尘密度：半拉格朗日对流 + 沉降 + 耗散 + 底部/壁面发射 → 完成时 Fd = FdT，记 FluidLastMs/FluidEmaMs
//   计算公式与原版逐格一致；StepFluid(Dt) 保留为同步包装（InitFluid / 预热用：无预算限制一次跑完）。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StartFluidJob(float Dt)
{
	FluidJob = EFluidJob::Step;
	FluidPhase = 0;
	FluidIter = 0;
	FluidRowIdx = 0;
	FluidJobDt = FMath::Min(Dt, 0.09f);
	FluidJobElapsedMs = 0.f;
}

bool AFuelSandboxActor::RunFluidJob(float BudgetMs)
{
	if (FluidJob == EFluidJob::Idle) return true;
	const double T0 = FPlatformTime::Seconds();
	double LastT = T0;
	auto Flush = [&]() { const double Now = FPlatformTime::Seconds(); FluidJobElapsedMs += static_cast<float>((Now - LastT) * 1000.0); LastT = Now; };
	auto OutOfBudget = [&]() { return static_cast<float>((FPlatformTime::Seconds() - T0) * 1000.0) > BudgetMs; };
	const float Dt = FluidJobDt;
	const float InvX = 1.f / FCellCm, InvZ = 1.f / FCellZCm;
	const int32 Rows = FNz * FNy;

	if (FluidPhase == 0)
	{
		// 1) Semi-Lagrangian self-advection of velocity.
		while (FluidRowIdx < Rows)
		{
			const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Gx = I - Fu[Idx] * Dt * InvX;
				const float Gy = J - Fv[Idx] * Dt * InvX;
				const float Gz = K - Fw[Idx] * Dt * InvZ;
				// ── 1) 速度半拉格朗日自对流：按本格速度回溯到 Gx/Gy/Gz 采样旧速度写临时数组，循环后整体拷回 ──
				const FVector V = SampleFluidVel(Gx, Gy, Gz);
				FuT[Idx] = V.X; FvT[Idx] = V.Y; FwT[Idx] = V.Z;
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		Fu = FuT; Fv = FvT; Fw = FwT;
		FluidPhase = 1; FluidRowIdx = 0;
	}
	if (FluidPhase == 1)
	{
		// 2) Forcing: tornado flow relaxes the box field toward the analytical twister near the bottom + buoyancy + ambient gust.
		while (FluidRowIdx < Rows)
		{
			const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const FVector P(FluidOrigin.X + I * FCellCm, FluidOrigin.Y + J * FCellCm, FluidOrigin.Z + K * FCellZCm);
				// ── 2) 强迫项：取解析龙卷风速度场；耦合权重 = min(1,Dt×2.4)×(0.35+0.65×(1-高度占比)) ──
				const FVector Flow = TwisterFlowAt(P);
				const float ZFrac = static_cast<float>(K) / (FNz - 1);
				const float Coupling = FMath::Min(1.f, Dt * 2.4f) * (0.35f + 0.65f * (1.f - ZFrac));
				Fu[Idx] += (Flow.X - Fu[Idx]) * Coupling;
				Fv[Idx] += (Flow.Y - Fv[Idx]) * Coupling;
				Fw[Idx] += (Flow.Z - Fw[Idx]) * Coupling;
				// ── 浮力 + 湍流泵浦：尘密度上浮 260×Dens，叠加 90×时空正弦余弦扰动 ──
				const float Dens = Fd[Idx];
				Fw[Idx] += Dt * (260.f * Dens + 90.f * FMath::Sin(P.X * 0.0041f + SimTime * 2.6f) * FMath::Cos(P.Y * 0.0037f - SimTime * 2.1f));
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		FluidPhase = 2; FluidRowIdx = 0;
	}
	if (FluidPhase == 2)
	{
		// 3) Vorticity confinement (Fedkiw 2001) to keep the swirl filamentary.
		const float Eps = 2.4f;
		const int32 RowsV = (FNz - 2) * (FNy - 2);
		while (FluidRowIdx < RowsV)
		{
			const int32 K = 1 + FluidRowIdx / (FNy - 2), J = 1 + FluidRowIdx % (FNy - 2);
			for (int32 I = 1; I < FNx - 1; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Cx = ((Fw[FIdx(I, J + 1, K)] - Fw[FIdx(I, J - 1, K)]) * 0.5f * InvX - (Fv[FIdx(I, J, K + 1)] - Fv[FIdx(I, J, K - 1)]) * 0.5f * InvZ);
				const float Cy = ((Fu[FIdx(I, J, K + 1)] - Fu[FIdx(I, J, K - 1)]) * 0.5f * InvZ - (Fw[FIdx(I + 1, J, K)] - Fw[FIdx(I - 1, J, K)]) * 0.5f * InvX);
				const float Cz = ((Fv[FIdx(I + 1, J, K)] - Fv[FIdx(I - 1, J, K)]) * 0.5f * InvX - (Fu[FIdx(I, J + 1, K)] - Fu[FIdx(I, J - 1, K)]) * 0.5f * InvX);
				// ── 3) 涡量约束：径向向外（相对龙卷风轴）+Nz=0.15 代理法线 N，加速度 ε×(N×curl)×60 单轴夹 ±900 后×Dt 累加 ──
				const float Mag = FMath::Sqrt(Cx * Cx + Cy * Cy + Cz * Cz);
				if (Mag > 1.e-5f)
				{
					const float PLx = FluidOrigin.X + I * FCellCm - TornadoXY.X, PLy = FluidOrigin.Y + J * FCellCm - TornadoXY.Y;
					const float PR = FMath::Sqrt(PLx * PLx + PLy * PLy) + 1.f;
					const float Nx = PLx / PR, Ny = PLy / PR, Nz = 0.15f;
					const float Fx = Eps * (Ny * Cz - Nz * Cy) * 60.f;
					const float Fy = Eps * (Nz * Cx - Nx * Cz) * 60.f;
					const float Fz = Eps * (Nx * Cy - Ny * Cx) * 60.f;
					Fu[Idx] += FMath::Clamp(Fx, -900.f, 900.f) * Dt;
					Fv[Idx] += FMath::Clamp(Fy, -900.f, 900.f) * Dt;
					Fw[Idx] += FMath::Clamp(Fz, -900.f, 900.f) * Dt;
				}
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		FluidPhase = 3; FluidRowIdx = 0;
	}
	if (FluidPhase == 3)
	{
		// 4a) Divergence (right-hand side of the Poisson solve) and pressure reset.
		while (FluidRowIdx < Rows)
		{
			const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				float Dx = 0.f, Dy = 0.f, Dz = 0.f;
				// ── 4a) 速度散度：内部中心差分，X/Y 边界单侧；Fdiv 存 -(散度) 作为泊松右端项，压力清零 ──
				if (I > 0 && I < FNx - 1) Dx = (Fu[Idx + 1] - Fu[Idx - 1]) * 0.5f;
				else if (I == FNx - 1) Dx = -Fu[Idx];
				else Dx = Fu[Idx];
				if (J > 0 && J < FNy - 1) Dy = (Fv[Idx + FNx] - Fv[Idx - FNx]) * 0.5f;
				else if (J == FNy - 1) Dy = -Fv[Idx];
				else Dy = Fv[Idx];
				if (K > 0 && K < FNz - 1) Dz = (Fw[Idx + FNx * FNy] - Fw[Idx - FNx * FNy]) * 0.5f;
				else if (K == FNz - 1) Dz = -Fw[Idx];
				else Dz = Fw[Idx];
				Fdiv[Idx] = -(Dx + Dy + Dz);
				Fp[Idx] = 0.f;
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		FluidPhase = 4; FluidIter = 0; FluidRowIdx = 0;
	}
	if (FluidPhase == 4)
	{
		// 4b) Jacobi Poisson, 5 iterations.
		// P75：Jacobi 泊松迭代 5→3 次（体积尘气软边 raymarch，3 次压力投影观感几乎一致，省 40% 该阶段 CPU）
		while (FluidIter < 3)
		{
			while (FluidRowIdx < Rows)
			{
				const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
				for (int32 I = 0; I < FNx; ++I)
				{
					const int32 Idx = FIdx(I, J, K);
					float Sum = 0.f; int32 Cnt = 0;
					if (I > 0) { Sum += Fp[Idx - 1]; ++Cnt; }
					if (I < FNx - 1) { Sum += Fp[Idx + 1]; ++Cnt; }
					if (J > 0) { Sum += Fp[Idx - FNx]; ++Cnt; }
					if (J < FNy - 1) { Sum += Fp[Idx + FNx]; ++Cnt; }
					if (K > 0) { Sum += Fp[Idx - FNx * FNy]; ++Cnt; }
					if (K < FNz - 1) { Sum += Fp[Idx + FNx * FNy]; ++Cnt; }
					FpT[Idx] = (Sum - Fdiv[Idx]) / FMath::Max(Cnt, 1);
				}
				++FluidRowIdx;
				if (OutOfBudget()) { Flush(); return false; }
			}
			Fp = FpT;
			++FluidIter;
			FluidRowIdx = 0;
		}
		FluidPhase = 5; FluidIter = 0; FluidRowIdx = 0;
	}
	if (FluidPhase == 5)
	{
		// 4c) Pressure projection + hard wall conditions.
		while (FluidRowIdx < Rows)
		{
			const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				// ── 4c) 压力投影：内部格减去压力中心差分梯度；盒侧 X/Y 法向速度与底面 Z 速度强制为 0（固壁，顶部开放）──
				if (I > 0 && I < FNx - 1) Fu[Idx] -= 0.5f * (Fp[Idx + 1] - Fp[Idx - 1]);
				if (J > 0 && J < FNy - 1) Fv[Idx] -= 0.5f * (Fp[Idx + FNx] - Fp[Idx - FNx]);
				if (K > 0 && K < FNz - 1) Fw[Idx] -= 0.5f * (Fp[Idx + FNx * FNy] - Fp[Idx - FNx * FNy]);
				if (I == 0 || I == FNx - 1) Fu[Idx] = 0.f;
				if (J == 0 || J == FNy - 1) Fv[Idx] = 0.f;
				if (K == 0) Fw[Idx] = 0.f;
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		FluidPhase = 6; FluidRowIdx = 0;
	}
	if (FluidPhase == 6)
	{
		// 5) Dust density: semi-Lagrangian advection with settling, dissipation, emission.
		const float Settle = 130.f;
		while (FluidRowIdx < Rows)
		{
			const int32 K = FluidRowIdx / FNy, J = FluidRowIdx % FNy;
			for (int32 I = 0; I < FNx; ++I)
			{
				const int32 Idx = FIdx(I, J, K);
				const float Gx = I - Fu[Idx] * Dt * InvX;
				const float Gy = J - Fv[Idx] * Dt * InvX;
				const float Gz = K - (Fw[Idx] - Settle) * Dt * InvZ;
				const float D = SampleFluidDensity(Gx, Gy, Gz) * (1.f - Dt * 0.85f);
				const FVector P(FluidOrigin.X + I * FCellCm, FluidOrigin.Y + J * FCellCm, FluidOrigin.Z + K * FCellZCm);
				const float ZRel = P.Z - TornadoBaseZ;
				const float R = FMath::Sqrt(FMath::Square(P.X - TornadoXY.X) + FMath::Square(P.Y - TornadoXY.Y));
				float Emit = 0.f;
				if (K <= 2)
				{
					// ── 底部（K≤2）发射：漏斗底部环带 R≈700cm 高斯 Collar×0.55 最强，叠加半径 3400cm 高斯 Skirt×0.22×0.35 ──
					const float Collar = FMath::Exp(-FMath::Square((R - 700.f) / 1100.f));
					const float Skirt = FMath::Exp(-FMath::Square(R / 3400.f)) * 0.22f;
					Emit = (0.55f * Collar + Skirt * 0.35f) * (K == 0 ? 1.f : 0.55f);
				}
				else if (K >= 3 && K <= 12 && ZRel > 200.f)
				{
					// ── 壁面上升带：按高度占比 T 算漏斗半径剖面 Rw，在 R≈0.78Rw 处高斯发射 0.42×Belt×(1-0.4T) ──
					const float T = FMath::Clamp(ZRel / TornadoHeightCm, 0.f, 1.2f);
					const float Rw = TornadoR0Cm * (0.34f + 0.90f * FMath::Pow(T, 0.58f) + 0.8f * FMath::Pow(T, 6.f));
					const float Belt = FMath::Exp(-FMath::Square((R - Rw * 0.78f) / FMath::Max(Rw * 0.42f, 260.f)));
					Emit = 0.42f * Belt * (1.f - T * 0.4f);
				}
				float Dn = FMath::Clamp(D + Emit * Dt, 0.f, 1.5f);
				if (J == 0 || J == FNy - 1 || I == 0 || I == FNx - 1) Dn *= 0.5f;
				FdT[Idx] = Dn;
			}
			++FluidRowIdx;
			if (OutOfBudget()) { Flush(); return false; }
		}
		Fd = FdT;
		Flush();
		FluidLastMs = FluidJobElapsedMs;
		FluidEmaMs = 0.9f * FluidEmaMs + 0.1f * FluidLastMs;
		FluidJob = EFluidJob::Idle;
		return true;
	}
	// 预算耗尽但阶段切换后还没开始扫新阶段（阶段切换本身几乎不耗时）→ 保持作业活跃，下帧继续
	Flush();
	return false;
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::StepFluid —— 兼容旧调用（InitFluid 预热 / 测试）：无预算限制，一次跑完整个流体步进 ──
// ----------------------------------------------------------------------------
void AFuelSandboxActor::StepFluid(float Dt)
{
	StartFluidJob(Dt);
	RunFluidJob(1.0e9f);
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UploadVolumeAtlas
// 作用：把 16 层尘密度切片排成 8×2 的 BGRA8 图集并上传 GPU（详见文件头）；顺带统计 FluidMean/FluidMax 供诊断使用。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UploadVolumeAtlas()
{
	if (!VolAtlasTex) return;
	const int32 RowBytes = AtlasW * 4;
	for (int32 K = 0; K < FNz; ++K)
	{
		const int32 TileRow = K / AtlasCols, TileCol = K % AtlasCols;
		// ── 高度软边：顶层 4 层与最底 1.5 层 Smooth01 淡出；X/Y 各 6 格淡出——避免光线步进时露出盒子的矩形轮廓 ──
		const float FadeZ = Smooth01((FNz - 1 - K) / 4.0f) * Smooth01((K + 0.5f) / 1.5f);
		for (int32 J = 0; J < FNy; ++J)
		{
			uint8* RowPtr = AtlasPixels.GetData() + ((TileRow * FNy + J) * AtlasW + TileCol * FNx) * 4;
			const float FadeY = Smooth01(FMath::Min(J, FNy - 1 - J) / 6.f);
			for (int32 I = 0; I < FNx; ++I)
			{
				const float FadeX = Smooth01(FMath::Min(I, FNx - 1 - I) / 6.f);
				// Soft box walls so the raymarch volume never shows a rectangular silhouette against the sky.
				const float D = FMath::Clamp(Fd[FIdx(I, J, K)], 0.f, 1.f) * FadeX * FadeY * FadeZ;
				const uint8 B = static_cast<uint8>(D * 255.f + 0.5f);
				RowPtr[I * 4 + 0] = B; RowPtr[I * 4 + 1] = B; RowPtr[I * 4 + 2] = B; RowPtr[I * 4 + 3] = 255;
			}
		}
	}
	// ── 上传整张图集到 GPU（每行 AtlasW×4 字节）；随后遍历 Fd 计算均值与最大值 ──
	VolAtlasTex->UpdateTextureRegions(0, 1, &AtlasRegion, RowBytes, 4, AtlasPixels.GetData(), [](uint8*, const FUpdateTextureRegion2D*) {});
	FluidMean = 0.f; FluidMax = 0.f;
	for (float D : Fd) { FluidMean += D; FluidMax = FMath::Max(FluidMax, D); }
	FluidMean /= FMath::Max(1, Fd.Num());
}

// ----------------------------------------------------------------------------
// 函数：AFuelSandboxActor::UploadSandMesh
// 作用：按当前沙厚场刷新 121×121 显示网格并上传（详见文件头）：边缘/赛道处隐藏顶点沉入地下、可见顶点按沙厚隆起并加
//   1.3cm 正向抬升避免与地面 Z 冲突，法线由高度场差分或地形法线给出。
// ----------------------------------------------------------------------------
void AFuelSandboxActor::UploadSandMesh()
{
	const int32 VN = DispVertsPerSide;
	const int32 VCount = VN * VN;
	// P79：复用成员暂存 Hs，Z 直接写 DispVerts，省去每次刷新两块动态数组分配
	if (DispScratchH.Num() != VCount) DispScratchH.SetNumUninitialized(VCount);
	TArray<float>& Hs = DispScratchH;
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			const FVector& Cached = DispVerts[Idx];
			const float H = SampleSandH(Cached.X, Cached.Y);
			// ── 边缘 7 格淡出权重；可见度 T = Smooth01((H-0.25)/3.0)×Edge，H 为负或极薄时 T=0；赛道上（DispRoad>0.22）或极边缘 T 强制 0 ──
			const float Edge = Smooth01(FMath::Min(FMath::Min(I, VN - 1 - I), FMath::Min(J, VN - 1 - J)) / 7.f);
			// Ramp the rim down below the ground so deposits feather out instead of ending in a 1.6 cm ledge.
			float T = Smooth01((H - 0.25f) / 3.0f) * Edge;
			if (DispRoad[Idx] > 0.22f || Edge < 0.04f) T = 0.f;
			const bool bHide = T <= 0.001f;
			Hs[Idx] = bHide ? -260.f : H;
			// ── Z 偏移随 T 从 -7cm（藏到地面下）过渡到 +1.3cm（略高于地面）；最终顶点 Z = 基高 + H×T + ZOff（不可见时=基高-260）──
			const float ZOff = FMath::Lerp(-7.f, 1.3f, T);
			DispVerts[Idx].Z = DispBaseZ[Idx] + (bHide ? -260.f : H * T + ZOff);
		}
	}
	// Normals from the height field (hidden verts use terrain normal).
	// ── 法线：深度隐藏顶点（Hs<-100）用地形 NormalAt；其余由左右/上下相邻高度差分（至少夹 -50cm）得 (-dH/dx,-dH/dy,1) 归一化 ──
	const float StepCm = SandSpanCm / DispN;
	for (int32 J = 0; J < VN; ++J)
	{
		for (int32 I = 0; I < VN; ++I)
		{
			const int32 Idx = J * VN + I;
			if (Hs[Idx] < -100.f)
			{
				DispNormals[Idx] = FFuelTerrain::NormalAt(DispVerts[Idx].X, DispVerts[Idx].Y);
				continue;
			}
			const int32 IL = FMath::Max(I - 1, 0), IR = FMath::Min(I + 1, VN - 1);
			const int32 JD = FMath::Max(J - 1, 0), JU = FMath::Min(J + 1, VN - 1);
			const float HL = FMath::Max(Hs[J * VN + IL], -50.f), HR = FMath::Max(Hs[J * VN + IR], -50.f);
			const float HD = FMath::Max(Hs[JD * VN + I], -50.f), HU = FMath::Max(Hs[JU * VN + I], -50.f);
			const float DX = (HR - HL) / FMath::Max(1, IR - IL) / StepCm;
			const float DY = (HU - HD) / FMath::Max(1, JU - JD) / StepCm;
			DispNormals[Idx] = FVector(-DX, -DY, 1.f).GetSafeNormal();
		}
	}
	// ── 上传更新后的顶点/法线/UV/颜色/切线到沙床 ProceduralMesh ──
	SandMesh->UpdateMeshSection_LinearColor(0, DispVerts, DispNormals, DispUVs, DispColors, DispTangents);
}
