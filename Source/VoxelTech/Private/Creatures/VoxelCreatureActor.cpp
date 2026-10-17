#include "Creatures/VoxelCreatureActor.h"

#include "Components/SceneComponent.h"
#include "Entity/VoxelBodyComponent.h"
#include "Gameplay/VoxelGameplayCore.h"

AVoxelCreatureActor::AVoxelCreatureActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Feet"));
	Body = CreateDefaultSubobject<UVoxelBodyComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
}

void AVoxelCreatureActor::Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& Look, uint32 Seed)
{
	Body->SetSeed(Seed);
	Body->Show(Core, Entity, Look);
	ShownCore = &Core;
}
