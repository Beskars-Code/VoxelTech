#include "Gameplay/VoxelGameplayCore.h"

#include "Bridge/VoxelBridgeConversions.h"
#include "Engine/Texture2D.h"
#include "Terrain/VoxelTerrainCore.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "voxeltech_bridge.h"

namespace
{
	constexpr double BlockSize = FVoxelTerrainCore::BlockSize;

	FVoxelPartMesh ToPartMesh(const VtMesh& Raw)
	{
		FVoxelPartMesh Mesh;
		const int32 VertexCount = static_cast<int32>(Raw.vertex_count);
		Mesh.Vertices.Reserve(VertexCount);
		Mesh.Normals.Reserve(VertexCount);
		Mesh.Colors.Reserve(VertexCount);
		for (int32 Index = 0; Index < VertexCount; ++Index)
		{
			Mesh.Vertices.Add(ToUnreal(Raw.positions + Index * 3, BlockSize));
			Mesh.Normals.Add(ToUnreal(Raw.normals + Index * 3, 1.0));
			const uint8* Rgba = Raw.colors + Index * 4;
			Mesh.Colors.Add(FColor(Rgba[0], Rgba[1], Rgba[2], Rgba[3]));
		}
		// Swapping y and z mirrors the mesh, which turns the Rust side's counter-clockwise
		// triangles clockwise: the order Unreal draws as front faces. The indices carry over.
		Mesh.Triangles.Reserve(static_cast<int32>(Raw.index_count));
		for (size_t Index = 0; Index < Raw.index_count; ++Index)
		{
			Mesh.Triangles.Add(static_cast<int32>(Raw.indices[Index]));
		}
		return Mesh;
	}

	/** Lets the Rust side call a TFunctionRef through a plain C function pointer. */
	uint16 CallBlockAt(void* Context, int32_t X, int32_t Y, int32_t Z)
	{
		return (*static_cast<TFunctionRef<uint16(const FIntVector&)>*>(Context))(FIntVector(X, Y, Z));
	}
}

FVector FVoxelMotion::ToUnreal(const FVector& Blocks)
{
	return FVector(Blocks.X, Blocks.Z, Blocks.Y) * BlockSize;
}

FVector FVoxelMotion::FromUnreal(const FVector& Location)
{
	return FVector(Location.X, Location.Z, Location.Y) / BlockSize;
}

TSharedPtr<FVoxelGameplayCore> FVoxelGameplayCore::Create(
	const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, FString& OutError)
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> VtFiles;
	for (const FDefinitionFileType& File : Files)
	{
		VtFiles.Add(VtDefinitionFile{Strings.Add(File.Path), Strings.Add(File.Text)});
	}
	TArray<VtPaletteEntry> VtPalette;
	for (const FBlockPaletteType& Entry : Palette)
	{
		VtPalette.Add(VtPaletteEntry{Entry.Number, Strings.Add(Entry.Variant)});
	}
	char* Error = nullptr;
	VtGameplay* Gameplay = vt_gameplay_new(VtFiles.GetData(), VtFiles.Num(), VtPalette.GetData(), VtPalette.Num(), &Error);
	if (!Gameplay)
	{
		OutError = UTF8_TO_TCHAR(Error);
		vt_free_error(Error);
		return nullptr;
	}
	const TSharedPtr<FVoxelGameplayCore> Core = MakeShareable(new FVoxelGameplayCore(Gameplay));
	for (const FBlockPaletteType& Entry : Palette)
	{
		Core->Variants.Add(Entry.Number, Entry.Variant);
	}
	return Core;
}

FVoxelGameplayCore::~FVoxelGameplayCore()
{
	vt_gameplay_free(Gameplay);
}

TOptional<uint32> FVoxelGameplayCore::EntityIndex(const FString& Id) const
{
	FVoxelBridgeStrings Strings;
	const int32 Index = vt_entity_index(Gameplay, Strings.Add(Id));
	return Index >= 0 ? TOptional<uint32>(static_cast<uint32>(Index)) : TOptional<uint32>();
}

uint32 FVoxelGameplayCore::PlayerEntity() const
{
	return vt_player_entity(Gameplay);
}

