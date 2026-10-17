#include "Dev/Control/VoxelDevActions.h"

#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/** Gives up when no frame has saved it by then (the game draws no frames). */
	constexpr double SaveSeconds = 10.0;

	/** Saves what the camera sees to Saved/Screenshots/Live/<name>.png, with the HUD and screens unless noui. */
	class FScreenshotAction final : public IVoxelDevAction
	{
	public:
		FScreenshotAction(FString InPath, bool bInShowUi) : Path(MoveTemp(InPath)), bShowUi(bInShowUi) {}

		virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override
		{
			Waited += DeltaSeconds;
			if (Waited > SaveSeconds) { return FVoxelDevOutcome::Fail(TEXT("not saved: no frame drawn")); }
			// Another screenshot (a playtest's) is being saved: one at a time, or this one would take its name.
			if (FScreenshotRequest::IsScreenshotRequested()) { return {}; }
			if (!bRequested)
			{
				IFileManager::Get().Delete(*Path);
				FScreenshotRequest::RequestScreenshot(Path, bShowUi, false);
				bRequested = true;
				return {};
			}
			// Unreal writes the file before it clears the request.
			if (!IFileManager::Get().FileExists(*Path)) { return FVoxelDevOutcome::Fail(TEXT("not saved")); }
			return FVoxelDevOutcome::Ok(FPaths::ConvertRelativePathToFull(Path));
		}

	private:
		FString Path;
		bool bShowUi = true;
		bool bRequested = false;
		float Waited = 0.f;
	};
}

void AddScreenshotActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("screenshot"), TEXT("<name> [noui] (Saved/Screenshots/Live/<name>.png; wait about 3 s after a move or camera change first)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			FString Name, Option;
			if (!Arguments.Split(TEXT(" "), &Name, &Option)) { Name = Arguments; }
			Option.TrimStartAndEndInline();
			if (Name.IsEmpty() || (!Option.IsEmpty() && Option != TEXT("noui"))) { return nullptr; }
			if (FPaths::GetCleanFilename(Name) != Name || Name.Contains(TEXT(".")))
			{
				Error = TEXT("a name, not a path or a file name");
				return nullptr;
			}
			const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots/Live"), Name + TEXT(".png"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
			return MakeUnique<FScreenshotAction>(Path, Option.IsEmpty());
		});
}
