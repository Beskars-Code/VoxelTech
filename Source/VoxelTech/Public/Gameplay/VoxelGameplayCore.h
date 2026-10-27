#pragma once

#include "CoreMinimal.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtAnimator;
struct VtGameplay;
class UTexture2D;

/** A value the server keeps for each creature of a type, such as health, shown as a bar; the server's my_stat rows hold the current value. */
struct FVoxelStatInfo
{
	/** Such as "health": my_stat rows name it. */
	FString Id;
	FString Name;
	float Max = 0.f;
	/** Its bar's color. */
	FLinearColor Color = FLinearColor::White;
	/** The icon ID beside its bar (see Icon). */
	FString Icon;
};

/** The icon IDs screens show beside a world's time of day, temperature, humidity and wind (see Icon). */
struct FVoxelWorldIcons
{
	/** Its sky's clock_icon, or empty when the world has no sky. */
	FString Clock;
	/** Its weather's temperature_icon, humidity_icon and wind_icon, each empty when the world has no weather. */
	FString Temperature;
	FString Humidity;
	/** Drawn pointing up: screens turn it to where the wind blows. */
	FString Wind;
};

/** An icon from definitions/icons: Width by Height RGBA8 pixels, rows top to bottom. */
struct FVoxelIconPixels
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Rgba;
};

/** A creature's hitbox and model layout. */
struct FVoxelEntityInfo
{
	/** Hitbox, in blocks. */
	float Width = 0.f;
	float Height = 0.f;
	float EyeHeight = 0.f;
	int32 PartCount = 0;
	int32 EquipmentSlotCount = 0;
};

struct FVoxelPartInfo
{
	FName Name;
	/** The joint, in centimeters from the point between the feet (X forward, Y right, Z up). */
	FVector Pivot = FVector::ZeroVector;
};

/** What else a creature does that its animation shows: bits of FVoxelCreatureState::Actions, in the order of crates/content ACTIONS. */
namespace EVoxelAction
{
	enum : uint32
	{
		Crouch = 1u << 0,
		Eat = 1u << 1,
		/** Its arm swings place a block instead of striking. */
		Place = 1u << 2,
		Sit = 1u << 3,
	};
}

/** What a creature is doing this frame, which its animation plays from. */
struct FVoxelCreatureState
{
	/** Blocks per second, in the server's axes (x east, y up, z south). */
	FVector Velocity = FVector::ZeroVector;
	bool bOnGround = true;
	bool bFlying = false;
	/** Breaking, placing or attacking: its arm swings again and again while this holds. */
	bool bSwinging = false;
	/** Where it looks, in degrees: Unreal's yaw (from east toward south) and pitch (up). */
	float LookYaw = 0.f;
	float LookPitch = 0.f;
	/** EVoxelAction bits for what else it does: crouching, eating, placing, sitting. */
	uint32 Actions = 0;
};

/**
 * One creature's animation (crates/animation through the bridge): its formulas' inputs, eased from frame to
 * frame, and which way its body faces. FVoxelGameplayCore::Animate moves it on; any core can, since it holds no
 * definitions.
 */
class VOXELTECH_API FVoxelAnimator
{
public:
	/** Seed tells creatures apart, so a herd does not move in step. */
	explicit FVoxelAnimator(uint32 Seed);
	~FVoxelAnimator();
	FVoxelAnimator(const FVoxelAnimator&) = delete;
	FVoxelAnimator& operator=(const FVoxelAnimator&) = delete;

private:
	friend class FVoxelGameplayCore;
	VtAnimator* Animator;
};

/** One part's real voxel geometry, in centimeters from its joint, with its colors in the vertex colors (sRGB). */
struct FVoxelPartMesh
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FColor> Colors;
};

/** What a tool does: its kind (what blocks name in their harvest) and its material's numbers. */
struct FVoxelToolInfo
{
	/** Such as "pickaxe". */
	FString Kind;
	/** The highest harvest level it reaches. */
	int32 Harvest = 0;
	/** How many times faster than a hand it breaks blocks of its kind. */
	float Speed = 1.f;
	/** How many uses it lasts; a stack's wear counts the uses spent. */
	int32 Durability = 0;
	/** Health one hit takes from a creature. */
	float Damage = 0.f;