FVoxelEntityInfo FVoxelGameplayCore::EntityInfo(uint32 Entity) const
{
	const VtEntityInfo Raw = vt_entity_info(Gameplay, Entity);
	FVoxelEntityInfo Info;
	Info.Width = Raw.width;
	Info.Height = Raw.height;
	Info.EyeHeight = Raw.eye_height;
	Info.PartCount = static_cast<int32>(Raw.part_count);
	Info.EquipmentSlotCount = static_cast<int32>(Raw.equipment_slot_count);
	return Info;
}

TArray<FVoxelStatInfo> FVoxelGameplayCore::Stats(uint32 Entity) const
{
	TArray<FVoxelStatInfo> Stats;
	for (uint32 Index = 0; Index < vt_entity_stat_count(Gameplay, Entity); ++Index)
	{
		const VtStat Raw = vt_entity_stat(Gameplay, Entity, Index);
		FVoxelStatInfo& Stat = Stats.AddDefaulted_GetRef();
		Stat.Id = ToFString(Raw.id);
		Stat.Name = ToFString(Raw.name);
		Stat.Max = Raw.max;
		Stat.Color = FLinearColor(FColor(Raw.color[0], Raw.color[1], Raw.color[2]));
		Stat.Icon = ToFString(Raw.icon);
	}
	return Stats;
}

TOptional<FVoxelIconPixels> FVoxelGameplayCore::Icon(const FString& Id) const
{
	FVoxelBridgeStrings Strings;
	VtIcon Raw;
	if (!vt_icon(Gameplay, Strings.Add(Id), &Raw))
	{
		return {};
	}
	FVoxelIconPixels Pixels;
	Pixels.Width = static_cast<int32>(Raw.width);
	Pixels.Height = static_cast<int32>(Raw.height);
	Pixels.Rgba = TArray<uint8>(Raw.rgba, Pixels.Width * Pixels.Height * 4);
	return Pixels;
}

FString FVoxelGameplayCore::WeatherIcon(const FString& WeatherType) const
{
	FVoxelBridgeStrings Strings;
	return ToFString(vt_weather_type_icon(Gameplay, Strings.Add(WeatherType)));
}

FVoxelWorldIcons FVoxelGameplayCore::WorldIcons(const FString& WorldType) const
{
	FVoxelBridgeStrings Strings;
	const VtWorldIcons Raw = vt_world_icons(Gameplay, Strings.Add(WorldType));
	return FVoxelWorldIcons{ToFString(Raw.clock), ToFString(Raw.temperature), ToFString(Raw.humidity), ToFString(Raw.wind)};
}

FString FVoxelGameplayCore::BiomeName(const FString& WorldType, int32 Biome) const
{
	FVoxelBridgeStrings Strings;
	return Biome < 0 ? FString() : ToFString(vt_world_biome_name(Gameplay, Strings.Add(WorldType), static_cast<uint32>(Biome)));
}

FVoxelPartInfo FVoxelGameplayCore::Part(uint32 Entity, int32 PartIndex) const
{
	const VtPart Raw = vt_entity_part(Gameplay, Entity, PartIndex);
	FVoxelPartInfo Part;
	Part.Name = FName(ToFString(Raw.name));
	Part.Pivot = ToUnreal(Raw.pivot, BlockSize);
	return Part;
}

FVoxelAnimator::FVoxelAnimator(uint32 Seed) : Animator(vt_animator_new(Seed))
{
}

FVoxelAnimator::~FVoxelAnimator()
{
	vt_animator_free(Animator);
}

float FVoxelGameplayCore::Animate(
	FVoxelAnimator& Animator, uint32 Entity, float Seconds, const FVoxelCreatureState& State, TArray<FTransform>& OutParts) const
{
	TArray<VtPlacement> Raw;
	Raw.SetNumUninitialized(EntityInfo(Entity).PartCount);
	const VtObserved Observed{
		{static_cast<float>(State.Velocity.X), static_cast<float>(State.Velocity.Y), static_cast<float>(State.Velocity.Z)},
		State.bOnGround, State.bFlying, State.bSwinging, State.LookYaw, State.LookPitch, State.Actions};
	const float BodyYaw = vt_animator_step(Animator.Animator, Gameplay, Entity, Seconds, &Observed, Raw.GetData());
	OutParts.Reset(Raw.Num());
	for (const VtPlacement& Placement : Raw)
	{
		// The mesh's own Unreal axes are the creature's x, z and y (see ToUnreal), so they map to its placed x, z and y axes.
		const FMatrix Matrix(ToUnreal(Placement.axes[0], 1.0), ToUnreal(Placement.axes[2], 1.0), ToUnreal(Placement.axes[1], 1.0),
			ToUnreal(Placement.at, BlockSize));
		OutParts.Add(FTransform(Matrix));
	}
	return BodyYaw;
}

