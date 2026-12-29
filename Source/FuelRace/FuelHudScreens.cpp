// ============================================================================
// 文件：FuelHudScreens.cpp
// 所属模块：HUD / 菜单界面（标题、加载、菜单背景、赛事选择、地点选择、天体屏幕投影）
// 文件职责：
//   实现 AFuelPlayerController 中非驾驶阶段的界面绘制（全部为 UCanvas 即时绘制）：
//   - DrawTitleBackdrop：标题/加载/无世界页面的背景。P9 优先使用 2K 电影主视觉贴图 /Game/FuelRace/UI/T_TitleKeyArt 做 cover-fit
//     的慢速 Ken-Burns 推镜与平移 + 右上方太阳呼吸光晕 + 两条缓慢漂移的暖色沙尘帘 + 上下暗角；贴图缺失时回退到 P5 程序化沙漠黄昏
//     （天空渐变、确定性哈希星星闪烁、右侧落日渐变光晕、四层带夕阳轮廓光的沙丘剪影由远到近逐列绘制并相互遮挡、暗角）。
//   - DrawLoading：资源加载界面：标题背景压暗 + 品牌/档案角标 + FUEL AFTERBURN 大标题 + 目标文案（进入赛事/自由驾驶/车库/准备沙漠）+
//     底部进度面板：旋转指示环、阶段说明（LOADING/FINALIZING/READY // ENTERING）、大号百分比、带轨道/填充/高光/10% 刻度的进度条，
//     P7：仅当进度>=97% 且 IsEntryResourcesReady()（所有异步任务排空、渲染稳定中）时文字/进度条才变绿显示 READY；底部副说明。
//   - DrawMenuBackdrop：各菜单页的半透明压暗与边缘渐变底（Root 左侧重压暗；Locations/Events 全屏淡压暗 + 左侧重压暗；Options/Garage 保留
//     中央 3D 展厅可见，仅在四周加暗角与左右渐变）。
//   - DrawRoot：主菜单：品牌/档案 + FUEL AFTERBURN 大标题 + 副标题与中文说明 + 世界按需加载提示条（无世界时）+ 5 个菜单项（选中项高亮
//     底/左侧橙条/右侧橙块/说明行）+ 底部按键图例（手柄/键鼠）+ 右下角版本署名。
//   - DrawEvents：赛事选择：顶部 STEP 02/02 位置标题 + 左侧赛事卡片列表（卡片含赛事编号、名称、天气与副标题、元数据（赛段/圈数/公里/金牌）、
//     最佳成绩与三枚奖牌状态圆点；选中卡片有强调色边框与左侧竖条；卡片高度按该地区赛事数量自适应为紧凑/普通两档）+ 右侧详情面板
//     （赛事名、副标题、自动换行简介最多 4 行、距离/赛段或圈数/金牌目标/奖金四个统计格、个人最佳与奖牌、路线小地图子面板、
//     底部按键提示与说明）。
//   - DrawLocations：地点选择：顶部 STEP 01/02 标题 + 左侧两张地区卡（SINAI DESERT 橙 / PRIME RIDGE 青：编号、标签、名称、统计、
//     地形列表、说明、选中勾选块）+ 右侧当前选中地区的路线预览（DrawEventRouteMap 画代表赛事）+ 底部按键图例。
//   - DrawCelestial：把太阳/月亮方向投影到屏幕并绘制 HUD 级天体叠加：太阳按仰角决定可见度与色温（高空近白、低空橙红），由外到内
//     多层大气光晕 + 白热核心 + 低仰角外环，中心远离视口时整体剔除；月亮在日落后按 -Elev/7 渐显，多层冷色光晕 + 月盘 + 月牙缺口阴影；
//     沙暴/雷暴/暴雪天气会按 WeatherAlpha 压暗/隐藏天体。
// ============================================================================

#include "FuelPlayerController.h"
#include "FuelGameMode.h"
#include "FuelWorld.h"
#include "FuelVehicle.h"
#include "FuelSaveGame.h"
#include "FuelGraphics.h"
#include "FuelLoc.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"
#include "Engine/Engine.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "FuelHudInternal.h"


