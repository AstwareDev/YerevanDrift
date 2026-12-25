#include "YerevanTools.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

TArray<FString> UYerevanTools::Bodies(UPhysicsAsset* Asset)
{
	TArray<FString> Out; if (!Asset) return Out;
	for (const USkeletalBodySetup* B : Asset->SkeletalBodySetups) if (B)
	{
		FString S = FString::Printf(TEXT("%s|%d|"), *B->BoneName.ToString(), int32(B->PhysicsType));
		for (const FKBoxElem& X : B->AggGeom.BoxElems) S += FString::Printf(TEXT("[%s / %.1f %.1f %.1f]"), *X.Center.ToCompactString(), X.X, X.Y, X.Z);
		Out.Add(S + FString::Printf(TEXT(" sphyl %d sphere %d convex %d"), B->AggGeom.SphylElems.Num(), B->AggGeom.SphereElems.Num(), B->AggGeom.ConvexElems.Num()));
	}
	return Out;
}

bool UYerevanTools::SetBoxes(UPhysicsAsset* Asset, FName Bone, const TArray<FVector>& Centres, const TArray<FVector>& Sizes)
{
	if (!Asset || Centres.Num() != Sizes.Num()) return false;
	for (USkeletalBodySetup* B : Asset->SkeletalBodySetups) if (B && B->BoneName == Bone)
	{
		B->Modify(); B->AggGeom.EmptyElements();
		for (int32 I = 0; I < Centres.Num(); ++I) { FKBoxElem X(Sizes[I].X, Sizes[I].Y, Sizes[I].Z); X.Center = Centres[I]; B->AggGeom.BoxElems.Add(X); }
		B->InvalidatePhysicsData(); B->CreatePhysicsMeshes(); Asset->MarkPackageDirty(); return true;
	}
	return false;
}

void UYerevanTools::SetTorque(UChaosWheeledVehicleMovementComponent* Car, const TArray<FVector2D>& Points)
{
	if (!Car) return;
	Car->Modify(); Car->EngineSetup.TorqueCurve.ExternalCurve = nullptr; FRichCurve* C = Car->EngineSetup.TorqueCurve.GetRichCurve(); C->Reset();
	for (const FVector2D& P : Points) C->SetKeyInterpMode(C->AddKey(P.X, P.Y), RCIM_Linear);
}

TArray<FVector2D> UYerevanTools::GetTorque(UChaosWheeledVehicleMovementComponent* Car)
{
	TArray<FVector2D> Out; if (Car) for (const FRichCurveKey& Q : Car->EngineSetup.TorqueCurve.GetRichCurve()->GetConstRefOfKeys()) Out.Add(FVector2D(Q.Time, Q.Value));
	return Out;
}
