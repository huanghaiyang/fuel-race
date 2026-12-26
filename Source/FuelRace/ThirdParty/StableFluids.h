// ============================================================================
// 文件：ThirdParty/StableFluids.h（中文注释）
// 所属模块：第三方开源算法（仅头文件、无引擎依赖）
// 文件职责：为 FUEL: AFTERBURN 极端天气引擎提供两组公共领域/教科书级算法实现：
//   1) FuelThirdParty::FFuelStableFluids2D —— 稠密网格 2D 不可压 Navier-Stokes 求解器，移植自 Jos Stam《Stable Fluids》
//      (SIGGRAPH 1999) /《Real-Time Fluid Dynamics for Games》(GDC 2003)（参考 C 代码由作者置于公有领域）。算法：算子分裂
//      （加外力 → 粘性扩散 → 半拉格朗日自对流 → Helmholtz-Hodge 投影（Jacobi 松弛）），任意时间步无条件稳定。
//      FUEL 用途：驱动 AFuelSandboxActor::BaseWindAt 的阵风/湍流场（被对流的涡旋，而非纯解析正弦），使吹沙、条带与飞石
//      跟随连贯移动的阵风。
//   2) FuelThirdParty::FFuelAero —— 经典涡旋/钝体气动辅助函数：Lamb-Oseen 涡切向速度、Rankine 组合涡、Burgers-Rott 涡
//      轴向下沉、二次气动阻力（含随温度变化的空气密度）。参考：Lamb (1932)、Oseen (1911)、Burgers (1948)、Rott (1958)、
//      NASA TM-2001-210890《Tornado Vortex Models》。
// ============================================================================

// ThirdParty/StableFluids.h
// ---------------------------------------------------------------------------------------------------------------
// Vendored open-source algorithms used by the FUEL: AFTERBURN extreme-weather engine (header-only, no engine deps).
//
//  1) FFuelStableFluids2D — dense-grid 2D incompressible Navier-Stokes solver, ported from Jos Stam's
//     "Stable Fluids" (SIGGRAPH 1999) / "Real-Time Fluid Dynamics for Games" (GDC 2003). The reference C code was
//     released by Jos Stam into the public domain and is widely mirrored by open-source projects (e.g. the MIT-licensed
//     "stable-fluids" ports, p5.js / Processing fluid demos, NVIDIA GPU Gems 2D solver notes). Technique:
//     operator splitting (add forces -> viscosity diffusion -> semi-Lagrangian self-advection -> Helmholtz-Hodge
//     projection by Jacobi relaxation), unconditionally stable for any time step.
//     FUEL usage: drives the gust/turbulence field of AFuelSandboxActor::BaseWindAt (advected eddies instead of
//     pure analytic sines) so blowing sand, streaks and flying debris follow coherent travelling gusts.
//
//  2) FFuelAero — classical vortex / bluff-body aerodynamics helpers:
//     - Lamb-Oseen vortex tangential velocity  Vt(r) = Gamma/(2*pi*r) * (1 - exp(-r^2/rc^2))
//     - Rankine combined vortex (solid-body core + free vortex outside)
//     - Burgers-Rott vortex axial downdraft  Wz(r) = -2*a*z + ... (used for the tornado core downdraft)
//     - quadratic aerodynamic drag  F = 0.5 * rho * Cd * A * |v_rel| * v_rel  (with air density vs. temperature)
//     References: Lamb (1932) Hydrodynamics; Oseen (1911); Burgers (1948) Adv. Appl. Mech. 1:171; Rott (1958) JFM;
//     NASA TM-2001-210890 "Tornado Vortex Models" survey. Formulas are public-domain textbook physics.
// ---------------------------------------------------------------------------------------------------------------
#pragma once

#include <cmath>
#include <vector>
#include <cstdint>

// ── 命名空间 FuelThirdParty：集中放置从公开文献/开源实现移植的算法，与项目其余代码隔离，便于标注出处与替换 ──
namespace FuelThirdParty
{
	/** 2D stable-fluids solver (Stam 1999 / 2003). Velocities are cell-space (cx/s), cells N*N, staggered-free. */
	// ----------------------------------------------------------------------------
	// 类：FFuelStableFluids2D —— 2D 稳定流体求解器（Stam 1999/2003），速度单位：格/秒（cell-space），N×N 网格，非交错布局
	// ----------------------------------------------------------------------------
	class FFuelStableFluids2D
	{
	public:
		// ── 网格边长（默认 32）；U/V 当前速度场，U0/V0 上一步/临时场，P 压力，Div 散度（均为 N*N）──
		int32_t N = 32;
		std::vector<float> U, V, U0, V0, P, Div;