	/** The uses left in a stack with that wear. */
	int32 UsesLeft(uint32 Wear) const { return FMath::Max(0, Durability - static_cast<int32>(Wear)); }
};

/** How many of an item share a slot: the bridge's VT_STACK_* values. FVoxelGameplayCore::SlotLimit gives the number for a container. */
enum class EVoxelStacking : uint8
{
	/** One per slot: tools, worn items, full buckets. */
	Single = 0,
	/** Up to the item's own number, or the container's full stack when that is smaller (a bucket's 16). */
	Limited = 1,
	/** A full stack of the container it is in (block items, ingots, sticks). */
	Full = 2,
};

struct FVoxelItemInfo
{
	FString Name;
	EVoxelStacking Stacking = EVoxelStacking::Single;
	/** Set for a tool. */
	TOptional<FVoxelToolInfo> Tool;
	/** Seconds it burns as fuel in a furnace; 0 when it does not burn. */
	float FuelSeconds = 0.f;
	/** The creature and equipment slot it is worn in, or INDEX_NONE for both. */
	int32 WornEntity = INDEX_NONE;
	int32 WornSlot = INDEX_NONE;
	/** Whether it places a block. */
	bool bBlock = false;
	/** The creature it spawns (a spawn egg), or INDEX_NONE. */
	int32 SpawnsEntity = INDEX_NONE;
	/** Whether it holds a fluid it pours (a water bucket). */
	bool bPoursFluid = false;
	/** Whether it is an empty container a fluid fills (a bucket). */
	bool bTakesFluid = false;
};

/** What aiming needs to know about a block. How long it takes to break is FVoxelGameplayCore::BreakSeconds. */
struct FVoxelBlockInfo
{
	/** Something you can aim at: not air, not a liquid. */
	bool bTargetable = false;
	/** A fluid's still source, which an empty bucket takes up. */
	bool bFluidSource = false;
};

/** What right click on a placed block opens: the bridge's VT_OPENS_* values. */
enum class EVoxelOpens : uint8
{
	Nothing = 0,
	/** A 3x3 grid that crafts workbench recipes as well as hand ones. */
	Workbench = 1,
	/** Slots to keep items in: a chest. */
	Storage = 2,
	/** A machine's input, fuel and output slots: a furnace. */
	Machine = 3,
};

/** What a placed block needs and does (definitions' harvest and opens). */
struct FVoxelBlockUse
{
	/** The tool kind it wants, such as "pickaxe"; empty when any tool does. */
	FString HarvestTool;
	/** The harvest level that tool needs for the block to drop; 0 when the tool only breaks it faster. */
	int32 HarvestLevel = 0;
	EVoxelOpens Opens = EVoxelOpens::Nothing;
	/** The machine it opens, such as "Furnace"; empty unless it opens a machine. */
	FString MachineName;
};

/** What a creature wants to do for one movement step. */
struct FVoxelMoveInput
{
	/** Along the server's x (east) and z (south); longer than 1 counts as 1. */
	FVector2D Direction = FVector2D::ZeroVector;
	bool bJump = false;
	/** Run at the creature's run speed instead of walking. */
	bool bSprint = false;
	/** Fly instead of walk (creatures with a fly speed). */
	bool bFly = false;
	/** While flying: 1 up, -1 down, 0 hover. */
	float Rise = 0.f;
	/** Multiplies the speed along x and z (walking, running, flying); 1 is normal. */
	float Speed = 1.f;
};

/** Where a creature is and how it moves, in the server's units: blocks, x east, y up, z south. */
struct FVoxelMotion
{
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	bool bOnGround = false;

	/** A position in blocks as an Unreal location in centimeters, and back. */
	static FVector ToUnreal(const FVector& Blocks);
	static FVector FromUnreal(const FVector& Location);
};

