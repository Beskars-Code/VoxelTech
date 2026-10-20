#include "Dev/VoxelPlaytestSubsystem.h"

#include "Building/VoxelBuildingComponent.h"
#include "Camera/CameraActor.h"
#include "Chat/VoxelChatScreen.h"
#include "Chat/VoxelChatSubsystem.h"
#include "Dev/VoxelDevStage.h"
#include "Entity/VoxelMotionComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/VoxelHorizonSubsystem.h"
#include "Inventory/VoxelInventoryScreen.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelTheme.h"
#include "TimerManager.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelPlaytest, Log, All);

namespace
{
	/** Wait between staged steps that need a server answer first. */
	constexpr float StepSeconds = 1.5f;
	/** Wait after landing before measuring, so one-time warm-up (the voxel lighting reading and spreading light for new terrain) is not counted. -VoxelPlaytestSettle=N overrides it. */
	constexpr float DefaultSettleSeconds = 8.f;
	/** How long frame timing is recorded. */
	constexpr float MeasureSeconds = 5.f;
	/** Give up if the terrain is not shown by then (the log says why), instead of waiting forever. */
	constexpr double TerrainTimeoutSeconds = 90.0;
	constexpr double LoadingCaptureSeconds[] = {0.25, 1.0, 2.0, 3.0, 5.0};
	constexpr int32 LoadingCaptureCount = UE_ARRAY_COUNT(LoadingCaptureSeconds);
	constexpr double HorizonTourStageSeconds = 5.0;
	constexpr double HorizonTourCaptureSeconds = 4.0;
	constexpr int32 HorizonTourStages = 5;
	const FVector HorizonTourLocations[] = {
		FVector(0.0, 0.0, 300000.0),
		FVector(0.0, 0.0, 10000000.0),
		FVector(500000.0, 0.0, 100000.0),
	};
	const FRotator HorizonTourRotations[] = {
		FRotator(-90.0, 0.0, 0.0),
		FRotator(-90.0, 0.0, 0.0),
		FRotator(-30.0, 0.0, 0.0),
	};

	/** Whether -VoxelPlaytestStrike or -VoxelPlaytestStrike=<meters> was given; Meters stays empty for the default distance. */
	bool StrikeRequested(FString& Meters)
	{
		return FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestStrike")) || FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestStrike="), Meters);
	}

	/** A shot waits this long after its time, camera and chat change, so lighting, the sky light and clouds catch up. */
	constexpr float DefaultShotSettleSeconds = 3.f;
	/** After the camera cut that sets a shot's exposure, the antialiasing history builds back up this long. */
	constexpr float ShotSharpenSeconds = 1.f;
	/** The GPU profile reaches the log two frames after the screenshot's: quit once this many frames have passed. */
	constexpr uint64 ProfileFrames = 10;
	/**
	 * How long a shot waits for its /tp: the move, the ground there and the player landing. Long, because the database
	 * holds every move while it writes a snapshot (134 s seen).
	 */
	constexpr double ShotLandSeconds = 180.0;
	/** Quit anyway if the screenshot is still not saved by then (no frame drawn). */
	constexpr double ScreenshotTimeoutSeconds = 5.0;

	/**
	 * -VoxelPlaytestShotSettle=N overrides the wait before a shot's camera cut. Shorter waits show visibly coarser far
	 * terrain after a camera move: it refines around the new view for about 3 seconds.
	 */
	float ShotSettleSeconds()
	{
		float Seconds = DefaultShotSettleSeconds;
		FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestShotSettle="), Seconds);
		return Seconds;
	}

	/**
	 * A playtest's sky stays at noon on this machine, so captures compare between runs whatever the
	 * world's clock says. -VoxelPlaytestTime=hh:mm holds another hour; -VoxelPlaytestTime=clock follows the clock (/time).
	 */
	void HoldSkyTime()
	{
		FString Time = TEXT("12:00");
		FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestTime="), Time);
		VoxelDevStage::HoldSkyAt(Time);
	}
}

bool UVoxelPlaytestSubsystem::IsPlaytestRun()
{
	FString Path;
	return FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytest="), Path);
}

bool UVoxelPlaytestSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game;
}

void UVoxelPlaytestSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytest="), ScreenshotPath))
	{
		if (!ReadShots(Shots.List))
		{
			FPlatformMisc::RequestExit(false);
			return;
		}
		HoldSkyTime();
		HorizonTour.bEnabled = FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestHorizonTour"));
		LoadingCapture.bEnabled = !HorizonTour.bEnabled && FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestLoadingFrames"));
		const float PollSeconds = LoadingCapture.bEnabled ? 0.01f : 0.5f;
		InWorld.GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::WaitForTerrain, PollSeconds, true);
	}
}

