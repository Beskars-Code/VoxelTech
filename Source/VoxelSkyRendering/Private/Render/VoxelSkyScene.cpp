#include "Render/VoxelSkyScene.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "EngineModule.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RendererInterface.h"
#include "RenderGraphBuilder.h"
#include "RHIStaticStates.h"
#include "SceneRenderTargetParameters.h"
#include "ShaderParameterStruct.h"

DECLARE_GPU_STAT_NAMED(VoxelSky, TEXT("VoxelSky"));

namespace
{
	TAutoConsoleVariable<int32> CVarDraw(TEXT("voxel.Sky.Draw"), 1,
		TEXT("1 draws the voxel sky (the sun and moons, stars, aurora and blocky clouds); 0 leaves only Unreal's sky."),
		ECVF_RenderThreadSafe);

	/** Suns and moons the pass draws at most: the sun and seven moons. */
	constexpr int32 MaxBodies = 8;

	class FVoxelSkyPS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FVoxelSkyPS);
		SHADER_USE_PARAMETER_STRUCT(FVoxelSkyPS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
		{
			Environment.SetDefine(TEXT("MAX_BODIES"), MaxBodies);
		}

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
			// Per body: toward it and its half width (radians); its light and glow; toward what lights it and the glow's
			// reach; its seed and whether it shines by itself.
			SHADER_PARAMETER_ARRAY(FVector4f, BodyDirections, [MaxBodies])
			SHADER_PARAMETER_ARRAY(FVector4f, BodyLights, [MaxBodies])
			SHADER_PARAMETER_ARRAY(FVector4f, BodyTowardLights, [MaxBodies])
			SHADER_PARAMETER_ARRAY(FUintVector4, BodyKinds, [MaxBodies])
			SHADER_PARAMETER(uint32, BodyCount)
			SHADER_PARAMETER(FMatrix44f, WorldToSky)
			SHADER_PARAMETER(float, StarBrightness)
			SHADER_PARAMETER(float, AuroraBrightness)
			SHADER_PARAMETER(FVector3f, AuroraLow)
			SHADER_PARAMETER(FVector3f, AuroraHigh)
			SHADER_PARAMETER(float, CloudBottom)
			SHADER_PARAMETER(float, CloudThickness)
			SHADER_PARAMETER(float, CloudCellSize)
			SHADER_PARAMETER(float, CloudCoverage)
			SHADER_PARAMETER(float, CloudDarkness)
			SHADER_PARAMETER(FIntPoint, CloudCameraCell)
			SHADER_PARAMETER(FVector2f, CloudCameraInCell)
			SHADER_PARAMETER(float, CameraHeight)
			SHADER_PARAMETER(uint32, CloudSeed)
			SHADER_PARAMETER(FVector3f, CloudSkyLight)
			SHADER_PARAMETER(FVector3f, CloudSunLight)
			SHADER_PARAMETER(FVector3f, CloudTowardSun)
			SHADER_PARAMETER(float, CloudFadeStart)
			SHADER_PARAMETER(float, CloudFadeEnd)
			SHADER_PARAMETER(float, HazeEnd)
			SHADER_PARAMETER(float, HazeThickness)
			SHADER_PARAMETER(float, Seconds)
			RENDER_TARGET_BINDING_SLOTS()
		END_SHADER_PARAMETER_STRUCT()
	};

	IMPLEMENT_GLOBAL_SHADER(FVoxelSkyPS, "/VoxelSky/Private/VoxelSky.usf", "SkyPS", SF_Pixel);

	FVector3f ToVector(const FLinearColor& Color)
	{
		return FVector3f(Color.R, Color.G, Color.B);
	}

	FVector4f ToVector4(const FVector3f& Vector, float W)
	{
		return FVector4f(Vector.X, Vector.Y, Vector.Z, W);
	}

	void SetBodies(const TArray<FVoxelSkyBody>& Bodies, FVoxelSkyPS::FParameters& Pass)
	{
		Pass.BodyCount = static_cast<uint32>(FMath::Min(Bodies.Num(), MaxBodies));
		for (uint32 Index = 0; Index < Pass.BodyCount; ++Index)
		{
			const FVoxelSkyBody& Body = Bodies[Index];
			Pass.BodyDirections[Index] = ToVector4(Body.Direction.GetSafeNormal(), FMath::DegreesToRadians(Body.Size) * 0.5f);
			Pass.BodyLights[Index] = ToVector4(ToVector(Body.Light), Body.Glow);
			Pass.BodyTowardLights[Index] = ToVector4(Body.TowardLight, Body.GlowReach);
			Pass.BodyKinds[Index] = FUintVector4(Body.Seed, Body.TowardLight.IsNearlyZero() ? 1u : 0u, 0u, 0u);
		}
	}

	/** The clouds, seen from a camera (Unreal world centimeters). */
	void SetClouds(const FVoxelSkyClouds& Clouds, const FVector& Camera, FVoxelSkyPS::FParameters& Pass)
	{
		const FVoxelSkyCloudPlace Place = VoxelSkyCloudPlace(Clouds, Camera);
		Pass.CloudCameraCell = Place.Cell;
		Pass.CloudCameraInCell = Place.InCell;
		Pass.CameraHeight = static_cast<float>(Camera.Z / 100.0);
		Pass.CloudBottom = Clouds.Bottom;
		Pass.CloudThickness = Clouds.Thickness;
		Pass.CloudCellSize = FMath::Max(Clouds.CellSize, 1.f);
		Pass.CloudCoverage = Clouds.Coverage;
		Pass.CloudDarkness = Clouds.Darkness;
		Pass.CloudSeed = Clouds.Seed;
		Pass.CloudSkyLight = ToVector(Clouds.SkyLight);
		Pass.CloudSunLight = ToVector(Clouds.SunLight);
		Pass.CloudTowardSun = Clouds.TowardSun.GetSafeNormal();
		Pass.CloudFadeStart = Clouds.FadeStart;
		Pass.CloudFadeEnd = FMath::Max(Clouds.FadeEnd, Clouds.FadeStart + 1.f);
	}

	void SetHaze(const FVoxelSkyHaze& Haze, FVoxelSkyPS::FParameters& Pass)
	{
		const bool bHazy = Haze.End > 0.f && Haze.EndLight < 1.f;
		Pass.HazeEnd = FMath::Max(Haze.End, 1.f);
		Pass.HazeThickness = bHazy ? -FMath::Loge(FMath::Max(Haze.EndLight, 1e-4f)) : 0.f;
	}
}

