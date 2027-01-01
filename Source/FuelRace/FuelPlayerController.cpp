// ============================================================================
// 文件：FuelPlayerController.cpp
// 所属模块：输入 / HUD 绘制入口（底部图例绘制、控制器与 HUD 生命周期、DrawFuelHUD 流程分派、开发网格读数）
// 文件职责：
//   - DrawLegend：绘制屏幕底部的按键图例玻璃胶囊：按 LegendWidth 算总宽并用 SoftShadow + RoundFill + RoundStroke 画圆角底条，
//     逐个 KeyCap 画键帽并跟动作标签（最后一项且 bLastPrimary 时用高亮纸白）。
//   - AFuelPlayerController 构造：开启 Tick、隐藏鼠标光标；BeginPlay 设为 GameOnly 输入模式（不显示光标）。
//   - AFuelHUD::DrawHUD：Super 后把 PlayerOwner 转成 AFuelPlayerController 并调用 DrawFuelHUD(Canvas)。
//   - DrawFuelHUD：HUD 主入口：取 GameMode、初始化 FFuelHudPainter（按实际分辨率缩放设计稿 1920×1080）；P27 太阳/月亮改由
//     M_FuelCelestial 后处理混合实现（旧的 2D HUD 圆盘不再绘制）；随后按 GM->Flow 分派：
//     * Menu：无世界时先画程序化标题背景，再按 Page 画压暗底与对应页面（Events/Locations/Garage/Tune/Parts/EventEnv/Options/默认 Root）；
//     * Loading：DrawLoading；
//     * Countdown：若门控预热中(IsCountdownWarmup 即尚未武装)继续显示加载界面，不显示 3-2-1；否则画比赛 HUD + 倒计时；
//     * Racing：DrawRaceHud + DrawBanner；Paused：比赛 HUD + （Options 页则 DrawOptions 否则 DrawPause）；
//     * Results：DrawResults；FreeRide：DrawFreeRideHud + DrawBanner；
//     * 非 Shipping：当世界存在、开发网格可见且已建好、处于赛车/倒计时武装后/自由驾驶时，在阶段标题下方显示“[DEV GRID] CELL 单元格 X/Y 坐标”
//       小字读数，使每张 QA 截图自识别位置。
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


// Bottom-of-screen control legend. Caps are keycaps for keyboard/mouse or Xbox glyph labels (A / B / RT / LS ...).
// ----------------------------------------------------------------------------
// 函数：DrawLegend —— 绘制底部按键图例：P15 统一样式——一条带柔影/深色渐变/顶部高光描边的玻璃胶囊包住全部圆角键帽与动作标签；
//   逐项画 KeyCap（返回下一项起始 x），随后画本地化标签（最后一项在 bLastPrimary 时用高亮纸白，其余 70% 透明度纸白）。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawLegend(const FFuelHudPainter& P, float X, float Y, const TArray<FLegendEntry>& Items, bool bLastPrimary) const
{
	// P59: Forza 风格扁平斜切底条（无圆角、无柔影）：右上切角深墨平板 + 左侧橙色促销色条 + 顶部发丝线，键帽改为直角小方块。
	const float Total = LegendWidth(P, Items);
	P.ChamferFill(X - 18.f, Y - 9.f, Total + 36.f, 42.f, 12.f, 0, FLinearColor(0.030f, 0.036f, 0.050f, 0.74f), FLinearColor(0.010f, 0.012f, 0.018f, 0.84f), true);
	P.Tile(X - 18.f, Y - 9.f, 4.f, 42.f, HC::Orange);
	P.Tile(X - 14.f, Y - 9.f, Total + 32.f, 1.f, WithA(HC::Paper, 0.16f));
	float CX = X;
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		CX = KeyCap(P, CX, Y, Items[i].Cap);
		const FString Label = FFuelLoc::T(Items[i].Label);
		const FLinearColor Col = (bLastPrimary && i == Items.Num() - 1) ? HC::Paper : WithA(HC::Paper, 0.68f);
		P.Text(Label, CX + 4.f, Y + 6.f, 12.f, Col, 6, 0, 1.f, 0.5f);
		CX += P.TextW(Label, 12, 6) + 26.f;
	}
}