FString FVoxelGameplayCore::EntityName(uint32 Entity) const
{
	return ToFString(vt_entity_info(Gameplay, Entity).name);
}

FString FVoxelGameplayCore::EquipmentSlot(uint32 Entity, int32 Slot) const
{
	return ToFString(vt_entity_equipment_slot(Gameplay, Entity, Slot));
}

TArray<FVoxelPartMesh> FVoxelGameplayCore::MeshEntity(uint32 Entity, const TArray<FString>& WornItems, uint32 Seed) const
{
	FVoxelBridgeStrings Strings;
	TArray<VtText> Worn;
	for (const FString& Item : WornItems)
	{
		Worn.Add(Strings.Add(Item));
	}
	TArray<VtMesh> Raw;
	Raw.SetNumZeroed(EntityInfo(Entity).PartCount);
	vt_entity_mesh(Gameplay, Entity, Worn.GetData(), Worn.Num(), Seed, Raw.GetData());
	TArray<FVoxelPartMesh> Meshes;
	for (const VtMesh& Mesh : Raw)
	{
		Meshes.Add(ToPartMesh(Mesh));
		vt_mesh_free(Mesh);
	}
	return Meshes;
}

TOptional<FVoxelItemInfo> FVoxelGameplayCore::Item(const FString& Id) const
{
	FVoxelBridgeStrings Strings;
	VtItem Raw;
	if (!vt_item(Gameplay, Strings.Add(Id), &Raw))
	{
		return {};
	}
	FVoxelItemInfo Info;
	Info.Name = ToFString(Raw.name);
	Info.Stacking = static_cast<EVoxelStacking>(Raw.stacking);
	if (Raw.tool)
	{
		Info.Tool = FVoxelToolInfo{ToFString(Raw.tool_kind), static_cast<int32>(Raw.tool_harvest), Raw.tool_speed,
			static_cast<int32>(Raw.tool_durability), Raw.tool_damage};
	}
	Info.FuelSeconds = Raw.fuel;
	Info.WornEntity = Raw.worn_entity;
	Info.WornSlot = Raw.worn_slot;
	Info.bBlock = Raw.block;
	Info.SpawnsEntity = Raw.spawns;
	Info.bPoursFluid = Raw.pours_fluid;
	Info.bTakesFluid = Raw.takes_fluid;
	return Info;
}

static_assert(static_cast<uint8>(EVoxelStacking::Single) == VT_STACK_SINGLE && static_cast<uint8>(EVoxelStacking::Limited) == VT_STACK_LIMITED
	&& static_cast<uint8>(EVoxelStacking::Full) == VT_STACK_FULL, "EVoxelStacking must match the bridge's stackings");

int32 FVoxelGameplayCore::SlotLimit(const FString& Item, uint32 FullStack) const
{
	FVoxelBridgeStrings Strings;
	return static_cast<int32>(vt_slot_limit(Gameplay, Strings.Add(Item), FullStack));
}

TArray<FString> FVoxelGameplayCore::ItemIds() const
{
	TArray<FString> Ids;
	const uint32 Count = vt_item_count(Gameplay);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		Ids.Add(ToFString(vt_item_id(Gameplay, Index)));
	}
	return Ids;
}

FVoxelBlockInfo FVoxelGameplayCore::Block(uint16 Number) const
{
	const VtBlock Raw = vt_block(Gameplay, Number);
	FVoxelBlockInfo Info;
	Info.bTargetable = Raw.targetable;
	Info.bFluidSource = Raw.fluid_source;
	return Info;
}

static_assert(static_cast<uint8>(EVoxelOpens::Nothing) == VT_OPENS_NOTHING && static_cast<uint8>(EVoxelOpens::Workbench) == VT_OPENS_WORKBENCH
	&& static_cast<uint8>(EVoxelOpens::Storage) == VT_OPENS_STORAGE && static_cast<uint8>(EVoxelOpens::Machine) == VT_OPENS_MACHINE,
	"EVoxelOpens must match the bridge's VT_OPENS values");