/** How a creature travels its route. The numbers are the bridge's (VtRoute::gait). */
enum class EVoxelGait : uint8
{
	Walk = 0,
	Hop = 1,
	Fly = 2,
};

/** A route the server gave a creature (its creature_route row): from where it set off, through Points. */
struct FVoxelRoute
{
	EVoxelGait Gait = EVoxelGait::Walk;
	/** Blocks per second; hopping, the seconds it rests before each hop. */
	double Speed = 1.0;
	double Rest = 0.0;
	/** Flying: it lands on the last point instead of hovering there. */
	bool bLands = false;
	/** Feet points in blocks, x east, y up, z south. */
	TArray<FVector> Points;
};

/** Where a creature is on its route, and how it moves there. */
struct FVoxelRouteSample
{
	/** In blocks, x east, y up, z south; blocks per second. */
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	bool bOnGround = true;
	bool bFlying = false;
	bool bArrived = true;
};

/** Some number of one item, such as a recipe's ingredient. */
struct FVoxelItemCount
{
	FString Item;
	int32 Count = 0;
};

/** Where a grid recipe is made. */
enum class EVoxelStation : uint8
{
	/** In the player's own grid anywhere, and at a workbench. */
	Hand,
	/** Only in a workbench's grid. */
	Workbench,
};

/**
 * A recipe from definitions/recipes: what one craft uses and makes, where, how long it takes, and how its items lie in
 * the 3x3 crafting grid (one item per cell per craft).
 */
struct FVoxelRecipe
{
	FString Id;
	EVoxelStation Station = EVoxelStation::Hand;
	float Seconds = 0.f;
	FVoxelItemCount Result;
	/** What one craft uses, for both shapes: each item once, with how many grid cells hold it. */
	TArray<FVoxelItemCount> Ingredients;
	/** Shaped: laid out as drawn (Width by Height Cells), anywhere in the grid where it fits, never mirrored. Shapeless: Ingredients in any cells. */
	bool bShaped = false;
	/** Shaped only: the drawing's columns and rows, 1 to 3. */
	int32 Width = 0;
	int32 Height = 0;
	/** Shaped only: the drawing's cells row by row from the top left, Width * Height of them; an empty string for an empty cell. */
	TArray<FString> Cells;
};

/**
 * A machine's recipe (a furnace smelting an ore): what one run takes from the machine's input slots and makes in its
 * output slots, and how long it takes. The server runs machines; the game shows their recipes.
 */
struct FVoxelMachineRecipe
{
	FString Id;
	/** The machine that runs it, such as "Furnace". */
	FString MachineName;
	float Seconds = 0.f;
	/** Each in its own input slot: an item, or "#" and an item tag's ID for any of its items, and how many. */
	TArray<FVoxelItemCount> Inputs;
	/** Each in its own output slot. */
	TArray<FVoxelItemCount> Outputs;
};

/** Which recipe the crafting grid makes, and how many crafts it allows. */
struct FVoxelGridMatch
{
	/** The recipe's index in Recipes() (ID order), or INDEX_NONE when the grid makes nothing. */
	int32 Recipe = INDEX_NONE;
	/** The smallest count among occupied cells, up to 64; 0 when the grid makes nothing. */
	int32 Crafts = 0;
};

/** What a tag groups: its values are the bridge's VT_TAG_ITEM and VT_TAG_BLOCK. */
enum class EVoxelTagKind : uint8
{
	/** Items, such as the planks a recipe takes any of. */
	Item = 0,
	/** Placed block variants, such as the ores the look panel names. */
	Block = 1,
};

/** A tag from definitions: its ID, such as "c:ores/iron", and the name players read ("Iron Ore"), empty for a technical tag. */
struct FVoxelTag
{
	FString Id;
	FString Name;
};

/**
 * The Rust gameplay library (crates/bridge/src/gameplay.rs): creatures, items and
 * movement from the server's definitions, with the code the server runs.
 * Creatures are numbered from 0. Game thread only.
 */