void FVoxelSkyScene::Start()
{
	check(IsInRenderingThread());
	Hook = GetRendererModule().RegisterPostOpaqueRenderDelegate(FPostOpaqueRenderDelegate::CreateSP(this, &FVoxelSkyScene::DrawView));
}

void FVoxelSkyScene::Stop()
{
	check(IsInRenderingThread());
	GetRendererModule().RemovePostOpaqueRenderDelegate(Hook);
	Hook.Reset();
	Views.Reset();
}

void FVoxelSkyScene::NoteView(const FSceneView& View)
{
	Views.Add({View.ViewUniformBuffer, View.ViewMatrices.GetViewOrigin()});
}

const FVoxelSkyScene::FNotedView* FVoxelSkyScene::FindView(const FRHIUniformBuffer* ViewBuffer) const
{
	return Views.FindByPredicate([ViewBuffer](const FNotedView& View) { return View.ViewBuffer.GetReference() == ViewBuffer; });
}

void FVoxelSkyScene::DrawView(FPostOpaqueRenderParameters& Parameters)
{
	const FNotedView* View = FindView(Parameters.ViewUniformBuffer);
	if (!View || !Parameters.GraphBuilder || !Parameters.ColorTexture || !Parameters.SceneTexturesUniformParams || CVarDraw.GetValueOnRenderThread() == 0)
	{
		return;
	}
	FRDGBuilder& Graph = *Parameters.GraphBuilder;
	RDG_EVENT_SCOPE_STAT(Graph, VoxelSky, "VoxelSky");
	auto* Pass = Graph.AllocParameters<FVoxelSkyPS::FParameters>();
	Pass->View = View->ViewBuffer;
	Pass->SceneTextures = Parameters.SceneTexturesUniformParams;
	SetBodies(Params.Bodies, *Pass);
	Pass->WorldToSky = Params.Stars.WorldToSky;
	Pass->StarBrightness = Params.Stars.Brightness;
	Pass->AuroraBrightness = Params.Aurora.Brightness;
	Pass->AuroraLow = ToVector(Params.Aurora.Low);
	Pass->AuroraHigh = ToVector(Params.Aurora.High);
	SetClouds(Params.Clouds, View->Origin, *Pass);
	SetHaze(Params.Haze, *Pass);
	Pass->Seconds = Params.Seconds;
	Pass->RenderTargets[0] = FRenderTargetBinding(Parameters.ColorTexture, ERenderTargetLoadAction::ELoad);
	// The pass returns what it adds in front of the scene and how much of the scene still shows through the clouds.
	FPixelShaderUtils::AddFullscreenPass(Graph, GetGlobalShaderMap(GMaxRHIFeatureLevel), RDG_EVENT_NAME("VoxelSky"),
		TShaderMapRef<FVoxelSkyPS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), Pass, Parameters.ViewportRect,
		TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_SourceAlpha>::GetRHI());
}
