#include "FuelLoc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
	struct FLocEntry
	{
		const TCHAR* En;
		const TCHAR* Zh;
	};

	// English source string -> Simplified Chinese. Keys must match the literals used in the code
	// (and the data tables in FuelTypes.cpp) character for character, including the double spaces.
	const FLocEntry GZhTable[] = {
		// ---------------------------------------------------------------- brand / root menu
		{ TEXT("ORIGINAL TRIBUTE  //  UE 5.9 + BLENDER"), TEXT("原创致敬  //  UE 5.9 + BLENDER") },
		{ TEXT("CREDITS"), TEXT("信用点") },
		{ TEXT("MEDALS %d / %d"), TEXT("奖牌 %d / %d") },
		{ TEXT("OPEN-WORLD OFF-ROAD RACING TRIBUTE"), TEXT("开放世界越野竞速致敬之作") },
		{ TEXT("3 LANDMARK EVENTS  //  CANYON RUSH, STORM CHASE, WHITEOUT"), TEXT("3 场地标赛事  //  西奈拉力、风暴追击、极地白障") },
		{ TEXT("2.6 KM OPEN WORLD  //  12 HIDDEN FUEL CACHES  //  4 WEATHER STATES"), TEXT("2.6 公里开放世界  //  12 个隐藏燃料缓存  //  4 种天气") },
		{ TEXT("3 OFF-ROAD MACHINES  //  12 LIVERIES  //  LIVE SHOWROOM PREVIEW"), TEXT("3 台越野座驾  //  12 套涂装  //  实时展厅预览") },
		{ TEXT("QUALITY PRESETS  //  ADVANCED RENDER SWITCHES  //  1K-4K TEXTURE CLARITY  //  FPS CAP"), TEXT("画质预设  //  高级渲染开关  //  1K-4K 贴图清晰度  //  帧率上限") },
		{ TEXT("EXIT TO DESKTOP"), TEXT("退出到桌面") },
		{ TEXT("PRIME RIDGE  //  BUILD 1.1  //  ORIGINAL FAN TRIBUTE"), TEXT("PRIME RIDGE  //  版本 1.1  //  原创致敬作品") },
		{ TEXT("EVENTS  //  CAREER"), TEXT("赛事  //  生涯") },
		{ TEXT("FREE RIDE  //  OPEN WORLD"), TEXT("自由骑  //  开放世界") },
		{ TEXT("GARAGE  //  VEHICLES & PAINT"), TEXT("车库  //  车辆与涂装") },
		{ TEXT("OPTIONS  //  GRAPHICS & DISPLAY"), TEXT("选项  //  画质与显示") },
		{ TEXT("QUIT TO DESKTOP"), TEXT("退出游戏") },

		// ---------------------------------------------------------------- control legend labels
		{ TEXT("NAVIGATE"), TEXT("导航") },
		{ TEXT("CONFIRM"), TEXT("确认") },
		{ TEXT("BACK"), TEXT("返回") },
		{ TEXT("ADJUST"), TEXT("调整") },
		{ TEXT("SELECT EVENT"), TEXT("选择赛事") },
		{ TEXT("START EVENT"), TEXT("开始赛事") },
		{ TEXT("VEHICLE / PAINT"), TEXT("车辆 / 涂装") },
		{ TEXT("SAVE & BACK"), TEXT("保存并返回") },
		{ TEXT("TOGGLE / RESET"), TEXT("切换 / 重置") },
		{ TEXT("RESUME"), TEXT("继续") },

		// ---------------------------------------------------------------- events page
		{ TEXT("THREE LANDMARK ROUTES ACROSS PRIME RIDGE  //  PICK YOUR CHALLENGE"), TEXT("三条地标路线横贯 PRIME RIDGE  //  选择你的挑战") },
		{ TEXT("EVENT 0%d / 0%d"), TEXT("赛事 0%d / 0%d") },
		{ TEXT("%d STAGES  ·  %.2f KM  ·  GOLD %s"), TEXT("%d 赛段  ·  %.2f 公里  ·  金牌 %s") },
		{ TEXT("BEST  %s"), TEXT("最佳  %s") },
		{ TEXT("BEST  --:--.--"), TEXT("最佳  --:--.--") },
		{ TEXT("%.2f KM"), TEXT("%.2f 公里") },
		{ TEXT("DISTANCE"), TEXT("距离") },
		{ TEXT("STAGES"), TEXT("赛段") },
		{ TEXT("LAPS"), TEXT("圈数") },
		{ TEXT("GOLD PAR"), TEXT("金牌目标") },
		{ TEXT("PRIZE MONEY"), TEXT("奖金") },
		{ TEXT("PERSONAL BEST"), TEXT("个人最佳") },
		{ TEXT("MEDAL"), TEXT("奖牌") },
		{ TEXT("NOT EARNED YET"), TEXT("尚未获得") },
		{ TEXT("ROUTE MAP"), TEXT("路线图") },
		{ TEXT("%d STAGES"), TEXT("%d 赛段") },
		{ TEXT("%d CHECKPOINTS"), TEXT("%d 检查点") },
		{ TEXT("START"), TEXT("起点") },
		{ TEXT("START / FINISH"), TEXT("起终点") },
		{ TEXT("FINISH"), TEXT("终点") },
		{ TEXT("3 AI RIVALS  //  BOOST RECHARGES AT EVERY CHECKPOINT"), TEXT("3 名 AI 对手  //  每过一个检查点氮气回满") },

		// ---------------------------------------------------------------- garage
		{ TEXT("GARAGE"), TEXT("车库") },
		{ TEXT("CHOOSE YOUR MACHINE  //  D-PAD UP/DOWN VEHICLE   D-PAD LEFT/RIGHT PAINT   A SAVE"), TEXT("选择你的座驾  //  十字键上/下 切换车辆   左/右 切换涂装   A 保存") },
		{ TEXT("CHOOSE YOUR MACHINE  //  W/S VEHICLE   A/D PAINT   ENTER SAVE"), TEXT("选择你的座驾  //  W/S 切换车辆   A/D 切换涂装   ENTER 保存") },
		{ TEXT("LIVERY"), TEXT("涂装") },
		{ TEXT("%d COLORS"), TEXT("%d 种颜色") },
		{ TEXT("CUSTOM"), TEXT("自定义") },
		{ TEXT("ENGINE"), TEXT("引擎") },
		{ TEXT("NITRO"), TEXT("氮气") },
		{ TEXT("TOP SPEED"), TEXT("极速") },
		{ TEXT("GRIP"), TEXT("抓地") },
		{ TEXT("HANDLING"), TEXT("操控") },
		{ TEXT("%.0f KM/H"), TEXT("%.0f 公里/时") },
		{ TEXT("LIVE SHOWROOM  //  ROTATING PREVIEW"), TEXT("实时展厅  //  旋转预览") },

		// ---------------------------------------------------------------- options page
		{ TEXT("OPTIONS"), TEXT("选项") },
		{ TEXT("GRAPHICS & DISPLAY  //  EVERY CHANGE APPLIES TO THE LIVE RENDERER INSTANTLY AND SAVES TO YOUR PROFILE"), TEXT("画质与显示  //  每项改动即时作用于渲染器并保存到存档") },
		{ TEXT("QUALITY PRESET"), TEXT("画质预设") },
		{ TEXT("RESOLUTION SCALE"), TEXT("分辨率缩放") },
		{ TEXT("SHADOWS"), TEXT("阴影质量") },
		{ TEXT("VIEW DISTANCE"), TEXT("视距") },
		{ TEXT("EFFECTS"), TEXT("特效") },
		{ TEXT("POST PROCESSING"), TEXT("后处理") },
		{ TEXT("TEXTURE CLARITY"), TEXT("贴图清晰度") },
		{ TEXT("MAX TEXTURE RESOLUTION SAMPLED  //  r.MipMapLODBias  //  1K · 2K · 4K"), TEXT("贴图最高采样分辨率  //  r.MipMapLODBias  //  1K · 2K · 4K") },
		{ TEXT("MOTION BLUR"), TEXT("动态模糊") },
		{ TEXT("RENDER RESOLUTION"), TEXT("渲染分辨率") },
		{ TEXT("DISPLAY MODE"), TEXT("显示模式") },
		{ TEXT("VERTICAL SYNC"), TEXT("垂直同步") },
		{ TEXT("FRAME RATE LIMIT"), TEXT("帧率上限") },
		{ TEXT("LANGUAGE"), TEXT("语言") },
		{ TEXT("RESET TO DEFAULTS"), TEXT("恢复默认") },
		// ---------------------------------------------------------------- P1 driving options / upgrades / sprint
		{ TEXT("CAMERA FIELD OF VIEW"), TEXT("镜头视野 FOV") },
		{ TEXT("STEERING SENSITIVITY"), TEXT("转向灵敏度") },
		{ TEXT("GAMEPAD DEADZONE"), TEXT("手柄摇杆死区") },
		{ TEXT("GAMEPAD VIBRATION"), TEXT("手柄震动强度") },
		{ TEXT("DRIVE ASSIST"), TEXT("驾驶辅助") },
		{ TEXT("SHOW FPS COUNTER"), TEXT("显示帧率") },
		{ TEXT("AI DIFFICULTY"), TEXT("AI 难度") },
		{ TEXT("CHASE / HOOD CAMERA FIELD OF VIEW  //  70 - 100 DEGREES  //  APPLIES LIVE"), TEXT("追尾 / 引擎盖镜头视野  //  70 - 100 度  //  即时生效") },
		{ TEXT("STEERING RESPONSE MULTIPLIER FOR PAD AND KEYBOARD  //  0.60 - 1.40"), TEXT("手柄与键盘的转向响应倍率  //  0.60 - 1.40") },
		{ TEXT("LEFT STICK DEAD-ZONE  //  RAISE IF THE CAR CREEPS ON ITS OWN"), TEXT("左摇杆死区  //  车辆自行偏移时调大") },
		{ TEXT("CONTROLLER VIBRATION STRENGTH  //  OFF · LOW · MEDIUM · FULL"), TEXT("手柄震动强度  //  关 · 低 · 中 · 满") },
		{ TEXT("SPEED-SENSITIVE STEERING STABILISER + EXTRA GRIP TUCK  //  OFF = RAW"), TEXT("随速转向稳定 + 额外抓地  //  关闭 = 原始手感") },
		{ TEXT("DRAW A LIVE FRAME-RATE COUNTER IN THE HUD"), TEXT("在 HUD 上显示实时帧率") },
		{ TEXT("AI OPPONENT PACE AND RUBBER-BAND FACTOR  //  EASY · NORMAL · HARD"), TEXT("AI 对手节奏与追赶系数  //  简单 · 普通 · 困难") },
		{ TEXT("EASY"), TEXT("简单") },
		{ TEXT("NORMAL"), TEXT("普通") },
		{ TEXT("HARD"), TEXT("困难") },
		{ TEXT("UPGRADE MAXED"), TEXT("升级已满级") },
		{ TEXT("%s ALREADY LEVEL 3 / 3"), TEXT("%s 已是 3 / 3 级") },
		{ TEXT("NOT ENOUGH CREDITS"), TEXT("信用点不足") },
		{ TEXT("NEED %d  //  HAVE %d"), TEXT("需要 %d  //  当前 %d") },
		{ TEXT("%s UPGRADED"), TEXT("%s 已升级") },
		{ TEXT("LEVEL %d / 3  //  -%d CREDITS"), TEXT("等级 %d / 3  //  花费 %d 信用点") },
		{ TEXT("90 SECOND SPRINT"), TEXT("90 秒冲刺") },
		{ TEXT("SECURE AS MANY CACHES AS POSSIBLE  //  BEST %d"), TEXT("尽可能多地收集燃料缓存  //  最佳 %d") },
		{ TEXT("SPRINT COMPLETE"), TEXT("冲刺结束") },
		{ TEXT("90s SPRINT"), TEXT("90 秒冲刺") },
		{ TEXT("X  START 90s SPRINT"), TEXT("X  开始 90 秒冲刺") },
		{ TEXT("T  START 90s SPRINT"), TEXT("T  开始 90 秒冲刺") },
		{ TEXT("TYRES"), TEXT("轮胎") },
		{ TEXT("MAX"), TEXT("满级") },
		{ TEXT("PART"), TEXT("部件") },
		{ TEXT("UPGRADE"), TEXT("升级") },
		{ TEXT("%.0f FPS   %.1f MS"), TEXT("%.0f 帧   %.1f 毫秒") },
		{ TEXT("DAMAGE"), TEXT("损伤") },
		{ TEXT("DAMAGE %d%%"), TEXT("损伤 %d%%") },
		{ TEXT("%.0f s   //   %d CACHES   //   BEST %d"), TEXT("%.0f 秒   //   %d 个缓存   //   最佳 %d") },
		{ TEXT("%d CACHES  //  BEST %d%s"), TEXT("%d 个缓存  //  最佳 %d%s") },
		{ TEXT("  //  NEW BEST"), TEXT("  //  新纪录") },
		{ TEXT("%s  //  SPLIT %s"), TEXT("%s  //  分段 %s") },
		{ TEXT("%s  //  SPLIT %s  (+%.2fs)"), TEXT("%s  //  分段 %s  (+%.2f 秒)") },
		{ TEXT("ONE CLICK PROFILE FOR EVERY RENDER GROUP  //  LOW · MEDIUM · HIGH · ULTRA"), TEXT("一键设定全部渲染档位  //  低 · 中 · 高 · 超高") },
		{ TEXT("INTERNAL RENDER PERCENTAGE UPSCALED BY TSR  //  r.ScreenPercentage"), TEXT("内部渲染比例，由 TSR 超分输出  //  r.ScreenPercentage") },
		{ TEXT("VIRTUAL SHADOW MAPS, CASCADES, VOLUMETRIC FOG + PCSS QUALITY"), TEXT("虚拟阴影贴图、级联阴影、体积雾与 PCSS 质量") },
		{ TEXT("r.ViewDistanceScale FOR FOLIAGE, PROPS AND DISTANT GEOMETRY"), TEXT("植被、道具与远景几何体的可见距离  //  r.ViewDistanceScale") },
		{ TEXT("PARTICLES, WHEEL DUST, WEATHER FX AND TRANSLUCENCY"), TEXT("粒子、车轮扬尘、天气特效与半透明") },
		{ TEXT("BLOOM, AMBIENT OCCLUSION, DEPTH OF FIELD, TONEMAPPER"), TEXT("泛光、环境光遮蔽、景深与色调映射") },
		{ TEXT("CAMERA MOTION BLUR  //  r.MotionBlurQuality"), TEXT("镜头运动模糊  //  r.MotionBlurQuality") },
		{ TEXT("RENDER RESOLUTION  //  APPLIES IMMEDIATELY"), TEXT("渲染分辨率  //  立即生效") },
		{ TEXT("FULLSCREEN EXCLUSIVE · BORDERLESS DESKTOP · WINDOWED"), TEXT("全屏独占 · 无边框桌面 · 窗口") },
		{ TEXT("SYNCHRONISES PRESENTATION WITH THE DISPLAY REFRESH"), TEXT("将画面呈现与显示器刷新率同步") },
		{ TEXT("CAP THE FRAME RATE INDEPENDENTLY OF VSYNC"), TEXT("独立于垂直同步限制帧率上限") },
		{ TEXT("LANGUAGE  //  APPLIES INSTANTLY AND SAVES TO THE PROFILE"), TEXT("界面语言  //  即时生效并保存到存档") },
		{ TEXT("RESTORE HIGH PRESET, 4K TEXTURE CLARITY, 100% SCALE, NATIVE BORDERLESS, VSYNC ON, FULL GI + REFLECTIONS + VSM + TSR"), TEXT("恢复 HIGH 预设、4K 贴图清晰度、100% 缩放、原生无边框、开启垂直同步、完整全局光照 / 反射 / 虚拟阴影 / TSR") },
		{ TEXT("LUMEN DIFFUSE GI  //  sg.GlobalIlluminationQuality  //  OFF = NO LUMEN GI"), TEXT("Lumen 漫反射全局光照  //  sg.GlobalIlluminationQuality  //  关 = 关闭 Lumen 全局光照") },
		{ TEXT("LUMEN + SCREEN-SPACE REFLECTIONS  //  OFF = NO REFLECTIONS"), TEXT("Lumen + 屏幕空间反射  //  关 = 完全关闭反射") },
		{ TEXT("VIRTUAL SHADOW MAPS  //  OFF = CASCADED SHADOW MAPS"), TEXT("虚拟阴影贴图  //  关 = 退回级联阴影贴图") },
		{ TEXT("TEMPORAL SUPER-RESOLUTION (TSR)  //  OFF = NO ANTI-ALIASING"), TEXT("时间超级分辨率（TSR）  //  关 = 关闭抗锯齿") },
		{ TEXT("ANTI-ALIASING (TSR)"), TEXT("抗锯齿（TSR）") },
		{ TEXT("ROWS %02d-%02d OF %02d"), TEXT("第 %02d-%02d 项 / 共 %02d 项") },
		{ TEXT("SCROLL  //  MORE SETTINGS BELOW"), TEXT("滚动  //  下方还有更多设置") },
		{ TEXT("TEXTURE CLARITY"), TEXT("贴图清晰度") },
		{ TEXT("CASCADED SHADOWS"), TEXT("级联阴影") },
		{ TEXT("PRESS CONFIRM"), TEXT("按确认键") },
		{ TEXT("LOW"), TEXT("低") },
		{ TEXT("MEDIUM"), TEXT("中") },
		{ TEXT("HIGH"), TEXT("高") },
		{ TEXT("ULTRA"), TEXT("超高") },
		{ TEXT("EPIC"), TEXT("极致") },
		{ TEXT("ON"), TEXT("开") },
		{ TEXT("OFF"), TEXT("关") },
		{ TEXT("FULLSCREEN"), TEXT("全屏独占") },
		{ TEXT("BORDERLESS"), TEXT("无边框") },
		{ TEXT("WINDOWED"), TEXT("窗口") },
		{ TEXT("UNLIMITED"), TEXT("不限") },
		{ TEXT("%d FPS"), TEXT("%d 帧/秒") },
		{ TEXT("PERFORMANCE  //  LUMEN GI + REFLECTIONS OFF  //  LOWEST SHADOW + VIEW DISTANCE"), TEXT("性能优先  //  关闭 Lumen 全局光照与反射  //  最低阴影与视距") },
		{ TEXT("BALANCED  //  IRRADIANCE-FIELD LUMEN GI  //  MEDIUM SHADOWS + VIEW DISTANCE"), TEXT("均衡  //  Lumen 辐照场全局光照  //  中等阴影与视距") },
		{ TEXT("RECOMMENDED  //  FULL LUMEN GI + REFLECTIONS  //  HIGH QUALITY VIRTUAL SHADOWS"), TEXT("推荐  //  完整 Lumen 全局光照与反射  //  高质量虚拟阴影") },
		{ TEXT("MAXIMUM  //  ULTRA SHADOWS + 200% TSR HISTORY  //  FULL VIEW DISTANCE"), TEXT("极致画质  //  超高阴影 + 200% TSR 历史帧  //  完整视距") },
		{ TEXT("CUSTOM  //  PER-GROUP OVERRIDES  //  EVERY RENDER FEATURE TUNED INDIVIDUALLY"), TEXT("自定义  //  各项单独覆盖  //  每个渲染特性均可单独调节或关闭") },
		{ TEXT("LIVE RENDER TELEMETRY"), TEXT("实时渲染遥测") },
		{ TEXT("AUTO-SAVED  //  PROFILE"), TEXT("已自动保存  //  存档") },
		{ TEXT("FRAME RATE"), TEXT("帧率") },
		{ TEXT("FRAME TIME"), TEXT("帧时间") },
		{ TEXT("OUTPUT"), TEXT("输出分辨率") },
		{ TEXT("%.1f MS"), TEXT("%.1f 毫秒") },
		{ TEXT("ACTIVE RENDER FEATURES"), TEXT("当前渲染特性") },
		{ TEXT("LUMEN GLOBAL ILLUMINATION"), TEXT("Lumen 全局光照") },
		{ TEXT("LUMEN REFLECTIONS"), TEXT("Lumen 反射") },
		{ TEXT("VIRTUAL SHADOW MAPS"), TEXT("虚拟阴影贴图") },
		{ TEXT("TSR UPSCALING"), TEXT("TSR 超分") },
		{ TEXT("%d%% SCREEN"), TEXT("%d%% 屏幕比例") },
		{ TEXT("VIEW DISTANCE SCALE"), TEXT("视距缩放") },
		{ TEXT("VISUAL EFFECTS"), TEXT("视觉特效") },
		{ TEXT("ENGINE STATE  //  LIVE CONSOLE VARIABLES"), TEXT("引擎状态  //  实时控制台变量") },
		{ TEXT("F2 QUICK-CYCLES THE QUALITY PRESET FROM ANY SCREEN  //  ESC / B RETURNS"), TEXT("任意界面按 F2 快速切换画质预设  //  ESC / B 返回") },
		{ TEXT("ACTIVE INPUT  //  XINPUT GAMEPAD"), TEXT("当前输入  //  XINPUT 手柄") },
		{ TEXT("ACTIVE INPUT  //  KEYBOARD + MOUSE"), TEXT("当前输入  //  键盘 + 鼠标") },

		// ---------------------------------------------------------------- in-race HUD
		{ TEXT("N"), TEXT("北") },
		{ TEXT("KM/H"), TEXT("公里/时") },
		{ TEXT("%.1f M/S2"), TEXT("%.1f 米/秒²") },
		{ TEXT("PAINT"), TEXT("涂装") },
		{ TEXT("WEATHER  //  LIVE"), TEXT("天气  //  实时") },
		{ TEXT("GRIP %d%%"), TEXT("抓地 %d%%") },
		{ TEXT("GET READY"), TEXT("准备就绪") },
		{ TEXT("EVENT 0%d // %s"), TEXT("赛事 0%d // %s") },
		{ TEXT("STAGE  %d / %d"), TEXT("赛段  %d / %d") },
		{ TEXT("ELAPSED"), TEXT("已用时") },
		{ TEXT("CHECKPOINT  %d / %d  ·  %s"), TEXT("检查点  %d / %d  ·  %s") },
		{ TEXT("LAP"), TEXT("圈数") },
		{ TEXT("LAP TIME"), TEXT("本圈用时") },
		{ TEXT("CHECKPOINT  %d / %d"), TEXT("检查点  %d / %d") },
		{ TEXT("BEST %s   //   GOLD %s"), TEXT("最佳 %s   //   金牌 %s") },
		{ TEXT("RT THROTTLE  ·  LT BRAKE  ·  LS STEER  ·  A DRIFT  ·  X NITRO  ·  Y CAMERA  ·  B RECOVER  ·  START PAUSE"), TEXT("RT 油门 · LT 刹车 · LS 转向 · A 漂移 · X 氮气 · Y 视角 · B 复位 · START 暂停") },
		{ TEXT("W/S THROTTLE  ·  A/D STEER  ·  SPACE DRIFT  ·  SHIFT NITRO  ·  C CAMERA  ·  R RECOVER  ·  ESC PAUSE"), TEXT("W/S 油门 · A/D 转向 · SPACE 漂移 · SHIFT 氮气 · C 视角 · R 复位 · ESC 暂停") },
		{ TEXT("RT THROTTLE  ·  LT BRAKE  ·  LS STEER  ·  A DRIFT  ·  X NITRO  ·  Y CAMERA  ·  VIEW WEATHER  ·  B RECOVER  ·  START MENU"), TEXT("RT 油门 · LT 刹车 · LS 转向 · A 漂移 · X 氮气 · Y 视角 · VIEW 天气 · B 复位 · START 菜单") },
		{ TEXT("W/S THROTTLE  ·  A/D STEER  ·  SPACE DRIFT  ·  SHIFT NITRO  ·  C CAMERA  ·  V WEATHER  ·  R RECOVER  ·  ESC MENU"), TEXT("W/S 油门 · A/D 转向 · SPACE 漂移 · SHIFT 氮气 · C 视角 · V 天气 · R 复位 · ESC 菜单") },
		{ TEXT("AIRBORNE  %.1fs"), TEXT("腾空  %.1fs") },
		{ TEXT("DRIFTING"), TEXT("漂移中") },
		{ TEXT("WRONG WAY"), TEXT("逆行") },
		{ TEXT("TURN AROUND  //  PRESS B TO RECOVER"), TEXT("请调头  //  按 B 复位") },
		{ TEXT("TURN AROUND  //  PRESS R TO RECOVER"), TEXT("请调头  //  按 R 复位") },

		// ---------------------------------------------------------------- free ride HUD
		{ TEXT("FREE RIDE // PRIME RIDGE"), TEXT("自由骑 // PRIME RIDGE") },
		{ TEXT("OPEN WORLD"), TEXT("开放世界") },
		{ TEXT("FUEL CACHES"), TEXT("燃料缓存") },
		{ TEXT("NEAREST CACHE  %d m"), TEXT("最近缓存  %d 米") },
		{ TEXT("ALL 12 CACHES SECURED  //  PRIME RIDGE COMPLETE"), TEXT("12 个缓存全部回收  //  PRIME RIDGE 探索完成") },
		{ TEXT("VIEW / RB  CYCLE WEATHER"), TEXT("VIEW / RB  切换天气") },
		{ TEXT("V  CYCLE WEATHER"), TEXT("V  切换天气") },

		// ---------------------------------------------------------------- pause menu
		{ TEXT("PAUSED"), TEXT("已暂停") },
		{ TEXT("%s  //  %s  //  STAGE %d / %d"), TEXT("%s  //  %s  //  赛段 %d / %d") },
		{ TEXT("RACE TIME  %s   //   POSITION  P%d"), TEXT("比赛用时  %s   //   名次  P%d") },
		{ TEXT("RESUME EVENT"), TEXT("继续比赛") },
		{ TEXT("RESTART EVENT"), TEXT("重新开始") },
		{ TEXT("GRAPHICS & DISPLAY"), TEXT("画质与显示") },
		{ TEXT("ABANDON TO EVENTS"), TEXT("放弃并返回赛事") },

		// ---------------------------------------------------------------- results page
		{ TEXT("EVENT COMPLETE"), TEXT("赛事完成") },
		{ TEXT("%s  //  %s  //  %d STAGES"), TEXT("%s  //  %s  //  %d 赛段") },
		{ TEXT("FINISH TIME"), TEXT("完赛用时") },
		{ TEXT("NEW PERSONAL BEST"), TEXT("新的个人最佳") },
		{ TEXT("PREVIOUS BEST  %s"), TEXT("此前最佳  %s") },
		{ TEXT("FIRST RECORDED RUN ON THIS ROUTE"), TEXT("此路线的首次记录") },
		{ TEXT("POSITION"), TEXT("名次") },
		{ TEXT("CHEQUERED FLAG"), TEXT("冲线名次") },
		{ TEXT("GOLD"), TEXT("金牌") },
		{ TEXT("SILVER"), TEXT("银牌") },
		{ TEXT("BRONZE"), TEXT("铜牌") },
		{ TEXT("EARNED"), TEXT("已达成") },
		{ TEXT("TARGET"), TEXT("目标") },
		{ TEXT("PURSE AWARDED"), TEXT("奖金入账") },
		{ TEXT("+%s CREDITS"), TEXT("+%s 信用点") },
		{ TEXT("CREDIT BALANCE  %s"), TEXT("信用点余额  %s") },
		{ TEXT("STANDINGS"), TEXT("排名") },
		{ TEXT("FINAL CLASSIFICATION"), TEXT("最终成绩") },
		{ TEXT("POS"), TEXT("名次") },
		{ TEXT("DRIVER"), TEXT("车手") },
		{ TEXT("VEHICLE"), TEXT("车辆") },
		{ TEXT("TIME"), TEXT("用时") },
		{ TEXT("ON TRACK"), TEXT("行驶中") },
		{ TEXT("RUN TELEMETRY"), TEXT("本局遥测") },
		{ TEXT("CHECKPOINTS PASSED"), TEXT("通过检查点") },
		{ TEXT("RESETS USED"), TEXT("复位次数") },
		{ TEXT("WEATHER"), TEXT("天气") },
		{ TEXT("BEST LAP"), TEXT("最佳圈速") },
		{ TEXT("SURFACE AT FINISH"), TEXT("冲线路面") },
		{ TEXT("BACK TO EVENTS"), TEXT("返回赛事") },
		{ TEXT("MAIN MENU"), TEXT("主菜单") },
		{ TEXT("PROFILE SAVED"), TEXT("存档已保存") },
		{ TEXT("YOU"), TEXT("你") },
		{ TEXT("GOLD MEDAL"), TEXT("金牌") },
		{ TEXT("SILVER MEDAL"), TEXT("银牌") },
		{ TEXT("BRONZE MEDAL"), TEXT("铜牌") },
		{ TEXT("FINISHED  //  NO MEDAL"), TEXT("完赛  //  未获奖牌") },

		// ---------------------------------------------------------------- banners (GameMode)
		{ TEXT("FREE RIDE"), TEXT("自由骑") },
		{ TEXT("EXPLORE PRIME RIDGE  //  SECURE FUEL CACHES  //  %d / 12"), TEXT("探索 PRIME RIDGE  //  回收燃料缓存  //  %d / 12") },
		{ TEXT("GOLDEN HOUR ABOVE PRIME RIDGE"), TEXT("金色时刻笼罩 PRIME RIDGE") },
		{ TEXT("SANDSTORM WARNING  //  GRIP -7%"), TEXT("沙尘暴预警  //  抓地 -7%") },
		{ TEXT("SUPERCELL OVERHEAD  //  VISIBILITY LOW"), TEXT("超级单体雷暴过境  //  能见度低") },
		{ TEXT("BLIZZARD  //  GRIP -22%"), TEXT("暴风雪  //  抓地 -22%") },
		{ TEXT("QUALITY  //  %s"), TEXT("画质  //  %s") },
		{ TEXT("VEHICLE RECOVERED"), TEXT("车辆已复位") },
		{ TEXT("RESET TO ROUTE  //  +1 RESET"), TEXT("已复位到赛道  //  复位次数 +1") },
		{ TEXT("RESET TO NEAREST ROUTE POINT"), TEXT("已复位到最近赛道点") },
		{ TEXT("CHECKPOINT %d / %d"), TEXT("检查点 %d / %d") },
		{ TEXT("LAP %d / %d"), TEXT("第 %d / %d 圈") },
		{ TEXT("LAP TIME %s  //  +18 BOOST"), TEXT("本圈用时 %s  //  氮气 +18") },
		{ TEXT("+18 BOOST  //  KEEP THE PEDAL DOWN"), TEXT("氮气 +18  //  油门到底") },
		{ TEXT("+250 CREDITS  //  CACHE %d / 12"), TEXT("+250 信用点  //  缓存 %d / 12") },
		{ TEXT("FUEL CACHE SECURED"), TEXT("燃料缓存已回收") },
		{ TEXT("GO!"), TEXT("出发！") },

		// ---------------------------------------------------------------- events data
		{ TEXT("SINAI RALLY RAID"), TEXT("西奈沙漠拉力赛") },
		{ TEXT("GULF OF SUEZ  //  SHARM EL-SHEIKH  //  10 STAGES"), TEXT("苏伊士湾  //  沙姆沙伊赫  //  10 赛段") },
		{ TEXT("Point-to-point desert raid across the Sinai: Gulf of Suez highway start, high dunes, red rock canyon, Red Sea coast, dry riverbed, salt flats, mountain climb, dune maze, gravel attack and the Sharm El-Sheikh finish."), TEXT("横贯西奈半岛的点对点沙漠拉力：苏伊士湾公路起点、高沙丘、红岩峡谷、红海海岸、干涸河床、盐碱滩、山地攀爬、沙丘迷宫、碎石冲刺，直至沙姆沙伊赫终点。") },
		{ TEXT("GOLDEN HOUR"), TEXT("金色时刻") },
		{ TEXT("STORM CHASE"), TEXT("风暴追击") },
		{ TEXT("BLACK BASIN  //  2 LAP CIRCUIT"), TEXT("黑盆火山区  //  2 圈环线") },
		{ TEXT("Thunderheads swallow the volcanic basin. Two laps of wet, fast, punishing switchbacks lit by lightning."), TEXT("雷暴云团吞没火山盆地。两圈湿滑、高速、严苛的连续发卡弯，全程被闪电照亮。") },
		{ TEXT("SUPERCELL"), TEXT("超级单体雷暴") },
		{ TEXT("ALPINE PASS  //  BLIZZARD"), TEXT("高山隘口  //  暴风雪") },
		{ TEXT("Climb into the frozen Crown Range. Zero visibility, ice-cold grip and a long ridge road above the clouds."), TEXT("攀入冰封的皇冠山脉。能见度归零，冰冷抓地，一条悬于云海之上的漫长山脊公路。") },
		{ TEXT("WHITEOUT"), TEXT("极地白障") },
		{ TEXT("SS1 · GULF OF SUEZ START"), TEXT("SS1 · 苏伊士湾起点") },
		{ TEXT("SS2 · HIGH-SPEED DUNES"), TEXT("SS2 · 沙丘高速段") },
		{ TEXT("SS3 · ROCK CANYON"), TEXT("SS3 · 岩石峡谷段") },
		{ TEXT("SS4 · RED SEA COAST"), TEXT("SS4 · 红海海岸段") },
		{ TEXT("SS5 · DRY RIVERBED"), TEXT("SS5 · 干河床段") },
		{ TEXT("SS6 · SALT FLAT"), TEXT("SS6 · 盐碱滩段") },
		{ TEXT("SS7 · MOUNTAIN CLIMB"), TEXT("SS7 · 山地攀爬段") },
		{ TEXT("SS8 · DUNE MAZE"), TEXT("SS8 · 沙丘迷宫段") },
		{ TEXT("SS9 · GRAVEL ATTACK"), TEXT("SS9 · 碎石冲刺段") },
		{ TEXT("SS10 · SHARM EL-SHEIKH FINISH"), TEXT("SS10 · 沙姆沙伊赫终点") },

		// ---------------------------------------------------------------- vehicles data
		{ TEXT("DUNE REAPER"), TEXT("沙丘收割者") },
		{ TEXT("BAJA TROPHY TRUCK"), TEXT("BAJA 奖杯卡车") },
		{ TEXT("Long-travel suspension. V8 muscle. Born for the dunes."), TEXT("长行程悬挂，V8 肌肉动力，为沙丘而生。") },
		{ TEXT("SOLAR ORANGE"), TEXT("太阳橙") },
		{ TEXT("ION CYAN"), TEXT("离子青") },
		{ TEXT("ACID LIME"), TEXT("酸橙绿") },
		{ TEXT("GHOST WHITE"), TEXT("幽灵白") },
		{ TEXT("RIDGE BREAKER"), TEXT("山脊破袭者") },
		{ TEXT("RALLY RAID 4X4"), TEXT("拉力四驱 4X4") },
		{ TEXT("Twin-turbo power, iron-clad stability, unstoppable pace."), TEXT("双涡轮增压，钢铁般稳定，势不可挡。") },
		{ TEXT("HEMATITE RED"), TEXT("赤铁红") },
		{ TEXT("COBALT STRIKE"), TEXT("钴蓝突击") },
		{ TEXT("OBSIDIAN"), TEXT("黑曜石") },
		{ TEXT("SANDSTORM YELLOW"), TEXT("沙暴黄") },
		{ TEXT("SAND VIPER"), TEXT("沙海蝰蛇") },
		{ TEXT("MID-ENGINE DUNE BUGGY"), TEXT("中置引擎沙地越野车") },
		{ TEXT("Featherweight frame, razor turn-in, brutal boost surge."), TEXT("轻量车架，刀锋般转向，狂暴氮气爆发。") },
		{ TEXT("SIGNAL YELLOW"), TEXT("信号黄") },
		{ TEXT("PLASMA MAGENTA"), TEXT("等离子洋红") },
		{ TEXT("TOXIC TEAL"), TEXT("毒青") },
		{ TEXT("WHITEOUT WHITE"), TEXT("极地白") },

		// ---------------------------------------------------------------- weather / biome / surface names
		{ TEXT("CLEAR SKIES"), TEXT("晴朗天空") },
		{ TEXT("SANDSTORM"), TEXT("沙尘暴") },
		{ TEXT("THUNDERSTORM"), TEXT("雷暴") },
		{ TEXT("BLIZZARD"), TEXT("暴风雪") },
		{ TEXT("UNKNOWN"), TEXT("未知") },
		{ TEXT("BASE CAMP"), TEXT("大本营") },
		{ TEXT("EMBER DUNES"), TEXT("余烬沙海") },
		{ TEXT("RED MESA"), TEXT("红岩台地") },
		{ TEXT("BLACK BASIN"), TEXT("黑盆火山") },
		{ TEXT("CROWN RANGE"), TEXT("皇冠山脉") },
		{ TEXT("GULF OF SUEZ HIGHWAY"), TEXT("苏伊士湾公路") },
		{ TEXT("HIGH DUNES"), TEXT("高沙丘") },
		{ TEXT("ROCK CANYON"), TEXT("岩石峡谷") },
		{ TEXT("RED SEA COAST"), TEXT("红海海岸") },
		{ TEXT("DRY RIVERBED"), TEXT("干河床") },
		{ TEXT("SALT FLAT"), TEXT("盐湖盐碱地") },
		{ TEXT("MOUNTAIN CLIMB"), TEXT("山地攀爬") },
		{ TEXT("DUNE MAZE"), TEXT("沙丘迷宫") },
		{ TEXT("GRAVEL ATTACK"), TEXT("碎石冲刺") },
		{ TEXT("SHARM EL-SHEIKH"), TEXT("沙姆沙伊赫") },
		{ TEXT("WASTELAND"), TEXT("荒原") },
		{ TEXT("ASPHALT HIGHWAY"), TEXT("沥青公路") },
		{ TEXT("COASTAL SAND"), TEXT("海岸沙地") },
		{ TEXT("DUNE SAND TRACK"), TEXT("沙丘沙道") },
		{ TEXT("LOOSE DUNE SAND"), TEXT("松散沙丘") },
		{ TEXT("CANYON GRAVEL"), TEXT("峡谷砂石") },
		{ TEXT("RED SANDSTONE"), TEXT("红砂岩") },
		{ TEXT("COASTAL GRAVEL"), TEXT("海岸砾石") },
		{ TEXT("CORAL GRAVEL"), TEXT("珊瑚砾石") },
		{ TEXT("CRACKED MUD"), TEXT("龟裂泥地") },
		{ TEXT("WADI SILT"), TEXT("干河淤泥") },
		{ TEXT("SALT PAN"), TEXT("盐壳盐滩") },
		{ TEXT("SABKHA CRUST"), TEXT("盐碱硬壳") },
		{ TEXT("MOUNTAIN GRAVEL"), TEXT("山路砂石") },
		{ TEXT("ROCKY SLOPE"), TEXT("多石山坡") },
		{ TEXT("MAZE SAND TRACK"), TEXT("迷宫沙道") },
		{ TEXT("DUNE SAND"), TEXT("沙丘细沙") },
		{ TEXT("CRUSHED GRAVEL"), TEXT("碎石路面") },
		{ TEXT("GRAVEL FIELD"), TEXT("碎石地带") },
		{ TEXT("CITY ASPHALT"), TEXT("城市沥青") },
		{ TEXT("PAVED PLAZA"), TEXT("铺装广场") },
		{ TEXT("SNOW & ICE"), TEXT("冰雪路面") },
		{ TEXT("PACKED DIRT"), TEXT("压实土路") },
		{ TEXT("SANDSTONE"), TEXT("砂岩") },
		{ TEXT("WET BASALT"), TEXT("湿玄武岩") },
		{ TEXT("LOOSE SAND"), TEXT("松软沙地") },
	};

	const TMap<FStringView, const TCHAR*>& GetTable()
	{
		static const TMap<FStringView, const TCHAR*>* Table = []()
		{
			TMap<FStringView, const TCHAR*>* M = new TMap<FStringView, const TCHAR*>();
			M->Reserve(UE_ARRAY_COUNT(GZhTable));
			for (const FLocEntry& E : GZhTable) M->Add(FStringView(E.En), E.Zh);
			return M;
		}();
		return *Table;
	}

	int32 GCurrentLanguage = FFuelLoc::EN;
}

