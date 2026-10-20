#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelPlaytestSubsystem.generated.h"

class AActor;
class ACameraActor;
class APlayerController;
class AVoxelCharacter;
class UVoxelBuildingComponent;
class UVoxelItemsSubsystem;

/**
 * Development check, off unless -VoxelPlaytest=<file.png> is on the command line. Once the
 * terrain is ready and has settled, it records frame timing for a few seconds (FPS chart, written to the log),
 * profiles one GPU frame into the log, saves what the player sees, then quits. Lets an agent
 * check the running game through Unreal itself instead of capturing the desktop.
 *
 * Options: -VoxelPlaytestView=behind|front (camera), -VoxelPlaytestInventory (opens the
 * inventory; the screenshot then includes screens), -VoxelPlaytestUndress or
 * -VoxelPlaytestDress (asks the server to take every worn item off, or wear every
 * wearable in the backpack), -VoxelPlaytestWalk (keeps walking forward), -VoxelPlaytestSettle=N
 * (seconds to wait after landing before measuring, 8 by default), -VoxelPlaytestLoadingFrames
 * (screenshots at 0.25, 1, 2, 3 and 5 seconds after spawn),
 * -VoxelPlaytestOverviewHeight=N (meters above the world center, looking straight down),
 * -VoxelPlaytestChat="/gamemode creative|/fly" (sends chat lines), then after the server
 * answers: -VoxelPlaytestTake=<item> (creative: a stack into the hotbar slot in hand),
 * -VoxelPlaytestLook=<pitch> (degrees, negative looks down), -VoxelPlaytestScreen=inventory|creative|chat,
 * -VoxelPlaytestRecipe=<item id> (opens the inventory showing that item's recipes in its right panel),
 * -VoxelPlaytestUse=place|break (presses that button; -VoxelPlaytestHold=N holds it N seconds).
 * -VoxelPlaytestFly (takes off and rises briefly). Chat, building and flying runs capture the HUD too.
 * -VoxelPlaytestStrike strikes lightning 300 m in front of the camera just before the screenshot (=<meters> for another distance).
 * -VoxelPlaytestEffect=<id> plays an effect once (voxeltech:block_debris) on the ground 8 blocks in front of the camera just before it.
 * The sky stays at noon on this machine: -VoxelPlaytestTime=hh:mm holds another hour, -VoxelPlaytestTime=clock follows the world's clock (/time).
 * -VoxelPlaytestHorizonTour visits the staged view, 3 km and 100 km overhead, 5 km away at 1 km altitude, then
 * restores the staged view. Saves _tour_0..4.png, measures after at least 25 seconds, and skips
 * equipment, inventory, chat, building, walking, flying and loading-capture options.
 * -VoxelPlaytestHorizonTourCacheMiB=N optionally changes the live horizon cache budget (32..1024)
 * at tour stage 2, logs the old and new values, and leaves it active through final measurement.
 * -VoxelPlaytestShots="name time camera [chat|chat];..." saves several views in one run, so a look check pays the
 * game's start once: after the settle, each shot holds the sky at its time (hh:mm or clock), looks from its camera
 * (X,Height,Z,Yaw,Pitch as -VoxelPlaytestCamera, or - for the player's view), sends its chat lines, waits
 * -VoxelPlaytestShotSettle=N seconds (and, when its chat moved the player, until they have landed) and saves
 * <screenshot>_<name>.png. Shots record no frame timing; use a single capture for that.
 */