void UVoxelPlaytestSubsystem::Deinitialize()
{
	EndHorizonTour();
	EndLoadingCaptures();
	EndShots();
	GetWorld()->GetTimerManager().ClearTimer(Timer);
	GetWorld()->GetTimerManager().ClearTimer(WalkTimer);
	Super::Deinitialize();
}

void UVoxelPlaytestSubsystem::WaitForTerrain()
{
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	if (!Viewport)
	{
		return;
	}
	Viewport->SetIgnoreInput(true);
	if (!IsReadyToStage())
	{
		GiveUpAfterTimeout();
		return;
	}
	Stage();
	if (!BeginHorizonTour())
	{
		GetWorld()->GetTimerManager().ClearTimer(Timer);
		FPlatformMisc::RequestExit(false);
		return;
	}
	BeginLoadingCaptures();
	// Shots save their own screenshots instead of measuring.
	const auto Next = Shots.List.IsEmpty() ? &UVoxelPlaytestSubsystem::Measure : &UVoxelPlaytestSubsystem::TakeShot;
	GetWorld()->GetTimerManager().SetTimer(Timer, this, Next, SettleSeconds(), false);
}

bool UVoxelPlaytestSubsystem::IsReadyToStage()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const AVoxelCharacter* Character = Player ? Cast<AVoxelCharacter>(Player->GetPawn()) : nullptr;
	return Character && Character->HasArrived() && ReachStart(*Character);
}

void UVoxelPlaytestSubsystem::GiveUpAfterTimeout()
{
	if (GetWorld()->GetTimeSeconds() <= TerrainTimeoutSeconds)
	{
		return;
	}
	if (bAskedForSpawn)
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Playtest failed: the player never reached spawn after %.0f s. Its /tp is for operators only: see the chat reply above."), TerrainTimeoutSeconds);
	}
	else
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Playtest failed: no terrain after %.0f s, see LogVoxelTerrain above."), TerrainTimeoutSeconds);
	}
	GetWorld()->GetTimerManager().ClearTimer(Timer);
	FPlatformMisc::RequestExit(false);
}

float UVoxelPlaytestSubsystem::SettleSeconds() const
{
	float Seconds = DefaultSettleSeconds;
	FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestSettle="), Seconds);
	// The reply to the /tp that reached spawn stays on screen this long: measure once it is gone, so every run looks alike.
	if (bAskedForSpawn)
	{
		Seconds = FMath::Max(Seconds, FVoxelTheme::ChatLineSeconds);
	}
	if (HorizonTour.bEnabled)
	{
		Seconds = FMath::Max(Seconds, static_cast<float>(HorizonTourStageSeconds * HorizonTourStages));
	}
	return FMath::Max(Seconds, 0.1f);
}

bool UVoxelPlaytestSubsystem::ReachStart(const AVoxelCharacter& Character)
{
	const TOptional<FVector> Spawn = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetSpawnLocation();
	if (FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestResume")) || !Spawn)
	{
		return true;
	}
	if (FVector::Dist2D(Character.GetActorLocation(), *Spawn) < FVoxelTerrainCore::BlockSize)
	{
		return true;
	}
	if (!bAskedForSpawn)
	{
		bAskedForSpawn = true;
		// Unreal's X, Y, Z are the world's x, z and height.
		const FVector Blocks = *Spawn / FVoxelTerrainCore::BlockSize;
		const FString Line = FString::Printf(TEXT("/tp me %.2f %.2f %.2f"), Blocks.X, Blocks.Z, Blocks.Y);
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Moving to spawn: %s"), *Line);
		GetWorld()->GetSubsystem<UVoxelChatSubsystem>()->Send(Line);
	}
	return false;
}

void UVoxelPlaytestSubsystem::Stage()
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	AVoxelCharacter* Character = Player ? Cast<AVoxelCharacter>(Player->GetPawn()) : nullptr;
	if (!Character)
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("No AVoxelCharacter to stage: view, inventory, dress and walk options are skipped."));
		return;
	}
	StageView(*Player, *Character);
	if (HorizonTour.bEnabled) { return; }
	StageEquipment();
	if (FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestInventory")))
	{
		bShowScreens = true;
		Player->GetLocalPlayer()->GetSubsystem<UVoxelScreenSubsystem>()->Open(
			MakeShared<FVoxelInventoryScreen>(*GetWorld(), Character->FindComponentByClass<UVoxelBuildingComponent>()), EKeys::Tab);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestWalk")))
	{
		GetWorld()->GetTimerManager().SetTimer(WalkTimer, this, &UVoxelPlaytestSubsystem::Walk, 0.01f, true);
	}
	StageChat();
}

void UVoxelPlaytestSubsystem::StageChat()
{
	FString Lines;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestChat="), Lines, false))
	{
		StageBuilding();
		return;
	}
	// The answers show in the chat lines on screen, so capture them.
	bShowScreens = true;
	TArray<FString> Each;
	Lines.ParseIntoArray(Each, TEXT("|"));
	for (const FString& Line : Each)
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Sending chat: %s"), *Line);
		GetWorld()->GetSubsystem<UVoxelChatSubsystem>()->Send(Line);
	}
	// Give the server a moment to answer (a game mode change) before building.
	GetWorld()->GetTimerManager().SetTimer(BuildTimer, this, &UVoxelPlaytestSubsystem::StageBuilding, StepSeconds, false);
}