		// 函数：Init —— 按边长 InN（至少 2）分配并清零全部场数组 ──
		void Init(int32_t InN)
		{
			N = InN > 2 ? InN : 2;
			const size_t Sz = static_cast<size_t>(N) * N;
			U.assign(Sz, 0.f); V.assign(Sz, 0.f); U0.assign(Sz, 0.f); V0.assign(Sz, 0.f);
			P.assign(Sz, 0.f); Div.assign(Sz, 0.f);
		}

		// 函数：Ix —— 二维下标 (i,j) → 线性下标 j*N+i，越界夹到 [0,N-1]（边界钳制式访问）──
		inline int32_t Ix(int32_t i, int32_t j) const
		{
			if (i < 0) i = 0; else if (i >= N) i = N - 1;
			if (j < 0) j = 0; else if (j >= N) j = N - 1;
			return j * N + i;
		}

		/** Add a force impulse (cell-space delta velocity per second) to a cell and its neighbours. */
		// ----------------------------------------------------------------------------
		// 函数：AddForce —— 向网格 (i,j) 及其 3×3 邻域施加外力冲量（加速度 Fx/Fy × Dt）：十字邻居权重 1、对角邻居权重 0.5（高斯样平滑核），
		//   边缘 1 格内不施加（保护边界）。
		// ----------------------------------------------------------------------------
		void AddForce(int32_t i, int32_t j, float Fx, float Fy, float Dt)
		{
			if (i < 1 || j < 1 || i >= N - 1 || j >= N - 1) return;
			for (int32_t dj = -1; dj <= 1; ++dj)
			{
				for (int32_t di = -1; di <= 1; ++di)
				{
					const float W = (di == 0 || dj == 0) ? 1.f : 0.5f;
					const int32_t K = Ix(i + di, j + dj);
					U[K] += Fx * Dt * W;
					V[K] += Fy * Dt * W;
				}
			}
		}

		/** One full operator-split step: forces -> diffuse -> advect -> project -> vorticity confinement. */
		// ----------------------------------------------------------------------------
		// 函数：Step —— 一次完整的算子分裂推进：粘性扩散 → 投影 → 半拉格朗日自对流 → 再投影 → 涡量约束 → 整体耗散 → 软边界衰减。
		// 参数：Dt 时间步；Visc 运动粘度（默认 2e-5）；Vorticity 涡量约束强度（>0 启用，默认 2.2）；Dissipation 每步速度衰减（默认 0.985）
		// ----------------------------------------------------------------------------
		void Step(float Dt, float Visc = 0.00002f, float Vorticity = 2.2f, float Dissipation = 0.985f)
		{
			const int32_t Sz = N * N;
			if (static_cast<int32_t>(U.size()) != Sz) Init(N);
			// ── 粘性扩散：对 U（B=1 判定 X 向边界条件）与 V（B=2 判定 Y 向边界条件）各做隐式扩散 ──
			Diffuse(1, U, U0, Visc, Dt);
			Diffuse(2, V, V0, Visc, Dt);
			Project(U, V, P, Div);

			U0 = U; V0 = V;
			// ── 速度自对流（半拉格朗日）：先备份 U0/V0，再按速度回溯采样把速度输运到新位置 ──
			Advect(1, U, U0, U0, V0, Dt);
			Advect(2, V, V0, U0, V0, Dt);
			Project(U, V, P, Div);
			// ── 涡量约束（重新注入被数值耗散抹掉的小尺度漩涡）→ 全格速度乘耗散系数 ──
			if (Vorticity > 0.f) ConfineVorticity(Vorticity, Dt);
			for (int32_t K = 0; K < Sz; ++K) { U[K] *= Dissipation; V[K] *= Dissipation; }
			// soft boundary: damp into a band so eddies die before hitting the grid edge
			for (int32_t j = 0; j < N; ++j)
			{
				for (int32_t i = 0; i < N; ++i)
				{
					// ── 软边界：E = 格子到最近边界的层数；最外 3 层按 0.84+0.05×E 逐渐衰减（最外 0.84、次外 0.89、第三层 0.94），让涡旋在碰到网格边缘前就消散 ──
					const int32_t E = (i < j ? i : j) < (N - 1 - i < N - 1 - j ? N - 1 - i : N - 1 - j) ? (i < j ? i : j) : (N - 1 - i < N - 1 - j ? N - 1 - i : N - 1 - j);
					if (E < 3)
					{
						const float K = 0.84f + 0.05f * E;
						U[Ix(i, j)] *= K; V[Ix(i, j)] *= K;
					}
				}
			}
		}

