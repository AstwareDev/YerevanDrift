#include "YerevanCrash.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "YerevanTraffic.h"

DEFINE_LOG_CATEGORY_STATIC(LogCrash, Log, All);

namespace
{
	constexpr int32 BlastCards = 90, FireCards = 40, SparkCount = 900, LeafCount = 220, RingCount = 4, ScrapCount = 42, PanelCount = 45;
	constexpr float Cell = 1600, Heavy = 981;
	const FVector Wind(190, 120, 70);  // what the smoke drifts with
	const FTransform Nowhere(FQuat::Identity, FVector(0, 0, -300000), FVector(.001));
	float Rand(float A, float B) { return FMath::FRandRange(A, B); }
	struct FName2 { const TCHAR* Start; int32 Kind; float High, Wide; };
	const FName2 Known[] = { { TEXT("SM_TR_Barrier"), -1, 0, 0 }, { TEXT("SM_TR_Clipped"), -1, 0, 0 }, { TEXT("SM_TR_Grass"), -1, 0, 0 }, { TEXT("SM_TR_Pit"), -1, 0, 0 }, { TEXT("SM_TR_"), 0, 900, 22 }, { TEXT("SM_Lamp"), 1, 800, 12 }, { TEXT("SM_SG_B_"), 1, 420, 14 }, { TEXT("SM_SG_"), 1, 260, 8 }, { TEXT("SM_CR_"), 3, 150, 0 }, { TEXT("SM_CarShadow"), 4, 0, 0 },
		{ TEXT("SM_BH_P_Lamp"), 1, 700, 12 }, { TEXT("SM_BH_P_Pole"), 1, 800, 14 }, { TEXT("SM_BH_P_Bin"), 2, 90, 30 }, { TEXT("SM_BH_P_Dumpster"), 2, 130, 70 }, { TEXT("SM_BH_P_Boll"), 2, 80, 12 }, { TEXT("SM_BH_P_AFrame"), 2, 100, 30 }, { TEXT("SM_BH_P_Scooter"), 2, 110, 40 }, { TEXT("SM_Bench"), 2, 80, 60 }, { TEXT("SM_Bin"), 2, 90, 28 }, { TEXT("SM_Bollard"), 2, 80, 12 } };
}

static TAutoConsoleVariable<int32> CVarNoCars(TEXT("yvn.NoCars"), 0, TEXT("1: no parked cars."));

bool UYerevanShake::ModifyCamera(float Dt, FMinimalViewInfo& View)
{
	Super::ModifyCamera(Dt, View); if (Force < .01f) return false; T += Dt; const float A = Force * Force;
	auto N = [this](float K, float Off) { return FMath::PerlinNoise1D(T * K + Off); };
	View.Rotation += FRotator(N(17, 3) * 2.2f, N(15, 41) * 1.8f, N(13, 77) * 2.6f) * A; View.Location += FVector(N(14, 9), N(16, 23), N(19, 57)) * 26 * A; Force = FMath::Max(0.f, Force - Dt * 1.1f); return false;
}

AYerevanCrash::AYerevanCrash() { PrimaryActorTick.bCanEverTick = true; PrimaryActorTick.TickGroup = TG_PrePhysics; RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root")); }
AYerevanCrash* AYerevanCrash::Get(const UObject* In) { static TWeakObjectPtr<AYerevanCrash> It; if (!It.IsValid() || It->GetWorld() != In->GetWorld()) { TActorIterator<AYerevanCrash> A(In->GetWorld()); It = A ? *A : nullptr; } return It.Get(); }

UInstancedStaticMeshComponent* AYerevanCrash::Pool(UMaterialInterface* M, int32 N, int32 Data)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this); C->SetupAttachment(RootComponent); C->SetMobility(EComponentMobility::Movable); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCastShadow(false); C->NumCustomDataFloats = Data; C->SetStaticMesh(Fx.Card); C->SetMaterial(0, M); C->bAffectDynamicIndirectLighting = false; C->bHiddenInSceneCapture = false; C->SetCanEverAffectNavigation(false); C->RegisterComponent();
	TArray<FTransform> T; T.Init(Nowhere, N); C->AddInstances(T, false, true); return C;
}

void AYerevanCrash::Setup(const FYerevanFx& What)
{
	Fx = What; if (!Fx.Card || !Fx.Blast || !Fx.Fire) { UE_LOG(LogCrash, Error, TEXT("no effects given")); SetActorTickEnabled(false); return; }
	GasSets = { Pool(Fx.Blast, BlastCards, 5), Fx.Blast2 ? Pool(Fx.Blast2, BlastCards, 5) : nullptr, Pool(Fx.Fire, FireCards, 5), Fx.Wreck ? Pool(Fx.Wreck, 8, 5) : nullptr }; SparkSet = Pool(Fx.Spark, SparkCount, 4); LeafSet = Pool(Fx.Leaf, LeafCount, 4); RingSet = Pool(Fx.Ring, RingCount, 2); for (int32 I = 0; I < 4; ++I) if (GasSets[I]) GasSets[I]->TranslucencySortPriority = I < 2 ? 4 : I == 3 ? 2 : 3; RingSet->TranslucencySortPriority = 1;
	for (int32 I = 0; I < 5; ++I) { UPointLightComponent* L = NewObject<UPointLightComponent>(this); L->SetupAttachment(RootComponent); L->SetMobility(EComponentMobility::Movable); L->SetCastShadows(false); L->SetLightColor(FLinearColor(1, .40f, .10f)); L->SetSpecularScale(.3f); L->SetIntensity(0); L->SetVisibility(false); L->RegisterComponent(); if (I < 3) { Lamps.Add(L); Glow.Add(0); } else { L->SetAttenuationRadius(2600); L->SetSourceRadius(70); FireLamps.Add(L); } }
	for (int32 I = 0; I < 3; ++I) { UAudioComponent* A = NewObject<UAudioComponent>(this); A->SetupAttachment(RootComponent); A->bAutoActivate = false; A->bOverrideAttenuation = true; A->AttenuationOverrides.bSpatialize = true; A->AttenuationOverrides.AttenuationShapeExtents = FVector(400); A->AttenuationOverrides.FalloffDistance = 6000; A->AttenuationOverrides.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound; A->SetSound(Fx.Burning); A->RegisterComponent(); Crackle.Add(A); }
	for (int32 I = 0; I < ScrapCount && Fx.Parts.Num(); ++I)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this); M->SetupAttachment(RootComponent); M->SetMobility(EComponentMobility::Movable); M->SetStaticMesh(Fx.Parts[I % Fx.Parts.Num()]); M->SetCollisionProfileName(TEXT("PhysicsActor")); M->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore); M->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetVisibility(false); M->SetCanEverAffectNavigation(false); M->RegisterComponent(); Scrap.Add(M); ScrapT.Add(0);
	}
	for (int32 I = 0; I < PanelCount && Fx.Wrecks.Num(); ++I)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this); M->SetupAttachment(RootComponent); M->SetMobility(EComponentMobility::Movable); M->SetCollisionProfileName(TEXT("PhysicsActor")); M->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore); M->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetVisibility(false); M->SetCanEverAffectNavigation(false); M->RegisterComponent(); Panels.Add(M); PanelT.Add(0);
	}
	RubLamp = NewObject<UPointLightComponent>(this); RubLamp->SetupAttachment(RootComponent); RubLamp->SetMobility(EComponentMobility::Movable); RubLamp->SetCastShadows(false); RubLamp->SetLightColor(FLinearColor(1, .62f, .26f)); RubLamp->SetAttenuationRadius(700); RubLamp->SetSourceRadius(12); RubLamp->SetSpecularScale(.4f); RubLamp->SetIntensity(0); RubLamp->SetVisibility(false); RubLamp->RegisterComponent();
	Collect();
}