// P5: procedural desert-dusk backdrop for the world-less title / location / event screens. The interactive boot no
// longer spawns AFuelWorld (zero terrain / mesh / texture loads at startup), so there is nothing 3D to render
// behind the menus: this paints sky gradient, stars, a setting sun with layered glow and 4 parallax dune ridges
// with a sunset rim light -- pure canvas tiles/discs, no assets, deterministic and allocation-light.
// ----------------------------------------------------------------------------
// 函数：DrawTitleBackdrop —— 标题/加载等无世界页面的背景绘制：
//   P9 主视觉路径：加载（并缓存）T_TitleKeyArt 贴图，按视口宽高比做 cover-fit 计算 UV 跨度，叠加正弦驱动的慢速缩放/平移（Ken-Burns），
//   再在右上太阳位置叠两层呼吸光晕、两条由 22 段半透明小片组成的横向漂移暖色沙尘帘，最后上下各一条暗角渐变。
//   回退路径（贴图缺失）：P5 程序化沙漠黄昏——天空三层渐变、46 颗哈希位置星星闪烁、右侧低空落日六层光晕、4 层沙丘剪影（每 12px 采样
//   合成正弦山脊 + 靠太阳一侧的夕阳轮廓光）、上下暗角。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawTitleBackdrop(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const float W = P.DW, H = P.DH;
	const float T = (float)FPlatformTime::Seconds();
	// ---- P9 title re-implementation: one 2K cinematic key visual (/Game/FuelRace/UI/T_TitleKeyArt, source
	// ArtSource/UI/T_TitleKeyArt.png) painted cover-fit with a slow Ken-Burns push-in + pan, a breathing sun glow over
	// the key art's sun (top-right) and two slowly drifting warm dust curtains above the horizon. Still zero world /
	// terrain / mesh data at the title: only this single texture is touched. The P5 procedural sunset below stays as
	// the fallback when the asset is missing.
	// ── P9：缓存加载 2K 电影主视觉贴图；按 cover-fit 计算 UV 窗口(USpan/VSpan)，Zoom 在 0.86..0.96 间缓慢呼吸，U0/V0 正弦慢速平移 ──
	static TWeakObjectPtr<UTexture2D> KeyArtCache;
	if (!KeyArtCache.IsValid()) KeyArtCache = LoadObject<UTexture2D>(nullptr, TEXT("/Game/FuelRace/UI/T_TitleKeyArt.T_TitleKeyArt"));
	UTexture2D* KeyArt = KeyArtCache.Get();
	if (KeyArt && KeyArt->GetResource())
	{
		const float ImgAspect = 2048.f / 1152.f;
		const float ViewAspect = W / FMath::Max(1.f, H);
		float USpan = 1.f, VSpan = 1.f;
		if (ViewAspect > ImgAspect) VSpan = ImgAspect / ViewAspect; else USpan = ViewAspect / ImgAspect;
		const float Zoom = 0.86f + 0.10f * (0.5f + 0.5f * FMath::Sin(T * 0.05f));
		USpan *= Zoom; VSpan *= Zoom;
		const float U0 = (0.5f + 0.42f * FMath::Sin(T * 0.031f + 0.4f)) * (1.f - USpan);
		const float V0 = (0.5f + 0.42f * FMath::Sin(T * 0.023f)) * (1.f - VSpan);
		P.Image(KeyArt, 0.f, 0.f, W, H, U0, V0, U0 + USpan, V0 + VSpan);

		const float Pulse = 0.5f + 0.5f * FMath::Sin(T * 0.42f);
		P.Disc(W * 0.925f, H * 0.085f, H * 0.34f, FLinearColor(1.f, 0.66f, 0.34f, 0.026f + 0.020f * Pulse), 40);
		P.Disc(W * 0.925f, H * 0.085f, H * 0.16f, FLinearColor(1.f, 0.80f, 0.52f, 0.030f + 0.022f * Pulse), 36);
		for (int32 i = 0; i < 2; ++i)
		{
			const float Ph = T * (0.020f - 0.007f * (float)i) + (float)i * 1.7f;
			const float Cx = W * (0.32f + 0.36f * (float)i) + FMath::Sin(Ph) * W * 0.10f;
			const float Cy = H * (0.60f + 0.035f * (float)i) + FMath::Sin(Ph * 1.31f + 0.7f) * H * 0.012f;
			const float Cw = W * (0.52f - 0.10f * (float)i);
			const float Ch = H * (0.050f + 0.018f * (float)i);
			const float A0 = 0.028f + 0.012f * FMath::Sin(Ph * 0.9f + 1.3f);
			const int32 Steps = 22;
			for (int32 k = 0; k < Steps; ++k)
			{
				const float u = ((float)k + 0.5f) / (float)Steps;
				const float Env = FMath::Sin(u * PI);
				const float A = A0 * Env * Env;
				if (A > 0.002f) P.Tile(Cx - Cw * 0.5f + Cw * (float)k / (float)Steps, Cy - Ch, Cw / (float)Steps + 0.6f, Ch * 2.f, FLinearColor(1.f, 0.78f, 0.50f, A));
			}
		}
		P.GradVertical(0.f, H - H * 0.32f, W, H * 0.32f, FLinearColor(0.006f, 0.008f, 0.016f, 1.f), 0.f, 0.86f, 16);
		P.GradVertical(0.f, 0.f, W, H * 0.11f, FLinearColor(0.006f, 0.008f, 0.016f, 1.f), 0.45f, 0.f, 10);
		return;
	}

	// ---- fallback: P5 procedural desert-dusk sunset ----
	// ── 回退路径：P5 程序化沙漠黄昏。地平线位于 65.5% 高度处，天空由冷蓝顶部渐变到尘土紫再到贴地琥珀色带 ──
	const float Horizon = H * 0.655f;

	// --- sky: cool zenith -> dusty violet -> hot amber band sitting on the horizon
	P.Tile(0.f, 0.f, W, H, FLinearColor(0.028f, 0.034f, 0.062f, 1.f));
	P.GradVertical(0.f, 0.f, W, Horizon, FLinearColor(0.10f, 0.115f, 0.205f, 1.f), 0.90f, 0.0f, 22);
	P.GradVertical(0.f, Horizon - H * 0.34f, W, H * 0.34f, FLinearColor(0.85f, 0.36f, 0.20f, 1.f), 0.0f, 0.55f, 24);
	P.GradVertical(0.f, Horizon - H * 0.13f, W, H * 0.13f, FLinearColor(1.0f, 0.56f, 0.22f, 1.f), 0.05f, 0.62f, 14);

	// --- stars (upper sky only; deterministic hash positions, gentle twinkle)
	for (int32 i = 0; i < 46; ++i)
	{
		const float fx = FMath::Frac(FMath::Sin((float)i * 12.9898f) * 43758.5453f);
		const float fy = FMath::Frac(FMath::Sin((float)i * 78.233f + 1.7f) * 12543.852f);
		const float sx = fx * W;
		const float sy = fy * fy * H * 0.46f;
		const float tw = 0.55f + 0.45f * FMath::Sin(T * (0.7f + fx * 1.3f) + (float)i);
		P.Disc(sx, sy, 1.1f + 1.3f * FMath::Frac(fx * 7.13f), FLinearColor(0.86f, 0.90f, 1.f, 0.42f * tw), 8);
	}

	// --- setting sun on the right, low over the dunes: layered halo + white-gold core
	// ── 右侧低空落日：由外到内 6 层暖色光晕圆叠加至高亮核 ──
	const float SunX = W * 0.705f;
	const float SunY = Horizon - H * 0.055f;
	const float SunR = H * 0.070f;
	P.Disc(SunX, SunY, SunR * 6.4f, FLinearColor(1.f, 0.42f, 0.16f, 0.055f), 32);
	P.Disc(SunX, SunY, SunR * 3.6f, FLinearColor(1.f, 0.50f, 0.20f, 0.10f), 32);
	P.Disc(SunX, SunY, SunR * 1.95f, FLinearColor(1.f, 0.64f, 0.30f, 0.20f), 28);
	P.Disc(SunX, SunY, SunR * 1.16f, FLinearColor(1.f, 0.78f, 0.46f, 0.50f), 28);
	P.Disc(SunX, SunY, SunR, FLinearColor(1.f, 0.90f, 0.66f, 0.95f), 28);
	P.Disc(SunX, SunY - SunR * 0.12f, SunR * 0.72f, FLinearColor(1.f, 0.97f, 0.86f, 0.9f), 24);

	// --- four dune ridges (far -> near) built column by column; each front layer covers the previous one
	const FLinearColor DuneCol[4] = {
		FLinearColor(0.315f, 0.185f, 0.155f, 1.f),
		FLinearColor(0.185f, 0.110f, 0.100f, 1.f),
		FLinearColor(0.090f, 0.058f, 0.066f, 1.f),
		FLinearColor(0.028f, 0.026f, 0.038f, 1.f) };
	const float DuneBase[4] = { 0.012f, 0.050f, 0.108f, 0.170f }; // fraction of H below the horizon
	const float DuneAmp[4]  = { 0.014f, 0.026f, 0.040f, 0.058f }; // fraction of H
	const float DuneFreq[4] = { 0.0030f, 0.0022f, 0.0016f, 0.00115f };
	const float DuneSpeed[4] = { 0.012f, 0.020f, 0.032f, 0.048f };
	// ── 四层沙丘剪影（由远到近逐层覆盖）：每层按 12px 列宽采样合成山脊线并向下填色，山脊顶部绘制靠近太阳一侧更亮的夕阳轮廓光 ──
	for (int32 L = 0; L < 4; ++L)
	{
		const float BaseY = Horizon + H * DuneBase[L];
		const float Amp = H * DuneAmp[L];
		const float Fq = DuneFreq[L];
		const float Ph = T * DuneSpeed[L] + (float)L * 1.9f;
		for (float x = 0.f; x < W; x += 12.f)
		{
			const float u = x * Fq;
			const float Ridge = BaseY - Amp * (0.62f * FMath::Sin(u + Ph) + 0.26f * FMath::Sin(u * 2.31f + Ph * 0.6f + 1.3f) + 0.12f * FMath::Sin(u * 4.7f - Ph * 0.35f + 0.4f));
			P.Tile(x, Ridge, 12.8f, H - Ridge + 1.f, DuneCol[L]);
			// sunset rim light on the crest, strongest on the sun side
			const float Dx = (x + 6.f - SunX) / (W * 0.24f);
			const float Hl = FMath::Exp(-Dx * Dx) * (0.46f - 0.09f * L);
			if (Hl > 0.01f) P.Tile(x, Ridge, 12.8f, 2.4f, FLinearColor(1.f, 0.62f, 0.32f, Hl));
		}
	}

	// --- vignettes
	P.GradVertical(0.f, H - H * 0.30f, W, H * 0.30f, FLinearColor(0.012f, 0.012f, 0.02f, 1.f), 0.f, 0.72f, 16);
	P.GradVertical(0.f, 0.f, W, H * 0.12f, FLinearColor(0.01f, 0.012f, 0.025f, 1.f), 0.50f, 0.f, 10);
}


