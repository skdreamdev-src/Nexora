// Copyright Nexora project.
#include "Activities/NexoraActivity.h"

#include "Kismet/GameplayStatics.h"
#include "NexoraLog.h"

TArray<FNexoraActivity>& FNexoraActivityRegistry::Storage()
{
	static TArray<FNexoraActivity> Activities;
	return Activities;
}

void FNexoraActivityRegistry::Register(const FNexoraActivity& Activity)
{
	TArray<FNexoraActivity>& A = Storage();
	A.RemoveAll([&Activity](const FNexoraActivity& X) { return X.Id == Activity.Id; });
	A.Add(Activity);
	A.StableSort([](const FNexoraActivity& L, const FNexoraActivity& R) { return L.SortOrder < R.SortOrder; });
}

void FNexoraActivityRegistry::Unregister(FName Id)
{
	Storage().RemoveAll([Id](const FNexoraActivity& X) { return X.Id == Id; });
}

TArray<FNexoraActivity> FNexoraActivityRegistry::GetAll()
{
	return Storage();
}

bool FNexoraActivityRegistry::Find(FName Id, FNexoraActivity& Out)
{
	for (const FNexoraActivity& A : Storage())
	{
		if (A.Id == Id)
		{
			Out = A;
			return true;
		}
	}
	return false;
}

bool FNexoraActivityRegistry::Launch(UObject* WorldContext, FName Id, const FString& ExtraOptions)
{
	FNexoraActivity A;
	if (!Find(Id, A))
	{
		UE_LOG(LogNexora, Error, TEXT("Hub: unknown activity %s"), *Id.ToString());
		return false;
	}
	FString Options = FString::Printf(TEXT("game=%s?activity=%s"), *A.GameModePath, *Id.ToString());
	if (!ExtraOptions.IsEmpty())
	{
		Options += TEXT("?") + ExtraOptions;
	}
	UE_LOG(LogNexora, Log, TEXT("Hub: launching %s (%s)"), *A.Title.ToString(), *Options);
	UGameplayStatics::OpenLevel(WorldContext, FName(*A.MapPath), true, Options);
	return true;
}

void FNexoraActivityRegistry::ReturnToHub(UObject* WorldContext)
{
	const TArray<FNexoraActivity>& A = Storage();
	if (A.Num() == 0)
	{
		return;
	}
	UGameplayStatics::OpenLevel(WorldContext, FName(*A[0].MapPath), true, FString::Printf(TEXT("game=%s?hub"), *A[0].GameModePath));
}
