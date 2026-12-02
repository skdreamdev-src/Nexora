// Nexora - shared services module.

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NexoraLog.h"

DEFINE_LOG_CATEGORY(LogNexora);
DEFINE_LOG_CATEGORY(LogNexoraTracking);

void NexoraReportSmoke(const FString& Line)
{
	UE_LOG(LogNexora, Display, TEXT("%s"), *Line);
	GLog->Flush();
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("SmokeResults.txt");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	FFileHelper::SaveStringToFile(Line + LINE_TERMINATOR, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(), FILEWRITE_Append);
}

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, NexoraCore, "Nexora");