void AYerevanCrash::Rub(UPrimitiveComponent* Mine, AActor*, UPrimitiveComponent* Its, FVector, const FHitResult& Hit)
{
	const UStaticMeshComponent* S = Cast<UStaticMeshComponent>(Its); const FString Name = S && S->GetStaticMesh() ? S->GetStaticMesh()->GetName() : FString(); const bool bBarrier = Name.StartsWith(TEXT("SM_TR_Barrier")); if (Name.StartsWith(TEXT("SM_TR_")) && !bBarrier) return;  // wood and leaves
	const FVector N = Hit.ImpactNormal.GetSafeNormal(); if (FMath::Abs(N.Z) > (bBarrier ? .95 : .6) || !Mine) return;  // the ground; a barrier has a sloping foot
	FVector V = Mine->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint); if (Its && Its->GetMobility() == EComponentMobility::Movable) V -= Its->GetComponentVelocity(); V -= N * (V | N); if (V.Size() < 350) return;
	RubAt = Hit.ImpactPoint; RubV = V; RubN = (N | (Mine->GetComponentLocation() - RubAt)) < 0 ? -N : N; RubT = .12f;
}

/** Finds everything in the city that can be knocked over: single copies of trees, lamps, signs and parked cars. */
void AYerevanCrash::Collect()
{
	for (TActorIterator<AActor> A(GetWorld()); A; ++A) for (UActorComponent* Q : A->GetComponents())
	{
		UInstancedStaticMeshComponent* C = Cast<UInstancedStaticMeshComponent>(Q); if (!C || !C->GetStaticMesh() || C->GetOwner() == this) continue; const FString N = C->GetStaticMesh()->GetName(); if (N.StartsWith(TEXT("SM_TR_"))) C->SetWorldPositionOffsetDisableDistance(6500);  // leaves move only near the camera
		const FName2* K = nullptr; for (const FName2& W : Known) if (N.StartsWith(W.Start)) { K = &W; break; }
		if (!K || K->Kind < 0) continue; const int32 S = Sets.Num(); FSet F; F.C = C; F.Kind = EKind(K->Kind); const FBoxSphereBounds B = C->GetStaticMesh()->GetBounds(); F.High = K->Kind < 2 ? float(B.Origin.Z + B.BoxExtent.Z) : K->High; F.Wide = K->Wide; F.Solid = C->GetCollisionEnabled(); Sets.Add(F);
		for (int32 I = 0; I < C->GetInstanceCount(); ++I) { FTransform T; if (!C->GetInstanceTransform(I, T, true)) continue; const FVector P = T.GetLocation(); Grid.FindOrAdd(FIntPoint(FMath::FloorToInt(P.X / Cell), FMath::FloorToInt(P.Y / Cell))).Add(Spots.Num()); Spots.Add({ FVector3f(P), S, I, false }); }
	}
	UE_LOG(LogCrash, Log, TEXT("things that can be knocked over: %d in %d sets"), Spots.Num(), Sets.Num());
}

void AYerevanCrash::Play(USoundBase* S, const FVector& At, float Far, float Loud, float Pitch)
{
	if (!S) return; const float D = FVector::Dist(At, Cam); if (D > Far * 1.5f) return;
	UAudioComponent* A = UGameplayStatics::SpawnSoundAtLocation(this, S, At, FRotator::ZeroRotator, Loud, Pitch, 0, nullptr, nullptr, true); if (!A) return;
	A->bOverrideAttenuation = true; A->AttenuationOverrides.bSpatialize = true; A->AttenuationOverrides.AttenuationShapeExtents = FVector(1200); A->AttenuationOverrides.FalloffDistance = Far; A->AttenuationOverrides.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound; A->Stop(); A->Play();
}

void AYerevanCrash::Shake(float Force)
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); if (!PC || !PC->PlayerCameraManager) return;
	UYerevanShake* S = Cast<UYerevanShake>(PC->PlayerCameraManager->FindCameraModifierByClass(UYerevanShake::StaticClass())); if (!S) S = Cast<UYerevanShake>(PC->PlayerCameraManager->AddNewCameraModifier(UYerevanShake::StaticClass())); if (S) S->Force = FMath::Clamp(FMath::Max(S->Force, Force), 0.f, 1.f);
}

void AYerevanCrash::Bits(const FVector& At, const FVector& V, int32 N, float Spread, bool bLeaf, float Floor)
{
	for (int32 I = 0; I < N; ++I)
	{
		FBit B; B.bLeaf = bLeaf; B.At = At + FMath::VRand() * (bLeaf ? 180 : 40) * FMath::FRand(); B.V = V * Rand(.5f, 1.1f) + FMath::VRand() * Spread * FMath::Pow(FMath::FRand(), .5f); if (!bLeaf) B.V.Z = FMath::Abs(B.V.Z) + Rand(0, Spread * .5f); B.Life = bLeaf ? Rand(1.6f, 3.6f) : Rand(.5f, 1.9f); B.Size = bLeaf ? Rand(9, 19) : Rand(1.4f, 3.4f); B.Floor = Floor + 3;
		const float G = FMath::FRand(); B.Colour = bLeaf ? FVector3f(FMath::Lerp(.05f, .16f, G), FMath::Lerp(.10f, .17f, G), .02f) : FVector3f(1, FMath::Lerp(.32f, .6f, G), FMath::Lerp(.05f, .22f, G)); Dots.Add(B);
	}
	const int32 Most = SparkCount + LeafCount; if (Dots.Num() > Most) Dots.RemoveAt(0, Dots.Num() - Most);
}

void AYerevanCrash::Flames(UStaticMeshComponent* On, float Life, float Size, const FVector& Off) { FCard C; C.Off = Off; C.At = On->GetComponentTransform().TransformPosition(Off); C.Set = Size > 400 && Off.IsZero() ? 3 : 2; C.On = On; C.bLoop = true; C.Life = Life; C.Size = Size; C.Age = Rand(0, 2); C.bFlip = FMath::RandBool(); Gas.Add(C); }

void AYerevanCrash::Glass(const FVector& At, const FVector& V, int32 N, float Spread, float Floor)
{
	for (int32 I = 0; I < N; ++I) { FBit B; B.bLeaf = B.bGlass = true; B.At = At + FMath::VRand() * FVector(110, 80, 35) * FMath::FRand(); B.V = V * Rand(.5f, 1.1f) + FMath::VRand() * Spread * FMath::FRand(); B.V.Z = FMath::Abs(B.V.Z) + Rand(40, Spread * .4f); B.Life = Rand(2.5f, 6); B.Size = Rand(1.6f, 5); B.Floor = Floor + 2; const float G = Rand(.35f, 1); B.Colour = FVector3f(.42f, .52f, .54f) * G; Dots.Add(B); }
}