void UVoxelPlaytestSubsystem::StageScreen(APlayerController& Player, UVoxelBuildingComponent& Building)
{
	FString Screen;
	FString Recipe;
	FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestScreen="), Screen);
	FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestRecipe="), Recipe);
	UVoxelScreenSubsystem* Screens = Player.GetLocalPlayer()->GetSubsystem<UVoxelScreenSubsystem>();
	if (Screen == TEXT("chat"))
	{
		bShowScreens = true;
		Screens->Open(MakeShared<FVoxelChatScreen>(*GetWorld(), *Player.GetLocalPlayer(), TEXT("/gamemode creative")), FKey());
		return;
	}
	// "creative" is the inventory too: its item list gives stacks in creative.
	if (Recipe.IsEmpty() && Screen != TEXT("inventory") && Screen != TEXT("creative"))
	{
		return;
	}
	bShowScreens = true;
	const TSharedRef<FVoxelInventoryScreen> Inventory = MakeShared<FVoxelInventoryScreen>(*GetWorld(), &Building);
	Screens->Open(Inventory, EKeys::Tab);
	if (!Recipe.IsEmpty())
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Showing the recipes of %s"), *Recipe);
		Inventory->ShowRecipes(Recipe);
	}
}

void UVoxelPlaytestSubsystem::StageBuilding()
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	AVoxelCharacter* Character = Player ? Cast<AVoxelCharacter>(Player->GetPawn()) : nullptr;
	UVoxelBuildingComponent* Building = Character ? Character->FindComponentByClass<UVoxelBuildingComponent>() : nullptr;
	if (!Building)
	{
		return;
	}
	StageTakeAndLook(*Player, *Building);
	StageScreen(*Player, *Building);
	StageFly(*Character);
	StageUse(*Building);
}

void UVoxelPlaytestSubsystem::StageTakeAndLook(APlayerController& Player, UVoxelBuildingComponent& Building)
{
	FString Item;
	if (FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestTake="), Item))
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Taking %s into hotbar slot %d"), *Item, Building.GetSelectedSlot());
		GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->CreativeTake(Item, Building.GetSelectedSlot());
	}
	float Pitch = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestLook="), Pitch))
	{
		Player.SetControlRotation(FRotator(Pitch, Player.GetControlRotation().Yaw, 0.0));
	}
}

void UVoxelPlaytestSubsystem::StageFly(AVoxelCharacter& Character)
{
	UVoxelMotionComponent* Motion = Character.FindComponentByClass<UVoxelMotionComponent>();
	if (!Motion || !FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestFly")))
	{
		return;
	}
	// Take off and rise for a moment, then hover; the server must allow flying (creative or /fly).
	bShowScreens = true;
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Flying up"));
	Motion->SetFlying(true);
	Motion->SetRise(1.f);
	const TWeakObjectPtr<UVoxelMotionComponent> WeakMotion = Motion;
	GetWorld()->GetTimerManager().SetTimer(WalkTimer, [WeakMotion]() { if (WeakMotion.IsValid()) { WeakMotion->SetRise(0.f); } }, 0.8f, false);
}

void UVoxelPlaytestSubsystem::StageUse(UVoxelBuildingComponent& Building)
{
	FString Use;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestUse="), Use))
	{
		return;
	}
	// Press the button once the item has had time to arrive, and hold it for -VoxelPlaytestHold seconds (a click by default).
	bShowScreens = true;
	const bool bPlace = Use == TEXT("place");
	float Hold = 0.1f;
	FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestHold="), Hold);
	const TWeakObjectPtr<UVoxelBuildingComponent> WeakBuilding = &Building;
	GetWorld()->GetTimerManager().SetTimer(BuildTimer, [this, WeakBuilding, bPlace, Hold]()
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Pressing %s for %.1f s"), bPlace ? TEXT("place") : TEXT("break"), Hold);
		bPlace ? WeakBuilding->SetPlaceHeld(true) : WeakBuilding->SetBreakHeld(true);
		GetWorld()->GetTimerManager().SetTimer(BuildTimer, [WeakBuilding, bPlace]()
		{
			if (WeakBuilding.IsValid())
			{
				bPlace ? WeakBuilding->SetPlaceHeld(false) : WeakBuilding->SetBreakHeld(false);
			}
		}, Hold, false);
	}, StepSeconds, false);
}

