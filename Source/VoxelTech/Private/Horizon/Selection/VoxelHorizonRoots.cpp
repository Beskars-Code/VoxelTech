#include "Horizon/VoxelHorizonSubsystem.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	constexpr int32 MaxSourceLevel = 13;
	int32 RootCoordinate(double Value, double Span) { return FMath::FloorToInt(Value / Span); }
	TOptional<int32> FindRootLevel(const TArray<FIntVector>& Roots, const FIntVector& Key)
	{
		for (const auto& Root : Roots)
		{
			if (Key.Z > Root.Z) { continue; }
			const int32 Scale = 1 << (Root.Z - Key.Z);
			const FIntVector Ancestor(FMath::FloorToInt(double(Key.X) / Scale), FMath::FloorToInt(double(Key.Y) / Scale), Root.Z);
			if (Ancestor == Root) { return Root.Z; }
		}
		return {};
	}
}

TArray<FIntVector> UVoxelHorizonSubsystem::ChooseRoots(const FVector2D& Camera, double Radius) const
{
	int32 Level = 0;
	while (Level < MaxSourceLevel && 15.0 * (1 << Level) < Radius / 8.0) { ++Level; }
	auto Keys = RootsAtLevel(Camera, Radius, Level);
	while (Level < MaxSourceLevel && !RootsFit(Keys)) { Keys = RootsAtLevel(Camera, Radius, ++Level); }
	return Keys;
}

TArray<FIntVector> UVoxelHorizonSubsystem::RootsAtLevel(const FVector2D& Camera, double Radius, int32 Level) const
{
	const double Span = 15.0 * (1 << Level), Border = Core->HalfSize();
	const FIntPoint First(RootCoordinate(FMath::Max(Camera.X - Radius, -Border), Span),
		RootCoordinate(FMath::Max(Camera.Y - Radius, -Border), Span));
	const FIntPoint Last(RootCoordinate(FMath::Min(Camera.X + Radius, Border) - 0.000001, Span),
		RootCoordinate(FMath::Min(Camera.Y + Radius, Border) - 0.000001, Span));
	TArray<FIntVector> Result;
	for (int32 Z = First.Y; Z <= Last.Y; ++Z)
	{
		for (int32 X = First.X; X <= Last.X; ++X)
		{
			const FIntVector Key(X, Z, Level);
			if (Distance(Key, Camera) <= Radius) { Result.Add(Key); }
		}
	}
	return Result;
}

void UVoxelHorizonSubsystem::StageRoots(const FVector2D& Camera)
{
	UpdateAdmissionBudget();
	const double Radius = RequestedRange();
	TArray<FIntVector> Next = ChooseRoots(Camera, Radius);
	if (!ValidateRoots(Next)) { return; }
	if (Roots.IsEmpty()) { Roots = MoveTemp(Next); CoveredRange = Radius; return; }
	if (Next == Roots) { PendingRoots.Reset(); RootTransitionPins.Reset(); CoveredRange = Radius; return; }
	CaptureRootPins();
	PendingRoots = MoveTemp(Next);
	PendingRange = Radius;
	if (!PendingRootsReady()) { return; }
	Roots = MoveTemp(PendingRoots);
	RootTransitionPins.Reset();
	CoveredRange = PendingRange;
	bVisibilityDirty = true;
}

bool UVoxelHorizonSubsystem::ValidateRoots(const TArray<FIntVector>& Keys)
{
	if (RootsFit(Keys)) { bReportedRootLimit = false; return true; }
	if (!bReportedRootLimit) { UE_LOG(LogVoxelTerrain, Warning, TEXT("Horizon target and active ceiling cannot fit coarse roots, retained fallback and minimum workspace; retaining the covered range.")); }
	bReportedRootLimit = true;
	return false;
}

void UVoxelHorizonSubsystem::CaptureRootPins()
{
	RootTransitionPins = MinimumRootFallback();
	ConstrainTransitionCut();
}

TSet<FIntVector> UVoxelHorizonSubsystem::MinimumRootFallback() const
{
	TSet<FIntVector> Pins;
	for (const auto& Root : Roots)
	{
		if (HasUploaded(Root)) { Pins.Add(Root); continue; }
		Resolve(Root, Pins);
	}
	return Pins;
}

void UVoxelHorizonSubsystem::ConstrainTransitionCut()
{
	DesiredSplits.Reset();
	for (auto Key : RootTransitionPins)
	{
		const int32 Last = ContainingRootLevel(Key);
		while (Key.Z < Last) { Key = Parent(Key); DesiredSplits.Add(Key); }
	}
}

int64 UVoxelHorizonSubsystem::FallbackBytes(const TArray<FIntVector>& Replacement) const
{
	int64 Bytes = 0;
	for (const auto& Key : MinimumRootFallback())
	{
		if (Replacement.Contains(Key)) { continue; }
		const FReady& Ready = Nodes.FindChecked(Key).Ready.GetValue();
		Bytes += Ready.Bytes;
		if (Ready.Volume.IsValid()) { Bytes += Ready.Volume->Bytes(); }
	}
	return Bytes;
}

bool UVoxelHorizonSubsystem::RootsFit(const TArray<FIntVector>& Keys) const
{
	const auto* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Horizon.CacheMiB"));
	const int64 Target = int64(FMath::Clamp(Setting->GetInt(), 32, 1024)) * 1024 * 1024;
	const uint64 Work = WorkBytes(225, 225, 0);
	if (Work > static_cast<uint64>(Target)) { return false; }
	int64 Bytes = static_cast<int64>(Work);
	for (const auto& Key : Keys) { Bytes += EstimateBytes(Key); }
	return Bytes <= Target && Bytes + FallbackBytes(Keys) <= AdmissionBudget();
}

int64 UVoxelHorizonSubsystem::DesiredRootBytes() const
{
	int64 Bytes = 0;
	for (const auto& Root : Roots) { Bytes += EstimateBytes(Root); }
	for (const auto& Root : PendingRoots) { if (!Roots.Contains(Root)) { Bytes += EstimateBytes(Root); } }
	return Bytes;
}

int64 UVoxelHorizonSubsystem::AdmissionBudget() const { return AdmissionCeiling; }

void UVoxelHorizonSubsystem::UpdateAdmissionBudget()
{
	const auto* Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Horizon.CacheMiB"));
	const int64 Target = int64(FMath::Clamp(Setting->GetInt(), 32, 1024)) * 1024 * 1024;
	if (AdmissionCeiling < Target) { AdmissionCeiling = Target; }
	if (Core->ChargedBytes() > Target) { return; }
	if (!PendingRoots.IsEmpty()) { return; }
	AdmissionCeiling = Target;
}

bool UVoxelHorizonSubsystem::PendingRootsReady() const
{
	if (PendingRoots.IsEmpty()) { return false; }
	for (const auto& Root : PendingRoots) { if (!HasUploaded(Root)) { return false; } }
	return true;
}

bool UVoxelHorizonSubsystem::IsRenderingRoot(const FIntVector& Key) const
{
	return Roots.Contains(Key) || PendingRoots.Contains(Key);
}

int32 UVoxelHorizonSubsystem::ContainingRootLevel(const FIntVector& Key) const
{
	const auto Active = FindRootLevel(Roots, Key);
	if (Active.IsSet()) { return *Active; }
	const auto Pending = FindRootLevel(PendingRoots, Key);
	if (Pending.IsSet()) { return *Pending; }
	return Key.Z;
}