class VOXELTECH_API FVoxelGameplayCore
{
public:
	/** Returns null and sets OutError when a definition is broken. */
	static TSharedPtr<FVoxelGameplayCore> Create(
		const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, FString& OutError);

	~FVoxelGameplayCore();
	FVoxelGameplayCore(const FVoxelGameplayCore&) = delete;
	FVoxelGameplayCore& operator=(const FVoxelGameplayCore&) = delete;

	/** The creature players are. */
	uint32 PlayerEntity() const;
	/** The entity number of a creature ID such as "voxeltech:pig". */
	TOptional<uint32> EntityIndex(const FString& Id) const;
	/** What players call a creature, such as "Pig". */
	FString EntityName(uint32 Entity) const;
	FVoxelEntityInfo EntityInfo(uint32 Entity) const;
	FVoxelPartInfo Part(uint32 Entity, int32 PartIndex) const;
	/** The name of equipment slot N, such as "shirt". It is slot N of the server's equipment container. */
	FString EquipmentSlot(uint32 Entity, int32 Slot) const;

	/** A creature's stats in file order, such as the player's health, energy and hydration: Stats(PlayerEntity()). */
	TArray<FVoxelStatInfo> Stats(uint32 Entity) const;
	/** An icon's pixels by ID (such as "voxeltech:heart"), or unset when there is no such icon. */
	TOptional<FVoxelIconPixels> Icon(const FString& Id) const;
	/** The icon ID a weather type shows (such as "voxeltech:sun" for "voxeltech:clear"), or empty when it has none. */
	FString WeatherIcon(const FString& WeatherType) const;
	/** The icons a world type (such as "voxeltech:terra") shows beside its clock, temperature, humidity and wind, all empty for no such type. */
	FVoxelWorldIcons WorldIcons(const FString& WorldType) const;
	/** The name of a world type's biome by index (FVoxelWeatherPlace::Biome), such as "Forest"; empty when there is none. */
	FString BiomeName(const FString& WorldType, int32 Biome) const;

	/** Every part in the default appearance wearing these item IDs (ones it cannot wear are skipped; a wearable ID, such as a
	 * creature's variant, shows that wearable), in part order, as
	 * the creature numbered Seed (colors a wearable varies stay the same for the same number). Vertex alpha is 255 minus how
	 * brightly the voxel glows. */
	TArray<FVoxelPartMesh> MeshEntity(uint32 Entity, const TArray<FString>& WornItems, uint32 Seed) const;
	/**
	 * Plays a creature's animation on by Seconds of it doing State. Fills OutParts with where each part's mesh goes
	 * (relative to the feet, facing the body's way; part order) and returns the yaw its body faces (Unreal degrees).
	 */
	float Animate(FVoxelAnimator& Animator, uint32 Entity, float Seconds, const FVoxelCreatureState& State, TArray<FTransform>& OutParts) const;

	TOptional<FVoxelItemInfo> Item(const FString& Id) const;
	/** How many of an item one slot holds in a container whose full stack is FullStack (its container row's StackLimit):
	 *  the rule the server checks with. 0 for an unknown item. */
	int32 SlotLimit(const FString& Item, uint32 FullStack) const;
	/** Every item ID (files and placeable blocks), in ID order. */
	TArray<FString> ItemIds() const;
	FVoxelBlockInfo Block(uint16 Number) const;
	/** What the block at a palette number needs to drop and opens on right click; unset for air. */
	TOptional<FVoxelBlockUse> BlockUse(uint16 Number) const;
	/** Seconds breaking the block at a palette number takes in survival holding HeldItem (empty for an empty hand): the
	 *  rule the server checks with. Below 0 when it never breaks. */
	float BreakSeconds(uint16 Number, const FString& HeldItem) const;
	/** Whether breaking the block holding HeldItem gives its drops: false when it needs a better tool. */
	bool Harvests(uint16 Number, const FString& HeldItem) const;
	/** The block variant a palette number stands for, such as "voxeltech:log/oak", which is also its item's ID; empty for air or an unknown number. */
	FString Variant(uint16 Number) const { return Variants.FindRef(Number); }
	/** Every recipe, in ID order. The server crafts them; the game shows them and asks. */
	TArray<FVoxelRecipe> Recipes() const;
	/** Every machine recipe, in ID order. */
	TArray<FVoxelMachineRecipe> MachineRecipes() const;
	/** The recipe the crafting grid makes, as the server matches it. NineCells: row by row from the top left, an empty Item for an empty cell. */
	FVoxelGridMatch MatchGrid(const TArray<FVoxelItemCount>& NineCells) const;