void UVoxelPlaytestSubsystem::StageView(APlayerController& Player, AVoxelCharacter& Character)
{
	if (!HorizonTour.bEnabled && (StageFixedCamera(Player) || StageOverview(Player))) { return; }
	StageNamedView(Character);
}

void UVoxelPlaytestSubsystem::StageNamedView(AVoxelCharacter& Character)
{
	FString View;
	if (FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestView="), View))
	{
		Character.SetView(View == TEXT("front") ? EVoxelView::Front : View == TEXT("behind") ? EVoxelView::Behind : EVoxelView::FirstPerson);
	}
}

bool UVoxelPlaytestSubsystem::StageFixedCamera(APlayerController& Player)
{
	FString Spot;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestCamera="), Spot, false))
	{
		return false;
	}
	FVector Location;
	FRotator Rotation;
	if (!VoxelDevStage::ParseSpot(Spot, Location, Rotation))
	{
		UE_LOG(LogVoxelPlaytest, Warning, TEXT("-VoxelPlaytestCamera wants X,Height,Z,Yaw,Pitch, got '%s'"), *Spot);
		return false;
	}
	ACameraActor* Camera = CreateCaptureCamera(Location, Rotation);
	if (!Camera) { return false; }
	Camera->GetCameraComponent()->SetFieldOfView(VoxelDevStage::FixedCameraFieldOfView);
	Player.SetViewTarget(Camera);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Fixed camera at %s"), *Spot);
	return true;
}

bool UVoxelPlaytestSubsystem::StageOverview(APlayerController& Player)
{
	double Height = 0;
	FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestOverviewHeight="), Height);
	if (Height <= 0) { return false; }
	ACameraActor* Camera = CreateCaptureCamera(FVector(0.0, 0.0, Height * 100.0), FRotator(-90.0, 0.0, 0.0));
	if (!Camera) { return false; }
	Player.SetViewTarget(Camera);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Overview camera height=%.0fm center=(0,0) pitch=-90 fov=110; pawn unchanged"), Height);
	return true;
}

ACameraActor* UVoxelPlaytestSubsystem::CreateCaptureCamera(const FVector& Location, const FRotator& Rotation)
{
	FActorSpawnParameters Parameters;
	Parameters.ObjectFlags |= RF_Transient;
	ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Location, Rotation, Parameters);
	if (!Camera) { return nullptr; }
	Camera->GetCameraComponent()->SetFieldOfView(110.f);
	return Camera;
}

void UVoxelPlaytestSubsystem::StageEquipment()
{
	const bool bUndress = FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestUndress"));
	const bool bDress = FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestDress"));
	if (!bUndress && !bDress) { return; }
	UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const TOptional<uint64> From = Items->FindContainer(bUndress ? EContainerKindType::Equipment : EContainerKindType::Backpack);
	if (From) { QuickMoveSlots(*Items, *From); }
}

void UVoxelPlaytestSubsystem::QuickMoveSlots(UVoxelItemsSubsystem& Items, uint64 Container)
{
	for (uint32 Slot = 0; Slot < static_cast<uint32>(Items.ContainerSize(Container)); ++Slot)
	{
		if (!Items.StackAt(Container, Slot)) { continue; }
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Asking the server to quick-move slot %u of container %llu"), Slot, Container);
		Items.QuickMove(Container, Slot);
	}
}

void UVoxelPlaytestSubsystem::Walk()
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (APawn* Pawn = Player ? Player->GetPawn() : nullptr)
	{
		Pawn->AddMovementInput(Pawn->GetActorForwardVector());
	}
}

void UVoxelPlaytestSubsystem::Measure()
{
	if (HorizonTour.bActive)
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::Measure, 0.05f, false);
		return;
	}
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->LogWorkStats();
	GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->LogWorkStats();
	GEngine->Exec(GetWorld(), TEXT("StartFPSChart"));
	GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::Finish, MeasureSeconds, false);
}