// P5: resource loading screen (EFuelFlow::Loading). Shows the deferred-load destination, the current pipeline
// stage caption, a smooth monotonic progress bar with percentage and an animated spinner. Input is locked
// (PlayerTick + MenuInput both ignore input while loading): the player enters play only after FinishLoading().
// ----------------------------------------------------------------------------
// 函数：DrawLoading —— P5 资源加载界面（EFuelFlow::Loading，期间输入被锁定）：
//   以标题背景为底并整体压暗；品牌/档案角标；FUEL AFTERBURN 大标题；按 LoadHudTarget 显示进入目标（赛事名/自由驾驶/车库/准备沙漠）；
//   底部进度面板含：旋转指示环、阶段标题（未到 90% 显示 LOADING，否则 FINALIZING；就绪后显示绿色 READY // ENTERING）、右侧大号百分比、
//   带高光与 10% 刻度线的进度条及游标、底部资源预加载说明。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawLoading —— P59 Forza 风格资源加载界面（EFuelFlow::Loading，期间输入被锁定）：
//   标题背景整体压暗 54%；品牌/档案角标；左侧双橙色斜切块 + 窄体巨号 FUEL + 橙色 AFTERBURN + 实心橙横条；按 LoadHudTarget 显示进入目标；
//   底部切角深墨进度面板（左侧橙条 + 顶部橙细线）：三根脉冲斜切小条（替代旧旋转圆环）+ 阶段说明（LOADING/FINALIZING，就绪后绿色 READY //
//   ENTERING）+ 44 号窄体大号百分比 + 扁平进度条（轨道/填充/6px 斜切游标/10% 刻度）；底部资源预加载说明。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawLoading(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const float W = P.DW, H = P.DH;
	const float T = (float)FPlatformTime::Seconds();
	DrawTitleBackdrop(P, GM);
	P.Tile(0.f, 0.f, W, H, WithA(HC::Ink, 0.54f)); // dim the backdrop so the loading HUD reads clearly
	DrawBrand(P);
	DrawProfile(P, GM);

	const float X = 108.f;
	// ── P59 标题：双橙色斜切块 + 窄体白字 FUEL + 橙色 AFTERBURN + 实心橙横条 ──
	P.Parallelogram(X - 6.f, 162.f, 18.f, 150.f, 36.f, HC::Orange);
	P.Parallelogram(X + 24.f, 162.f, 7.f, 150.f, 36.f, HC::Orange);
	P.Text(TEXT("FUEL"), X + 58.f, 148.f, 150.f, HC::Paper, 5, 0, 4.f, 0.55f);
	P.Text(TEXT("AFTERBURN"), X + 62.f, 314.f, 58.f, HC::Orange, 5, 0, 3.f, 0.55f);
	P.Tile(X + 62.f, 388.f, 420.f, 4.f, HC::Orange);

	FString Dest;
	if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::Event)
	{
		const int32 EI = FMath::Clamp(GM->EventIndex, 0, FFuelEvents::Count() - 1);
		Dest = FFuelLoc::Tf(TEXT("ENTERING  //  %s"), *FFuelLoc::T(FFuelEvents::Get(EI).Name));
	}
	else if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::FreeRide)
	{
		Dest = FFuelLoc::T(TEXT("ENTERING  //  FREE RIDE  ·  PRIME RIDGE"));
	}
	else if (GM->LoadHudTarget == AFuelGameMode::EFuelLoadTarget::Garage)
	{
		Dest = FFuelLoc::T(TEXT("ENTERING  //  GARAGE SHOWROOM"));
	}
	else
	{
		Dest = FFuelLoc::T(TEXT("PREPARING THE DESERT"));
	}
	P.Text(Dest, X + 64.f, 410.f, 26.f, HC::Paper, 5, 0, 2.f, 0.6f);

	// ── 进度条布局：横跨屏幕宽度减去两侧 108 边距，位于底部；Pct 取 LoadShownProgress（平滑单调进度）──
	const float BarX = X, BarW = W - 2.f * X, BarY = H - 152.f;
	const float Pct = FMath::Clamp(GM->LoadShownProgress, 0.f, 1.f);
	// P7: the green READY caption only lights up when the strict entry gate reports every async job drained and the
	// render settle is running (no more "READY" while 60+ compile jobs are still pending).
	const bool bReady = Pct >= 0.97f && GM->IsEntryResourcesReady();
	const FLinearColor AccC = bReady ? HC::Green : HC::Orange;
	P.Panel(BarX - 28.f, BarY - 82.f, BarW + 56.f, 166.f, WithA(HC::Ink, 0.88f), WithA(HC::Paper, 0.14f), 1.2f, 5.f, AccC);
	P.Tile(BarX - 23.f, BarY - 82.f, BarW + 46.f, 2.f, WithA(AccC, 0.85f));

	// ── P59 三根脉冲斜切小条（替代旧旋转指示环）+ 阶段说明 ──
	for (int32 k = 0; k < 3; ++k)
	{
		const float Ph = T * 6.f - (float)k * 0.8f;
		const float A = 0.22f + 0.78f * FMath::Max(0.f, FMath::Sin(Ph));
		P.Parallelogram(BarX + k * 11.f, BarY - 56.f + (1.f - A) * 8.f, 7.f, 22.f, 4.f, WithA(AccC, 0.30f + 0.70f * A));
	}
	const FString Caption = bReady ? FFuelLoc::T(TEXT("READY  //  ENTERING"))
		: FString::Printf(TEXT("%s  //  %s"), (GM->Flow == EFuelFlow::Loading && GM->LoadShownProgress < 0.90f) ? TEXT("LOADING") : TEXT("FINALIZING"), *GM->LoadStageText);
	P.Text(Caption, BarX + 48.f, BarY - 53.f, 17.f, bReady ? HC::Green : HC::Paper, 6, 0, 1.2f, 0.5f);
	P.Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Pct * 100.f)), BarX + BarW, BarY - 68.f, 48.f, AccC, 5, 2, 2.f, 0.6f);

	// progress bar with track, fill, slanted head cursor and 10 % ticks
	// ── 进度条本体：轨道、填充（就绪后变绿）、顶部高光线、右端斜切纸白游标、10 个 10% 等分刻度 ──
	const float TrackH = 12.f;
	P.Tile(BarX, BarY, BarW, TrackH, WithA(HC::Paper, 0.10f));
	if (Pct > 0.001f)
	{
		P.Tile(BarX, BarY, BarW * Pct, TrackH, AccC);
		P.Tile(BarX, BarY, BarW * Pct, 2.f, WithA(FLinearColor::White, 0.35f));
	}
	const float EdgeX = BarX + BarW * Pct;
	P.Parallelogram(FMath::Clamp(EdgeX - 5.f, BarX, BarX + BarW - 8.f), BarY - 6.f, 8.f, TrackH + 12.f, 5.f, WithA(HC::Paper, 0.95f));
	for (int32 i = 1; i < 10; ++i) P.Tile(BarX + BarW * (float)i * 0.1f - 1.f, BarY - 3.f, 2.f, TrackH + 6.f, WithA(HC::Ink, 0.55f));

	const FString Sub = FFuelLoc::T(TEXT("PRELOADING TEXTURES · MESHES · MATERIALS · AUDIO  //  THE WORLD IS BUILT ONLY WHEN YOU PLAY"));
	P.Text(Sub, BarX, BarY + 34.f, 13.f, HC::Dim, 6);
}

