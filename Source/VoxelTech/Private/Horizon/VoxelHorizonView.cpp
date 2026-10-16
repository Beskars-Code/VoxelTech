#include "Horizon/VoxelHorizonView.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "SceneView.h"
#include "UnrealClient.h"

namespace
{
	bool Projection(const APlayerController& Player, FSceneViewProjectionData& Data)
	{
		const ULocalPlayer* Local = Player.GetLocalPlayer();
		if (!Local) { return false; }
		if (!Local->ViewportClient) { return false; }
		FViewport* Viewport = Local->ViewportClient->Viewport;
		if (!Viewport) { return false; }
		return Local->GetProjectionData(Viewport, Data);
	}
}

void FVoxelHorizonView::Update(const APlayerController& Player, const FVector& Camera)
{
	Position = Camera / 100.0;
	FSceneViewProjectionData Data;
	bProjected = Projection(Player, Data);
	if (!bProjected) { return; }
	Position = Data.ViewOrigin / 100.0;
	PixelScale = Data.GetConstrainedViewRect().Width() * 0.5 * FMath::Abs(Data.ProjectionMatrix.M[0][0]);
	GetViewFrustumBounds(Frustum, Data.ComputeViewProjectionMatrix(), true, false);
}

double FVoxelHorizonView::Distance(const FBox& Bounds) const
{
	return FMath::Sqrt(Bounds.ComputeSquaredDistanceToPoint(Position));
}

double FVoxelHorizonView::Pixels(double Step, const FBox& Bounds) const
{
	return Step * PixelScale / FMath::Max(Distance(Bounds), 1.0);
}

bool FVoxelHorizonView::Sees(const FBox& Bounds) const
{
	return !bProjected || Frustum.IntersectBox(Bounds.GetCenter() * 100.0, Bounds.GetExtent() * 100.0);
}
