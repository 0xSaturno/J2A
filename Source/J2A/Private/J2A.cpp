#include "J2A.h"
#include "ToolMenus.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserItemPath.h"
#include "AssetToolsModule.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/FileHelper.h"
#include "JsonToAssetImporter.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"

#include "Input/DragAndDrop.h"
#include "Misc/Paths.h"
#include "Dialog/SCustomDialog.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FJ2AModule"

// The material a JSON file would replace in PackagePath, if one exists there
static UMaterialInterface* FindExistingMaterial(const FString& File, const FString& PackagePath)
{
	if (!FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
	{
		return nullptr;
	}
	const FString Name = FPaths::GetBaseFilename(File);
	UObject* Asset = LoadObject<UObject>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *PackagePath, *Name, *Name), nullptr, LOAD_Quiet | LOAD_NoWarn);
	return (Cast<UMaterialInstanceConstant>(Asset) || Cast<UMaterial>(Asset)) ? Cast<UMaterialInterface>(Asset) : nullptr;
}

// One dialog for a whole import. Returns the button pressed, -1 if closed; the last button is Cancel.
// The checkbox sets FJsonToAssetImporter::bImportStaticPermutation unless the import is cancelled
static int32 AskImport(const FString& Message, bool bAskStatic, const TArray<FText>& Buttons)
{
	TSharedRef<bool> bImportStatic = MakeShared<bool>(FJsonToAssetImporter::bImportStaticPermutation);
	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(FText::FromString(Message)).WrapTextAt(640.f)
		];
	if (bAskStatic)
	{
		Content->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
		[
			SNew(SCheckBox)
			.IsChecked(*bImportStatic ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged_Lambda([bImportStatic](ECheckBoxState State) { *bImportStatic = State == ECheckBoxState::Checked; })
			.ToolTipText(LOCTEXT("ImportStatic_Tip", "Advanced. Stock UE then cooks its own shaders for these instances, which the game can't run: they show as worldgrid in game."))
			[
				SNew(STextBlock).Text(LOCTEXT("ImportStatic_Label", "Import static switches and property overrides anyway (advanced)"))
			]
		];
	}

	TArray<SCustomDialog::FButton> DialogButtons;
	for (const FText& Button : Buttons)
	{
		DialogButtons.Add(SCustomDialog::FButton(Button));
	}
	TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
		.Title(LOCTEXT("ImportDialog_Title", "J2A: Import FModel JSON"))
		.UseScrollBox(true)
		.Content()[Content]
		.Buttons(DialogButtons);
	const int32 Choice = Dialog->ShowModal();

	if (bAskStatic && Choice >= 0 && Choice < Buttons.Num() - 1)
	{
		FJsonToAssetImporter::bImportStaticPermutation = *bImportStatic;
	}
	return Choice;
}

static const TCHAR* StaticWarning = TEXT("J2A imports them without those, so stock UE doesn't cook shaders the game can't run (worldgrid in game). Their parameters still apply, but they may look different from the game.");

static bool IsJsonFile(const FString& File)
{
	return FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase);
}

static void ImportJsonFiles(const TArray<FString>& Files, const FString& PackagePath)
{
	TArray<FString> NewFiles;
	TMap<FString, UMaterialInterface*> Updates;
	FString UpdateList;
	FString StaticList;
	for (const FString& File : Files)
	{
		FString FileContent;
		if (IsJsonFile(File) && FFileHelper::LoadFileToString(FileContent, *File))
		{
			const FString Static = FJsonToAssetImporter::DescribeStaticPermutation(FileContent);
			if (!Static.IsEmpty())
			{
				StaticList += FString::Printf(TEXT("\n  %s: %s"), *FPaths::GetBaseFilename(File), *Static);
			}
		}

		if (UMaterialInterface* Existing = FindExistingMaterial(File, PackagePath))
		{
			Updates.Add(File, Existing);
			UpdateList += TEXT("\n  ") + Existing->GetName();
		}
		else
		{
			NewFiles.Add(File);
		}
	}

	if (Updates.Num() > 0 || !StaticList.IsEmpty())
	{
		FString Message;
		if (Updates.Num() > 0)
		{
			Message += FString::Printf(TEXT("These %d asset(s) already exist in %s:%s\n\nUpdating them replaces your edits with every value the JSON lists, parameter colors included."),
				Updates.Num(), *PackagePath, *UpdateList);
		}
		if (!StaticList.IsEmpty())
		{
			Message += FString::Printf(TEXT("%sThese instances have static switches or property overrides:%s\n\n%s"),
				Message.IsEmpty() ? TEXT("") : TEXT("\n\n"), *StaticList, StaticWarning);
		}

		const TArray<FText> Buttons = Updates.Num() > 0
			? TArray<FText>{ LOCTEXT("UpdateAndImport", "Update existing and import"), LOCTEXT("SkipExisting", "Skip existing"), LOCTEXT("Cancel", "Cancel") }
			: TArray<FText>{ LOCTEXT("Import", "Import"), LOCTEXT("Cancel", "Cancel") };
		const int32 Choice = AskImport(Message, !StaticList.IsEmpty(), Buttons);
		if (Choice < 0 || Choice == Buttons.Num() - 1)
		{
			return;
		}

		if (Updates.Num() > 0 && Choice == 0)
		{
			for (const TPair<FString, UMaterialInterface*>& Update : Updates)
			{
				FString FileContent;
				// Update in place: Unreal's replace deletes the asset first, which fails while meshes or instances use it
				if (FFileHelper::LoadFileToString(FileContent, *Update.Key) && FJsonToAssetImporter::UpdateExistingAssetFromJson(Update.Value, FileContent))
				{
					Update.Value->MarkPackageDirty();
				}
			}
		}
	}

	if (NewFiles.Num() > 0)
	{
		// Unreal's own import picks UJ2AFactory and reports failures
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssets(NewFiles, PackagePath);
	}
}