// ----------------------------------------------------------------------------
// 函数：DrawMenuBackdrop —— 菜单页背景压暗/渐变遮罩，按 GM->Page 分支：
//   Root：左侧 1180 宽墨色横向渐变 + 上下渐变；Locations：全屏 40% 压暗 + 左侧重压暗 + 上下渐变；
//   Events：全屏 46% 压暗 + 左侧 900 宽重压暗 + 底部渐变；Options：50% 压暗保留 3D 展厅做画质预览 + 上下渐变；
//   其他(Garage)：保留中央 3D 展车清晰，仅上下及左右边缘渐变压暗。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawMenuBackdrop(FFuelHudPainter& P, AFuelGameMode* GM)
{
	const EFuelPage Pg = GM->Page;
	if (Pg == EFuelPage::Root)
	{
		P.GradHorizontal(0.f, 0.f, 1180.f, P.DH, WithA(HC::Ink, 0.90f), true, 32);
		P.GradVertical(0.f, 0.f, P.DW, 140.f, HC::Ink, 0.55f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 130.f, P.DW, 130.f, HC::Ink, 0.0f, 0.65f, 10);
	}
	else if (Pg == EFuelPage::Locations)
	{
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.40f));
		P.GradHorizontal(0.f, 0.f, 980.f, P.DH, WithA(HC::Ink, 0.72f), true, 26);
		P.GradVertical(0.f, P.DH - 130.f, P.DW, 130.f, HC::Ink, 0.0f, 0.62f, 8);
		P.GradVertical(0.f, 0.f, P.DW, 130.f, HC::Ink, 0.55f, 0.0f, 8);
	}
	else if (Pg == EFuelPage::Events)
	{
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.46f));
		P.GradHorizontal(0.f, 0.f, 900.f, P.DH, WithA(HC::Ink, 0.62f), true, 24);
		P.GradVertical(0.f, P.DH - 120.f, P.DW, 120.f, HC::Ink, 0.0f, 0.6f, 8);
	}
	else if (Pg == EFuelPage::Options)
	{
		// Options from the title: keep the live showroom visible around the panels as a quality preview.
		P.Tile(0.f, 0.f, P.DW, P.DH, WithA(HC::Ink, 0.50f));
		P.GradVertical(0.f, 0.f, P.DW, 170.f, HC::Ink, 0.68f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 150.f, P.DW, 150.f, HC::Ink, 0.0f, 0.70f, 10);
	}
	else
	{
		// Garage: keep the live 3D showcase clear in the centre
		P.GradVertical(0.f, 0.f, P.DW, 150.f, HC::Ink, 0.55f, 0.0f, 10);
		P.GradVertical(0.f, P.DH - 150.f, P.DW, 150.f, HC::Ink, 0.0f, 0.62f, 10);
		P.GradHorizontal(0.f, 0.f, 760.f, P.DH, WithA(HC::Ink, 0.55f), true, 22);
		P.GradHorizontal(P.DW, 0.f, -660.f, P.DH, WithA(HC::Ink, 0.5f), true, 20);
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawRoot —— 主菜单：角标/档案；FUEL / AFTERBURN 大标题与橙色分隔线、副标题与固定中文说明行；无世界时显示
//   “WORLD LOADS ON DEMAND // NO SCENE DATA UNTIL YOU ENTER”提示胶囊；随后 5 个菜单项（01..05，选中项带高亮底、左右橙块、更亮字体与
//   对应描述行 Descs[i]）；底部按输入设备绘制按键图例，右下角显示版本署名。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawRoot —— P59 Forza Horizon 风格主菜单：角标/档案；双橙色斜切块 + 窄体巨号 FUEL + 橙色 AFTERBURN + 实心橙横条 + 副标题与中文说明；
//   无世界时斜切深墨提示条（左侧橙条）；5 个菜单项（01..05）：选中项 = 整行实心品牌橙斜切块 + 深墨反白窄体大字 + 右侧深墨方块 + 块下方描述行，
//   未选中项 = 纸白 68% 常规体；底部按键图例（手柄/键鼠）与右下角版本署名。行高 74、起始 y=630。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawRoot(FFuelHudPainter& P, AFuelGameMode* GM)
{
	// P59：左侧墨色横向渐隐遮罩——保证标题与未选中菜单项在明亮沙景/车身上也清晰可读
	P.RoundFill(0.f, 0.f, 980.f, P.DH, 0.f, WithA(HC::Ink, 0.60f), WithA(HC::Ink, 0.0f), false);
	DrawBrand(P);
	DrawProfile(P, GM);

	const float X = 108.f;
	// ── P59 标题：双橙色斜切块 + 窄体白字 FUEL + 橙色 AFTERBURN + 实心橙横条 ──
	P.Parallelogram(X - 6.f, 184.f, 20.f, 196.f, 46.f, HC::Orange);
	P.Parallelogram(X + 32.f, 184.f, 8.f, 196.f, 46.f, HC::Orange);
	P.Text(TEXT("FUEL"), X + 70.f, 168.f, 196.f, HC::Paper, 5, 0, 4.f, 0.55f);
	P.Text(TEXT("AFTERBURN"), X + 74.f, 392.f, 74.f, HC::Orange, 5, 0, 3.f, 0.55f);
	P.Tile(X + 74.f, 494.f, 470.f, 4.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("OPEN-WORLD OFF-ROAD RACING TRIBUTE")), X + 74.f, 512.f, 24.f, HC::Paper, 2, 0, 2.f, 0.65f);
	P.Text(TEXT("原创致敬版  ·  开放地形  ·  极端天气  ·  AI 对手  ·  车辆涂装"), X + 75.f, 550.f, 18.f, HC::Dim, 2, 0, 1.5f);
	if (!GM->World)
	{
		// P5: world-less title screen -- the scene is not loaded until the player commits to play; say so quietly.
		const FString Hint = FFuelLoc::T(TEXT("WORLD LOADS ON DEMAND  //  NO SCENE DATA UNTIL YOU ENTER"));
		const float HintW = P.TextW(Hint, 13, 6) + 52.f;
		P.ChamferFill(X + 8.f, 580.f, HintW, 30.f, 10.f, 0, FLinearColor(0.040f, 0.048f, 0.064f, 0.84f), FLinearColor(0.014f, 0.018f, 0.026f, 0.90f), true);
		P.Tile(X + 8.f, 580.f, 4.f, 30.f, HC::Orange);
		P.Parallelogram(X + 24.f, 590.f, 8.f, 10.f, 4.f, HC::Orange);
		P.Text(Hint, X + 42.f, 587.f, 13.f, WithA(HC::Paper, 0.88f), 6);
	}

	// ── 主菜单 5 个选项各自的描述行（赛事/自由世界/车库/选项/退出桌面）──
	static const TCHAR* Descs[5] =
	{
		TEXT("3 LANDMARK EVENTS  //  CANYON RUSH, STORM CHASE, WHITEOUT"),
		TEXT("2.6 KM OPEN WORLD  //  12 HIDDEN FUEL CACHES  //  4 WEATHER STATES"),
		TEXT("3 OFF-ROAD MACHINES  //  12 LIVERIES  //  LIVE SHOWROOM PREVIEW"),
		TEXT("QUALITY PRESETS  //  RESOLUTION & DISPLAY  //  MOTION BLUR  //  FPS CAP"),
		TEXT("EXIT TO DESKTOP")
	};

	const float StartY = 630.f;
	const float RowH = 74.f;
	// ── 菜单行循环：选中项(RootIndex) = 整行实心品牌橙斜切块（深墨反白窄体大字 + 序号）+ 右侧深墨斜切方块，块下方一行描述；未选中 = 纸白常规体 ──
	for (int32 i = 0; i < 5; ++i)
	{
		const float Y = StartY + i * RowH;
		const bool bSel = (GM->RootIndex == i);
		if (bSel)
		{
			P.Parallelogram(X - 16.f, Y - 12.f, 664.f, 52.f, 14.f, HC::Orange);
			P.Parallelogram(X + 590.f, Y - 2.f, 12.f, 12.f, 5.f, HC::Ink);
			P.Text(FFuelLoc::T(Descs[i]), X + 60.f, Y + 46.f, 13.f, WithA(HC::Paper, 0.84f), 2, 0, 1.2f, 0.55f);
		}
		P.Text(FString::Printf(TEXT("0%d"), i + 1), X + 4.f, Y + 3.f, 18.f, bSel ? WithA(HC::Ink, 0.72f) : WithA(HC::Paper, 0.50f), 6);
		P.Text(GM->GetRootLabel(i), X + 52.f, Y - 6.f, bSel ? 29.f : 27.f, bSel ? HC::Ink : WithA(HC::Paper, 0.86f), bSel ? 5 : 2, 0, bSel ? 0.f : 1.5f, 0.5f);
	}

	// Bottom control legend (switches between keyboard keycaps and Xbox glyphs with the active device)
	const float CY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 108.f, CY, { { TEXT("D-PAD"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("B"), TEXT("BACK") } });
	}
	else
	{
		DrawLegend(P, 108.f, CY, { { TEXT("W"), TEXT("NAVIGATE") }, { TEXT("S"), TEXT("NAVIGATE") }, { TEXT("A"), TEXT("ADJUST") }, { TEXT("D"), TEXT("ADJUST") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("BACK") } });
	}

	P.Text(FFuelLoc::T(TEXT("PRIME RIDGE  //  BUILD 1.1  //  ORIGINAL FAN TRIBUTE")), P.DW - 96.f, CY + 7.f, 13.f, WithA(HC::Paper, 0.42f), 6, 2);
}