int32 FFuelLoc::DetectSystemLanguage()
{
	// 1) The engine culture (editor -game, or a build started with -culture=zh-*).
	const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
	if (Culture.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) return ZH;
#if PLATFORM_WINDOWS
	// 2) Packaged Shipping builds report the default "en" UE culture unless a culture switch is passed,
	//    so fall back to the Windows display language: any Chinese UI language selects Simplified Chinese.
	const LANGID UiLang = ::GetUserDefaultUILanguage();
	if (PRIMARYLANGID(UiLang) == LANG_CHINESE) return ZH;
#endif
	return EN;
}

int32 FFuelLoc::ParseCommandLineLanguage()
{
	FString Val;
	if (!FParse::Value(FCommandLine::Get(), TEXT("Lang="), Val)) return -1;
	Val = Val.ToLower();
	if (Val.StartsWith(TEXT("zh")) || Val == TEXT("chinese") || Val == TEXT("cn") || Val == TEXT("中文")) return ZH;
	if (Val.StartsWith(TEXT("en")) || Val == TEXT("english")) return EN;
	return -1;
}

int32 FFuelLoc::GetLanguage()
{
	return GCurrentLanguage;
}

bool FFuelLoc::IsZh()
{
	return GCurrentLanguage == ZH;
}

void FFuelLoc::SetLanguage(int32 Lang)
{
	GCurrentLanguage = (Lang == ZH) ? ZH : EN;
}

