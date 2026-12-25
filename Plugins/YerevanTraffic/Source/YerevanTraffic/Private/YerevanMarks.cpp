#include "YerevanMarks.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriftCar.h"
#include "ChaosVehicleWheel.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"

static TAutoConsoleVariable<int32> CVarMarks(TEXT("yvn.Marks"), 1, TEXT("Rubber on the road: 0 off, 1 on."));

namespace
{
	constexpr int32 MarkPoints = 96, MarkPieces = 40;  // points of one piece of line, pieces: the oldest is used again
	constexpr float Step = 28;                                  // cm between two points of a line
	float Ramp(float X, float A, float B) { return FMath::SmoothStep(0.f, 1.f, (X - A) / (B - A)); }
}

AYerevanMarks::AYerevanMarks()
{
	PrimaryActorTick.bCanEverTick = true; PrimaryActorTick.TickGroup = TG_PostUpdateWork;  // after the car and the camera have moved
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Rubber = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Rubber"));
	Rubber->SetupAttachment(RootComponent); Rubber->SetCollisionEnabled(ECollisionEnabled::NoCollision); Rubber->SetCastShadow(false); Rubber->bHiddenInSceneCapture = true; Rubber->bUseAsyncCooking = true; Rubber->bAffectDistanceFieldLighting = false;
	Rubber->TranslucencySortPriority = -20;
}

void AYerevanMarks::Setup(UMaterialInterface* Mark)
{
	TArray<int32> T; TArray<FProcMeshTangent> None; for (int32 I = 0; I < MarkPoints - 1; ++I) T.Append({ I * 2, I * 2 + 1, I * 2 + 3, I * 2, I * 2 + 3, I * 2 + 2 });
	Chunks.SetNum(MarkPieces);
	for (int32 I = 0; I < MarkPieces; ++I)
	{
		FChunk& C = Chunks[I]; C.P.Init(FVector::ZeroVector, MarkPoints * 2); C.N.Init(FVector::UpVector, MarkPoints * 2); C.U.Init(FVector2D::ZeroVector, MarkPoints * 2); C.C.Init(FLinearColor(0, 0, 0, 0), MarkPoints * 2);
		Rubber->CreateMeshSection_LinearColor(I, C.P, T, C.N, C.U, C.C, None, false); Rubber->SetMaterial(I, Mark);
	}
}

/** The next point of a line; the rest of the piece waits, folded up, at the same spot. */
void AYerevanMarks::Point(FTyre& T, const FVector& At, const FVector& Side, const FVector& Up, float Half, float Dark)
{
	if (T.Chunk < 0 || T.Next >= MarkPoints)
	{
		const FTyre Old = T; const int32 Was = T.Chunk; T.Chunk = Newest; Newest = (Newest + 1) % MarkPieces; T.Next = 0; T.Way = 0; for (FTyre& Q : Tyres) if (&Q != &T && Q.Chunk == T.Chunk) { Q.Chunk = -1; Q.bLine = false; }
		if (Was >= 0 && Old.bLine) { const FChunk& A = Chunks[Was]; FChunk& B = Chunks[T.Chunk]; const int32 L = MarkPoints * 2 - 2; for (int32 K = 0; K < 2; ++K) { B.P[K] = A.P[L + K]; B.N[K] = A.N[L + K]; B.U[K] = FVector2D(A.U[L + K].X, 0); B.C[K] = A.C[L + K]; } T.Next = 1; }
	}
	FChunk& C = Chunks[T.Chunk];
	for (int32 I = T.Next; I < MarkPoints; ++I) for (int32 K = 0; K < 2; ++K)
	{
		const int32 J = I * 2 + K; C.P[J] = At + Side * (K ? Half : -Half) + Up; C.N[J] = Up; C.U[J] = FVector2D(K, T.Way / 100); C.C[J] = FLinearColor(0, 0, Half / 50, I == T.Next ? Dark : 0);
	}
	++T.Next; Dirty.Add(T.Chunk); T.Last = At;
}