// ----------------------------------------------------------------------------
// 函数：DrawEvents —— 赛事选择页：顶部 STEP 02/02 当前地区标题与提示；左侧当前地区赛事卡片列表；右侧选中赛事详情面板。
//   卡片：选中项 88% 墨底 + 赛事强调色 2.2px 边框 + 左侧竖条；含 EVENT xx/xx、赛事名、天气//副标题、元数据（开放赛段为赛段数，
//   闭环为圈数，均含公里数与金牌时间）、最佳成绩（有奖牌时用奖牌色）、右侧三枚金/银/铜奖牌圆点（已获点亮并加外环）。
//   详情：顶部强调色条、地区//赛事编号、赛事名大字、自适应字号副标题、最多 4 行自动换行简介、距离/赛段或圈数/金牌目标/奖金四格统计、
//   个人最佳与奖牌状态、路线小地图子面板（DrawEventRouteMap 标出控制点）、底部按键提示（手柄/键鼠）与对手/氮气说明。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawEvents —— P59 Forza Horizon 风格赛事选择页：顶部双斜切块 + 窄体大标题 SELECT EVENT + 地区与数量说明；
//   左侧赛事卡片列表（切角面板；选中卡 = 实心纸白整块 + 深墨反白文字 + 左侧 8px 赛事强调色实心条，未选中卡 = 深墨半透明 + 纸白字）：
//   含 EVENT xx/xx、赛事名（窄体）、天气//副标题、元数据（赛段/圈数·公里·金牌）、最佳成绩与右下三枚奖牌方块（已获实心奖牌色）；
//   右侧详情面板（右上切角深墨板 + 顶部 5px 强调色整宽条）：赛事名窄体大字、副标题、最多 4 行简介、四个统计格（标签小字 + 窄体大数值）、
//   个人最佳与奖牌方块、右侧路线小地图子面板（顶部强调细线 + DrawEventRouteMap）、底部按键提示与对手/氮气说明。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawEvents(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	const int32 EI = FMath::Clamp(GM->EventIndex, 0, FFuelEvents::Count() - 1);
	const int32 Loc = AFuelGameMode::LocationOfEvent(EI);
	const int32 Count = AFuelGameMode::LocationEventCount(Loc);
	const TCHAR* LocName = (Loc == 1) ? TEXT("PRIME RIDGE") : TEXT("SINAI DESERT");
	const FLinearColor LocAccent = (Loc == 1) ? HC::Cyan : HC::Orange;

	// ── P59 页眉：左侧上下双斜切色块 + 强调色小标题 + 窄体巨号标题 + 等宽说明行 ──
	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, LocAccent);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, LocAccent);
	P.Text(FFuelLoc::Tf(TEXT("STEP 02 / 02  ·  LOCATION: %s"), *FFuelLoc::T(LocName)), 124.f, 96.f, 14.f, LocAccent, 6, 0, 1.2f, 0.5f);
	P.Text(FFuelLoc::T(TEXT("SELECT EVENT")), 122.f, 118.f, 62.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::Tf(TEXT("%d EVENTS IN THIS REGION  //  A / D SWITCHES REGION  //  ESC GOES BACK TO LOCATION"), Count), 126.f, 194.f, 16.f, HC::Dim, 6);

	// ── 左侧赛事卡片列表几何：宽 656，行高按地区赛事数选 150（4 赛以上紧凑）或 204，间距 14 ──
	const float CardX = 84.f, CardW = 656.f, CardTop = 228.f, Gap = 14.f;
	const float CardH = (Count >= 4) ? 150.f : 204.f;
	const bool bCompact = CardH < 180.f;
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		const int32 i = AFuelGameMode::LocationEventAt(Loc, Slot);
		const FFuelEventDef& Def = FFuelEvents::Get(i);
		const float Y = CardTop + Slot * (CardH + Gap);
		const bool bSel = (EI == i);
		// 选中卡：实心纸白整块 + 左侧 8px 赛事强调色条；未选中：深墨 62% + 发丝边
		P.Panel(CardX, Y, CardW, CardH, bSel ? WithA(HC::Paper, 0.94f) : WithA(HC::Ink, 0.62f), bSel ? FLinearColor::Transparent : WithA(HC::Paper, 0.12f), 1.1f, bSel ? 8.f : 0.f, bSel ? Def.Accent : FLinearColor::Transparent);

		const FLinearColor RowAcc = bSel ? LerpC(Def.Accent, HC::Ink, 0.32f) : WithA(Def.Accent, 0.62f);
		const FLinearColor MainCol = bSel ? HC::Ink : WithA(HC::Paper, 0.72f);
		const FLinearColor SubCol = bSel ? WithA(HC::Ink, 0.70f) : HC::Dim;
		P.Text(FFuelLoc::Tf(TEXT("EVENT %02d / %02d"), i + 1, FFuelEvents::Count()), CardX + 30.f, Y + (bCompact ? 12.f : 18.f), 12.f, RowAcc, 6);
		P.Text(FFuelLoc::T(Def.Name), CardX + 29.f, Y + (bCompact ? 27.f : 36.f), bCompact ? 34.f : 42.f, MainCol, 5);
		P.Text(FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle)), CardX + 30.f, Y + (bCompact ? 68.f : 94.f), bCompact ? 15.f : 18.f, RowAcc, 6, 0, 1.f, 0.4f);

		const float LenM = FFuelTracks::Get(i).LengthMeters;
		FString Meta;
		if (Def.bOpen)
		{
			Meta = FFuelLoc::Tf(TEXT("%d STAGES  ·  %.2f KM  ·  GOLD %s"), Def.GateControls.Num(), LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		else if (FFuelLoc::IsZh())
		{
			Meta = FFuelLoc::Tf(TEXT("%d 圈  ·  %.2f 公里  ·  金牌 %s"), Def.Laps, LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		else
		{
			Meta = FString::Printf(TEXT("%d LAP%s  ·  %.2f KM  ·  GOLD %s"), Def.Laps, Def.Laps > 1 ? TEXT("S") : TEXT(""), LenM / 1000.f, *FFuelText::FormatTime(Def.ParGold));
		}
		P.Text(Meta, CardX + 30.f, Y + (bCompact ? 94.f : 128.f), bCompact ? 14.f : 17.f, SubCol, 2);

		const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(i)) ? GM->Save->BestTimes[i] : -1.f;
		const FString BestStr = Best > 0.f ? FFuelLoc::Tf(TEXT("BEST  %s"), *FFuelText::FormatTime(Best)) : FFuelLoc::T(TEXT("BEST  --:--.--"));
		const int32 Medal = (GM->Save && GM->Save->Medals.IsValidIndex(i)) ? GM->Save->Medals[i] : 0;
		const FLinearColor BestCol = bSel
			? (Medal > 0 ? LerpC(MedalColor(Medal), HC::Ink, 0.22f) : WithA(HC::Ink, 0.70f))
			: (Medal > 0 ? MedalColor(Medal) : HC::Dim);
		P.Text(BestStr, CardX + 30.f, Y + (bCompact ? 118.f : 164.f), 14.f, BestCol, 5);

		// ── 卡片右下三枚奖牌方块：Level 从 3(金) 到 1(铜)，Medal>=Level 视为已获得（实心奖牌色斜切块；未获得为低透明暗块）──
		for (int32 m = 0; m < 3; ++m)
		{
			const int32 Level = 3 - m;
			const bool bEarned = Medal >= Level;
			const FLinearColor MC = Level == 3 ? HC::Gold : (Level == 2 ? HC::Silver : HC::Bronze);
			const float MX = CardX + CardW - 128.f + m * 32.f;
			const float MY = Y + (bCompact ? 116.f : 164.f);
			P.Parallelogram(MX, MY, 18.f, 18.f, 6.f, bEarned ? MC : (bSel ? WithA(HC::Ink, 0.14f) : WithA(HC::Paper, 0.12f)));
			if (bEarned) P.Tile(MX + 4.f, MY + 24.f, 18.f, 2.f, bSel ? WithA(HC::Ink, 0.55f) : WithA(MC, 0.70f));
		}
	}

	// ---------------- Detail panel ----------------
	const FFuelEventDef& Def = FFuelEvents::Get(EI);
	// ── 右侧赛事详情面板：1056×666 切角深墨板 + 顶部 5px 赛事强调色整宽条 ──
	const float DX = 780.f, DY = 228.f, DW = 1056.f, DH = 666.f;
	P.Panel(DX, DY, DW, DH, WithA(HC::Ink, 0.86f), WithA(HC::Paper, 0.14f), 1.3f, 0.f);
	P.Tile(DX, DY, DW - 14.f, 5.f, Def.Accent);

	const float LX = DX + 38.f;
	P.Text(FFuelLoc::Tf(TEXT("%s  //  EVENT %02d / %02d"), *FFuelLoc::T(LocName), EI + 1, FFuelEvents::Count()), LX, DY + 24.f, 14.f, Def.Accent, 6, 0, 1.2f, 0.4f);
	P.Text(FFuelLoc::T(Def.Name), LX - 2.f, DY + 42.f, 60.f, HC::Paper, 5, 0, 2.5f, 0.5f);
	{
		const FString SubStr = FString::Printf(TEXT("%s  //  %s"), *FFuelLoc::T(Def.WeatherName), *FFuelLoc::T(Def.Subtitle));
		float SubPx = 24.f;
		if (P.TextW(SubStr, SubPx, 6) > 512.f) SubPx = 19.f;
		P.Text(SubStr, LX, DY + 126.f, SubPx, Def.Accent, 6, 0, 1.2f, 0.4f);
	}

	TArray<FString> Lines;
	WrapText(P, FFuelLoc::T(Def.Description), 508.f, 18.f, 2, Lines);
	float TY = DY + 170.f;
	for (int32 l = 0; l < Lines.Num() && l < 4; ++l)
	{
		P.Text(Lines[l], LX, TY, 18.f, WithA(HC::Paper, 0.82f), 2, 0, 1.f, 0.5f);
		TY += 26.f;
	}

	const float LenM = FFuelTracks::Get(EI).LengthMeters;
	const float SX = LX, SY = DY + 296.f;
	P.Tile(SX, SY - 14.f, 508.f, 1.f, WithA(HC::Paper, 0.12f));
	// 函数（lambda）：StatCell —— 绘制一个统计格（强调色斜块 + 10.5 号字距标题 + 36 号窄体数值），用于距离/赛段或圈数/金牌目标/奖金 ──
	auto StatCell = [&](float X, float Y, const FString& Label, const FString& Value, const FLinearColor& ValCol)
	{
		P.Parallelogram(X, Y + 3.f, 5.f, 11.f, 3.f, Def.Accent);
		P.Text(Tracked(Label), X + 13.f, Y, 10.5f, WithA(HC::Paper, 0.55f), 6);
		P.Text(Value, X - 1.f, Y + 18.f, 36.f, ValCol, 5);
	};
	StatCell(SX, SY, FFuelLoc::T(TEXT("DISTANCE")), FFuelLoc::Tf(TEXT("%.2f KM"), LenM / 1000.f), HC::Paper);
	StatCell(SX + 252.f, SY, Def.bOpen ? FFuelLoc::T(TEXT("STAGES")) : FFuelLoc::T(TEXT("LAPS")), Def.bOpen ? FString::Printf(TEXT("%d"), Def.GateControls.Num()) : FString::Printf(TEXT("%d"), Def.Laps), HC::Paper);
	StatCell(SX, SY + 92.f, FFuelLoc::T(TEXT("GOLD PAR")), FFuelText::FormatTime(Def.ParGold), Def.Accent);
	StatCell(SX + 252.f, SY + 92.f, FFuelLoc::T(TEXT("PRIZE MONEY")), FString::Printf(TEXT("+%s"), *FormatInt(FMath::RoundToInt(Def.RewardGold))), HC::Paper);

	const float BY = SY + 200.f;
	const float Best = (GM->Save && GM->Save->BestTimes.IsValidIndex(EI)) ? GM->Save->BestTimes[EI] : -1.f;
	const int32 Medal = (GM->Save && GM->Save->Medals.IsValidIndex(EI)) ? GM->Save->Medals[EI] : 0;
	P.Tile(LX, BY - 8.f, 512.f, 1.f, WithA(HC::Paper, 0.14f));
	P.Text(Tracked(FFuelLoc::T(TEXT("PERSONAL BEST"))), LX, BY + 4.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(Best > 0.f ? FFuelText::FormatTime(Best) : FString(TEXT("--:--.--")), LX - 1.f, BY + 22.f, 32.f, Best > 0.f ? HC::Paper : HC::Dim, 5);
	P.Text(Tracked(FFuelLoc::T(TEXT("MEDAL"))), LX + 252.f, BY + 4.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Parallelogram(LX + 252.f, BY + 30.f, 20.f, 20.f, 6.f, Medal > 0 ? MedalColor(Medal) : WithA(HC::Paper, 0.12f));
	P.Text(Medal > 0 ? MedalName(Medal) : FFuelLoc::T(TEXT("NOT EARNED YET")), LX + 284.f, BY + 26.f, 22.f, Medal > 0 ? MedalColor(Medal) : HC::Dim, 5);

	// Route map sub panel (right)
	// ── 详情面板右侧路线小地图子面板：切角暗板 + 顶部强调细线 + 标题 ROUTE MAP + 赛段数/检查点数 + DrawEventRouteMap ──
	const float MX = DX + 588.f, MY = DY + 48.f, MW = 432.f, MH = 462.f;
	P.ChamferFill(MX, MY, MW, MH, 16.f, 0, WithA(HC::Paper, 0.075f), WithA(HC::Paper, 0.035f), true);
	P.Tile(MX, MY, MW - 16.f, 1.f, WithA(Def.Accent, 0.80f));
	P.Text(Tracked(FFuelLoc::T(TEXT("ROUTE MAP"))), MX + 18.f, MY + 15.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(Def.bOpen ? FFuelLoc::Tf(TEXT("%d STAGES"), Def.GateControls.Num()) : FFuelLoc::Tf(TEXT("%d CHECKPOINTS"), Def.ControlMeters.Num() - 1), MX + MW - 18.f, MY + 12.f, 13.f, Def.Accent, 5, 2);
	DrawEventRouteMap(P, EI, MX + 10.f, MY + 40.f, MW - 20.f, MH - 56.f, true, Def.Accent);

	// Prompt bar
	// ── 详情面板底部提示栏：分隔线 + 按键图例（手柄 D-PAD/LB-RB/A/B 或键鼠 W/S/A/D/T/ENTER/ESC）与右侧说明 ──
	const float PY = DY + DH - 68.f;
	P.Tile(DX + 1.f, PY - 10.f, DX + DW - 1.f, 1.f, WithA(HC::Paper, 0.12f));
	if (bUsingGamepad)
	{
		DrawLegend(P, LX, PY + 8.f, { { TEXT("D-PAD"), TEXT("SELECT EVENT") }, { TEXT("LB/RB"), TEXT("REGION") }, { TEXT("A"), TEXT("START EVENT") }, { TEXT("B"), TEXT("BACK") } }, true);
	}
	else
	{
		DrawLegend(P, LX, PY + 8.f, { { TEXT("W/S"), TEXT("SELECT EVENT") }, { TEXT("A/D"), TEXT("REGION") }, { TEXT("T"), TEXT("EVENT SETUP") }, { TEXT("ENTER"), TEXT("START EVENT") }, { TEXT("ESC"), TEXT("BACK") } }, true);
	}
	// ── P72：对手数随赛事车手设置（总车手 - 1）动态显示 ──
	const int32 Rivals = GM ? GM->GetAICount() : 3;
	P.Text(FFuelLoc::Tf(TEXT("%d AI RIVALS  //  BOOST RECHARGES AT EVERY CHECKPOINT"), Rivals), DX + DW - 28.f, PY + 15.f, 13.f, HC::Dim, 6, 2);
}

// ----------------------------------------------------------------------------
// 函数：DrawLocations —— 地点选择页：顶部 STEP 01/02 标题；左侧两张地区卡（索引 0=SINAI DESERT 橙色、1=PRIME RIDGE 青色；每卡含大号编号、
//   标签、地区名、统计行、地形列表、分隔线、描述，选中项有强调色边框/左侧竖条与右侧勾选块）；右侧选中地区的大路线预览面板
//   （地区名、统计、用代表赛事索引 RepEv 调 DrawEventRouteMap）；底部按键图例。
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// 函数：DrawLocations —— P59 Forza Horizon 风格地点选择页：顶部双斜切块 + 窄体大标题 CHOOSE YOUR TERRAIN + 说明行；
//   左侧两张地区卡（900×297，间距 24；选中卡 = 实心纸白整块 + 深墨反白文字 + 左侧 8px 地区强调色实心条 + 右侧强调色斜切勾选块；
//   未选中卡 = 深墨 62% + 纸白字）：大号窄体编号、标签、地区名、统计行、地形列表、分隔线、描述；
//   右侧选中地区大路线预览面板（切角深墨板 + 顶部 5px 强调色条 + 地区名 + 统计 + DrawEventRouteMap）；底部按键图例。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawLocations(FFuelHudPainter& P, AFuelGameMode* GM)
{
	DrawBrand(P);
	DrawProfile(P, GM);

	P.Parallelogram(86.f, 102.f, 14.f, 36.f, 9.f, HC::Orange);
	P.Parallelogram(104.f, 102.f, 6.f, 36.f, 9.f, HC::Orange);
	P.Text(FFuelLoc::T(TEXT("STEP 01 / 02  ·  SELECT LOCATION")), 124.f, 96.f, 14.f, HC::Orange, 6, 0, 1.2f, 0.5f);
	P.Text(FFuelLoc::T(TEXT("CHOOSE YOUR TERRAIN")), 122.f, 118.f, 62.f, HC::Paper, 5, 0, 3.f, 0.6f);
	P.Text(FFuelLoc::T(TEXT("TWO OPEN-WORLD THEATRES  //  NEXT: PICK THE TRACK INSIDE THAT REGION")), 126.f, 194.f, 16.f, HC::Dim, 6);

	struct FLocCard { const TCHAR* Name; const TCHAR* Tag; const TCHAR* Desc; const TCHAR* Surfaces; const TCHAR* Stat; int32 RepEv; FLinearColor Accent; };
	// ── 两张地区卡的静态文案表：名称、标签、描述、地形列表、统计、代表赛事索引、强调色 ──
	const FLocCard Infos[2] =
	{
		{ TEXT("SINAI DESERT"), TEXT("DESERT RALLY RAID  //  40 KM OPEN WORLD"), TEXT("10-STAGE RALLY RAID ACROSS DUNES, CANYON, COAST, WADI, SALT PAN, GRAVEL AND CITY  ·  24H DYNAMIC WEATHER + TORNADOES"), TEXT("DUNES · CANYON · COAST · WADI · SALT PAN · GRAVEL · CITY"), TEXT("4 EVENTS   ·   10 STAGES   ·   40 KM GRID"), 0, HC::Orange },
		{ TEXT("PRIME RIDGE"), TEXT("MOUNTAIN STRONGHOLD  //  STORM FRONT"), TEXT("HIGH-ALTITUDE RIDGES, FOREST, SNOW AND ROCK  ·  STORM CHASE & WHITEOUT EVENTS  ·  FOUR WEATHER STATES"), TEXT("RIDGES · FOREST · SNOW · ROCK"), TEXT("2 EVENTS   ·   LAPS + SPRINT"), 1, HC::Cyan }
	};
	const int32 SelLoc = FMath::Clamp(GM->LocationIndex, 0, 1);
	const float CX = 94.f, CY = 238.f, CW = 900.f, CH = 297.f, Gap = 24.f;
	// ── 地区卡循环：选中卡(LocationIndex) = 实心纸白整块（深墨反白字）+ 左侧 8px 强调色条 + 右上强调色斜切勾选块；未选中卡 = 深墨 62% ──
	for (int32 L = 0; L < 2; ++L)
	{
		const FLocCard& In = Infos[L];
		const float Y = CY + L * (CH + Gap);
		const bool bSel = (SelLoc == L);
		P.Panel(CX, Y, CW, CH, bSel ? WithA(HC::Paper, 0.94f) : WithA(HC::Ink, 0.62f), bSel ? FLinearColor::Transparent : WithA(HC::Paper, 0.12f), 1.1f, bSel ? 8.f : 0.f, bSel ? In.Accent : FLinearColor::Transparent);
		const FLinearColor NumCol = bSel ? LerpC(In.Accent, HC::Ink, 0.18f) : WithA(In.Accent, 0.55f);
		const FLinearColor TagCol = bSel ? LerpC(In.Accent, HC::Ink, 0.34f) : WithA(In.Accent, 0.62f);
		const FLinearColor NameCol = bSel ? HC::Ink : WithA(HC::Paper, 0.72f);
		const FLinearColor StatCol = bSel ? LerpC(In.Accent, HC::Ink, 0.20f) : WithA(In.Accent, 0.80f);
		const FLinearColor SurfCol = bSel ? WithA(HC::Ink, 0.72f) : HC::Dim;
		const FLinearColor DescCol = bSel ? WithA(HC::Ink, 0.82f) : WithA(HC::Paper, 0.80f);
		P.Text(FString::Printf(TEXT("0%d"), L + 1), CX + 36.f, Y + 20.f, 88.f, NumCol, 5);
		P.Text(FFuelLoc::T(In.Tag), CX + 198.f, Y + 26.f, 14.f, TagCol, 6, 0, 1.2f, 0.4f);
		P.Text(FFuelLoc::T(In.Name), CX + 196.f, Y + 46.f, 60.f, NameCol, 5, 0, 2.5f, 0.35f);
		P.Text(FFuelLoc::T(In.Stat), CX + 198.f, Y + 128.f, 20.f, StatCol, 6, 0, 1.f, 0.3f);
		P.Text(FFuelLoc::T(In.Surfaces), CX + 198.f, Y + 162.f, 15.f, SurfCol, 2);
		P.Tile(CX + 30.f, Y + CH - 86.f, CW - 60.f, 1.f, bSel ? WithA(HC::Ink, 0.18f) : WithA(HC::Paper, 0.12f));
		P.Text(FFuelLoc::T(In.Desc), CX + 34.f, Y + CH - 70.f, 14.f, DescCol, 2, 0, 1.2f, 0.35f);
		if (bSel)
		{
			// 选中勾选块：强调色斜切方块 + 深墨双笔画对勾
			P.Parallelogram(CX + CW - 82.f, Y + 28.f, 46.f, 46.f, 10.f, In.Accent);
			const float TX = CX + CW - 72.f, TY = Y + 50.f;
			P.Line(TX, TY, TX + 9.f, TY + 10.f, HC::Ink, 5.f);
			P.Line(TX + 9.f, TY + 10.f, TX + 26.f, TY - 10.f, HC::Ink, 5.f);
		}
	}

	// Right: big live region preview (featured route map)
	const FLocCard& Cur = Infos[SelLoc];
	// ── 右侧大预览面板：切角深墨板 + 顶部 5px 强调色条 + REGION ROUTE PREVIEW 小标题 + 地区名窄体大字 + 统计 + DrawEventRouteMap ──
	const float MX = 1032.f, MY = 232.f, MW = 804.f, MH = 624.f;
	P.Panel(MX, MY, MW, MH, WithA(HC::Ink, 0.80f), WithA(HC::Paper, 0.14f), 1.2f, 0.f);
	P.Tile(MX, MY, MW - 14.f, 5.f, Cur.Accent);
	P.Text(Tracked(FFuelLoc::T(TEXT("REGION ROUTE PREVIEW"))), MX + 26.f, MY + 22.f, 10.5f, WithA(HC::Paper, 0.55f), 6, 0, 0.f);
	P.Text(FFuelLoc::T(Cur.Name), MX + 24.f, MY + 40.f, 38.f, HC::Paper, 5, 0, 2.f, 0.45f);
	P.Text(FFuelLoc::T(Cur.Stat), MX + MW - 26.f, MY + 54.f, 15.f, Cur.Accent, 6, 2);
	DrawEventRouteMap(P, Cur.RepEv, MX + 16.f, MY + 100.f, MW - 32.f, MH - 124.f, true, Cur.Accent);

	// Prompts
	const float PY = 1012.f;
	if (bUsingGamepad)
	{
		DrawLegend(P, 108.f, PY, { { TEXT("D-PAD"), TEXT("SELECT LOCATION") }, { TEXT("A"), TEXT("CONFIRM") }, { TEXT("B"), TEXT("BACK") } });
	}
	else
	{
		DrawLegend(P, 108.f, PY, { { TEXT("W"), TEXT("SELECT LOCATION") }, { TEXT("S"), TEXT("SELECT LOCATION") }, { TEXT("ENTER"), TEXT("CONFIRM") }, { TEXT("ESC"), TEXT("BACK") } });
	}
}

// ----------------------------------------------------------------------------
// 函数：DrawCelestial —— HUD 级太阳/月亮屏幕叠加：取相机位置与 World 的太阳/月亮方向，按天气计算 WeatherAlpha（沙暴 0.30、雷暴 0.15、
//   暴雪 0.35、其余 1.0）；ProjectDir 把方向投影为屏幕点；太阳可见度 = smoothstep(-2.5°,4.5°,仰角)*WeatherAlpha，低仰角时更大更红，
//   画多层大气光晕与白热核心（中心离开视口超过 16 倍半径则剔除）；夜晚可见度 = clamp(-仰角/7°)*WeatherAlpha，画冷色月晕、月盘与
//   月牙缺口阴影。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawCelestial(FFuelHudPainter& P, AFuelGameMode* GM)
{
	if (!GM || !GM->World) return;
	FVector CamLoc = FVector::ZeroVector;
	if (PlayerCameraManager) CamLoc = PlayerCameraManager->GetCameraLocation();
	else if (GM->Player) CamLoc = GM->Player->GetActorLocation();

	const FVector SunDir = GM->World->GetSunDirection();
	const FVector MoonDir = GM->World->GetMoonDirection();
	const float Elev = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SunDir.Z, -1.f, 1.f)));
	const EFuelWeather Wx = GM->World->GetWeather();
	float WeatherAlpha = 1.f;
	if (Wx == EFuelWeather::Sandstorm) WeatherAlpha = 0.30f;
	else if (Wx == EFuelWeather::Thunder) WeatherAlpha = 0.15f;
	else if (Wx == EFuelWeather::Blizzard) WeatherAlpha = 0.35f;

	auto ProjectDir = [&](const FVector& Dir, FVector2D& Out) -> bool
	{
		return ProjectWorldLocationToScreen(CamLoc + Dir * 500000.f, Out, true);
	};

	// ---------------- Sun ----------------
	// ── 太阳：按仰角平滑出现；Low 表示贴近地平线程度，用它在暖白与橙红间插值色温；Rc 为屏幕角半径（低空时放大 1.55 倍）──
	float SunVis = FMath::SmoothStep(-2.5f, 4.5f, Elev) * WeatherAlpha;
	if (SunVis > 0.012f)
	{
		FVector2D Sp;
		if (ProjectDir(SunDir, Sp))
		{
			const float Low = 1.f - FMath::Clamp(Elev / 16.f, 0.f, 1.f);
			const FLinearColor Warm = FMath::Lerp(FLinearColor(1.f, 0.965f, 0.88f, 1.f), FLinearColor(1.f, 0.44f, 0.15f, 1.f), Low);
			const float Rc = P.DH * 0.0072f * (1.f + 0.55f * Low); // angular radius ~0.45 deg
			// P2: skip the whole sprite when the disc centre is well outside the viewport, otherwise the 13x outer halo
			// leaks in as a halo with no visible sun (seen top-right of the storm shots).
			const float SunMargin = Rc * 16.f;
			if (Sp.X < -SunMargin || Sp.X > P.DW + SunMargin || Sp.Y < -SunMargin || Sp.Y > P.DH + SunMargin) SunVis = 0.f; // zero alpha, moon pass still runs
			// layered atmospheric halo (inner bright, outer faint) + white-hot core
			P.Disc(Sp.X, Sp.Y, Rc * 13.f, WithA(Warm, 0.022f * SunVis), 28);
			P.Disc(Sp.X, Sp.Y, Rc * 7.5f, WithA(Warm, 0.040f * SunVis), 28);
			P.Disc(Sp.X, Sp.Y, Rc * 4.2f, WithA(Warm, 0.085f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc * 2.3f, WithA(Warm, 0.24f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc * 1.35f, WithA(LerpC(Warm, FLinearColor::White, 0.55f), 0.92f * SunVis), 24);
			P.Disc(Sp.X, Sp.Y, Rc, WithA(FLinearColor::White, 0.98f * SunVis), 24);
			P.Ring(Sp.X, Sp.Y, Rc * 3.0f, WithA(Warm, 0.10f * (1.f - Low) * SunVis), 1.6f, 36);
		}
	}
	// ---------------- Moon (rises as the sun sets) ----------------
	// ── 月亮（落日时升起）：随太阳下沉渐显，多层冷色光晕 + 月盘 + 偏右上的暗色圆缺口形成月牙 ──
	const float NightVis = FMath::Clamp(-Elev / 7.f, 0.f, 1.f) * WeatherAlpha;
	if (NightVis > 0.012f)
	{
		FVector2D Mp;
		if (ProjectDir(MoonDir, Mp))
		{
			const FLinearColor MoonCol(0.86f, 0.90f, 1.f, 1.f);
			const float Rm = P.DH * 0.0060f;
			P.Disc(Mp.X, Mp.Y, Rm * 6.5f, WithA(MoonCol, 0.035f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm * 3.1f, WithA(MoonCol, 0.075f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm * 1.6f, WithA(MoonCol, 0.16f * NightVis), 24);
			P.Disc(Mp.X, Mp.Y, Rm, WithA(MoonCol, 0.96f * NightVis), 24);
			// crescent shadow bite
			P.Disc(Mp.X + Rm * 0.45f, Mp.Y - Rm * 0.22f, Rm * 0.95f, WithA(FLinearColor(0.012f, 0.020f, 0.050f, 1.f), 0.82f * NightVis), 20);
		}
	}
}