TOptional<FVoxelBlockUse> FVoxelGameplayCore::BlockUse(uint16 Number) const
{
	VtBlockUse Raw;
	if (!vt_block_use(Gameplay, Number, &Raw))
	{
		return {};
	}
	FVoxelBlockUse Use;
	Use.HarvestTool = ToFString(Raw.harvest_tool);
	Use.HarvestLevel = static_cast<int32>(Raw.harvest_level);
	Use.Opens = static_cast<EVoxelOpens>(Raw.opens);
	Use.MachineName = ToFString(Raw.machine_name);
	return Use;
}

float FVoxelGameplayCore::BreakSeconds(uint16 Number, const FString& HeldItem) const
{
	FVoxelBridgeStrings Strings;
	return vt_break_seconds(Gameplay, Number, Strings.Add(HeldItem));
}

bool FVoxelGameplayCore::Harvests(uint16 Number, const FString& HeldItem) const
{
	FVoxelBridgeStrings Strings;
	return vt_harvests(Gameplay, Number, Strings.Add(HeldItem));
}

namespace
{
	/** A small sharp picture (an icon) from Size by Size RGBA8 pixels. */
	/** Puts Pixels (RGBA8, as many as the texture holds) into a texture and sends it to the GPU. */
	void WriteTexels(UTexture2D& Texture, const TArray<uint8>& Pixels)
	{
		FTexture2DMipMap& Mip = Texture.GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Pixels.GetData(), Pixels.Num());
		Mip.BulkData.Unlock();
		Texture.UpdateResource();
	}

	/**
	 * A small sharp picture (an icon) from Size by Size RGBA8 pixels. Each gets a
	 * name of its own: a new object with a taken name would replace the old one.
	 */
	UTexture2D* MakeIconTexture(const TArray<uint8>& Pixels, int32 Size, const FString& Name)
	{
		const FName Unique = MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), FName(*Name.Replace(TEXT(":"), TEXT("_"))));
		UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_R8G8B8A8, Unique);
		Texture->Filter = TF_Nearest;
		Texture->SRGB = true;
		WriteTexels(*Texture, Pixels);
		return Texture;
	}
}

namespace
{
	FVoxelItemCount ToCount(const VtItemCount& Count)
	{
		return FVoxelItemCount{ToFString(Count.item), static_cast<int32>(Count.count)};
	}

	/** The bridge names stations "hand" and "workbench". */
	EVoxelStation ToStation(const VtText& Station)
	{
		return ToFString(Station) == TEXT("workbench") ? EVoxelStation::Workbench : EVoxelStation::Hand;
	}
}

TArray<FVoxelRecipe> FVoxelGameplayCore::Recipes() const
{
	TArray<FVoxelRecipe> Recipes;
	for (uint32 Index = 0; Index < vt_recipe_count(Gameplay); ++Index)
	{
		VtRecipe Raw;
		vt_recipe(Gameplay, Index, &Raw);
		FVoxelRecipe& Recipe = Recipes.AddDefaulted_GetRef();
		Recipe.Id = ToFString(Raw.id);
		Recipe.Station = ToStation(Raw.station);
		Recipe.Seconds = Raw.seconds;
		Recipe.Result = ToCount(Raw.result);
		for (uint32 Ingredient = 0; Ingredient < Raw.ingredient_count; ++Ingredient)
		{
			Recipe.Ingredients.Add(ToCount(vt_recipe_ingredient(Gameplay, Index, Ingredient)));
		}
		Recipe.bShaped = Raw.shaped;
		Recipe.Width = static_cast<int32>(Raw.width);
		Recipe.Height = static_cast<int32>(Raw.height);
		for (uint32 Cell = 0; Cell < Raw.width * Raw.height; ++Cell)
		{
			Recipe.Cells.Add(ToFString(vt_recipe_cell(Gameplay, Index, Cell)));
		}
	}
	return Recipes;
}

TArray<FVoxelMachineRecipe> FVoxelGameplayCore::MachineRecipes() const
{
	TArray<FVoxelMachineRecipe> Recipes;
	for (uint32 Index = 0; Index < vt_machine_recipe_count(Gameplay); ++Index)
	{
		VtMachineRecipe Raw;
		vt_machine_recipe(Gameplay, Index, &Raw);
		FVoxelMachineRecipe& Recipe = Recipes.AddDefaulted_GetRef();
		Recipe.Id = ToFString(Raw.id);
		Recipe.MachineName = ToFString(Raw.machine_name);
		Recipe.Seconds = Raw.seconds;
		for (uint32 Input = 0; Input < Raw.input_count; ++Input)
		{
			Recipe.Inputs.Add(ToCount(vt_machine_recipe_input(Gameplay, Index, Input)));
		}
		for (uint32 Output = 0; Output < Raw.output_count; ++Output)
		{
			Recipe.Outputs.Add(ToCount(vt_machine_recipe_output(Gameplay, Index, Output)));
		}
	}
	return Recipes;
}