// 函数：AFuelPlayerController 构造 / BeginPlay —— 开启 Tick、隐藏鼠标；BeginPlay 设置 GameOnly 输入模式（全部输入直接给游戏，不显示光标）──
AFuelPlayerController::AFuelPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = false;
}

void AFuelPlayerController::BeginPlay()
{
	Super::BeginPlay();
	bShowMouseCursor = false;
	FInputModeGameOnly Mode;
	SetInputMode(Mode);
#if !UE_BUILD_SHIPPING
	// P90：启动时加载开发者模式标记/设置（不存在的文件将在首次保存时创建）
	LoadDevData();
#endif
}

// 函数：EndPlay —— 控制器结束时（退赛/关进程）若处于开发者模式则保存标记、设置与最后相机位姿 ──
void AFuelPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if !UE_BUILD_SHIPPING
	// P90：控制器结束（退赛/关进程）时落盘标记与相机位姿；世界正在销毁，只保存不再切 ViewTarget / 销毁相机
	if (bDevMode)
	{
		if (!DevCamLoc.IsNearlyZero()) { DevLastCamLoc = DevCamLoc; DevLastCamRot = DevCamRot; }
		bDevMode = false;
		DevCamActor = nullptr;
		SaveDevData(false);
	}
	else if (bDevDataLoaded) SaveDevData(false);
#endif
	Super::EndPlay(EndPlayReason);
}

// 函数：AFuelHUD::DrawHUD —— 引擎 HUD 回调：把当前 Canvas 交给玩家控制器的 DrawFuelHUD 执行即时绘制 ──
void AFuelHUD::DrawHUD()
{
	Super::DrawHUD();
	AFuelPlayerController* PC = Cast<AFuelPlayerController>(PlayerOwner);
	if (PC && Canvas) PC->DrawFuelHUD(Canvas);
}

