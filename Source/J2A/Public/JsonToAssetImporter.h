#pragma once

#include "CoreMinimal.h"

class UMaterialInstanceConstant;
class UMaterial;
class UMaterialInterface;
class UTexture2D;

class J2A_API FJsonToAssetImporter
{
public:
	/**
	 * True if the JSON is an FModel export of a type J2A can build.
	 */
	static bool CanImportJson(const FString& JsonString);

	/**
	 * Parses an FModel JSON string and updates an existing UObject.
	 */
	static bool UpdateExistingAssetFromJson(UObject* ExistingAsset, const FString& JsonString);

	/**
	 * Parses an FModel JSON string and generates the appropriate UObject.
	 */
	static UObject* ImportJsonToAsset(const FString& JsonString, UObject* InParent, FName InName, EObjectFlags Flags);

	/**
	 * Refreshes every Material Instance using this material or instance as its parent, including
	 * instances still parented to a dummy saved under the folder's name by older J2A versions.
	 * Returns the number of instances updated.
	 */
	static int32 RefreshInstancesOfMaterial(UMaterialInterface* Parent, bool bNotifyIfNone = true);

	/**
	 * Moves an instance from a misplaced dummy parent onto the real parent if it has been
	 * imported, then refreshes the instance. Returns true if it was refreshed.
	 */
	static bool RelinkInstanceParent(UMaterialInstanceConstant* Instance);

	/**
	 * Off by default: instances are imported without static switches and property overrides, which would
	 * make stock UE cook its own shaders that the game can't run. Remembered for the editor session.
	 */
	static bool bImportStaticPermutation;

	/**
	 * What an instance JSON has that bImportStaticPermutation decides on, e.g. "20 static switch(es), TwoSided";
	 * empty if nothing, or if the JSON is not a Material Instance.
	 */
	static FString DescribeStaticPermutation(const FString& JsonString);

private:
	static FString DescribeStaticPermutation(const TSharedPtr<FJsonObject>& Props);

	// The asset object of an FModel export, or null if the text is not one
	static TSharedPtr<FJsonObject> ParseRootObject(const FString& JsonString);

	// The class J2A builds for an FModel "Type", or null if unsupported
	static UClass* ResolveAssetClass(const FString& AssetType);

	// Specific asset importers
	static UObject* ImportDataTable(TSharedPtr<FJsonObject> JsonObject, UObject* InParent, FName InName, EObjectFlags Flags);
	static UObject* ImportMaterialInstance(TSharedPtr<FJsonObject> JsonObject, UObject* InParent, FName InName, EObjectFlags Flags, UMaterialInstanceConstant* ExistingMI = nullptr);
	static UObject* ImportDataAsset(TSharedPtr<FJsonObject> JsonObject, UClass* AssetClass, UObject* InParent, FName InName, EObjectFlags Flags);
	static UObject* ImportMasterMaterial(TSharedPtr<FJsonObject> JsonObject, UObject* InParent, FName InName, EObjectFlags Flags, UMaterial* ExistingMat = nullptr);

	// Helper for generating dummy nodes
	static void PopulateDummyMasterMaterial(UMaterial* NewMat, TSharedPtr<FJsonObject> Props, TSharedPtr<FJsonObject> CachedExpressionData = nullptr);
	
	// Helper to create dummy texture if it doesn't exist
	static UTexture2D* TryCreateDummyTexture(const FString& InObjectPath);
};