void FJ2AModule::StartupModule()
{
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FJ2AModule::RegisterMenus));

	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	ContentBrowserModule.GetAssetViewDragAndDropExtenders().Add(FAssetViewDragAndDropExtender(
		FAssetViewDragAndDropExtender::FOnDropDelegate::CreateRaw(this, &FJ2AModule::OnAssetViewDrop)));
}

void FJ2AModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	if (FContentBrowserModule* ContentBrowserModule = FModuleManager::GetModulePtr<FContentBrowserModule>("ContentBrowser"))
	{
		ContentBrowserModule->GetAssetViewDragAndDropExtenders().RemoveAll([this](const FAssetViewDragAndDropExtender& Extender)
		{
			return Extender.OnDropDelegate.IsBoundToObject(this);
		});
	}
}

bool FJ2AModule::OnAssetViewDrop(const FAssetViewDragAndDropExtender::FPayload& Payload)
{
	if (!Payload.DragDropOp.IsValid() || !Payload.DragDropOp->IsOfType<FExternalDragOperation>() || Payload.PackagePaths.Num() != 1)
	{
		return false;
	}
	TSharedPtr<FExternalDragOperation> Op = StaticCastSharedPtr<FExternalDragOperation>(Payload.DragDropOp);
	if (!Op->HasFiles())
	{
		return false;
	}

	// The asset view may hand over a virtual path such as /All/Game/...
	const FContentBrowserItemPath ItemPath(Payload.PackagePaths[0], EContentBrowserPathType::Virtual);
	const FString PackagePath = ItemPath.HasInternalPath() ? ItemPath.GetInternalPathString() : Payload.PackagePaths[0].ToString();

	// Every JSON drop goes through J2A, so one dialog covers the whole drop; drops without JSON stay Unreal's
	if (!Op->GetFiles().ContainsByPredicate(IsJsonFile))
	{
		return false;
	}
	ImportJsonFiles(Op->GetFiles(), PackagePath);
	return true;
}