UCLASS()
class VOXELTECH_API UVoxelPlaytestSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Whether this run is a playtest (-VoxelPlaytest=<png>): it plays on its own, with no start menu or saved settings. */
	static bool IsPlaytestRun();

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void WaitForTerrain();
	/**
	 * A playtest starts at spawn, so its numbers compare between runs: asks the server once to move the
	 * player there (they are an operator), and says whether they stand there. -VoxelPlaytestResume keeps
	 * the saved location instead.
	 */
	bool ReachStart(const AVoxelCharacter& Character);
	bool IsReadyToStage();
	/** Ends the playtest, saying why, once the player has not arrived in time. */
	void GiveUpAfterTimeout();
	/** Warm-up before measuring: -VoxelPlaytestSettle, longer when a reply or the horizon tour needs it. */
	float SettleSeconds() const;
	void Measure();
	void Finish();
	/** Fires what a capture catches in flight (-VoxelPlaytestStrike, -VoxelPlaytestEffect), once each; true when it fired one. */
	bool FireBeforeScreenshot();
	/** Applies the options once the player stands at spawn. */
	void Stage();
	void StageView(APlayerController& Player, AVoxelCharacter& Character);
	void StageNamedView(AVoxelCharacter& Character);
	bool StageOverview(APlayerController& Player);
	/** -VoxelPlaytestCamera=X,Height,Z,Yaw,Pitch (blocks and degrees): looks from a fixed spot, to capture one place. */
	bool StageFixedCamera(APlayerController& Player);
	ACameraActor* CreateCaptureCamera(const FVector& Location, const FRotator& Rotation);
	void StageEquipment();
	void QuickMoveSlots(UVoxelItemsSubsystem& Items, uint64 Container);
	void Walk();
	/** -VoxelPlaytestChat, then (after the server answers) -VoxelPlaytestTake, -Look, -Screen, -Recipe and -Use. */
	void StageChat();
	void StageBuilding();
	/** -VoxelPlaytestTake, then -VoxelPlaytestLook. */
	void StageTakeAndLook(APlayerController& Player, UVoxelBuildingComponent& Building);
	/** -VoxelPlaytestScreen opens the inventory or the chat; -VoxelPlaytestRecipe opens the inventory on an item's recipes. */
	void StageScreen(APlayerController& Player, UVoxelBuildingComponent& Building);
	void StageFly(AVoxelCharacter& Character);
	void StageUse(UVoxelBuildingComponent& Building);
	void BeginLoadingCaptures();
	void CaptureLoadingFrame();
	void LoadingScreenshotProcessed();
	void EndLoadingCaptures();
	bool BeginHorizonTour();
	void TickHorizonTour();
	bool ApplyHorizonTourStage();
	bool ApplyHorizonTourBudget();
	bool AwaitHorizonTourCapture(double Elapsed);
	void HorizonTourScreenshotProcessed();
	bool RestoreHorizonTourView();
	void EndHorizonTour();
	/** -VoxelPlaytestShots: sets up the next shot's view, then AwaitShot, CutToShot and SaveShot take it; quits after the last. */
	void TakeShot();
	bool LookFrom(const FString& Camera);
	/** Waits out the shot's settle, and after its chat moved the player (/tp), until they have landed. */
	void AwaitShot();
	/** The player stands where the shot's /tp put them: its move has come back and they have arrived. True without a /tp. */
	bool HasShotLanded() const;
	void CutToShot();
	void SaveShot();
	void ShotProcessed();
	void EndShots();
	enum class ETourCapture : uint8 { Waiting, Pending, Complete };
	struct FHorizonTour
	{
		bool bEnabled = false;
		bool bActive = false;
		int32 Stage = 0;
		double Started = 0;
		double StageStarted = 0;
		ETourCapture Capture = ETourCapture::Waiting;
		TWeakObjectPtr<AActor> OriginalViewTarget;
		TWeakObjectPtr<ACameraActor> Camera;
		FTimerHandle Timer;
		FDelegateHandle ProcessedHandle;
	};
	/** Loading-frame captures serialize through screenshot completion. */
	struct FLoadingCapture
	{
		bool bEnabled = false;
		bool bPending = false;
		int32 Next = 0;
		double Started = 0;
		FTimerHandle Timer;
		FDelegateHandle ProcessedHandle;
	};

	struct FShot
	{
		FString Name;
		/** hh:mm, or clock to follow the world's clock. */
		FString Time;
		/** X,Height,Z,Yaw,Pitch, or - for the player's view. */
		FString Camera;
		TArray<FString> Chat;
	};
	/** Shots save one at a time, through screenshot completion. */
	struct FShots
	{
		TArray<FShot> List;
		int32 Next = 0;
		/** World time the current shot's view was set up. */
		double Started = 0;
		/** The player's move count before the current shot's /tp; unset when it sends none. */
		TOptional<uint32> MovesBefore;
		bool bPending = false;
		TWeakObjectPtr<ACameraActor> Camera;
		FDelegateHandle ProcessedHandle;
	};
	/** -VoxelPlaytestShots into Out (none when not given); false when one cannot be read (the log says which). */
	static bool ReadShots(TArray<FShot>& Out);
	static bool ReadShot(const FString& Spec, FShot& Shot);

	FString ScreenshotPath;
	bool bAskedForSpawn = false;
	bool bShowScreens = false;
	/** Whether screenshots include the HUD and screens: -VoxelPlaytestNoScreens leaves them out, to compare looks. */
	bool ShowsScreens() const;
	/** -VoxelPlaytestStrike: lightning already struck for the screenshot. */
	bool bStruck = false;
	/** -VoxelPlaytestEffect: the effect already played for the screenshot. */
	bool bEffectPlayed = false;
	FTimerHandle Timer;
	FTimerHandle WalkTimer;
	FTimerHandle BuildTimer;
	FLoadingCapture LoadingCapture;
	FHorizonTour HorizonTour;
	FShots Shots;
};
