import unreal
unreal.log("[FuelTest] Hello from UE Python %s" % unreal.SystemLibrary.get_engine_version())
unreal.log("[FuelTest] Project dir: %s" % unreal.Paths.project_dir())
unreal.log("[FuelTest] Content dir: %s" % unreal.Paths.project_content_dir())