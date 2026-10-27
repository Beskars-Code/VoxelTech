#include "Render/VoxelLightScene.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "FXRenderingUtils.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "SceneRenderTargetParameters.h"
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"

using namespace VoxelLightLayout;

DECLARE_GPU_STAT_NAMED(VoxelLightSpread, TEXT("VoxelLight Spread"));
DECLARE_GPU_STAT_NAMED(VoxelLightView, TEXT("VoxelLight Shadow and Composite"));

namespace
{
	TAutoConsoleVariable<int32> CVarEnable(TEXT("voxel.Light.Enable"), 1,
		TEXT("1 lights opaque surfaces with the voxel lighting; 0 skips it (debugging only: Unreal's own sun and sky light no longer light them)."),
		ECVF_RenderThreadSafe);
	TAutoConsoleVariable<int32> CVarShadowRays(TEXT("voxel.Light.ShadowRays"), 2,
		TEXT("Shadow rays per traced point, spread over the sun's disc (soft edges); the upscaler averages them over frames."),
		ECVF_RenderThreadSafe | ECVF_Scalability);
	TAutoConsoleVariable<int32> CVarShadowHalfRes(TEXT("voxel.Light.ShadowHalfRes"), 1,
		TEXT("1 traces shadows at half resolution and blends them up along depth; 0 traces every pixel."),
		ECVF_RenderThreadSafe | ECVF_Scalability);
	TAutoConsoleVariable<int32> CVarDebug(TEXT("voxel.Light.Debug"), 0,
		TEXT("0 off; shows instead of the lit scene: 1 the traced shadow, 2 sky light level, 3 block light levels, 4 ambient light only, 5 direct light only, 6 how open face corners are."),
		ECVF_RenderThreadSafe);
	TAutoConsoleVariable<float> CVarCornerShade(TEXT("voxel.Light.CornerShade"), 0.35f,
		TEXT("What a closed face corner keeps of the sky and block light, as Minecraft's smooth lighting darkens corners (1 turns it off)."),
		ECVF_RenderThreadSafe);
	TAutoConsoleVariable<float> CVarCornerShadeSun(TEXT("voxel.Light.CornerShadeSun"), 0.7f,
		TEXT("What a closed face corner keeps of the sun's or moon's light (1 leaves it)."),
		ECVF_RenderThreadSafe);
	TAutoConsoleVariable<float> CVarCloudShade(TEXT("voxel.Light.CloudShade"), 0.65f,
		TEXT("How much of the sun's or moon's light a cloud takes where its way crosses one (0: clouds cast no shade)."),
		ECVF_RenderThreadSafe);
	TAutoConsoleVariable<int32> CVarFarShadows(TEXT("voxel.Light.FarShadows"), 1,
		TEXT("1 lets far land (far terrain's tops) cast the sun's and moon's shadows past the column tops, out to 6 km; 0 stops shadows at 384 blocks."),
		ECVF_RenderThreadSafe | ECVF_Scalability);
	TAutoConsoleVariable<float> CVarFarShade(TEXT("voxel.Light.FarShade"), 0.6f,
		TEXT("How much far land shades the sky's light on far terrain where higher land around hides the sky (valleys, canyons, the foot of cliffs); 0 turns it off."),
		ECVF_RenderThreadSafe);

	/** Light spreads one level per pass: 15 passes carry a full light from its block to darkness. */
	constexpr int32 SpreadPasses = 15;
	/** Groups per section or slot: 4 by 4 by 4 bricks of 4 by 4 by 4 cells cover its 15 by 15 by 15. */
	constexpr int32 BricksPerSection = 64;

	/** Every voxel light pass needs compute shaders and typed loads of SM5. */
	bool SupportsVoxelLight(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}