// ----------------------------------------------------------------------------
// 函数：DrawFuelHUD —— HUD 主绘制入口（详见文件头）：初始化按分辨率缩放的设计空间画家，按当前游戏流程与菜单页面分派到各 Draw* 实现；
//   非 Shipping 构建下额外绘制开发 QA 网格单元读数。
// ----------------------------------------------------------------------------
void AFuelPlayerController::DrawFuelHUD(UCanvas* InCanvas)
{
	AFuelGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AFuelGameMode>() : nullptr;
	if (!GM || !InCanvas) return;
	FFuelHudPainter P;
	P.Init(InCanvas);
	// P90：开发者模式开启时用专用叠加层（自由相机读数/准星/世界标记/问题详情/按键提示）替换常规赛车 HUD
	if (bDevMode)
	{
		DrawDevOverlay(P, GM);
		P.FlushPending();
		return;
	}
	// P2: sun / moon discs projected from the world lighting state (follows the 24h clock + weather)
	// P27: sun / moon are now rendered by the M_FuelCelestial post-process blendable (limb-darkened sun, phased moon,
	// terrain-occluded via depth mask) — the old flat 2D HUD discs read as fake and are no longer drawn.
	// if (GM->Flow != EFuelFlow::Results) DrawCelestial(P, GM);

	// ── 按游戏流程分派 HUD 画面：Menu 菜单页 / Loading 加载 / Countdown 倒计时 / Racing 比赛 / Paused 暂停 / Results 结算 / FreeRide 自由驾驶 ──
	switch (GM->Flow)
	{
	// ── 菜单流程：P5 尚未构建世界时先画程序化沙漠黄昏标题背景，再叠加菜单压暗底；按 GM->Page 分派（Events、Locations、Garage、Tune、Parts、
	//    EventEnv、Options，其余画主菜单 Root）──
	case EFuelFlow::Menu:
		// P5: no world has been built yet on the interactive title screens -> pure canvas desert-dusk backdrop.
		// P84-12: when the indoor garage scene is the live 3D backdrop (garage page / after leaving it), keep the real render visible.
		if (!GM->World && !GM->IsGarageSceneActive()) DrawTitleBackdrop(P, GM);
		DrawMenuBackdrop(P, GM);
		if (GM->Page == EFuelPage::Events) DrawEvents(P, GM);
		else if (GM->Page == EFuelPage::Locations) DrawLocations(P, GM);
		else if (GM->Page == EFuelPage::Garage) DrawGarage(P, GM);
		else if (GM->Page == EFuelPage::Tune) DrawTune(P, GM);
		else if (GM->Page == EFuelPage::Parts) DrawParts(P, GM);
		else if (GM->Page == EFuelPage::EventEnv) DrawEventEnv(P, GM);
		else if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawRoot(P, GM);
		break;
	// ── P5 加载流程：整屏显示资源加载界面（进度条、阶段文本、就绪读数）──
	case EFuelFlow::Loading:
		DrawLoading(P, GM);
		break;
	// ── P7 倒计时流程：若入场门控仍在排空起跑视角（IsCountdownWarmup），加载界面继续覆盖，不显示 3-2-1；武装后才画比赛 HUD + 倒计时 ──
	case EFuelFlow::Countdown:
		// P7: while the entry gate is still draining the start-grid view, the loading screen stays on top and the
		// 3-2-1 countdown is NOT shown (it only begins once bCountdownArmed == true).
		if (GM->IsCountdownWarmup()) DrawLoading(P, GM);
		else { FFuelHudPainter PH = P; PH.ScaleForGameplay(0.86f, 0.82f); DrawRaceHud(PH, GM); DrawCountdown(P, GM); }
		break;
	// ── 比赛流程：比赛 HUD（名次/计时/进度/小地图/速度表/图例/逆行警示）+ 顶部横幅 ──
	case EFuelFlow::Racing:
	{
		FFuelHudPainter PH = P; PH.ScaleForGameplay(0.86f, 0.82f);
		DrawRaceHud(PH, GM);
		DrawBanner(PH, GM);
		break;
	}
	// ── 暂停流程：保留比赛 HUD 作背景；暂停页为 Options 时画选项界面，否则画暂停菜单 ──
	case EFuelFlow::Paused:
	{
		FFuelHudPainter PH = P; PH.ScaleForGameplay(0.86f, 0.82f);
		DrawRaceHud(PH, GM);
		if (GM->Page == EFuelPage::Options) DrawOptions(P, GM);
		else DrawPause(P, GM);
		break;
	}
	// ── 结算流程：显示结算大面板（时间/奖牌/奖金/排名/遥测）──
	case EFuelFlow::Results:
		DrawResults(P, GM);
		break;
	// ── 自由驾驶流程：自由 HUD（缓存追踪/冲刺/天气/小地图/速度表）+ 顶部横幅 ──
	case EFuelFlow::FreeRide:
	{
		FFuelHudPainter PH = P; PH.ScaleForGameplay(0.86f, 0.82f);
		DrawFreeRideHud(PH, GM);
		DrawBanner(PH, GM);
		break;
	}
	}
#if !UE_BUILD_SHIPPING
	// Dev QA grid readout: the id (A1..S20) of the 100 m cell the car is in, drawn small under the stage header so
	// every screenshot self-identifies without any world-space text blocking the view.
	// ── 非 Shipping：开发 QA 网格读数——世界已建、网格可见、玩家存在且处于赛车/已武装倒计时/自由驾驶时，在 (24,252) 处用青色小字显示当前
	//    所在 100m 网格单元名（如 Q10）与 X/Y 米坐标，便于截图自识别；FuelGrid 0 可隐藏 ──
	if (GM->World && GM->World->IsDevGridVisible() && GM->World->IsWorldBuilt() && GM->Player && (GM->Flow == EFuelFlow::Racing || (GM->Flow == EFuelFlow::Countdown && GM->IsCountdownArmed()) || GM->Flow == EFuelFlow::FreeRide))
	{
		const FVector CarCm = GM->Player->GetActorLocation();
		const FString Info = FString::Printf(TEXT("[DEV GRID] CELL %s   X=%.0f m  Y=%.0f m   (FuelGrid 0 hides)"),
			*FFuelTerrain::SinaiGridNameCm(CarCm.X, CarCm.Y), CarCm.X * 0.01f, CarCm.Y * 0.01f);
		P.Text(Info, 24.f, 252.f, 14.f, FLinearColor(0.25f, 0.95f, 1.f), 3, 0, 1.5f, 0.8f);
	}
#endif
	// P96c：提交本帧剩余累积的纯色 HUD 三角（共享缓冲，PH 的绘制也合并在这里）
	P.FlushPending();
}