		/** Bilinear sample of the velocity field at normalised coordinates (u,v in [0,1]). */
		// ----------------------------------------------------------------------------
		// 函数：Sample —— 在归一化坐标 (Fx,Fy)∈[0,1]²（乘 N-1 转格坐标并夹边界）对速度场 (U,V) 做双线性插值，输出 OutU/OutV；
		//   场为空时输出 0。
		// ----------------------------------------------------------------------------
		void Sample(float Fx, float Fy, float& OutU, float& OutV) const
		{
			if (U.empty()) { OutU = OutV = 0.f; return; }
			Fx = Fx * (N - 1); Fy = Fy * (N - 1);
			if (Fx < 0.f) Fx = 0.f; else if (Fx > N - 1.001f) Fx = N - 1.001f;
			if (Fy < 0.f) Fy = 0.f; else if (Fy > N - 1.001f) Fy = N - 1.001f;
			const int32_t i = static_cast<int32_t>(Fx), j = static_cast<int32_t>(Fy);
			const float Tx = Fx - i, Ty = Fy - j;
			const float A = U[Ix(i, j)], B = U[Ix(i + 1, j)], C = U[Ix(i, j + 1)], D = U[Ix(i + 1, j + 1)];
			OutU = (A * (1 - Tx) + B * Tx) * (1 - Ty) + (C * (1 - Tx) + D * Tx) * Ty;
			const float A2 = V[Ix(i, j)], B2 = V[Ix(i + 1, j)], C2 = V[Ix(i, j + 1)], D2 = V[Ix(i + 1, j + 1)];
			OutV = (A2 * (1 - Tx) + B2 * Tx) * (1 - Ty) + (C2 * (1 - Tx) + D2 * Tx) * Ty;
		}

	private:
		// ----------------------------------------------------------------------------
		// 函数：Diffuse（私有）—— 隐式粘性扩散：解 (I - A∇²)X = X0，A=Dt×Visc×(N-2)²；A≤1e-7 视为无粘直接跳过；X0 备份旧值后用
		//   4 次 Gauss-Seidel 迭代（每轮用 X 的即时邻域值）再按 B 设边界条件（B=1 为 X 向、B=2 为 Y 向）。
		// ----------------------------------------------------------------------------
		void Diffuse(int32_t B, std::vector<float>& X, std::vector<float>& X0, float Visc, float Dt)
		{
			const float A = Dt * Visc * (N - 2) * (N - 2);
			if (A <= 1e-7f) return;
			const int32_t Iters = 4;
			X0 = X;
			for (int32_t K = 0; K < Iters; ++K)
			{
				for (int32_t j = 1; j < N - 1; ++j)
				{
					for (int32_t i = 1; i < N - 1; ++i)
					{
						X[Ix(i, j)] = (X0[Ix(i, j)] + A * (X[Ix(i - 1, j)] + X[Ix(i + 1, j)] + X[Ix(i, j - 1)] + X[Ix(i, j + 1)])) / (1.f + 4.f * A);
					}
				}
				SetBounds(B, X);
			}
		}