void UVoxelPlaytestSubsystem::Finish()
{
	if ((LoadingCapture.bEnabled && LoadingCapture.Next < LoadingCaptureCount) || FScreenshotRequest::IsScreenshotRequested())
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::Finish, 0.05f, false);
		return;
	}
	if (FireBeforeScreenshot())
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::Finish, 0.1f, false);
		return;
	}
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->LogWorkStats();
	GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>()->LogWorkStats();
	GEngine->Exec(GetWorld(), TEXT("StopFPSChart"));
	GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
	FScreenshotRequest::RequestScreenshot(ScreenshotPath, ShowsScreens(), false);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Screenshot requested: %s"), *ScreenshotPath);
	const uint64 QuitFrame = GFrameCounter + ProfileFrames;
	const double QuitBy = GetWorld()->GetTimeSeconds() + ScreenshotTimeoutSeconds;
	GetWorld()->GetTimerManager().SetTimer(Timer, [this, QuitFrame, QuitBy]()
	{
		// Unreal writes the screenshot's file before it stops reporting it requested.
		const bool bSaved = !FScreenshotRequest::IsScreenshotRequested();
		if ((!bSaved || GFrameCounter < QuitFrame) && GetWorld()->GetTimeSeconds() < QuitBy) { return; }
		if (!bSaved) { UE_LOG(LogVoxelPlaytest, Warning, TEXT("Screenshot not saved after %.0f s, quitting anyway"), ScreenshotTimeoutSeconds); }
		GetWorld()->GetTimerManager().ClearTimer(Timer);
		FPlatformMisc::RequestExit(false);
	}, 0.05f, true);
}

bool UVoxelPlaytestSubsystem::ShowsScreens() const
{
	return bShowScreens && !FParse::Param(FCommandLine::Get(), TEXT("VoxelPlaytestNoScreens"));
}

bool UVoxelPlaytestSubsystem::FireBeforeScreenshot()
{
	FString StrikeMeters;
	if (!bStruck && StrikeRequested(StrikeMeters))
	{
		// Lightning in front of the camera, caught during the first return stroke (the leader takes at most 0.09 s).
		bStruck = true;
		GEngine->Exec(GetWorld(), *(TEXT("voxel.Weather.Strike ") + StrikeMeters));
		return true;
	}
	FString Effect;
	if (!bEffectPlayed && FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestEffect="), Effect))
	{
		// An effect played once (debris) on the ground in front of the camera, caught in flight.
		bEffectPlayed = true;
		GEngine->Exec(GetWorld(), *(TEXT("voxel.Effects.Play ") + Effect));
		return true;
	}
	return false;
}

void UVoxelPlaytestSubsystem::BeginLoadingCaptures()
{
	if (!LoadingCapture.bEnabled) { return; }
	EndLoadingCaptures();
	LoadingCapture.Next = 0;
	LoadingCapture.Started = FPlatformTime::Seconds();
	LoadingCapture.ProcessedHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &UVoxelPlaytestSubsystem::LoadingScreenshotProcessed);
	GetWorld()->GetTimerManager().SetTimer(LoadingCapture.Timer, this, &UVoxelPlaytestSubsystem::CaptureLoadingFrame, 0.01f, true);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Loading-frame capture timeline started after spawn staging"));
}

void UVoxelPlaytestSubsystem::CaptureLoadingFrame()
{
	if (LoadingCapture.Next >= LoadingCaptureCount) { EndLoadingCaptures(); return; }
	if (LoadingCapture.bPending || FScreenshotRequest::IsScreenshotRequested()) { return; }
	const double Elapsed = FPlatformTime::Seconds() - LoadingCapture.Started;
	const double Target = LoadingCaptureSeconds[LoadingCapture.Next];
	if (Elapsed < Target) { return; }
	const FString Name = FString::Printf(TEXT("%s_load_%04dms.png"), *FPaths::GetBaseFilename(ScreenshotPath), FMath::RoundToInt32(Target * 1000.0));
	const FString Path = FPaths::Combine(FPaths::GetPath(ScreenshotPath), Name);
	LoadingCapture.bPending = true;
	FScreenshotRequest::RequestScreenshot(Path, ShowsScreens(), false, false, FIntRect(), true);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Loading-frame capture requested target=%.2fs actual=%.3fs path=%s"), Target, Elapsed, *Path);
}

void UVoxelPlaytestSubsystem::LoadingScreenshotProcessed()
{
	if (!LoadingCapture.bPending) { return; }
	LoadingCapture.bPending = false;
	++LoadingCapture.Next;
	if (LoadingCapture.Next >= LoadingCaptureCount) { EndLoadingCaptures(); }
}