	/** Gives every voxel light shader the sizes the game thread uses (VoxelLightLayout), so none keeps its own copy. */
	void SetLayoutDefines(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Environment);
		Environment.SetDefine(TEXT("SECTION_SIDE"), SectionSide);
		Environment.SetDefine(TEXT("WINDOW_SECTIONS"), WindowSections);
		Environment.SetDefine(TEXT("WINDOW_BLOCKS"), WindowBlocks);
		Environment.SetDefine(TEXT("HEIGHT_BLOCKS"), HeightBlocks);
		Environment.SetDefine(TEXT("SECTION_WORDS"), SectionWords);
		Environment.SetDefine(TEXT("COLUMN_WORDS"), ColumnWords);
		Environment.SetDefine(TEXT("BLOCK_WORDS"), BlockWords);
		Environment.SetDefine(TEXT("SPREAD_FADE_START"), SpreadFadeStart);
		Environment.SetDefine(TEXT("SPREAD_FADE_END"), SpreadFadeEnd);
		Environment.SetDefine(TEXT("CASTER_CELL_BLOCKS"), CasterCellBlocks);
		Environment.SetDefine(TEXT("CASTER_GRID_CELLS"), CasterGridCells);
		Environment.SetDefine(TEXT("CASTER_CELL_CAPACITY"), CasterCellCapacity);
		Environment.SetDefine(TEXT("CASTER_VECTORS"), CasterVectors);
		Environment.SetDefine(TEXT("FAR_LEVELS"), FarLevels);
		Environment.SetDefine(TEXT("FAR_SIDE"), FarSide);
		Environment.SetDefine(TEXT("FAR_PAGE"), FarPage);
		Environment.SetDefine(TEXT("FAR_PAGES"), FarPages);
		Environment.SetDefine(TEXT("FAR_FIRST_TEXEL"), FarFirstTexel);
		Environment.SetDefine(TEXT("FAR_PAGE_WORDS"), FarPageWords);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FVoxelLightWorldParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D<uint>, Blocks)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, ColumnTops)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, BlockTable)
		SHADER_PARAMETER(uint32, BlockCount)
		SHADER_PARAMETER(FIntVector, WindowMinBlock)
		SHADER_PARAMETER(FIntPoint, HeightMinBlock)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, FarTops)
		SHADER_PARAMETER_ARRAY(FIntVector4, FarPageMin, [FarLevels])
		SHADER_PARAMETER(int32, FarMaxTop)
		SHADER_PARAMETER(FVector2f, Planet)
	END_SHADER_PARAMETER_STRUCT()

	class FWriteSectionsCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FWriteSectionsCS);
		SHADER_USE_PARAMETER_STRUCT(FWriteSectionsCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<int4>, Entries)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, EntryData)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, BlocksOut)
		END_SHADER_PARAMETER_STRUCT()
	};

	class FWriteTopsCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FWriteTopsCS);
		SHADER_USE_PARAMETER_STRUCT(FWriteTopsCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<int4>, Entries)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, EntryData)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, ColumnTopsOut)
		END_SHADER_PARAMETER_STRUCT()
	};

	class FWriteFarTopsCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FWriteFarTopsCS);
		SHADER_USE_PARAMETER_STRUCT(FWriteFarTopsCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<int4>, Entries)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, EntryData)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, FarTopsOut)
		END_SHADER_PARAMETER_STRUCT()
	};

	BEGIN_SHADER_PARAMETER_STRUCT(FSpreadParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FVoxelLightWorldParameters, World)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, DirtySlots)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, LightOut)
	END_SHADER_PARAMETER_STRUCT()

	class FResetLightCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FResetLightCS);
		SHADER_USE_PARAMETER_STRUCT(FResetLightCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		using FParameters = FSpreadParameters;
	};

	class FSpreadLightCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FSpreadLightCS);
		SHADER_USE_PARAMETER_STRUCT(FSpreadLightCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		using FParameters = FSpreadParameters;
	};

	class FBinCastersCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FBinCastersCS);
		SHADER_USE_PARAMETER_STRUCT(FBinCastersCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Casters)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, CasterCountsOut)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, CasterListsOut)
			SHADER_PARAMETER(FIntVector, CasterGridMin)
		END_SHADER_PARAMETER_STRUCT()
	};

	class FShadowCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FShadowCS);
		SHADER_USE_PARAMETER_STRUCT(FShadowCS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
			SHADER_PARAMETER_STRUCT_INCLUDE(FVoxelLightWorldParameters, World)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, ShadowOut)
			SHADER_PARAMETER(FVector3f, CameraToWindow)
			SHADER_PARAMETER(FVector3f, TowardLight)
			SHADER_PARAMETER(float, LightTanRadius)
			SHADER_PARAMETER(uint32, RayCount)
			SHADER_PARAMETER(uint32, FrameIndex)
			SHADER_PARAMETER(int32, MaxTop)
			SHADER_PARAMETER(FUintVector2, OutputSize)
			SHADER_PARAMETER(uint32, Scale)
			SHADER_PARAMETER(FUintVector2, ViewMin)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Casters)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, CasterCounts)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, CasterLists)
			SHADER_PARAMETER(uint32, CasterCount)
			SHADER_PARAMETER(FIntVector, CasterGridMin)
			SHADER_PARAMETER(float, CasterTop)
			SHADER_PARAMETER(float, CloudShadeBottom)
			SHADER_PARAMETER(float, CloudShadeThickness)
			SHADER_PARAMETER(float, CloudShadeCellSize)
			SHADER_PARAMETER(float, CloudShadeCoverage)
			SHADER_PARAMETER(float, CloudShadeStrength)
			SHADER_PARAMETER(uint32, CloudShadeSeed)
			SHADER_PARAMETER(FIntPoint, CloudShadeCameraCell)
			SHADER_PARAMETER(FVector2f, CloudShadeCameraInCell)
			SHADER_PARAMETER(float, CloudShadeCameraHeight)
			SHADER_PARAMETER(uint32, FarShadows)
		END_SHADER_PARAMETER_STRUCT()
	};

	class FCompositePS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FCompositePS);
		SHADER_USE_PARAMETER_STRUCT(FCompositePS, FGlobalShader);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return SupportsVoxelLight(Parameters); }
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment) { SetLayoutDefines(Parameters, Environment); }
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
			SHADER_PARAMETER_STRUCT_INCLUDE(FVoxelLightWorldParameters, World)
			SHADER_PARAMETER_RDG_TEXTURE(Texture3D<uint>, Light)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, Shadow)
			SHADER_PARAMETER(FVector3f, CameraToWindow)
			SHADER_PARAMETER(FVector3f, TowardLight)
			SHADER_PARAMETER(FVector3f, LightColor)
			SHADER_PARAMETER(FVector3f, SkyAmbient)
			SHADER_PARAMETER(FVector3f, BlockLightColor)
			SHADER_PARAMETER(uint32, ShadowScale)
			SHADER_PARAMETER(FUintVector2, ShadowSize)
			SHADER_PARAMETER(FUintVector2, ViewMin)
			SHADER_PARAMETER(uint32, DebugMode)
			SHADER_PARAMETER(float, CornerDarkest)
			SHADER_PARAMETER(float, DirectCornerDarkest)
			SHADER_PARAMETER(float, FarShade)
			RENDER_TARGET_BINDING_SLOTS()
		END_SHADER_PARAMETER_STRUCT()
	};

	IMPLEMENT_GLOBAL_SHADER(FWriteSectionsCS, "/VoxelLight/Private/VoxelLightUpload.usf", "WriteSectionsCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FWriteTopsCS, "/VoxelLight/Private/VoxelLightUpload.usf", "WriteTopsCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FWriteFarTopsCS, "/VoxelLight/Private/VoxelLightUpload.usf", "WriteFarTopsCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FResetLightCS, "/VoxelLight/Private/VoxelLightPropagate.usf", "ResetCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FSpreadLightCS, "/VoxelLight/Private/VoxelLightPropagate.usf", "SpreadCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FBinCastersCS, "/VoxelLight/Private/VoxelLightCasters.usf", "BinCastersCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FShadowCS, "/VoxelLight/Private/VoxelLightShadow.usf", "ShadowCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FCompositePS, "/VoxelLight/Private/VoxelLightComposite.usf", "CompositePS", SF_Pixel);

	FVector3f ToVector(const FLinearColor& Color) { return FVector3f(Color.R, Color.G, Color.B); }

	/** Unreal's X, Y, Z are the blocks' x, z and height. */
	FVector ToBlockAxes(const FVector& Unreal) { return FVector(Unreal.X, Unreal.Z, Unreal.Y); }

	FRDGTextureRef Persistent(FRDGBuilder& Graph, TRefCountPtr<IPooledRenderTarget>& Pooled, const FRDGTextureDesc& Desc, const TCHAR* Name)
	{
		if (Pooled.IsValid()) { return Graph.RegisterExternalTexture(Pooled); }
		FRDGTextureRef Texture = Graph.CreateTexture(Desc, Name);
		AddClearUAVPass(Graph, Graph.CreateUAV(Texture), 0u);
		Pooled = Graph.ConvertToExternalTexture(Texture);
		return Texture;
	}

	FVoxelLightWorldParameters WorldParameters(FRDGBuilder& Graph, const FVoxelLightScene::FTextures& Textures, const FVoxelLightFrame& At)
	{
		FVoxelLightWorldParameters Parameters;
		Parameters.Blocks = Textures.Blocks;
		Parameters.ColumnTops = Textures.ColumnTops;
		Parameters.BlockTable = Graph.CreateSRV(Textures.Table);
		Parameters.BlockCount = Textures.BlockCount;
		Parameters.WindowMinBlock = At.WindowMinBlock;
		Parameters.HeightMinBlock = At.HeightMinBlock;
		Parameters.FarTops = Textures.FarTops;
		for (int32 Level = 0; Level < FarLevels; ++Level)
		{
			Parameters.FarPageMin[Level] = FIntVector4(At.FarPageMin[Level].X, At.FarPageMin[Level].Y, 0, 0);
		}
		Parameters.FarMaxTop = At.FarMaxTop;
		Parameters.Planet = At.Planet;
		return Parameters;
	}

	void WriteSections(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, FRDGTextureRef Blocks, FVoxelLightBatch& Batch)
	{
		if (Batch.Sections.IsEmpty()) { return; }
		const int32 Count = Batch.Sections.Num();
		auto* Parameters = Graph.AllocParameters<FWriteSectionsCS::FParameters>();
		Parameters->Entries = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.SectionEntries"), MoveTemp(Batch.Sections)));
		Parameters->EntryData = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.SectionData"), MoveTemp(Batch.SectionData)));
		Parameters->BlocksOut = Graph.CreateUAV(Blocks);
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.WriteSections %d", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FWriteSectionsCS>(Shaders), Parameters, FIntVector(BricksPerSection, Count, 1));
	}

	void WriteTops(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, FRDGTextureRef ColumnTops, FVoxelLightBatch& Batch)
	{
		if (Batch.Columns.IsEmpty()) { return; }
		const int32 Count = Batch.Columns.Num();
		auto* Parameters = Graph.AllocParameters<FWriteTopsCS::FParameters>();
		Parameters->Entries = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.ColumnEntries"), MoveTemp(Batch.Columns)));
		Parameters->EntryData = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.ColumnData"), MoveTemp(Batch.ColumnData)));
		Parameters->ColumnTopsOut = Graph.CreateUAV(ColumnTops);
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.WriteTops %d", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FWriteTopsCS>(Shaders), Parameters, FIntVector(Count, 1, 1));
	}

	void WriteFarTops(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, FRDGTextureRef FarTops, FVoxelLightBatch& Batch)
	{
		if (Batch.FarPages.IsEmpty()) { return; }
		const int32 Count = Batch.FarPages.Num();
		auto* Parameters = Graph.AllocParameters<FWriteFarTopsCS::FParameters>();
		Parameters->Entries = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.FarPageEntries"), MoveTemp(Batch.FarPages)));
		Parameters->EntryData = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.FarPageData"), MoveTemp(Batch.FarData)));
		Parameters->FarTopsOut = Graph.CreateUAV(FarTops);
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.WriteFarTops %d", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FWriteFarTopsCS>(Shaders), Parameters, FIntVector(Count, 1, 1));
	}

	FSpreadParameters* SpreadParameters(FRDGBuilder& Graph, const FVoxelLightWorldParameters& World, FRDGTextureUAVRef LightOut,
		FRDGBufferSRVRef Slots)
	{
		auto* Out = Graph.AllocParameters<FSpreadParameters>();
		Out->World = World;
		Out->DirtySlots = Slots;
		Out->LightOut = LightOut;
		return Out;
	}

	/** Sets the slots' light to each cell's own: its glow, and full sky light where the sky shines straight down. */
	void AddResetPass(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, const FVoxelLightWorldParameters& World, FRDGTextureUAVRef LightOut,
		TArray<uint32>&& Slots)
	{
		if (Slots.IsEmpty()) { return; }
		const int32 Count = Slots.Num();
		FRDGBufferSRVRef SlotList = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.ResetSlots"), MoveTemp(Slots)));
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.ResetLight %d", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FResetLightCS>(Shaders), SpreadParameters(Graph, World, LightOut, SlotList), FIntVector(BricksPerSection, Count, 1));
	}

	/** Works the light out again in the slots, all together: from each cell's own light, one level farther per pass. */
	void AddSpreadPasses(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, const FVoxelLightWorldParameters& World, FRDGTextureUAVRef LightOut,
		TArray<uint32>&& Slots)
	{
		if (Slots.IsEmpty()) { return; }
		const int32 Count = Slots.Num();
		FRDGBufferSRVRef SlotList = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.SpreadSlots"), MoveTemp(Slots)));
		const FIntVector Groups(BricksPerSection, Count, 1);
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.ResetLight %d", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FResetLightCS>(Shaders), SpreadParameters(Graph, World, LightOut, SlotList), Groups);
		for (int32 Pass = 0; Pass < SpreadPasses; ++Pass)
		{
			FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.SpreadLight %d", Count), ERDGPassFlags::Compute,
				TShaderMapRef<FSpreadLightCS>(Shaders), SpreadParameters(Graph, World, LightOut, SlotList), Groups);
		}
	}

	/** The shadow casters as the shadow pass reads them: the casters, and how many and which are listed in each cell of
	 *  the caster grid. Without casters, one empty entry each, so the pass binds something. */
	struct FCasterBuffers
	{
		FRDGBufferSRVRef Casters;
		FRDGBufferSRVRef Counts;
		FRDGBufferSRVRef Lists;
		uint32 Count = 0;
	};

	FCasterBuffers NoCasters(FRDGBuilder& Graph)
	{
		FCasterBuffers Out;
		Out.Casters = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.NoCasters"), TArray<FVector4f>{FVector4f(0.f, 0.f, 0.f, 0.f)}));
		Out.Counts = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("VoxelLight.NoCasterCounts"), TArray<uint32>{0u}));
		Out.Lists = Out.Counts;
		return Out;
	}

	FCasterBuffers BinCasters(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, const FVoxelLightFrame& At)
	{
		const uint32 Count = static_cast<uint32>(At.Casters.Num() / CasterVectors);
		if (Count == 0) { return NoCasters(Graph); }
		const uint32 Cells = CasterGridCells * CasterGridCells * CasterGridCells;
		FRDGBufferRef Casters = CreateStructuredBuffer(Graph, TEXT("VoxelLight.Casters"), TConstArrayView<FVector4f>(At.Casters));
		FRDGBufferRef Counts = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), Cells), TEXT("VoxelLight.CasterCounts"));
		FRDGBufferRef Lists = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), Cells * CasterCellCapacity), TEXT("VoxelLight.CasterLists"));
		AddClearUAVPass(Graph, Graph.CreateUAV(Counts), 0u);
		auto* Parameters = Graph.AllocParameters<FBinCastersCS::FParameters>();
		Parameters->Casters = Graph.CreateSRV(Casters);
		Parameters->CasterCountsOut = Graph.CreateUAV(Counts);
		Parameters->CasterListsOut = Graph.CreateUAV(Lists);
		Parameters->CasterGridMin = At.CasterGridMin;
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.BinCasters %u", Count), ERDGPassFlags::Compute,
			TShaderMapRef<FBinCastersCS>(Shaders), Parameters, FIntVector(Count, 1, 1));
		return {Graph.CreateSRV(Casters), Graph.CreateSRV(Counts), Graph.CreateSRV(Lists), Count};
	}

	/** Scene color among the base pass's targets. */
	FRDGTextureRef FindSceneColor(const FRenderTargetBindingSlots& Targets)
	{
		for (int32 Index = 0; Index < MaxSimultaneousRenderTargets; ++Index)
		{
			FRDGTextureRef Texture = Targets.Output[Index].GetTexture();
			if (Texture && FCString::Strcmp(Texture->Name, TEXT("SceneColor")) == 0) { return Texture; }
		}
		return nullptr;
	}

	/** Whether a view is one the player looks through (not a capture of the scene for reflections or a texture). */
	bool IsPlayerView(const FSceneView& View)
	{
		return !View.bIsSceneCapture && !View.bIsReflectionCapture && !View.bIsPlanarReflection;
	}

	/** What a view's shadow and lighting passes share. */
	struct FViewInputs
	{
		const FSceneView& View;
		const FVoxelLightFrame& Frame;
		const FGlobalShaderMap* Shaders;
		FIntRect Rect;
		FVoxelLightScene::FTextures Textures;
		TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures;
		FVoxelLightWorldParameters World;
		/** The camera's position in blocks minus the block window's corner (translated positions are relative to the camera). */
		FVector3f CameraToWindow;
		FVector3f TowardLight;
	};

	/** The traced shadows of a view, and how they are laid out over it. */
	struct FShadowOutput
	{
		FRDGTextureRef Texture;
		uint32 Scale;
		FUintVector2 Size;
	};

	FShadowOutput AddShadowPass(FRDGBuilder& Graph, const FViewInputs& In)
	{
		const uint32 Scale = CVarShadowHalfRes.GetValueOnRenderThread() != 0 ? 2u : 1u;
		const FUintVector2 Size((In.Rect.Width() + Scale - 1) / Scale, (In.Rect.Height() + Scale - 1) / Scale);
		FRDGTextureRef Shadow = Graph.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(Size.X, Size.Y), PF_G32R32F,
			FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("VoxelLight.Shadow"));
		const FCasterBuffers Casters = BinCasters(Graph, In.Shaders, In.Frame);
		auto* Parameters = Graph.AllocParameters<FShadowCS::FParameters>();
		Parameters->View = In.View.ViewUniformBuffer;
		Parameters->SceneTextures = In.SceneTextures;
		Parameters->World = In.World;
		Parameters->ShadowOut = Graph.CreateUAV(Shadow);
		Parameters->CameraToWindow = In.CameraToWindow;
		Parameters->TowardLight = FVector3f(In.TowardLight.X, In.TowardLight.Z, In.TowardLight.Y);
		Parameters->LightTanRadius = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(In.Frame.Params.LightRadiusDegrees, 0.f, 30.f)));
		Parameters->RayCount = static_cast<uint32>(FMath::Clamp(CVarShadowRays.GetValueOnRenderThread(), 1, 8));
		Parameters->FrameIndex = In.View.Family ? In.View.Family->FrameNumber : 0u;
		Parameters->MaxTop = In.Frame.MaxTop;
		Parameters->OutputSize = Size;
		Parameters->Scale = Scale;
		Parameters->ViewMin = FUintVector2(In.Rect.Min.X, In.Rect.Min.Y);
		Parameters->Casters = Casters.Casters;
		Parameters->CasterCounts = Casters.Counts;
		Parameters->CasterLists = Casters.Lists;
		Parameters->CasterCount = Casters.Count;
		Parameters->CasterGridMin = In.Frame.CasterGridMin;
		Parameters->CasterTop = In.Frame.CasterTop;
		const FVoxelSkyClouds& Clouds = In.Frame.Params.Clouds;
		const FVector Camera = In.View.ViewMatrices.GetViewOrigin();
		const FVoxelSkyCloudPlace Place = VoxelSkyCloudPlace(Clouds, Camera);
		Parameters->CloudShadeBottom = Clouds.Bottom;
		Parameters->CloudShadeThickness = Clouds.Thickness;
		Parameters->CloudShadeCellSize = FMath::Max(Clouds.CellSize, 1.f);
		Parameters->CloudShadeCoverage = Clouds.Coverage;
		Parameters->CloudShadeStrength = FMath::Clamp(CVarCloudShade.GetValueOnRenderThread(), 0.f, 1.f);
		Parameters->CloudShadeSeed = Clouds.Seed;
		Parameters->CloudShadeCameraCell = Place.Cell;
		Parameters->CloudShadeCameraInCell = Place.InCell;
		Parameters->CloudShadeCameraHeight = static_cast<float>(Camera.Z / 100.0);
		Parameters->FarShadows = CVarFarShadows.GetValueOnRenderThread() != 0 ? 1u : 0u;
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VoxelLight.Shadow %ux%u", Size.X, Size.Y), ERDGPassFlags::Compute,
			TShaderMapRef<FShadowCS>(In.Shaders), Parameters, FComputeShaderUtils::GetGroupCount(FIntPoint(Size.X, Size.Y), 8));
		return {Shadow, Scale, Size};
	}

	void AddCompositePass(FRDGBuilder& Graph, const FViewInputs& In, const FShadowOutput& Shadow, FRDGTextureRef SceneColor)
	{
		const int32 Debug = CVarDebug.GetValueOnRenderThread();
		const FVoxelLightParams& Params = In.Frame.Params;
		auto* Parameters = Graph.AllocParameters<FCompositePS::FParameters>();
		Parameters->View = In.View.ViewUniformBuffer;
		Parameters->SceneTextures = In.SceneTextures;
		Parameters->World = In.World;
		Parameters->Light = In.Textures.Light;
		Parameters->Shadow = Shadow.Texture;
		Parameters->CameraToWindow = In.CameraToWindow;
		Parameters->TowardLight = In.TowardLight;
		Parameters->LightColor = ToVector(Params.LightColor);
		Parameters->SkyAmbient = ToVector(Params.SkyAmbient);
		Parameters->BlockLightColor = ToVector(Params.BlockLight);
		Parameters->ShadowScale = Shadow.Scale;
		Parameters->ShadowSize = Shadow.Size;
		Parameters->ViewMin = FUintVector2(In.Rect.Min.X, In.Rect.Min.Y);
		Parameters->DebugMode = static_cast<uint32>(FMath::Max(Debug, 0));
		Parameters->CornerDarkest = FMath::Clamp(CVarCornerShade.GetValueOnRenderThread(), 0.f, 1.f);
		Parameters->DirectCornerDarkest = FMath::Clamp(CVarCornerShadeSun.GetValueOnRenderThread(), 0.f, 1.f);
		Parameters->FarShade = FMath::Clamp(CVarFarShade.GetValueOnRenderThread(), 0.f, 1.f);
		Parameters->RenderTargets[0] = FRenderTargetBinding(SceneColor, ERenderTargetLoadAction::ELoad);
		// Adds to the emissive light the base pass wrote; the debug views replace it.
		FRHIBlendState* Blend = Debug > 0 ? TStaticBlendState<CW_RGB>::GetRHI() : TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_One>::GetRHI();
		FPixelShaderUtils::AddFullscreenPass(Graph, In.Shaders, RDG_EVENT_NAME("VoxelLight.Composite"), TShaderMapRef<FCompositePS>(In.Shaders),
			Parameters, In.Rect, Blend);
	}
}