void AYerevanCrash::Dent(UBoxComponent* Box, UStaticMeshComponent* Mesh, float Knock, const FVector& Push)
{
	const FBox E = Mesh->GetStaticMesh()->GetBoundingBox(); const FTransform T = Mesh->GetComponentTransform(); FVector P = E.GetCenter(); const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (Me && FVector::Dist2D(Me->GetActorLocation(), Box->GetComponentLocation()) < 850) P = T.InverseTransformPosition(Me->GetActorLocation() + Me->GetActorForwardVector() * 120); else { const FVector D = T.InverseTransformVectorNoScale(Push.GetSafeNormal()); P = E.GetCenter() - D * E.GetExtent().Size(); }
	P = E.GetClosestPointTo(P); P.Z = E.Min.Z + (E.Max.Z - E.Min.Z) * Rand(.38f, .55f); const int32 K = P.X > E.GetCenter().X ? 16 : 20; const TArray<float>& Old = Mesh->GetCustomPrimitiveData().Data; const float Deep = Old.IsValidIndex(K + 3) ? Old[K + 3] : 0;
	Mesh->SetCustomPrimitiveDataVector4(K, FVector4(P.X, P.Y, P.Z, FMath::Min(46.f, Deep + Knock * .016f)));
}

void AYerevanCrash::Tear(UStaticMeshComponent* Mesh, const FVector& V)
{
	const FYerevanWreck* W = Fx.Wrecks.FindByPredicate([Mesh](const FYerevanWreck& Q) { return Q.Car == Mesh->GetStaticMesh(); }); const FTransform T = Mesh->GetComponentTransform(); const FVector Mid = Mesh->Bounds.Origin;
	if (!W || !W->Wreck) { for (int32 I = 0; I < Mesh->GetNumMaterials(); ++I) Mesh->SetMaterial(I, Fx.Burnt); return; }
	TMap<FName, UMaterialInterface*> Coat; { const TArray<FName> N = Mesh->GetMaterialSlotNames(); for (int32 I = 0; I < N.Num(); ++I) Coat.Add(N[I], Mesh->GetMaterial(I)); } const TArray<float> Data = Mesh->GetCustomPrimitiveData().Data;
	for (int32 I = 0; I < W->Parts.Num() && Panels.Num(); ++I)
	{
		UStaticMesh* S = W->Parts[I]; if (!S || !W->At.IsValidIndex(I)) continue; const int32 N = NextPanel; NextPanel = (NextPanel + 1) % Panels.Num(); UStaticMeshComponent* M = Panels[N]; PanelT[N] = Rand(26, 40);
		M->SetSimulatePhysics(false); M->EmptyOverrideMaterials(); M->SetStaticMesh(S); const TArray<FName> Slots = M->GetMaterialSlotNames(); for (int32 K = 0; K < Slots.Num(); ++K) if (UMaterialInterface* const* C = Coat.Find(Slots[K])) M->SetMaterial(K, *C);
		for (int32 K = 0; K < 3; ++K) M->SetCustomPrimitiveDataFloat(K, (Data.IsValidIndex(K) ? Data[K] : .4f) * .55f); M->SetCustomPrimitiveDataFloat(14, Data.IsValidIndex(14) ? Data[14] : 0);
		const FVector At = T.TransformPosition(W->At[I]); FVector Out = (At - Mid) * FVector(1, 1, .5); Out = (Out.GetSafeNormal() + FVector(Rand(-.25f, .25f), Rand(-.25f, .25f), Rand(.5f, 1.25f))).GetSafeNormal();
		M->SetWorldLocationAndRotation(At + Out * 25, T.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics); M->SetVisibility(true); M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); M->SetSimulatePhysics(true); M->SetPhysicsLinearVelocity(V * .6f + Out * Rand(620, 1350)); M->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * Rand(220, 760));
		if (FMath::FRand() < .55f) Flames(M, Rand(4, 11), Rand(90, 170));
	}
	Mesh->EmptyOverrideMaterials(); Mesh->SetStaticMesh(W->Wreck); for (int32 I = 0; I < Mesh->GetNumMaterials(); ++I) Mesh->SetMaterial(I, W->Wreck->GetMaterial(I)); for (int32 K = 16; K < 24; ++K) Mesh->SetCustomPrimitiveDataFloat(K, 0); Mesh->SetCustomPrimitiveDataFloat(24, 1); Hot.Emplace(Mesh, 1.f);
	Glass(Mid + FVector(0, 0, 40), V * .5f, 110, 900, float(Mesh->Bounds.Origin.Z - Mesh->Bounds.BoxExtent.Z));
}

/** What burning cars give off: smoke that rolls away with the wind, embers, light on the road. */
void AYerevanCrash::Smoulder(float Dt)
{
	TArray<FCard> New; TArray<const FCard*> Near;
	for (FCard& C : Gas) if (C.bLoop && C.Size > 200 && C.On.IsValid() && FVector::DistSquared(C.At, Cam) < FMath::Square(25000.))
	{
		Near.Add(&C); if ((C.Puff -= Dt) > 0) continue; C.Puff = Rand(.35f, .5f); const float Big = C.Size / 430;
		if (C.Life > 3) { FCard S; S.At = C.At + FVector(Rand(-90, 90), Rand(-90, 90), 60) * Big; S.Move = Wind * Rand(.75f, 1.25f) + FVector(Rand(-40, 40), Rand(-40, 40), Rand(0, 50)); S.Size = 620 * Big; S.Grow = .34f; S.First = Rand(28, 38); S.Life = Rand(4.5f, 6); S.Fire = 0; S.Dark = 1; S.bFlip = FMath::RandBool(); New.Add(S); }
		for (int32 I = 0; I < 3; ++I) { FBit B; B.bEmber = true; B.At = C.At + FVector(Rand(-170, 170), Rand(-120, 120), Rand(-20, 90)) * Big; B.V = FVector(Rand(-60, 60), Rand(-60, 60), Rand(160, 420)); B.Life = Rand(1.2f, 3); B.Size = Rand(1.2f, 2.8f); B.Colour = FVector3f(1, Rand(.25f, .45f), .05f); Dots.Add(B); }
	}
	Near.Sort([this](const FCard& A, const FCard& B) { return FVector::DistSquared(A.At, Cam) < FVector::DistSquared(B.At, Cam); });
	for (int32 I = 0; I < FireLamps.Num(); ++I) { const bool b = I < Near.Num(); FireLamps[I]->SetVisibility(b); if (b) { const float T = GetWorld()->GetTimeSeconds(); FireLamps[I]->SetWorldLocation(Near[I]->At + FVector(30 * FMath::Sin(T * 9), 30 * FMath::Cos(T * 11), 150)); FireLamps[I]->SetIntensity(1.8e5f * FMath::Min(1.f, Near[I]->Life * .3f) * (.75f + .3f * FMath::PerlinNoise1D(T * 7 + I * 31))); } }
	// burning pieces in the air draw a trail of smoke behind them
	for (FCard& C : Gas) if (C.bLoop && !C.bStay && C.Size <= 200 && C.Off.IsZero() && C.On.IsValid() && C.On->GetPhysicsLinearVelocity().SizeSquared() > 90000 && (C.Puff -= Dt) <= 0) { C.Puff = .08f; FCard S; S.At = C.At; S.Move = Wind * .3f; S.Size = C.Size * 1.1f; S.Grow = .9f; S.First = Rand(30, 40); S.Life = Rand(1.8f, 2.8f); S.Fire = 0; S.bFlip = FMath::RandBool(); New.Add(S); }
	for (int32 I = Hot.Num() - 1; I >= 0; --I) { UStaticMeshComponent* M = Hot[I].Key.Get(); if (M) M->SetCustomPrimitiveDataFloat(24, Hot[I].Value); if (!M || (Hot[I].Value -= Dt / 40) <= 0) Hot.RemoveAt(I); }  // the shell stops glowing
	for (int32 I = 0; I < Panels.Num(); ++I) if (PanelT[I] > 0 && (PanelT[I] -= Dt) <= 0) { if (!Unseen(Panels[I]->GetComponentLocation(), 1500)) { PanelT[I] = 2; continue; } Panels[I]->SetSimulatePhysics(false); Panels[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision); Panels[I]->SetVisibility(false); }
	Gas.Append(New);
}