void UVoxelPlaytestSubsystem::EndLoadingCaptures()
{
	GetWorld()->GetTimerManager().ClearTimer(LoadingCapture.Timer);
	FScreenshotRequest::OnScreenshotRequestProcessed().Remove(LoadingCapture.ProcessedHandle);
	LoadingCapture.ProcessedHandle.Reset();
	LoadingCapture.bPending = false;
}

bool UVoxelPlaytestSubsystem::BeginHorizonTour()
{
	if (!HorizonTour.bEnabled) { return true; }
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->GetViewTarget())
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Horizon tour failed: no original player view target."));
		return false;
	}
	HorizonTour.Camera = CreateCaptureCamera(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!HorizonTour.Camera.IsValid())
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Horizon tour failed: could not create its camera."));
		return false;
	}
	HorizonTour.OriginalViewTarget = Player->GetViewTarget();
	HorizonTour.bActive = true;
	HorizonTour.Stage = 0;
	HorizonTour.Capture = ETourCapture::Waiting;
	HorizonTour.Started = FPlatformTime::Seconds();
	HorizonTour.StageStarted = HorizonTour.Started;
	HorizonTour.ProcessedHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &UVoxelPlaytestSubsystem::HorizonTourScreenshotProcessed);
	GetWorld()->GetTimerManager().SetTimer(HorizonTour.Timer, this, &UVoxelPlaytestSubsystem::TickHorizonTour, 0.05f, true);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour stage 0: normal staged view; action and loading-capture flags skipped."));
	return true;
}

void UVoxelPlaytestSubsystem::TickHorizonTour()
{
	const double Now = FPlatformTime::Seconds();
	const double Elapsed = Now - HorizonTour.StageStarted;
	if (AwaitHorizonTourCapture(Elapsed)) { return; }
	if (Elapsed < HorizonTourStageSeconds) { return; }
	if (HorizonTour.Stage == HorizonTourStages - 1)
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour complete after %.3fs; all five screenshots processed."), Now - HorizonTour.Started);
		EndHorizonTour();
		return;
	}
	++HorizonTour.Stage;
	HorizonTour.StageStarted = Now;
	HorizonTour.Capture = ETourCapture::Waiting;
	if (!ApplyHorizonTourStage())
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Horizon tour failed: camera, original view target, or requested budget change unavailable."));
		EndHorizonTour();
		FPlatformMisc::RequestExit(false);
	}
}

bool UVoxelPlaytestSubsystem::ApplyHorizonTourStage()
{
	if (HorizonTour.Stage == HorizonTourStages - 1)
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour stage 4: restoring original view target."));
		return RestoreHorizonTourView();
	}
	if (HorizonTour.Stage == 2 && !ApplyHorizonTourBudget()) { return false; }
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	ACameraActor* Camera = HorizonTour.Camera.Get();
	if (!Player || !Camera) { return false; }
	const int32 Pose = HorizonTour.Stage - 1;
	Camera->SetActorLocationAndRotation(HorizonTourLocations[Pose], HorizonTourRotations[Pose]);
	Player->SetViewTarget(Camera);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour stage %d: camera meters=%s rotation=%s fov=110; pawn unchanged."), HorizonTour.Stage, *(HorizonTourLocations[Pose] / 100.0).ToString(), *HorizonTourRotations[Pose].ToString());
	return true;
}

bool UVoxelPlaytestSubsystem::ApplyHorizonTourBudget()
{
	int32 Requested = 0;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestHorizonTourCacheMiB="), Requested)) { return true; }
	if (Requested < 32 || Requested > 384)
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Horizon tour cache budget must be 32..384 MiB; requested %d."), Requested);
		return false;
	}
	IConsoleVariable* Budget = IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Horizon.CacheMiB"));
	if (!Budget)
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Horizon tour cannot find voxel.Horizon.CacheMiB."));
		return false;
	}
	const int32 Before = Budget->GetInt();
	const FString Command = FString::Printf(TEXT("voxel.Horizon.CacheMiB %d"), Requested);
	const bool bApplied = GEngine->Exec(GetWorld(), *Command);
	const int32 After = Budget->GetInt();
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour stage 2 cache budget MiB: old=%d requested=%d readback=%d command_ok=%d."), Before, Requested, After, static_cast<int32>(bApplied));
	return bApplied && After == Requested;
}