FVoxelGridMatch FVoxelGameplayCore::MatchGrid(const TArray<FVoxelItemCount>& NineCells) const
{
	check(NineCells.Num() == GridCells);
	FVoxelBridgeStrings Strings;
	VtText Items[GridCells];
	uint32 Counts[GridCells];
	for (int32 Cell = 0; Cell < GridCells; ++Cell)
	{
		Items[Cell] = Strings.Add(NineCells[Cell].Item);
		Counts[Cell] = static_cast<uint32>(FMath::Max(0, NineCells[Cell].Count));
	}
	uint32 Crafts = 0;
	const int32 Recipe = vt_match_grid(Gameplay, Items, Counts, &Crafts);
	return FVoxelGridMatch{Recipe, static_cast<int32>(Crafts)};
}

static_assert(static_cast<uint8>(EVoxelTagKind::Item) == VT_TAG_ITEM && static_cast<uint8>(EVoxelTagKind::Block) == VT_TAG_BLOCK,
	"EVoxelTagKind must match the bridge's tag kinds");

namespace
{
	FVoxelTag ToTag(const VtTag& Raw)
	{
		return FVoxelTag{ToFString(Raw.id), ToFString(Raw.name)};
	}
}

TArray<FString> FVoxelGameplayCore::TagMembers(EVoxelTagKind Kind, const FString& Tag) const
{
	FVoxelBridgeStrings Strings;
	const VtText RawTag = Strings.Add(Tag);
	const uint8 RawKind = static_cast<uint8>(Kind);
	TArray<FString> Members;
	const uint32 Count = vt_tag_member_count(Gameplay, RawKind, RawTag);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		Members.Add(ToFString(vt_tag_member(Gameplay, RawKind, RawTag, Index)));
	}
	return Members;
}

TArray<FVoxelTag> FVoxelGameplayCore::TagsHolding(EVoxelTagKind Kind, const FString& Member) const
{
	FVoxelBridgeStrings Strings;
	const VtText RawMember = Strings.Add(Member);
	const uint8 RawKind = static_cast<uint8>(Kind);
	TArray<FVoxelTag> Tags;
	const uint32 Count = vt_tags_holding_count(Gameplay, RawKind, RawMember);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		Tags.Add(ToTag(vt_tag_holding(Gameplay, RawKind, RawMember, Index)));
	}
	return Tags;
}

TArray<FVoxelTag> FVoxelGameplayCore::AllTags(EVoxelTagKind Kind) const
{
	const uint8 RawKind = static_cast<uint8>(Kind);
	TArray<FVoxelTag> Tags;
	const uint32 Count = vt_tag_count(Gameplay, RawKind);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		Tags.Add(ToTag(vt_tag(Gameplay, RawKind, Index)));
	}
	return Tags;
}

TArray<FString> FVoxelGameplayCore::ItemsOf(const FString& Ingredient) const
{
	if (Ingredient.IsEmpty())
	{
		return {};
	}
	return IsTagIngredient(Ingredient) ? TagMembers(EVoxelTagKind::Item, Ingredient.RightChop(1)) : TArray<FString>{Ingredient};
}

int32 FVoxelGameplayCore::ItemIconFrames(const FString& Id, int32 AnimatedFrames) const
{
	FVoxelBridgeStrings Strings;
	return static_cast<int32>(vt_item_icon_frames(Gameplay, Strings.Add(Id), static_cast<uint32>(AnimatedFrames)));
}

TArray<uint8> FVoxelGameplayCore::DrawItemIcon(const FString& Id, int32 Size, int32 Frame, int32 Frames) const
{
	FVoxelBridgeStrings Strings;
	TArray<uint8> Pixels;
	Pixels.SetNumZeroed(Size * Size * 4);
	vt_item_icon(Gameplay, Strings.Add(Id), Size, Frame, Frames, Pixels.GetData());
	return Pixels;
}