void AYerevanCrash::Forget(const UStaticMeshComponent* Mesh) { Gas.RemoveAll([Mesh](const FCard& C) { return C.On.IsValid() && C.On.Get() == Mesh; }); }

void AYerevanCrash::Explode(FVector At, float Size)
{
	FHitResult H; FCollisionQueryParams Q; Q.AddIgnoredActor(this); if (GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 150), At - FVector(0, 0, 1500), FCollisionObjectQueryParams(ECC_WorldStatic), Q)) At.Z = H.ImpactPoint.Z; const FVector Up = H.bBlockingHit ? FVector(H.ImpactNormal) : FVector::UpVector; ++Blasts;
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); APawn* P = PC ? PC->GetPawn() : nullptr; const float D = float(FVector::Dist(At, Cam));
	const int32 Kind = FMath::RandHelper(2); auto Card = [&](const FVector& Off, float S, float Wait, float Life, float Fire) { FCard C; C.Set = Fire < 1 ? 1 - Kind : Kind; C.At = At + Off; C.Size = S * Size; C.Wait = Wait; C.Life = Life; C.Fire = Fire; C.bFlip = FMath::RandBool(); C.Move = Wind * .35f + FVector(Rand(-40, 40), Rand(-40, 40), 15); Gas.Add(C); };
	Card(FVector::ZeroVector, Kind ? 1750 : 2350, 0, 3.9f, 1.1f); Card(FVector(Rand(-190, 190), Rand(-190, 190), 10), Kind ? 1300 : 1200, .08f, 3.6f, .99f); Card(FVector(Rand(-230, 230), Rand(-230, 230), 60), 950, .2f, 3.4f, 1.1f);  // one large ball of fire, and the tank's second and third breath
	Rings.Add(FVector4(At.X, At.Y, At.Z + 12, 0)); if (Rings.Num() > RingCount) Rings.RemoveAt(0);
	Bits(At + FVector(0, 0, 120), FVector(0, 0, 500), 170, 1900 * Size, false, At.Z);
	for (int32 I = 0; I < 13 && Scrap.Num(); ++I)
	{
		UStaticMeshComponent* M = Scrap[NextScrap]; ScrapT[NextScrap] = Rand(16, 26); NextScrap = (NextScrap + 1) % Scrap.Num(); const FVector Dir = (FMath::VRand() * FVector(1, 1, .6) + FVector(0, 0, .75)).GetSafeNormal();
		M->SetSimulatePhysics(false); M->SetWorldLocationAndRotation(At + FVector(0, 0, 110) + Dir * 90, FRotator(Rand(0, 360), Rand(0, 360), Rand(0, 360)), false, nullptr, ETeleportType::TeleportPhysics); M->SetVisibility(true); M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); M->SetSimulatePhysics(true); M->SetPhysicsLinearVelocity(Dir * Rand(600, 1900)); M->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * Rand(200, 1000)); if (I % 3 == 0) Flames(M, Rand(2.5f, 6), Rand(90, 160));
	}
	if (Fx.Scorch) { UDecalComponent* S = Burns.Num() < 14 ? UGameplayStatics::SpawnDecalAtLocation(this, Fx.Scorch, FVector(120, 420, 420), At, (-Up).Rotation(), 0) : nullptr; if (S) { S->SetFadeScreenSize(.002f); Burns.Add(S); } else if (Burns.Num()) { S = Burns[NextBurn = (NextBurn + 1) % Burns.Num()]; } if (S) { FRotator R = (-Up).Rotation(); R.Roll = Rand(0, 360); S->SetWorldLocationAndRotation(At, R); } }
	{ UPointLightComponent* L = Lamps[NextLamp]; Glow[NextLamp] = 1; NextLamp = (NextLamp + 1) % Lamps.Num(); L->SetWorldLocation(At + FVector(0, 0, 320)); L->SetAttenuationRadius(5200); L->SetVisibility(true); }
	for (int32 I = 0; I < 5; ++I) { FCard C; C.Set = 2; C.bLoop = C.bStay = true; const float A = I * 1.05f + Rand(-.4f, .4f), R = Rand(140, 330) * Size; C.At = At + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 12); C.Life = Rand(9, 22); C.Size = Rand(90, 170); C.Age = Rand(0, 2); C.bFlip = FMath::RandBool(); C.Wait = .15f; Gas.Add(C); }  // burning petrol on the road
	Late.Add({ D / 34300.f, At }); Shake(FMath::Clamp(1.15f - D / 9000, 0.f, 1.f));
	// the pressure: loose things fly, neighbours are hurt, the player's car only rocks
	if (P) if (UPrimitiveComponent* B = Cast<UPrimitiveComponent>(P->GetRootComponent())) { const FVector To = P->GetActorLocation() - At; const float F = FMath::Clamp(1 - float(To.Size()) / 1100, 0.f, 1.f); if (F > 0) B->SetPhysicsLinearVelocity(B->GetPhysicsLinearVelocity() + (To.GetSafeNormal2D() * 260 + FVector(0, 0, 150)) * F); }
	for (FItem& M : Items) if (M.Box) { const FVector To = M.Box->GetComponentLocation() - At; const float F = FMath::Clamp(1 - float(To.Size()) / 1000, 0.f, 1.f); if (F > 0 && To.Size() > 60) { M.Box->SetPhysicsLinearVelocity(M.Box->GetPhysicsLinearVelocity() + (To.GetSafeNormal2D() * 700 + FVector(0, 0, 380)) * F); M.Hurt.Health -= F * .8f; } }
	for (TActorIterator<AYerevanTraffic> T(GetWorld()); T; ++T) T->Pressure(At, 1000);
	const FIntPoint G(FMath::FloorToInt(At.X / Cell), FMath::FloorToInt(At.Y / Cell)); TArray<int32> Near; for (int32 X = -1; X < 2; ++X) for (int32 Y = -1; Y < 2; ++Y) if (const TArray<int32>* L = Grid.Find(G + FIntPoint(X, Y))) Near.Append(*L);
	for (const int32 I : Near) if (!Spots[I].bGone && Sets[Spots[I].Set].Kind != Shadow && !(bNoCars && Sets[Spots[I].Set].Kind == Parked)) { const FVector To = FVector(Spots[I].At) - At; const float R = float(To.Size()), Reach = Sets[Spots[I].Set].Kind == Parked ? 640 : Sets[Spots[I].Set].Kind == Tree ? 330 : 520; if (R < Reach && R > 30) Shoved.Emplace(I, To.GetSafeNormal2D() * 900 * (1.2f - R / Reach)); }  // not at once: this may run while Tick goes through Items
}