void FVoxelLightScene::Enqueue(FVoxelLightBatch&& Batch, const FVoxelLightFrame& InFrame)
{
	check(IsInRenderingThread());
	if (bReleased) { return; }
	Frame = InFrame;
	if (!Batch.HasWork()) { return; }
	// Queued work needs where the windows stand, not this frame's casters.
	FVoxelLightFrame Windows = InFrame;
	Windows.Casters.Empty();
	Pending.Add({MoveTemp(Batch), MoveTemp(Windows)});
}

FVoxelLightScene::FTextures FVoxelLightScene::RegisterTextures(FRDGBuilder& Graph)
{
	const ETextureCreateFlags Flags = TexCreate_ShaderResource | TexCreate_UAV;
	const FIntVector Window(WindowBlocks, WindowBlocks, WindowBlocks);
	FTextures Textures;
	Textures.Blocks = Persistent(Graph, Blocks, FRDGTextureDesc::Create3D(Window, PF_R16_UINT, FClearValueBinding::None, Flags), TEXT("VoxelLight.Blocks"));
	Textures.Light = Persistent(Graph, Light, FRDGTextureDesc::Create3D(Window, PF_R32_UINT, FClearValueBinding::None, Flags), TEXT("VoxelLight.Light"));
	Textures.ColumnTops = Persistent(Graph, ColumnTops, FRDGTextureDesc::Create2D(FIntPoint(HeightBlocks, HeightBlocks), PF_R32_UINT,
		FClearValueBinding::None, Flags), TEXT("VoxelLight.ColumnTops"));
	// The far tops' levels stacked: level L takes rows L * FarSide to (L + 1) * FarSide.
	Textures.FarTops = Persistent(Graph, FarTops, FRDGTextureDesc::Create2D(FIntPoint(FarSide, FarSide * FarLevels), PF_R32_UINT,
		FClearValueBinding::None, Flags), TEXT("VoxelLight.FarTops"));
	if (!Table.IsValid())
	{
		TArray<uint32> Air;
		Air.SetNumZeroed(BlockWords);
		Table = Graph.ConvertToExternalBuffer(CreateStructuredBuffer(Graph, TEXT("VoxelLight.Table"), MoveTemp(Air)));
		BlockCount = 0;
	}
	Textures.Table = Graph.RegisterExternalBuffer(Table);
	Textures.BlockCount = BlockCount;
	return Textures;
}