FString FFuelLoc::LanguageName(int32 Lang)
{
	return (Lang == ZH) ? FString(TEXT("简体中文")) : FString(TEXT("ENGLISH"));
}

FString FFuelLoc::T(const TCHAR* English)
{
	if (!English) return FString();
	if (GCurrentLanguage != ZH) return FString(English);
	if (const TCHAR* const* Found = GetTable().Find(FStringView(English))) return FString(*Found);
	return FString(English);
}

FString FFuelLoc::T(const FString& English)
{
	if (GCurrentLanguage != ZH || English.IsEmpty()) return English;
	if (const TCHAR* const* Found = GetTable().Find(FStringView(*English, English.Len()))) return FString(*Found);
	return English;
}

FString FFuelLoc::FormatRuntime(const TCHAR* Fmt, ...)
{
	FString Out;
	if (!Fmt) return Out;

	TCHAR Buf[128];
	va_list Args;
	va_start(Args, Fmt);
	for (const TCHAR* P = Fmt; *P; )
	{
		if (*P != TEXT('%'))
		{
			Out.AppendChar(*P++);
			continue;
		}
		++P;
		if (*P == TEXT('%')) { Out.AppendChar(TEXT('%')); ++P; continue; }

		// flags / width
		FString Spec(TEXT("%"));
		bool bLeft = false, bZero = false;
		while (*P == TEXT('-') || *P == TEXT('0') || *P == TEXT('+') || *P == TEXT(' '))
		{
			if (*P == TEXT('-')) bLeft = true;
			if (*P == TEXT('0')) bZero = true;
			Spec.AppendChar(*P++);
		}
		while (FChar::IsDigit(*P)) Spec.AppendChar(*P++);
		// precision
		int32 Precision = -1;
		if (*P == TEXT('.'))
		{
			Spec.AppendChar(*P++);
			Precision = 0;
			while (FChar::IsDigit(*P)) { Precision = Precision * 10 + (*P - TEXT('0')); Spec.AppendChar(*P++); }
		}
		// length modifiers (ignored: args are promoted to int / double)
		while (*P == TEXT('l') || *P == TEXT('h')) ++P;

		const TCHAR Conv = *P;
		if (Conv == 0) break;
		++P;

		switch (Conv)
		{
		case TEXT('d'):
		case TEXT('i'):
		{
			const int32 V = va_arg(Args, int32);
			FCString::Sprintf(Buf, TEXT("%d"), V);
			Out += Buf;
			break;
		}
		case TEXT('u'):
		case TEXT('x'):
		case TEXT('X'):
		{
			const uint32 V = va_arg(Args, uint32);
			if (Conv == TEXT('u')) FCString::Sprintf(Buf, TEXT("%u"), V);
			else if (Conv == TEXT('x')) FCString::Sprintf(Buf, TEXT("%x"), V);
			else FCString::Sprintf(Buf, TEXT("%X"), V);
			Out += Buf;
			break;
		}
		case TEXT('c'):
		{
			Out.AppendChar((TCHAR)va_arg(Args, int32));
			break;
		}
		case TEXT('s'):
		{
			const TCHAR* S = va_arg(Args, const TCHAR*);
			if (!S) S = TEXT("(null)");
			Out += S;
			break;
		}
		case TEXT('f'):
		{
			const double V = va_arg(Args, double);
			// Select a literal format so the compile-time checker is satisfied.
			if (Precision < 0) { FCString::Sprintf(Buf, TEXT("%f"), V); }
			else if (Precision == 0) { FCString::Sprintf(Buf, TEXT("%.0f"), V); }
			else if (Precision == 1) { FCString::Sprintf(Buf, TEXT("%.1f"), V); }
			else if (Precision == 2) { FCString::Sprintf(Buf, TEXT("%.2f"), V); }
			else if (Precision == 3) { FCString::Sprintf(Buf, TEXT("%.3f"), V); }
			else { FCString::Sprintf(Buf, TEXT("%.4f"), V); }
			Out += Buf;
			break;
		}
		default:
			Out.AppendChar(Conv);
			break;
		}
	}
	va_end(Args);
	return Out;
}