bool AYerevanCrash::Suffer(FHurt& H, UBoxComponent* Box, UStaticMeshComponent* Mesh, float Knock, float Dt)
{
	const FVector V = Box->GetPhysicsLinearVelocity(); if (Knock <= 0 && !H.Last.IsZero()) Knock = float((V - H.Last).Size()) - 60; H.Last = V; H.Since += Dt; if (H.bWreck) return false;
	if (Knock > 380)
	{
		H.Health -= FMath::Square(Knock / 3000); const FVector At = Box->GetComponentLocation(); Dent(Box, Mesh, Knock, V); if (Knock > 900) Glass(At + FVector(0, 0, 45), V * .6f, FMath::Min(60, int32(Knock / 30)), 330, At.Z - Box->GetScaledBoxExtent().Z); const FVector To = (Cam - At).GetSafeNormal2D(); Bits(At + To * 110, V * .5f, FMath::Min(40, int32(Knock / 45)), 380 + Knock * .25f, false, At.Z - Box->GetScaledBoxExtent().Z);
		if (H.Health < .36f && H.Burn < 0) { H.Burn = H.Health <= 0 ? Rand(.12f, .5f) : Rand(3.2f, 5.5f); Flames(Mesh, 40, H.Health <= 0 ? 330 : 240); }  // hard enough: at once; else the fire under the bonnet needs a few seconds to reach the tank
		else if (H.Health <= 0) H.Burn = FMath::Min(H.Burn, .3f);
	}
	if (H.Burn < 0 || (H.Burn -= Dt) > 0) return false;
	H.bWreck = true; H.Burn = -1; Forget(Mesh); Explode(Box->GetComponentLocation());
	Tear(Mesh, V);
	Box->SetPhysicsLinearVelocity(V * .5f + FVector(Rand(-140, 140), Rand(-140, 140), Rand(560, 800))); Box->SetPhysicsAngularVelocityInDegrees(FVector(Rand(-170, 170), Rand(-120, 120), Rand(-60, 60))); H.Last = FVector::ZeroVector; Flames(Mesh, 34, 430);
	{ const FBox E = Mesh->GetStaticMesh()->GetBoundingBox(); const FVector C = E.GetCenter(), S = E.GetExtent(); for (int32 K = 0; K < 9; ++K) Flames(Mesh, Rand(18, 33), Rand(120, 190), C + S * FVector(-.88f + .22f * K, Rand(.45f, .95f) * (K % 2 ? 1 : -1), Rand(-.55f, .5f))); }  // tongues along the whole body
	return true;
}

/** Takes a copy off its place: a tree or pole begins to fall, small things and parked cars become loose. */
void AYerevanCrash::Knock(int32 I, const FVector& V)
{
	FSpot& S = Spots[I]; FSet& F = Sets[S.Set]; UInstancedStaticMeshComponent* C = F.C.Get(); FTransform T; if (S.bGone || !C || !C->GetInstanceTransform(S.I, T, true)) return; if (Items.Num() > 70) { int32 Old = 0; for (int32 K = 1; K < Items.Num(); ++K) if (Items[K].T > Items[Old].T) Old = K; Restore(Items[Old]); Items.RemoveAt(Old); }
	auto Hide = [](UInstancedStaticMeshComponent* Q, int32 K, const FTransform& Was) { FTransform N = Was; N.AddToTranslation(FVector(0, 0, -20000)); Q->UpdateInstanceTransform(K, N, true, true, true); };
	FItem M; M.Kind = F.Kind; M.Spots.Add(I); M.Was.Add(T); M.Base = T.GetLocation(); M.Rot = T.GetRotation(); M.High = F.High * T.GetScale3D().Z; S.bGone = true; ++Knocked; const FVector Dir = V.GetSafeNormal2D(); const float Fast = float(V.Size());
	auto New = [this](auto* K, USceneComponent* To) { K->SetupAttachment(To); K->SetMobility(EComponentMobility::Movable); K->SetCanEverAffectNavigation(false); return K; };
	const bool bLoose = F.Kind == Small || F.Kind == Parked; UStaticMesh* Body = C->GetStaticMesh(); const FBox B = Body->GetBoundingBox(); const FVector Sc = T.GetScale3D(), E = B.GetExtent() * Sc;
	if (bLoose)
	{
		M.Box = New(NewObject<UBoxComponent>(this), RootComponent); M.Box->SetUsingAbsoluteLocation(true); M.Box->SetUsingAbsoluteRotation(true); M.Box->SetBoxExtent(F.Kind == Parked ? FVector(E.X - 4, E.Y - 10, E.Z - 3) : FVector(E)); M.Box->SetCollisionProfileName(TEXT("BlockAllDynamic")); M.Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore); if (F.Kind == Small) M.Box->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore); M.Box->RegisterComponent();
		M.Lift = float(E.Z) + 5; M.Box->SetWorldLocationAndRotation(M.Base + FVector(0, 0, M.Lift + B.Min.Z * Sc.Z), M.Rot, false, nullptr, ETeleportType::TeleportPhysics);
	}
	M.Mesh = New(NewObject<UStaticMeshComponent>(this), M.Box ? static_cast<USceneComponent*>(M.Box) : RootComponent.Get()); M.Mesh->SetStaticMesh(Body); for (int32 K = 0; K < C->GetNumMaterials(); ++K) M.Mesh->SetMaterial(K, C->GetMaterial(K)); if (F.Kind == Parked) if (const FYerevanWreck* W = Fx.Wrecks.FindByPredicate([Body](const FYerevanWreck& Q) { return Q.Car == Body; })) for (int32 K = 0; K < W->Coat.Num(); ++K) M.Mesh->SetMaterial(K, W->Coat[K]); M.Mesh->SetCustomPrimitiveDataFloat(14, FMath::FRand()); M.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); M.Mesh->SetWorldScale3D(Sc); M.Mesh->RegisterComponent();
	if (C->NumCustomDataFloats >= 3 && C->PerInstanceSMCustomData.IsValidIndex(S.I * C->NumCustomDataFloats + 2)) { for (int32 K = 0; K < 3; ++K) M.Mesh->SetCustomPrimitiveDataFloat(K, C->PerInstanceSMCustomData[S.I * C->NumCustomDataFloats + K]); M.Mesh->SetCustomPrimitiveDataFloat(3, 1); }
	if (bLoose)
	{
		M.Mesh->SetRelativeLocation(-B.GetCenter() * Sc); M.Box->SetSimulatePhysics(true); M.Box->SetMassOverrideInKg(NAME_None, F.Kind == Parked ? 1350 : 35); M.Box->SetAngularDamping(.6f); M.Box->SetLinearDamping(.15f);
		if (F.Kind == Parked) { M.Box->SetCenterOfMass(FVector(0, 0, -E.Z * .45)); }
		else { M.Box->SetPhysicsLinearVelocity(Dir * Fast * Rand(.9f, 1.2f) + FVector(0, 0, 120 + Fast * .16f)); M.Box->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::Min(600.f, Fast * .4f)); Play(Any(Fx.Metal), M.Base, 5000, .5f, Rand(1, 1.3f)); }
	}
	else
	{
		M.Mesh->SetWorldLocationAndRotation(M.Base, M.Rot); M.Axis = FVector(-Dir.Y, Dir.X, 0); M.Spin = FMath::Clamp(Fast / FMath::Max(M.High, 200.f) * .55f, .35f, 2.6f); M.Slide = Dir * Fast * (F.Kind == Tree ? .22f : .4f);
		Play(Any(F.Kind == Tree ? Fx.Wood : Fx.Metal), M.Base, 9000, F.Kind == Tree ? 1.f : .7f, Rand(.92f, 1.08f)); if (F.Kind == Tree) Bits(M.Base + FVector(0, 0, M.High * .55f), Dir * Fast * .2f, 42, 260, true, M.Base.Z); else Bits(M.Base + FVector(0, 0, 40), Dir * Fast * .4f, 22, 420, false, M.Base.Z);
	}
	Hide(C, S.I, T);
	if (F.Kind == Parked) if (const TArray<int32>* L = Grid.Find(FIntPoint(FMath::FloorToInt(M.Base.X / Cell), FMath::FloorToInt(M.Base.Y / Cell)))) for (const int32 K : *L) if (!Spots[K].bGone && Sets[Spots[K].Set].Kind == Shadow && FVector::Dist2D(FVector(Spots[K].At), M.Base) < 70) { UInstancedStaticMeshComponent* Q = Sets[Spots[K].Set].C.Get(); FTransform W; if (Q && Q->GetInstanceTransform(Spots[K].I, W, true)) { Hide(Q, Spots[K].I, W); Spots[K].bGone = true; M.Spots.Add(K); M.Was.Add(W); } }
	Items.Add(MoveTemp(M));
}

