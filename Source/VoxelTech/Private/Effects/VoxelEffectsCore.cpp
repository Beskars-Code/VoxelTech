#include "Effects/VoxelEffectsCore.h"

#include "Bridge/VoxelBridgeConversions.h"
#include "Terrain/VoxelTerrainCore.h"
#include "voxeltech_bridge.h"

namespace
{
	double FloorBelowThunk(void* Context, double X, double Y, double Z)
	{
		return (*static_cast<TFunctionRef<double(const FVector&)>*>(Context))(FVector(X, Y, Z));
	}
}

TUniquePtr<FVoxelEffectsCore> FVoxelEffectsCore::Create(
	const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed, FString& OutError)
{
	const FVoxelBridgeDefinitions Definitions(Files, Palette);
	char* Error = nullptr;
	VtEffects* Effects = vt_effects_new(Definitions.Files.GetData(), Definitions.Files.Num(), Definitions.Palette.GetData(), Definitions.Palette.Num(), Seed, &Error);
	if (!Effects)
	{
		OutError = UTF8_TO_TCHAR(Error);
		vt_free_error(Error);
		return nullptr;
	}
	return TUniquePtr<FVoxelEffectsCore>(new FVoxelEffectsCore(Effects));
}

FVoxelEffectsCore::~FVoxelEffectsCore()
{
	vt_effects_free(Effects);
}

void FVoxelEffectsCore::SetColumn(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& Spots)
{
	TArray<VtEffectSpot> VtSpots;
	VtSpots.Reserve(Spots.Num());
	for (const FVoxelEffectSpot& Spot : Spots)
	{
		VtSpots.Add(VtEffectSpot{Spot.Block.X, Spot.Block.Y, Spot.Block.Z, Spot.Number, static_cast<uint8_t>(Spot.bAirBelow),
			static_cast<uint8_t>(Spot.Facing), Spot.Height, static_cast<uint8_t>(Spot.bWaterfall), Spot.Influence});
	}
	vt_effects_set_column(Effects, Chunk.X, Chunk.Y, VtSpots.GetData(), VtSpots.Num());
}

static_assert(static_cast<uint8>(EVoxelEffectTrigger::Break) == VT_TRIGGER_BREAK, "EVoxelEffectTrigger follows the bridge's trigger numbers");

void FVoxelEffectsCore::Trigger(EVoxelEffectTrigger Trigger, const FIntVector& Block, uint16 Number)
{
	vt_effects_trigger(Effects, static_cast<uint8>(Trigger), Block.X, Block.Y, Block.Z, Number);
}

bool FVoxelEffectsCore::Play(const FString& Effect, const FVector& Block, uint16 ColorsOf)
{
	FVoxelBridgeStrings Strings;
	return vt_effects_play(Effects, Strings.Add(Effect), Block.X, Block.Y, Block.Z, ColorsOf);
}

bool FVoxelEffectsCore::FluidContact(uint16 Number, const FVector& Surface, float Influence)
{
	return vt_effects_fluid_contact(Effects, Number, Surface.X, Surface.Y, Surface.Z, Influence);
}

TArray<FVoxelEffectShape> FVoxelEffectsCore::Shapes() const
{
	TArray<FVoxelEffectShape> Shapes;
	for (size_t Shape = 0; Shape < vt_effects_shape_count(Effects); ++Shape)
	{
		const VtMesh Raw = vt_effects_shape_mesh(Effects, Shape);
		Shapes.Add({FVoxelTerrainCore::ToUnrealMesh(Raw), vt_effects_shape_see_through(Effects, Shape)});
		vt_mesh_free(Raw);
	}
	return Shapes;
}

void FVoxelEffectsCore::Step(const FVoxelEffectsFrame& Frame, TFunctionRef<double(const FVector&)> FloorBelow, float* Texels, int32 PerShape,
	TArray<uint32>& Counts)
{
	const VtEffectsFrame VtFrame{
		{Frame.Camera.X, Frame.Camera.Y, Frame.Camera.Z},
		{Frame.Wind.X, Frame.Wind.Y},
		Frame.Seconds,
		{Frame.Origin.X, Frame.Origin.Y, Frame.Origin.Z},
	};
	Counts.SetNumZeroed(vt_effects_shape_count(Effects));
	vt_effects_step(Effects, &VtFrame, &FloorBelowThunk, &FloorBelow, Texels, PerShape, Counts.GetData());
}