UTexture2D* FVoxelGameplayCore::CreatePartIcon(uint32 Entity, const FString& Part, const TArray<FString>& WornItems, int32 Size) const
{
	FVoxelBridgeStrings Strings;
	TArray<VtText> Worn;
	for (const FString& Item : WornItems)
	{
		Worn.Add(Strings.Add(Item));
	}
	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size * Size * 4);
	if (!vt_entity_part_icon(Gameplay, Entity, Strings.Add(Part), Worn.GetData(), Worn.Num(), Size, Pixels.GetData()))
	{
		return nullptr;
	}
	return MakeIconTexture(Pixels, Size, FString::Printf(TEXT("PartIcon_%u_%s"), Entity, *Part));
}

UTexture2D* FVoxelGameplayCore::CreateEntityPicture(uint32 Entity, const TArray<FString>& WornItems, float Yaw, int32 Size) const
{
	TArray<uint8> Pixels;
	DrawEntityPicture(Entity, WornItems, Yaw, Size, Pixels);
	return MakeIconTexture(Pixels, Size, FString::Printf(TEXT("EntityPicture_%u"), Entity));
}

void FVoxelGameplayCore::PaintEntityPicture(UTexture2D& Into, uint32 Entity, const TArray<FString>& WornItems, float Yaw) const
{
	TArray<uint8> Pixels;
	DrawEntityPicture(Entity, WornItems, Yaw, Into.GetSizeX(), Pixels);
	WriteTexels(Into, Pixels);
}

void FVoxelGameplayCore::DrawEntityPicture(uint32 Entity, const TArray<FString>& WornItems, float Yaw, int32 Size, TArray<uint8>& OutPixels) const
{
	FVoxelBridgeStrings Strings;
	TArray<VtText> Worn;
	for (const FString& Item : WornItems)
	{
		Worn.Add(Strings.Add(Item));
	}
	OutPixels.SetNumUninitialized(Size * Size * 4);
	vt_entity_picture(Gameplay, Entity, Worn.GetData(), Worn.Num(), Yaw, Size, OutPixels.GetData());
}

FVoxelRouteSample FVoxelGameplayCore::SampleRoute(uint32 Entity, const FString& WorldType, const FVoxelRoute& Route, double Seconds) const
{
	FVoxelBridgeStrings Strings;
	TArray<double> Points;
	Points.Reserve(Route.Points.Num() * 3);
	for (const FVector& Point : Route.Points)
	{
		Points.Append({Point.X, Point.Y, Point.Z});
	}
	const VtRoute Raw{static_cast<uint32>(Route.Gait), Route.Speed, Route.Rest, Route.bLands,
		reinterpret_cast<const double(*)[3]>(Points.GetData()), static_cast<uint32>(Route.Points.Num())};
	const VtRouteSample Sample = vt_route_sample(Gameplay, Strings.Add(WorldType), Entity, &Raw, Seconds);
	FVoxelRouteSample Result;
	Result.Position = FVector(Sample.position[0], Sample.position[1], Sample.position[2]);
	Result.Velocity = FVector(Sample.velocity[0], Sample.velocity[1], Sample.velocity[2]);
	Result.bOnGround = Sample.on_ground;
	Result.bFlying = Sample.flying;
	Result.bArrived = Sample.arrived;
	return Result;
}

FVoxelMotion FVoxelGameplayCore::Step(uint32 Entity, const FString& WorldType, const FVoxelMotion& Motion, const FVoxelMoveInput& Input,
	TFunctionRef<uint16(const FIntVector&)> BlockAt) const
{
	FVoxelBridgeStrings Strings;
	VtMotion Raw;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Raw.position[Axis] = Motion.Position[Axis];
		Raw.velocity[Axis] = Motion.Velocity[Axis];
	}
	Raw.on_ground = Motion.bOnGround;
	const VtMoveInput RawInput{{Input.Direction.X, Input.Direction.Y}, Input.bJump, Input.bSprint, Input.bFly, Input.Rise, Input.Speed};
	const VtMotion Next = vt_entity_step(Gameplay, Entity, Strings.Add(WorldType), Raw, RawInput, &CallBlockAt, &BlockAt);
	FVoxelMotion Result;
	Result.Position = FVector(Next.position[0], Next.position[1], Next.position[2]);
	Result.Velocity = FVector(Next.velocity[0], Next.velocity[1], Next.velocity[2]);
	Result.bOnGround = Next.on_ground;
	return Result;
}
