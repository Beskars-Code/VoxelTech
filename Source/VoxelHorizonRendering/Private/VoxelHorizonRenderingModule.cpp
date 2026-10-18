#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

class FVoxelHorizonRenderingModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/VoxelHorizon"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
	}
};

IMPLEMENT_MODULE(FVoxelHorizonRenderingModule, VoxelHorizonRendering);