void AYerevanMarks::Rub(FTyre& T, const FVector& At, const FVector& Up, float Half, float Dark)
{
	const FVector Move = At - T.Last; const float Far = Move.Size();
	if (T.bLine && Far > 400) T.bLine = false;  // put somewhere else
	if (!T.bLine) { if (Dark < .06f) return; const FVector Side = Car->GetActorRightVector(); if (T.Chunk >= 0 && T.Next) Point(T, T.Last, Side, Up, Half, 0);  // a line that was cut short ends there: all points of a piece are joined
		T.bLine = true; T.Fade = 0; Point(T, At, Side, Up, Half, 0); return; }
	if (Far < Step) return;
	const FVector Side = FVector::CrossProduct(Up, Move).GetSafeNormal(); T.Way += Far; Laid += Far; T.Fade += (Dark - T.Fade) * .6f; const bool bEnd = Dark < .04f && T.Fade < .06f;
	Point(T, At, Side, Up, Half, bEnd ? 0 : T.Fade); if (bEnd) T.bLine = false;
}

void AYerevanMarks::Tick(float Dt)
{
	Super::Tick(Dt); Dt = FMath::Min(Dt, .1f);
	const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0); UChaosWheeledVehicleMovementComponent* M = P ? P->FindComponentByClass<UChaosWheeledVehicleMovementComponent>() : nullptr;
	if (Car != P) { Car = P; Tyres.Reset(); }
	const bool bMarks = CVarMarks.GetValueOnGameThread() != 0; if (Rubber->IsVisible() != bMarks) Rubber->SetVisibility(bMarks);
	const USkeletalMeshComponent* Body = P ? P->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (Body && M && M->Wheels.Num() && M->GetNumWheels() == M->Wheels.Num())
	{
		Tyres.SetNum(M->Wheels.Num()); const FVector Up = P->GetActorUpVector(); const float Weight = FMath::Sqrt(M->Mass * 9.81f / M->Wheels.Num() * 3190);  // N; heavier cars have bigger tyres, which take more: the square root, 1300 kg = as it is
		for (int32 I = 0; I < Tyres.Num(); ++I)
		{
			FTyre& T = Tyres[I]; const FWheelStatus& S = M->GetWheelState(I); const UChaosVehicleWheel* W = M->Wheels[I]; if (!W) continue;
			const float Long = S.SlipMagnitude / 100, Wide = S.SkidMagnitude / 100, Rubs = S.bInContact ? FMath::Sqrt(Long * Long + Wide * Wide) : 0, Power = Weight * Rubs / 1000;  // m/s; kW of friction
			T.Heat = FMath::Clamp(T.Heat + (Power / 28 - T.Heat * 1.1f) * Dt, 0.f, 1.6f); if (!S.bInContact) { T.bLine = false; continue; }
			const FVector Fwd = P->GetActorForwardVector().RotateAngleAxis(W->GetSteerAngle(), Up), Hub = Body->GetSocketLocation(M->WheelSetups[I].BoneName);
			// under the wheel as it is drawn now: the contact point itself is one picture old, which lies beside the tyre in a slide
			const FVector At = Hub - Up * ((Hub - S.ContactPoint) | Up);
			// rubber: as wide as the tyre when it rolls or spins straight on, broader and thinner sideways
			if (bMarks)
			{
				const FVector Dir = (At - T.Last).GetSafeNormal(); const float Cross = T.bLine ? FMath::Abs(Dir | FVector::CrossProduct(Up, Fwd)) : 0, Half = .5f * (W->WheelWidth * .86f * FMath::Sqrt(1 - FMath::Min(Cross * Cross, 1.f)) + (W->WheelWidth * .45f + 6) * Cross);
				Rub(T, At, Up, Half, Drift::Paints(Long, Wide, P->GetVelocity().Size() / 100) * Ramp(Power, 2, 11) * (.7f + .3f * FMath::Min(T.Heat, 1.f)));
			}
			else T.bLine = false;
		}
	}
	for (int32 I : Dirty) { const FChunk& C = Chunks[I]; Rubber->UpdateMeshSection_LinearColor(I, C.P, C.N, C.U, C.C, {}, false); } Dirty.Reset();
}
