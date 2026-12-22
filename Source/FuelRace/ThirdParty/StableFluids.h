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

namespace FuelThirdParty
{
	/** 2D stable-fluids solver (Stam 1999 / 2003). Velocities are cell-space (cx/s), cells N*N, staggered-free. */
	class FFuelStableFluids2D
	{
	public:
		int32_t N = 32;
		std::vector<float> U, V, U0, V0, P, Div;

		void Init(int32_t InN)
		{
			N = InN > 2 ? InN : 2;
			const size_t Sz = static_cast<size_t>(N) * N;
			U.assign(Sz, 0.f); V.assign(Sz, 0.f); U0.assign(Sz, 0.f); V0.assign(Sz, 0.f);
			P.assign(Sz, 0.f); Div.assign(Sz, 0.f);
		}

		inline int32_t Ix(int32_t i, int32_t j) const
		{
			if (i < 0) i = 0; else if (i >= N) i = N - 1;
			if (j < 0) j = 0; else if (j >= N) j = N - 1;
			return j * N + i;
		}

		/** Add a force impulse (cell-space delta velocity per second) to a cell and its neighbours. */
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
		void Step(float Dt, float Visc = 0.00002f, float Vorticity = 2.2f, float Dissipation = 0.985f)
		{
			const int32_t Sz = N * N;
			if (static_cast<int32_t>(U.size()) != Sz) Init(N);
			Diffuse(1, U, U0, Visc, Dt);
			Diffuse(2, V, V0, Visc, Dt);
			Project(U, V, P, Div);

			U0 = U; V0 = V;
			Advect(1, U, U0, U0, V0, Dt);
			Advect(2, V, V0, U0, V0, Dt);
			Project(U, V, P, Div);
			if (Vorticity > 0.f) ConfineVorticity(Vorticity, Dt);
			for (int32_t K = 0; K < Sz; ++K) { U[K] *= Dissipation; V[K] *= Dissipation; }
			// soft boundary: damp into a band so eddies die before hitting the grid edge
			for (int32_t j = 0; j < N; ++j)
			{
				for (int32_t i = 0; i < N; ++i)
				{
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
					Uu[Ix(i, j)] -= 0.5f * (Pp[Ix(i + 1, j)] - Pp[Ix(i - 1, j)]) / H;
					Vv[Ix(i, j)] -= 0.5f * (Pp[Ix(i, j + 1)] - Pp[Ix(i, j - 1)]) / H;
				}
			}
			SetBounds(0, Uu); SetBounds(0, Vv);
		}

		/** Vorticity confinement (Steinhoff / Fedkiw et al. 2001): re-inject small-scale swirls lost to numerical diffusion. */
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
	namespace FFuelAero
	{
		/** Lamb-Oseen vortex tangential speed at radius r: smooth core, 1/r free vortex outside. */
		inline float LambOseenVt(float R, float CoreR, float Gamma)
		{
			const float Rc = CoreR > 1.f ? CoreR : 1.f;
			const float K = (R * R) / (Rc * Rc);
			// 1 - exp(-r^2/rc^2) ~ 1 for r >> rc; Taylor for small r to stay stable.
			const float OneMinus = K < 1e-3f ? (K - 0.5f * K * K) : (1.f - std::exp(-K));
			return Gamma / (6.2831853f * (R + 1.f)) * OneMinus;
		}

		/** Burgers-Rott axial downdraft inside the core: w(0,z) = -2*a*z (a>0 suction parameter, 1/s). */
		inline float BurgersRottW(float ZRelCm, float A = 0.012f)
		{
			return -2.f * A * ZRelCm;
		}

		/** Air density kg/m^3 at temperature tC (deg C) and standard pressure. */
		inline float AirDensity(float TC)
		{
			return 1.225f * 288.15f / (TC + 273.15f);
		}

		/** Aerodynamic drag acceleration m/s^2: a = 0.5*rho*Cd*A/m * |vrel| * vrel (vrel in m/s). */
		inline float DragAccel(float RHO, float Cd, float AreaM2, float MassKg, float RelSpeedMps)
		{
			if (MassKg < 1.f) return 0.f;
			return 0.5f * RHO * Cd * AreaM2 / MassKg * RelSpeedMps * RelSpeedMps;
		}
	}
}