void FVoxelLightScene::Prepare(FRDGBuilder& Graph, ERHIFeatureLevel::Type FeatureLevel)
{
	check(IsInRenderingThread());
	if (bReleased || FeatureLevel < ERHIFeatureLevel::SM5) { return; }
	if (Blocks.IsValid() && Pending.IsEmpty()) { return; }
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLight_Prepare);
	RDG_EVENT_SCOPE(Graph, "VoxelLight.Prepare");
	const FGlobalShaderMap* Shaders = GetGlobalShaderMap(FeatureLevel);
	FTextures Textures = RegisterTextures(Graph);
	for (FQueued& Item : Pending) { ApplyQueued(Graph, Shaders, Textures, Item); }
	Pending.Reset();
}

void FVoxelLightScene::ApplyQueued(FRDGBuilder& Graph, const FGlobalShaderMap* Shaders, FTextures& Textures, FQueued& Item)
{
	FVoxelLightBatch& Batch = Item.Batch;
	if (Batch.Blocks)
	{
		BlockCount = static_cast<uint32>(Batch.Blocks->Num() / BlockWords);
		Textures.Table = CreateStructuredBuffer(Graph, TEXT("VoxelLight.Table"), MoveTemp(*Batch.Blocks));
		Table = Graph.ConvertToExternalBuffer(Textures.Table);
		Textures.BlockCount = BlockCount;
	}
	WriteSections(Graph, Shaders, Textures.Blocks, Batch);
	WriteTops(Graph, Shaders, Textures.ColumnTops, Batch);
	if (Batch.bClearFarTops) { AddClearUAVPass(Graph, Graph.CreateUAV(Textures.FarTops), 0u); }
	WriteFarTops(Graph, Shaders, Textures.FarTops, Batch);
	RDG_EVENT_SCOPE_STAT(Graph, VoxelLightSpread, "VoxelLight.Spread");
	const FVoxelLightWorldParameters World = WorldParameters(Graph, Textures, Item.Frame);
	FRDGTextureUAVRef LightOut = Graph.CreateUAV(Textures.Light);
	AddResetPass(Graph, Shaders, World, LightOut, MoveTemp(Batch.ResetSlots));
	AddSpreadPasses(Graph, Shaders, World, LightOut, MoveTemp(Batch.DirtySlots));
}