void AYerevanCrash::Restore(FItem& M)
{
	for (int32 I = 0; I < M.Spots.Num(); ++I) if (UInstancedStaticMeshComponent* C = Sets[Spots[M.Spots[I]].Set].C.Get()) { C->UpdateInstanceTransform(Spots[M.Spots[I]].I, M.Was[I], true, true, true); Spots[M.Spots[I]].bGone = false; }
	Forget(M.Mesh); if (M.Mesh) M.Mesh->DestroyComponent(); if (M.Box) M.Box->DestroyComponent(); ++Back;
}

bool AYerevanCrash::Unseen(const FVector& P, float Far) const { const FVector D = P - Cam; return D.Size() > Far && ((D.GetSafeNormal() | CamFwd) < .4 || D.Size() > Far * 2.5); }

void AYerevanCrash::Obstacles(TArray<TTuple<FVector, FVector, float, float>>& Out) const
{
	for (const FItem& M : Items)
		if (M.Box && M.Kind == Parked) Out.Emplace(M.Box->GetComponentLocation() - FVector(0, 0, M.Lift), M.Box->GetForwardVector(), float(M.Box->GetScaledBoxExtent().X), float(M.Box->GetScaledBoxExtent().Y));
		else if (!M.Box && M.bDown) { const FVector D = FVector::CrossProduct(M.Axis, FVector::UpVector); Out.Emplace(M.Base + D * M.High * .4f, D, M.High * .4f, 45.f); }
}

/** Parked cars that were pushed about go back: the player is put here. */
void AYerevanCrash::Clear(const FVector& At, float Radius) { for (int32 I = Items.Num() - 1; I >= 0; --I) if (Items[I].Kind == Parked && FVector::Dist(Items[I].Base, At) < Radius) { Restore(Items[I]); Items.RemoveAtSwap(I); } }

/** Cards of gas turned to the eye, the far ones first, and all the small bright and green pieces. */
void AYerevanCrash::Cards(float Dt)
{
	const bool bAny = Gas.Num() || Dots.Num() || Rings.ContainsByPredicate([](const FVector4& Q) { return Q.W < 1.2; }); if (!bAny && !bDrawn) return; bDrawn = bAny;  // one more round hides the last ones
	struct FDraw { float D; const FCard* C; }; TArray<FDraw> L[4];
	for (int32 I = Gas.Num() - 1; I >= 0; --I)
	{
		FCard& C = Gas[I]; if (C.Wait > 0) { C.Wait -= Dt; continue; } C.Age += Dt; if ((C.Life -= C.bLoop ? Dt : 0) < 0 || (!C.bLoop && C.Age > C.Life) || (C.bLoop && !C.bStay && !C.On.IsValid())) { Gas.RemoveAtSwap(I); continue; }
		if (C.bStay) continue; if (C.bLoop) C.At = C.Off.IsZero() ? C.On->Bounds.Origin : C.On->GetComponentTransform().TransformPosition(C.Off); else C.At += C.Move * Dt;
	}
	for (const FCard& C : Gas) if (C.Wait <= 0) L[GasSets[C.Set] ? C.Set : C.Set & 2].Add({ float(FVector::DistSquared(C.At, Cam)), &C });
	const FVector Side = FVector::CrossProduct(FVector::UpVector, CamFwd).GetSafeNormal2D(); const bool bLeft = (Wind | Side) < 0;  // which way the smoke goes on the screen
	for (int32 K = 0; K < 4; ++K) if (UInstancedStaticMeshComponent* S = GasSets[K])
	{
		const bool bFire = K > 1; const int32 N = S->GetInstanceCount(); if (L[K].Num() > N) { L[K].Sort([](const FDraw& A, const FDraw& B) { return A.C->Size > B.C->Size; }); L[K].SetNum(N); }  /* too many: the little puffs go, never the ball of fire */ L[K].Sort([](const FDraw& A, const FDraw& B) { return A.D > B.D; });
		for (int32 I = 0; I < N; ++I)
		{
			if (I >= L[K].Num()) { FTransform W; if (S->GetInstanceTransform(I, W) && W.GetLocation().Z > -200000) S->UpdateInstanceTransform(I, Nowhere, true, false, true); continue; }
			const FCard& C = *L[K][I].C; const FVector To = (Cam - C.At).GetSafeNormal2D(); const float Grow = bFire ? FMath::Min(1.f, .35f + C.Age * .5f) * FMath::Min(1.f, .3f + C.Life * .25f) : 1 + C.Grow * C.Age, Tall = (K == 3 ? WreckSize * C.Size / 430 : C.Size * (K == 2 ? 2.2f : 1)) * Grow;
			const bool bFlip = K == 3 ? !bLeft : C.bFlip; const FVector At = C.At + (bFire ? FVector(0, 0, K == 3 ? -75 : -30) + To * FMath::Min(C.Size * .22f, 90.f) : FVector::ZeroVector) + (K == 3 ? Side * ((bLeft ? -1 : 1) * (.5f - WreckAt) * Tall) : FVector::ZeroVector);
			S->UpdateInstanceTransform(I, FTransform(FRotationMatrix::MakeFromXZ(To, FVector::UpVector).ToQuat(), At, FVector(1, Tall / 100, Tall / 100)), true, false, true);
			const float T = C.Age, Frame = bFire ? FMath::Fmod(T * (K == 3 ? 22 : 26), 64.f) : FMath::Min(C.First > 0 ? C.First + T * 5 : T < .2f ? T * 36 : 7.2f + (T - .2f) * 16, 63.f), Fade = bFire ? FMath::Min(1.f, C.Life * .5f) * FMath::Min(1.f, C.Age * 2) : FMath::SmoothStep(0.f, 1.f, (C.Life - C.Age) / (C.First > 0 ? 3.f : 1.3f)) * (C.First > 0 ? FMath::Min(.8f, T * 1.1f) : 1.f);
			const float Data[] = { Frame, bFlip ? 1.f : 0.f, C.Fire, Fade, C.First > 0 ? FMath::Max(0.f, 1 - T * .45f) : bFire ? (K == 2 && C.Size < 200 ? 2.f : 1.f) : FMath::Max(.1f, 1.2f - T * .4f) }; for (int32 J = 0; J < 5; ++J) S->SetCustomDataValue(I, J, Data[J], false);
		}
		S->MarkRenderStateDirty();
	}
	int32 At[2] = { 0, 0 };
	for (int32 I = Dots.Num() - 1; I >= 0; --I)
	{
		FBit& B = Dots[I]; if ((B.Age += Dt) > B.Life) { Dots.RemoveAtSwap(I); continue; }
		if (B.bLeaf && !B.bGlass) { B.V.Z -= 420 * Dt; B.V *= FMath::Exp(-2.6f * Dt); B.V += FVector(FMath::Sin(B.Age * 7 + I), FMath::Cos(B.Age * 6 + I * 2), 0) * 160 * Dt; } else if (B.bEmber) { B.V = FMath::VInterpTo(B.V, Wind + FVector(FMath::Sin(B.Age * 6 + I) * 130, FMath::Cos(B.Age * 5 + I * 2) * 130, 120), Dt, 1.6f); } else { B.V.Z -= Heavy * Dt; B.V *= FMath::Exp(-.5f * Dt); }
		B.At += B.V * Dt; if (B.At.Z < B.Floor) { B.At.Z = B.Floor; B.V.Z = FMath::Abs(B.V.Z) * (B.bLeaf && !B.bGlass ? 0 : .35f); B.V.X *= .7; B.V.Y *= .7; }
	}
	for (int32 I = 0; I < Dots.Num(); ++I)
	{
		const FBit& B = Dots[I]; UInstancedStaticMeshComponent* S = B.bLeaf ? LeafSet : SparkSet; int32& N = At[B.bLeaf]; if (N >= (B.bLeaf ? LeafCount : SparkCount)) continue; const FVector To = (Cam - B.At).GetSafeNormal(); const float Left = 1 - B.Age / B.Life; FTransform T;
		if (B.bLeaf) T = FTransform(FRotator(B.Age * 200 + I * 40, I * 77 + B.Age * 90, B.Age * 260), B.At, FVector(1, B.Size / 100, B.Size / 100) * FMath::Min(1.f, Left * 3));
		else { const float Away = float(FVector::Dist(Cam, B.At)), Long = FMath::Clamp(float(B.V.Size()) * (B.bHot ? .045f : .022f), B.Size, B.bHot ? FMath::Clamp(Away * .1f, B.Size, 70.f) : 70.f), Wide = B.bHot ? FMath::Max(B.Size, Away * .0014f) : B.Size; T = FTransform(FRotationMatrix::MakeFromZX(B.V.GetSafeNormal(1e-4, FVector::UpVector), To).ToQuat(), B.At, FVector(1, Wide * (.5f + .5f * Left) / 100, Long / 100)); }
		S->UpdateInstanceTransform(N, T, true, false, true); for (int32 J = 0; J < 3; ++J) S->SetCustomDataValue(N, J, B.Colour[J], false); S->SetCustomDataValue(N, 3, Left, false); ++N;
	}
	for (int32 K = 0; K < 2; ++K) { UInstancedStaticMeshComponent* S = K ? LeafSet : SparkSet; for (int32 I = At[K]; I < S->GetInstanceCount(); ++I) { FTransform W; if (!S->GetInstanceTransform(I, W) || W.GetLocation().Z < -200000) break; S->UpdateInstanceTransform(I, Nowhere, true, false, true); } S->MarkRenderStateDirty(); }
	for (int32 I = 0; I < RingCount; ++I)
	{
		if (I < Rings.Num()) Rings[I].W += Dt; const bool b = I < Rings.Num() && Rings[I].W < 1.1f; const float T = b ? Rings[I].W / 1.1f : 0, R = 24 * (1 - FMath::Square(1 - T));
		RingSet->UpdateInstanceTransform(I, b ? FTransform(FRotator(-90, 0, 0), FVector(Rings[I].X - 50 * R, Rings[I].Y, Rings[I].Z), FVector(1, R, R)) : Nowhere, true, true, true); RingSet->SetCustomDataValue(I, 0, T, true);
	}
}

