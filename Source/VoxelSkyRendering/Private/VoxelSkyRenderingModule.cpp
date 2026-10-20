#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

class FVoxelSkyRenderingModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/VoxelSky"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
	}
};

IMPLEMENT_MODULE(FVoxelSkyRenderingModule, VoxelSkyRendering);