bool FVoxelLightScene::ShouldLight(const FSceneView& View) const
{
	return !bReleased && Blocks.IsValid() && CVarEnable.GetValueOnRenderThread() != 0 && IsPlayerView(View);
}

void FVoxelLightScene::LightView(FRDGBuilder& Graph, FSceneView& View, const FRenderTargetBindingSlots& Targets)
{
	check(IsInRenderingThread());
	FRDGTextureRef SceneColor = FindSceneColor(Targets);
	if (!SceneColor || !ShouldLight(View)) { return; }
	RDG_EVENT_SCOPE_STAT(Graph, VoxelLightView, "VoxelLight");
	const FTextures Textures = RegisterTextures(Graph);
	const FVector Camera = ToBlockAxes(-View.ViewMatrices.GetPreViewTranslation()) / 100.0;
	const FViewInputs Inputs{View, Frame, GetGlobalShaderMap(View.GetFeatureLevel()), UE::FXRenderingUtils::GetRawViewRectUnsafe(View),
		Textures, CreateSceneTextureUniformBuffer(Graph, View, ESceneTextureSetupMode::SceneDepth | ESceneTextureSetupMode::GBuffers),
		WorldParameters(Graph, Textures, Frame), FVector3f(Camera - FVector(Frame.WindowMinBlock)), Frame.Params.TowardLight.GetSafeNormal()};
	AddCompositePass(Graph, Inputs, AddShadowPass(Graph, Inputs), SceneColor);
}

void FVoxelLightScene::Release()
{
	check(IsInRenderingThread());
	bReleased = true;
	Pending.Reset();
	Blocks.SafeRelease();
	ColumnTops.SafeRelease();
	FarTops.SafeRelease();
	Light.SafeRelease();
	Table.SafeRelease();
}