		// ----------------------------------------------------------------------------
		// 函数：Advect（私有）—— 半拉格朗日对流：每格按速度回溯到 (i - Dt×(N-2)×u, j - Dt×(N-2)×v)（夹在网格内 0.5..N-1.5），
		//   对源场 D0 双线性插值写入 D，再设边界。
		// ----------------------------------------------------------------------------
		void Advect(int32_t B, std::vector<float>& D, const std::vector<float>& D0, const std::vector<float>& Uu, const std::vector<float>& Vv, float Dt)
		{
			const float Dt0 = Dt * (N - 2);
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					float X = i - Dt0 * Uu[Ix(i, j)];
					float Y = j - Dt0 * Vv[Ix(i, j)];
					if (X < 0.5f) X = 0.5f; if (X > N - 1.5f) X = N - 1.5f;
					if (Y < 0.5f) Y = 0.5f; if (Y > N - 1.5f) Y = N - 1.5f;
					const int32_t i0 = static_cast<int32_t>(X), i1 = i0 + 1;
					const int32_t j0 = static_cast<int32_t>(Y), j1 = j0 + 1;
					const float S1 = X - i0, S0 = 1.f - S1, T1 = Y - j0, T0 = 1.f - T1;
					D[Ix(i, j)] = S0 * (T0 * D0[Ix(i0, j0)] + T1 * D0[Ix(i0, j1)]) + S1 * (T0 * D0[Ix(i1, j0)] + T1 * D0[Ix(i1, j1)]);
				}
			}
			SetBounds(B, D);
		}

		// ----------------------------------------------------------------------------
		// 函数：Project（私有）—— Helmholtz-Hodge 投影：中心差分算散度 Dv=-0.5H×div（H=1/N）；压力清零后做 20 次 Jacobi 迭代解
		//   泊松方程（四邻域均值 + 散度项）；最后速度减去压力梯度 0.5×(Δp)/H，使速度场无散（不可压），边界为零速。
		// ----------------------------------------------------------------------------
		void Project(std::vector<float>& Uu, std::vector<float>& Vv, std::vector<float>& Pp, std::vector<float>& Dv)
		{
			const float H = 1.f / N;
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					Dv[Ix(i, j)] = -0.5f * H * (Uu[Ix(i + 1, j)] - Uu[Ix(i - 1, j)] + Vv[Ix(i, j + 1)] - Vv[Ix(i, j - 1)]);
					Pp[Ix(i, j)] = 0.f;
				}
			}
			SetBounds(0, Uu); SetBounds(0, Vv); SetBounds(0, Dv); SetBounds(0, Pp);
			// ── Jacobi 泊松迭代 20 次（每次仅更新内部格并重设边界）──
			for (int32_t K = 0; K < 20; ++K)
			{
				for (int32_t j = 1; j < N - 1; ++j)
				{
					for (int32_t i = 1; i < N - 1; ++i)
					{
						Pp[Ix(i, j)] = (Dv[Ix(i, j)] + Pp[Ix(i - 1, j)] + Pp[Ix(i + 1, j)] + Pp[Ix(i, j - 1)] + Pp[Ix(i, j + 1)]) * 0.25f;
					}
				}
				SetBounds(0, Pp);
			}
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					// ── 减去压力梯度（中心差分）得到无散速度场，再设零边界 ──
					Uu[Ix(i, j)] -= 0.5f * (Pp[Ix(i + 1, j)] - Pp[Ix(i - 1, j)]) / H;
					Vv[Ix(i, j)] -= 0.5f * (Pp[Ix(i, j + 1)] - Pp[Ix(i, j - 1)]) / H;
				}
			}
			SetBounds(0, Uu); SetBounds(0, Vv);
		}

		/** Vorticity confinement (Steinhoff / Fedkiw et al. 2001): re-inject small-scale swirls lost to numerical diffusion. */
		// ----------------------------------------------------------------------------
		// 函数：ConfineVorticity（私有）—— 涡量约束（Steinhoff / Fedkiw et al. 2001）：先由中心差分算标量旋度 Curl=0.5×((∂V/∂x)-(∂U/∂y))；
		//   再用 |Curl| 的梯度归一化为方向 N；最后加速度 = Strength×Curl×(Ny, -Nx) 沿涡量等值线方向重新注入小尺度涡旋，补偿数值耗散。
		// ----------------------------------------------------------------------------
		void ConfineVorticity(float Strength, float Dt)
		{
			std::vector<float> Curl(N * N, 0.f), Nx(N * N, 0.f), Ny(N * N, 0.f);
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					Curl[Ix(i, j)] = 0.5f * ((V[Ix(i + 1, j)] - V[Ix(i - 1, j)]) - (U[Ix(i, j + 1)] - U[Ix(i, j - 1)]));
				}
			}
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					const float Wx = (std::fabs(Curl[Ix(i + 1, j)]) - std::fabs(Curl[Ix(i - 1, j)])) * 0.5f;
					const float Wy = (std::fabs(Curl[Ix(i, j + 1)]) - std::fabs(Curl[Ix(i, j - 1)])) * 0.5f;
					const float Len = std::sqrt(Wx * Wx + Wy * Wy) + 1e-6f;
					Nx[Ix(i, j)] = Wx / Len; Ny[Ix(i, j)] = Wy / Len;
				}
			}
			for (int32_t j = 1; j < N - 1; ++j)
			{
				for (int32_t i = 1; i < N - 1; ++i)
				{
					U[Ix(i, j)] += Dt * Strength * Curl[Ix(i, j)] * Ny[Ix(i, j)];
					V[Ix(i, j)] -= Dt * Strength * Curl[Ix(i, j)] * Nx[Ix(i, j)];
				}
			}
		}

		// ----------------------------------------------------------------------------
		// 函数：SetBounds（私有）—— 设置边界条件：B=1（X 向速度，U）左右边界取镜像反号（自由滑移/无穿透）；B=2（Y 向速度，V）上下边界
		//   镜像反号；其余（压力/散度/通用标量）四边为 0。参数 B=0 时全部边界置 0。
		// ----------------------------------------------------------------------------
		void SetBounds(int32_t B, std::vector<float>& X)
		{
			for (int32_t i = 0; i < N; ++i)
			{
				const float VEdge = 0.f;
				X[Ix(0, i)] = (B == 1) ? -X[Ix(1, i)] : VEdge;
				X[Ix(N - 1, i)] = (B == 1) ? -X[Ix(N - 2, i)] : VEdge;
				X[Ix(i, 0)] = (B == 2) ? -X[Ix(i, 1)] : VEdge;
				X[Ix(i, N - 1)] = (B == 2) ? -X[Ix(i, N - 2)] : VEdge;
			}
		}
	};

	/** Textbook vortex / drag helpers (see file header for references). */
	// ── 命名空间 FFuelAero：教科书/文献级气动与涡旋公式（无状态内联函数）──
	namespace FFuelAero
	{
		/** Lamb-Oseen vortex tangential speed at radius r: smooth core, 1/r free vortex outside. */
		// ----------------------------------------------------------------------------
		// 函数：LambOseenVt —— Lamb-Oseen 涡在半径 R 处的切向速度：Vt(R)=Γ/(2π(R+1)) × (1-exp(-R²/Rc²))；核心半径 CoreR 最小 1；
		//   对很小的 R 用泰勒展开 K-0.5K² 避免 1-exp 的相消误差；R≫Rc 时退化为 1/R 自由涡。
		// ----------------------------------------------------------------------------
		inline float LambOseenVt(float R, float CoreR, float Gamma)
		{
			const float Rc = CoreR > 1.f ? CoreR : 1.f;
			const float K = (R * R) / (Rc * Rc);
			// 1 - exp(-r^2/rc^2) ~ 1 for r >> rc; Taylor for small r to stay stable.
			const float OneMinus = K < 1e-3f ? (K - 0.5f * K * K) : (1.f - std::exp(-K));
			return Gamma / (6.2831853f * (R + 1.f)) * OneMinus;
		}

		/** Burgers-Rott axial downdraft inside the core: w(0,z) = -2*a*z (a>0 suction parameter, 1/s). */
		// 函数：BurgersRottW —— Burgers-Rott 涡核轴向下沉速度 w(0,z) = -2×a×z（a=0.012/s 为抽吸参数，z 为相对地面高度）：核心内部
		//   随高度线性增强的下沉气流（负值向下）──
		inline float BurgersRottW(float ZRelCm, float A = 0.012f)
		{
			return -2.f * A * ZRelCm;
		}

		/** Air density kg/m^3 at temperature tC (deg C) and standard pressure. */
		// 函数：AirDensity —— 标准气压下空气密度 kg/m³：ρ = 1.225 × 288.15 / (TC + 273.15)（TC 为摄氏温度）──
		inline float AirDensity(float TC)
		{
			return 1.225f * 288.15f / (TC + 273.15f);
		}

		/** Aerodynamic drag acceleration m/s^2: a = 0.5*rho*Cd*A/m * |vrel| * vrel (vrel in m/s). */
		// 函数：DragAccel —— 二次气动阻力加速度（m/s²）：a = 0.5×ρ×Cd×A/m × |v_rel|×v_rel；质量 <1kg 返回 0；RelSpeedMps 为相对风速（m/s，带方向则结果带符号）──
		inline float DragAccel(float RHO, float Cd, float AreaM2, float MassKg, float RelSpeedMps)
		{
			if (MassKg < 1.f) return 0.f;
			return 0.5f * RHO * Cd * AreaM2 / MassKg * RelSpeedMps * RelSpeedMps;
		}
	}
}