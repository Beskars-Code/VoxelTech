#include "Misc/Paths.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"
#include "Visibility/VoxelHorizonVisibility.h"

class FVoxelHorizonRenderingModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/VoxelHorizon"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
		PostEngineInit = FCoreDelegates::GetOnPostEngineInit().AddStatic(&InitializeHorizonVisibility);
		InitializeHorizonVisibility();
	}

	void ShutdownModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInit);
		ReleaseHorizonVisibility();
	}

private:
	FDelegateHandle PostEngineInit;
};

IMPLEMENT_MODULE(FVoxelHorizonRenderingModule, VoxelHorizonRendering);