bool UVoxelPlaytestSubsystem::AwaitHorizonTourCapture(double Elapsed)
{
	if (HorizonTour.Capture == ETourCapture::Pending || FScreenshotRequest::IsScreenshotRequested()) { return true; }
	if (HorizonTour.Capture == ETourCapture::Complete) { return false; }
	if (Elapsed < HorizonTourCaptureSeconds) { return true; }
	const FString Name = FString::Printf(TEXT("%s_tour_%d.png"), *FPaths::GetBaseFilename(ScreenshotPath), HorizonTour.Stage);
	const FString Path = FPaths::Combine(FPaths::GetPath(ScreenshotPath), Name);
	HorizonTour.Capture = ETourCapture::Pending;
	FScreenshotRequest::RequestScreenshot(Path, ShowsScreens(), false, false, FIntRect(), true);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Horizon tour capture %d requested at %.3fs (stage %.3fs): %s"), HorizonTour.Stage, FPlatformTime::Seconds() - HorizonTour.Started, Elapsed, *Path);
	return true;
}

void UVoxelPlaytestSubsystem::HorizonTourScreenshotProcessed()
{
	if (HorizonTour.Capture != ETourCapture::Pending) { return; }
	HorizonTour.Capture = ETourCapture::Complete;
}

bool UVoxelPlaytestSubsystem::RestoreHorizonTourView()
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	AActor* Original = HorizonTour.OriginalViewTarget.Get();
	if (!Player || !Original) { return false; }
	Player->SetViewTarget(Original);
	return true;
}

void UVoxelPlaytestSubsystem::EndHorizonTour()
{
	GetWorld()->GetTimerManager().ClearTimer(HorizonTour.Timer);
	FScreenshotRequest::OnScreenshotRequestProcessed().Remove(HorizonTour.ProcessedHandle);
	HorizonTour.ProcessedHandle.Reset();
	if (HorizonTour.OriginalViewTarget.IsValid()) { RestoreHorizonTourView(); }
	if (HorizonTour.Camera.IsValid()) { HorizonTour.Camera->Destroy(); }
	HorizonTour.Camera.Reset();
	HorizonTour.OriginalViewTarget.Reset();
	HorizonTour.bActive = false;
}

bool UVoxelPlaytestSubsystem::ReadShots(TArray<FShot>& Out)
{
	FString Text;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VoxelPlaytestShots="), Text, false)) { return true; }
	TArray<FString> Specs;
	Text.ParseIntoArray(Specs, TEXT(";"));
	for (const FString& Spec : Specs)
	{
		if (Spec.TrimStartAndEnd().IsEmpty()) { continue; }
		FShot Shot;
		const bool bRead = ReadShot(Spec, Shot);
		if (!bRead || Out.ContainsByPredicate([&Shot](const FShot& Other) { return Other.Name == Shot.Name; }))
		{
			UE_LOG(LogVoxelPlaytest, Error, TEXT("-VoxelPlaytestShots: '%s' is not 'name time camera [chat|chat]' (time hh:mm or clock, camera X,Height,Z,Yaw,Pitch or -), or repeats a name"), *Spec);
			return false;
		}
		Out.Add(MoveTemp(Shot));
	}
	UE_LOG(LogVoxelPlaytest, Log, TEXT("%d shots to take"), Out.Num());
	return true;
}

bool UVoxelPlaytestSubsystem::ReadShot(const FString& Spec, FShot& Shot)
{
	TArray<FString> Words;
	Spec.ParseIntoArrayWS(Words);
	FVector Location;
	FRotator Rotation;
	if (Words.Num() < 3 || !VoxelDevStage::IsSkyTime(Words[1]) || (Words[2] != TEXT("-") && !VoxelDevStage::ParseSpot(Words[2], Location, Rotation))) { return false; }
	Shot.Name = Words[0];
	Shot.Time = Words[1];
	Shot.Camera = Words[2];
	// The rest is its chat lines, | between them.
	Words.RemoveAt(0, 3);
	FString::Join(Words, TEXT(" ")).ParseIntoArray(Shot.Chat, TEXT("|"));
	for (FString& Line : Shot.Chat) { Line.TrimStartAndEndInline(); }
	return true;
}

void UVoxelPlaytestSubsystem::TakeShot()
{
	// The horizon tour puts its own view back when it ends: start once it has.
	if (HorizonTour.bActive)
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::TakeShot, 0.05f, false);
		return;
	}
	if (Shots.Next >= Shots.List.Num())
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Shots done"));
		EndShots();
		// Unreal writes a screenshot's file before it reports the request processed, so the last one is on disk.
		FPlatformMisc::RequestExit(false);
		return;
	}
	const FShot& Shot = Shots.List[Shots.Next];
	VoxelDevStage::HoldSkyAt(Shot.Time);
	if (!LookFrom(Shot.Camera))
	{
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Shot %s: no player or camera to look from"), *Shot.Name);
		EndShots();
		FPlatformMisc::RequestExit(false);
		return;
	}
	// A /tp counts once the server's move has come back: until then the player still stands where they were.
	const bool bMoves = Shot.Chat.ContainsByPredicate([](const FString& Line) { return Line.StartsWith(TEXT("/tp ")); });
	Shots.MovesBefore = bMoves ? TOptional<uint32>(GetWorld()->GetSubsystem<UVoxelLocationSubsystem>()->GetMoves()) : TOptional<uint32>();
	for (const FString& Line : Shot.Chat)
	{
		UE_LOG(LogVoxelPlaytest, Log, TEXT("Shot %s: sending chat: %s"), *Shot.Name, *Line);
		GetWorld()->GetSubsystem<UVoxelChatSubsystem>()->Send(Line);
	}
	Shots.Started = GetWorld()->GetTimeSeconds();
	AwaitShot();
}