void FJ2AModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AddNewContextMenu");
	if (Menu)
	{
		FToolMenuSection& Section = Menu->AddSection("J2AActions", LOCTEXT("J2ASection", "JSON 2 Asset"));
		Section.AddMenuEntry(
			"ImportFModelJson",
			LOCTEXT("ImportFModelJson_Label", "Import FModel JSON..."),
			LOCTEXT("ImportFModelJson_Tooltip", "Select an FModel JSON file to import into this folder."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnImportJsonClicked))
		);
	}

	UToolMenu* MatMenu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu.Material");
	if (MatMenu)
	{
		FToolMenuSection& Section = MatMenu->AddSection("J2AActions", LOCTEXT("J2ASection", "JSON 2 Asset"));
		Section.AddMenuEntry(
			"UpdateFromFModelJson",
			LOCTEXT("UpdateFromFModelJson_Label", "Update from JSON..."),
			LOCTEXT("UpdateFromFModelJson_Tooltip", "Update this asset using data from an FModel JSON."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnUpdateAssetClicked))
		);
		Section.AddMenuEntry(
			"RefreshMaterialInstances",
			LOCTEXT("RefreshMaterialInstances_Label", "Refresh Instances"),
			LOCTEXT("RefreshMaterialInstances_Tooltip", "Update every instance of this material, relinking any stuck on a misplaced dummy parent."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnRefreshInstancesClicked))
		);
	}

	UToolMenu* MIMenu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu.MaterialInstanceConstant");
	if (MIMenu)
	{
		FToolMenuSection& Section = MIMenu->AddSection("J2AActions", LOCTEXT("J2ASection", "JSON 2 Asset"));
		Section.AddMenuEntry(
			"UpdateFromFModelJson",
			LOCTEXT("UpdateFromFModelJson_Label", "Update from JSON..."),
			LOCTEXT("UpdateFromFModelJson_Tooltip", "Update this asset using data from an FModel JSON."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnUpdateAssetClicked))
		);
		Section.AddMenuEntry(
			"ReloadMaterialInstance",
			LOCTEXT("ReloadMaterialInstance_Label", "Reload Material"),
			LOCTEXT("ReloadMaterialInstance_Tooltip", "Relink this instance to its real parent material, if imported, and refresh its parameters."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnReloadInstanceClicked))
		);
		Section.AddMenuEntry(
			"RefreshMaterialInstances",
			LOCTEXT("RefreshMaterialInstances_Label", "Refresh Instances"),
			LOCTEXT("RefreshChildInstances_Tooltip", "Update every instance using this instance as its parent, relinking any stuck on a misplaced dummy parent."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FJ2AModule::OnRefreshInstancesClicked))
		);
	}
}

void FJ2AModule::OnImportJsonClicked()
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (DesktopPlatform)
	{
		TArray<FString> OutFilenames;
		const void* ParentWindowWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

		bool bOpened = DesktopPlatform->OpenFileDialog(
			ParentWindowWindowHandle,
			TEXT("Select FModel JSON File"),
			TEXT(""),
			TEXT(""),
			TEXT("JSON Files (*.json)|*.json"),
			EFileDialogFlags::Multiple,
			OutFilenames
		);

		if (bOpened && OutFilenames.Num() > 0)
		{
			FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
			const FContentBrowserItemPath CurrentPath = ContentBrowserModule.Get().GetCurrentPath();
			ImportJsonFiles(OutFilenames, CurrentPath.HasInternalPath() ? CurrentPath.GetInternalPathString() : FString(TEXT("/Game")));
		}
	}
}

void FJ2AModule::OnUpdateAssetClicked()
{
	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FAssetData> SelectedAssets;
	ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);

	if (SelectedAssets.Num() == 0) return;

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (DesktopPlatform)
	{
		TArray<FString> OutFilenames;
		const void* ParentWindowWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

		bool bOpened = DesktopPlatform->OpenFileDialog(
			ParentWindowWindowHandle,
			TEXT("Select FModel JSON File"),
			TEXT(""),
			TEXT(""),
			TEXT("JSON Files (*.json)|*.json"),
			EFileDialogFlags::None,
			OutFilenames
		);

		if (bOpened && OutFilenames.Num() > 0)
		{
			FString FileContent;
			if (FFileHelper::LoadFileToString(FileContent, *OutFilenames[0]))
			{
				const FString Static = FJsonToAssetImporter::DescribeStaticPermutation(FileContent);
				if (!Static.IsEmpty() && AskImport(FString::Printf(TEXT("%s has %s.\n\n%s"), *FPaths::GetBaseFilename(OutFilenames[0]), *Static, StaticWarning),
					true, { LOCTEXT("Update", "Update"), LOCTEXT("Cancel", "Cancel") }) != 0)
				{
					return;
				}

				for (const FAssetData& AssetData : SelectedAssets)
				{
					UObject* Asset = AssetData.GetAsset();
					if (Asset)
					{
						if (FJsonToAssetImporter::UpdateExistingAssetFromJson(Asset, FileContent))
						{
							Asset->MarkPackageDirty();
						}
					}
				}
			}
		}
	}
}

void FJ2AModule::OnRefreshInstancesClicked()
{
	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FAssetData> SelectedAssets;
	ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);

	for (const FAssetData& AssetData : SelectedAssets)
	{
		FJsonToAssetImporter::RefreshInstancesOfMaterial(Cast<UMaterialInterface>(AssetData.GetAsset()));
	}
}

void FJ2AModule::OnReloadInstanceClicked()
{
	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FAssetData> SelectedAssets;
	ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);

	for (const FAssetData& AssetData : SelectedAssets)
	{
		FJsonToAssetImporter::RelinkInstanceParent(Cast<UMaterialInstanceConstant>(AssetData.GetAsset()));
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FJ2AModule, J2A)