	/** What a tag holds (item IDs, or block variant IDs such as "voxeltech:log/oak"), in ID order; none for no such tag. */
	TArray<FString> TagMembers(EVoxelTagKind Kind, const FString& Tag) const;
	/** The tags holding an item or a block variant, in ID order. */
	TArray<FVoxelTag> TagsHolding(EVoxelTagKind Kind, const FString& Member) const;
	/** Every tag of a kind, in ID order. */
	TArray<FVoxelTag> AllTags(EVoxelTagKind Kind) const;
	/** Whether a recipe's ingredient (or cell) is "#" and an item tag's ID, taking any of its items, rather than one item. */
	static bool IsTagIngredient(const FString& Ingredient) { return Ingredient.StartsWith(TEXT("#")); }
	/** The items a recipe's ingredient takes: its tag's items, or the item itself; none for an empty cell. */
	TArray<FString> ItemsOf(const FString& Ingredient) const;
	/** How many frames the item's icon loops through: 0 when it has nothing to draw yet, 1 when it is still, AnimatedFrames when it is animated (a torch's flame flickers). */
	int32 ItemIconFrames(const FString& Id, int32 AnimatedFrames) const;
	/** Frame Frame of Frames of the item's icon: Size by Size RGBA8, rows top to bottom, transparent around it, and filling the square for linear filtering. */
	TArray<uint8> DrawItemIcon(const FString& Id, int32 Size, int32 Frame, int32 Frames) const;
	/** One part of a creature (such as the player's head) seen from the front, wearing the given items, as a texture; null when it has no such part. */
	UTexture2D* CreatePartIcon(uint32 Entity, const FString& Part, const TArray<FString>& WornItems, int32 Size) const;
	/** The whole creature wearing the given items, turned Yaw degrees from facing the viewer, as a texture. */
	UTexture2D* CreateEntityPicture(uint32 Entity, const TArray<FString>& WornItems, float Yaw, int32 Size) const;
	/** Draws the same picture again into a texture CreateEntityPicture made, such as while the player turns it. */
	void PaintEntityPicture(UTexture2D& Into, uint32 Entity, const TArray<FString>& WornItems, float Yaw) const;

	/** Moves a creature by one 1/60 s step, in a world of this type. BlockAt gives the palette number of a block (x, y up, z). */
	FVoxelMotion Step(uint32 Entity, const FString& WorldType, const FVoxelMotion& Motion, const FVoxelMoveInput& Input,
		TFunctionRef<uint16(const FIntVector&)> BlockAt) const;

	/** Where creature Entity is Seconds after it set off on Route, in a world of this type: the same function the
	 *  server reads creatures' positions with. */
	FVoxelRouteSample SampleRoute(uint32 Entity, const FString& WorldType, const FVoxelRoute& Route, double Seconds) const;

	/** Seconds per movement step. */
	static constexpr double StepSeconds = 1.0 / 60.0;
	/** Cells in the crafting grid, 3 by 3 (GridWidth per row); slot N of the server's crafting grid container is cell N. */
	static constexpr int32 GridCells = 9;
	static constexpr int32 GridWidth = 3;

private:
	explicit FVoxelGameplayCore(VtGameplay* InGameplay) : Gameplay(InGameplay) {}
	void DrawEntityPicture(uint32 Entity, const TArray<FString>& WornItems, float Yaw, int32 Size, TArray<uint8>& OutPixels) const;

	VtGameplay* Gameplay;
	/** The server's block palette: each palette number's variant ID. */
	TMap<uint16, FString> Variants;
};