void UVoxelPlaytestSubsystem::AwaitShot()
{
	const FShot& Shot = Shots.List[Shots.Next];
	const double Waited = GetWorld()->GetTimeSeconds() - Shots.Started;
	// Chat needs the server's answer first (a game mode, the time).
	const double Least = Shot.Chat.IsEmpty() ? ShotSettleSeconds() : FMath::Max(ShotSettleSeconds(), StepSeconds);
	const bool bLanded = HasShotLanded();
	if (Waited < Least || (!bLanded && Waited < ShotLandSeconds))
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::AwaitShot, 0.05f, false);
		return;
	}
	if (!bLanded)
	{
		// A picture of the old place under this shot's name would mislead: save none.
		UE_LOG(LogVoxelPlaytest, Error, TEXT("Shot %s: no player arrival after %.0f s (the move never came, or no land there: is worldgen --follow running?), skipped"), *Shot.Name, ShotLandSeconds);
		++Shots.Next;
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UVoxelPlaytestSubsystem::TakeShot);
		return;
	}
	CutToShot();
}

bool UVoxelPlaytestSubsystem::HasShotLanded() const
{
	return !Shots.MovesBefore || VoxelDevStage::HasLandedSince(*GetWorld(), *Shots.MovesBefore);
}

bool UVoxelPlaytestSubsystem::LookFrom(const FString& Camera)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) { return false; }
	if (Camera == TEXT("-"))
	{
		Player->SetViewTarget(Player->GetPawn());
		return true;
	}
	// Read when the shots were read, so it parses.
	FVector Location;
	FRotator Rotation;
	VoxelDevStage::ParseSpot(Camera, Location, Rotation);
	if (!VoxelDevStage::ViewFrom(*Player, Shots.Camera, Location, Rotation)) { return false; }
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Shot camera at %s"), *Camera);
	return true;
}

void UVoxelPlaytestSubsystem::CutToShot()
{
	// A camera cut sets exposure straight to what this view needs instead of adapting over seconds; the antialiasing
	// history it clears builds back up before the screenshot.
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (Player && Player->PlayerCameraManager) { Player->PlayerCameraManager->SetGameCameraCutThisFrame(); }
	GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::SaveShot, ShotSharpenSeconds, false);
}

void UVoxelPlaytestSubsystem::SaveShot()
{
	// One screenshot at a time: a loading frame still being saved would take this one's file name.
	if (LoadingCapture.bPending || FScreenshotRequest::IsScreenshotRequested())
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UVoxelPlaytestSubsystem::SaveShot, 0.05f, false);
		return;
	}
	const FShot& Shot = Shots.List[Shots.Next];
	const FString Name = FString::Printf(TEXT("%s_%s.png"), *FPaths::GetBaseFilename(ScreenshotPath), *Shot.Name);
	const FString Path = FPaths::Combine(FPaths::GetPath(ScreenshotPath), Name);
	if (!Shots.ProcessedHandle.IsValid())
	{
		Shots.ProcessedHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &UVoxelPlaytestSubsystem::ShotProcessed);
	}
	Shots.bPending = true;
	FScreenshotRequest::RequestScreenshot(Path, ShowsScreens(), false);
	UE_LOG(LogVoxelPlaytest, Log, TEXT("Shot %s: screenshot requested: %s"), *Shot.Name, *Path);
}

void UVoxelPlaytestSubsystem::ShotProcessed()
{
	if (!Shots.bPending) { return; }
	Shots.bPending = false;
	++Shots.Next;
	// Next frame: the screenshot request is still being finished now.
	GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UVoxelPlaytestSubsystem::TakeShot);
}

void UVoxelPlaytestSubsystem::EndShots()
{
	FScreenshotRequest::OnScreenshotRequestProcessed().Remove(Shots.ProcessedHandle);
	Shots.ProcessedHandle.Reset();
	Shots.bPending = false;
	if (Shots.Camera.IsValid()) { Shots.Camera->Destroy(); }
	Shots.Camera.Reset();
}
