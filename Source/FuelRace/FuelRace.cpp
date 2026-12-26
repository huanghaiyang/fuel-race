// ============================================================================
// 文件：FuelRace.cpp
// 所属模块：模块入口（Module）
// 文件职责：
//   注册 FuelRace 主游戏模块。IMPLEMENT_PRIMARY_GAME_MODULE 宏把本模块声明为
//   可执行游戏的主模块（Primary Game Module），并绑定默认实现 FDefaultGameModuleImpl
//   （无需自定义 StartupModule/ShutdownModule 逻辑时的标准做法）。
// 备注：
//   - 若将来需要在模块启动/关闭时注册全局对象（如自定义资产类型、命令行钩子），
//     可改为自定义 FGameModuleImpl 子类并在此实现 StartupModule/ShutdownModule。
// ============================================================================

#include "FuelRace.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, FuelRace, "FuelRace");