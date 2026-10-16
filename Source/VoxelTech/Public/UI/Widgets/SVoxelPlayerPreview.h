#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class UTexture2D;
class UVoxelItemsSubsystem;
class UWorld;

/**
 * The local player as a picture, wearing what they wear: drawn from their
 * voxels like an item icon, again when their clothes change. Dragging it with
 * the mouse turns them around.
 */
class VOXELTECH_API SVoxelPlayerPreview : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelPlayerPreview) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SVoxelPlayerPreview() override;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
	void Draw();

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	TStrongObjectPtr<UTexture2D> Picture;
	FSlateBrush Brush;
	float Yaw = 0.f;
	bool bStale = true;
	bool bDragging = false;
	FDelegateHandle ChangedHandle;
};
