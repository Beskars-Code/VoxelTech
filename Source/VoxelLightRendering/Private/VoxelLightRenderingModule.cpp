#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

class FVoxelLightRenderingModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/VoxelLight"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
	}
};

IMPLEMENT_MODULE(FVoxelLightRenderingModule, VoxelLightRendering);
