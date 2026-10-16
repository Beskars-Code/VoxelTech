#pragma once

// Conversions between the Rust bridge (crates/bridge) and Unreal: text and positions.

#include "CoreMinimal.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"
#include "voxeltech_bridge.h"

/** Holds UTF-8 copies alive while the Rust side reads them. Each copy lives in its own allocation, so adding more never moves earlier ones. */
struct FVoxelBridgeStrings
{
	TArray<TUniquePtr<FTCHARToUTF8>> Storage;

	VtText Add(const FString& Text)
	{
		const FTCHARToUTF8& Utf8 = *Storage.Add_GetRef(MakeUnique<FTCHARToUTF8>(*Text));
		return VtText{Utf8.Get(), static_cast<size_t>(Utf8.Length())};
	}
};

/** The server's definition files and block palette as the bridge reads them, valid while this lives. */
struct FVoxelBridgeDefinitions
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> Files;
	TArray<VtPaletteEntry> Palette;

	FVoxelBridgeDefinitions(const TArray<FDefinitionFileType>& InFiles, const TArray<FBlockPaletteType>& InPalette)
	{
		for (const FDefinitionFileType& File : InFiles)
		{
			Files.Add(VtDefinitionFile{Strings.Add(File.Path), Strings.Add(File.Text)});
		}
		for (const FBlockPaletteType& Entry : InPalette)
		{
			Palette.Add(VtPaletteEntry{Entry.Number, Strings.Add(Entry.Variant)});
		}
	}
};

/** The Rust side uses x east, y up, z south in blocks; Unreal uses X, Y, Z up in centimeters. */
template <typename T>
FVector ToUnreal(const T* Xyz, double Scale)
{
	return FVector(Xyz[0], Xyz[2], Xyz[1]) * Scale;
}

/** Text the Rust side owns, copied into an FString. */
inline FString ToFString(const VtText& Text)
{
	return FString(FUTF8ToTCHAR(Text.data, Text.length));
}