void AYerevanCrash::Tick(float Dt)
{
	if (const bool bNone = CVarNoCars.GetValueOnGameThread() > 0; bNone != bNoCars)
	{
		bNoCars = bNone; for (int32 I = Items.Num() - 1; I >= 0; --I) if (Items[I].Kind == Parked) { Restore(Items[I]); Items.RemoveAtSwap(I); }
		for (const FSet& F : Sets) if (UInstancedStaticMeshComponent* C = F.C.Get(); C && (F.Kind == Parked || F.Kind == Shadow)) { C->SetVisibility(!bNone); C->SetCollisionEnabled(bNone ? ECollisionEnabled::NoCollision : F.Solid); }
	}
	Super::Tick(Dt); const float Soon = FMath::Max(.04f, Dt * 1.7f); Dt = FMath::Min(Dt, .05f); const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); APawn* P = PC ? PC->GetPawn() : nullptr; if (!P) return;
	FRotator R; PC->GetPlayerViewPoint(Cam, R); CamFwd = R.Vector(); const FVector Me = P->GetActorLocation(), V = P->GetVelocity(); const float Fast = float(V.Size()); const USkeletalMeshComponent* Shell = P->FindComponentByClass<USkeletalMeshComponent>(); UPrimitiveComponent* Body = Cast<UPrimitiveComponent>(P->GetRootComponent());
	if (Shell && Body && Fast > 280)  // what stands in the way of the next two pictures
	{
		const FVector Size(Shell->GetLocalBounds().BoxExtent), F = P->GetActorForwardVector().GetSafeNormal2D(), S(-F.Y, F.X, 0); const float L = FMath::Max(225.f, float(Size.X)) + 6, W = FMath::Max(92.f, float(Size.Y) - 12) + 4; const FIntPoint G(FMath::FloorToInt(Me.X / Cell), FMath::FloorToInt(Me.Y / Cell)); TArray<int32, TInlineAllocator<16>> Hits;
		for (int32 X = -1; X < 2; ++X) for (int32 Y = -1; Y < 2; ++Y) if (const TArray<int32>* Q = Grid.Find(G + FIntPoint(X, Y))) for (const int32 I : *Q)
		{
			const FSpot& O = Spots[I]; const FSet& T = Sets[O.Set]; if (O.bGone || T.Kind == Shadow || (bNoCars && T.Kind == Parked)) continue; const FVector D = FVector(O.At) - Me; if (FMath::Abs(D.Z) > 260 || D.SizeSquared2D() > FMath::Square(1500.)) continue; const FVector To = D - V * Soon; const float U = float(D | F), A = float(D | S), U2 = float(To | F), A2 = float(To | S);
			if (T.Kind == Parked)
			{
				FTransform W0; UInstancedStaticMeshComponent* C = T.C.Get(); if (!C || !C->GetInstanceTransform(O.I, W0, true)) continue; const FVector E = C->GetStaticMesh()->GetBounds().BoxExtent * W0.GetScale3D(), FO = W0.GetRotation().GetForwardVector().GetSafeNormal2D(), SO(-FO.Y, FO.X, 0); bool bApart = false;
				for (const FVector& K : { F, S, FO, SO }) bApart |= FMath::Abs(To | K) > L * FMath::Abs(F | K) + W * FMath::Abs(S | K) + (E.X - 8) * FMath::Abs(FO | K) + (E.Y - 14) * FMath::Abs(SO | K); if (!bApart) Hits.Add(I);
			}
			else if (FMath::Min(U, U2) < L + T.Wide && FMath::Max(U, U2) > -L - T.Wide && FMath::Min(A, A2) < W + T.Wide && FMath::Max(A, A2) > -W - T.Wide && (D | V) > -Fast * 200) Hits.Add(I);
		}
		for (const int32 I : Hits)
		{
			const EKind K = Sets[Spots[I].Set].Kind; const int32 Was = Items.Num(); Knock(I, V); if (K == Parked) { if (Items.Num() > Was || Items.Num()) { FItem& M = Items.Last(); M.Hurt.Health = 1; Suffer(M.Hurt, M.Box, M.Mesh, Fast, 0); } continue; }
			const float Lose = K == Tree ? .06f : K == Pole ? .03f : .008f; Body->SetPhysicsLinearVelocity(Body->GetPhysicsLinearVelocity() * (1 - Lose)); Shake(K == Tree ? FMath::Clamp(Fast / 3600, .25f, .6f) : .22f);  // the car goes straight on
		}
	}
	if (Body && Rubbed != Body) { Rubbed = Body; Body->SetNotifyRigidBodyCollision(true); Body->OnComponentHit.AddUniqueDynamic(this, &AYerevanCrash::Rub); }
	if ((RubT -= Dt) > 0)
	{
		RubAt += V * Dt; const float Hard = FMath::Clamp(float(RubV.Size()) / 2600, .15f, 1.f), Burst = FMath::RandRange(0, 5) ? 1.f : 2.6f; RubOwed += Dt * 900 * Hard * Burst; const FVector Along = RubV.GetSafeNormal();
		for (; RubOwed >= 1; --RubOwed)  // hot chips: thrown back along the wall and out from it, they bounce on the road
		{
			FBit B; B.bHot = true; const float Q = FMath::Square(FMath::FRand()); B.At = RubAt + Along * Rand(-90, 90) + FVector(0, 0, Rand(-10, 34)) + RubN * Rand(2, 12); B.V = RubV * Rand(.05f, .8f) + RubN * Rand(30, 460) * (.4f + Hard) + FVector(0, 0, Rand(-60, 520) * (.45f + Hard)) + FMath::VRand() * 130;
			B.Life = Rand(.22f, .6f) + 1.f * Q; B.Size = Rand(.6f, 1.5f); B.Floor = float(FMath::Min(Me.Z, RubAt.Z)) + 1; B.Colour = FVector3f(1, Rand(.3f, .52f), Rand(.03f, .1f)) * Rand(.25f, .6f); Dots.Add(B);  // more heat than this burns out to white
		}
		if (Dots.Num() > SparkCount) Dots.RemoveAt(0, Dots.Num() - SparkCount); RubGlow = Hard * Rand(.45f, 1);
	}
	else { RubOwed = 0; RubGlow = FMath::Max(0.f, RubGlow - Dt * 9); }
	if (RubGlow > 0 || RubLamp->IsVisible()) { RubLamp->SetVisibility(RubGlow > 0); RubLamp->SetWorldLocation(RubAt + RubN * 30); RubLamp->SetIntensityUnits(ELightUnits::Candelas); RubLamp->SetIntensity(700 * RubGlow); }
	for (int32 I = Items.Num() - 1; I >= 0; --I)
	{
		FItem& M = Items[I]; M.T += Dt;
		if (M.Box) { if (M.Kind == Parked) Suffer(M.Hurt, M.Box, M.Mesh, 0, Dt); M.Base = M.Box->GetComponentLocation() - FVector(0, 0, M.Lift); }
		else if (!M.bDown)
		{
			M.Spin += 1.5f * Heavy / FMath::Max(M.High, 200.f) * FMath::Sin(M.Angle + .03f) * Dt; M.Angle += M.Spin * Dt; M.Slide *= FMath::Exp(-2.4f * Dt); M.Base += M.Slide * Dt; const float End = M.Kind == Tree ? 1.40f : 1.52f;
			if (M.Angle >= End) { M.Angle = End; if (FMath::Abs(M.Spin) < .5f) M.bDown = true; else { if (M.Spin > .9f) { const FVector Top = M.Base + FVector::CrossProduct(M.Axis, FVector::UpVector) * M.High * .6f; if (M.Kind == Tree) Bits(Top + FVector(0, 0, 90), FVector(0, 0, 120), 60, 380, true, M.Base.Z); Play(Any(M.Kind == Tree ? Fx.Wood : Fx.Metal), Top, 8000, .6f, .8f); } M.Spin *= -.16f; } }
			M.Mesh->SetWorldLocationAndRotation(M.Base + FVector(0, 0, 14 * FMath::Sin(M.Angle)), FQuat(M.Axis, M.Angle) * M.Rot);
		}
		const FVector Home = M.Was[0].GetLocation(); if (M.T > 6 && Unseen(Home, 9000) && Unseen(M.Base, 5000) && FVector::Dist2D(Home, Me) > 9000) { Restore(M); Items.RemoveAtSwap(I); }  // the player is gone: it stands there again
	}
	for (const auto& Q : Shoved) if (!Spots[Q.Key].bGone)
	{
		const int32 Was = Items.Num(); Knock(Q.Key, Q.Value); if (Items.Num() > Was && Items.Last().Kind == Parked) { FItem& M = Items.Last(); M.Box->SetPhysicsLinearVelocity(Q.Value * .7f + FVector(0, 0, 200)); M.Hurt.Health -= float(Q.Value.Size()) / 1300; }
	}
	Shoved.Reset();
	for (int32 I = 0; I < Scrap.Num(); ++I) if (ScrapT[I] > 0 && (ScrapT[I] -= Dt) <= 0) { Scrap[I]->SetSimulatePhysics(false); Scrap[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision); Scrap[I]->SetVisibility(false); }
	for (int32 I = Late.Num() - 1; I >= 0; --I) if ((Late[I].Key -= Dt) <= 0) { Play(Any(Fx.Boom), Late[I].Value, 60000, 1, Rand(.93f, 1.05f)); Late.RemoveAt(I); }  // sound is slower than light
	for (int32 I = 0; I < Lamps.Num(); ++I) if (Glow[I] > 0) { Glow[I] = FMath::Max(0.f, Glow[I] - Dt * (Glow[I] > .5f ? 1.6f : .45f)); Lamps[I]->SetIntensity(Glow[I] * Glow[I] * (.8f + .2f * FMath::FRand()) * 4.f * 1e6f); if (Glow[I] <= 0) Lamps[I]->SetVisibility(false); }
	{ TArray<const FCard*> Near; for (const FCard& C : Gas) if (C.bLoop && C.Size > 200) Near.Add(&C); Near.Sort([this](const FCard& A, const FCard& B) { return FVector::DistSquared(A.At, Cam) < FVector::DistSquared(B.At, Cam); }); for (int32 I = 0; I < Crackle.Num(); ++I) if (I < Near.Num()) { Crackle[I]->SetWorldLocation(Near[I]->At); if (!Crackle[I]->IsPlaying()) Crackle[I]->Play(FMath::FRand()); } else if (Crackle[I]->IsPlaying()) Crackle[I]->Stop(); }
	Smoulder(Dt); Cards(Dt);
}

FString AYerevanCrash::Report() const { int32 Down = 0, Loose = 0; for (const FItem& M : Items) (M.Box ? Loose : Down)++; return FString::Printf(TEXT("spots %d knocked %d back %d fallen %d loose %d blasts %d gas %d bits %d"), Spots.Num(), Knocked, Back, Down, Loose, Blasts, Gas.Num(), Dots.Num()); }
