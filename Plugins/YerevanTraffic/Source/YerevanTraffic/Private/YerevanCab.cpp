#include "YerevanMenu.h"
#include "Camera/CameraComponent.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "RenderCore.h"

namespace
{
	enum { Wheel, HandRight, HandLeft, ForeRight, ForeLeft, UpperRight, UpperLeft, Inside, Parts };
	constexpr float Gear = 8.5f, Most = 285, Up_ = 105, Down_ = 58, Slip = 620, Regrip = .19f;  // turns of the steering wheel per turn of the front wheels; how far it goes; how far a hand follows it upwards and downwards from its place (never both out of sight); degrees/s above which the rim runs through the hands; seconds a hand needs to a new place
	constexpr float ForeLong = 26, UpperLong = 30;
	/** The elbow of an arm from the shoulder to the wrist. */
	FVector Bend(const FVector& Wrist, const FVector& Shoulder, const FVector& Down)
	{
		const FVector D = Shoulder - Wrist; const double L = FMath::Clamp(D.Size(), 8., double(ForeLong + UpperLong) - .3); const FVector N = D.GetSafeNormal(); const double Along = (L * L + ForeLong * ForeLong - UpperLong * UpperLong) / (2 * L);
		return Wrist + N * Along + FVector::VectorPlaneProject(Down, N).GetSafeNormal() * FMath::Sqrt(FMath::Max(0., ForeLong * ForeLong - Along * Along));
	}
}

/** The driver's seat of the car that is there now. */
void AYerevanMenu::Sit()
{
	Seat.Reset(); Helm = HelmV = 0; for (FGrip& G : Grips) G = FGrip(); APawn* P = GetOwningPawn(); const int32 I = Get(TEXT("Car")); USkeletalMeshComponent* Body = P ? P->FindComponentByClass<USkeletalMeshComponent>() : nullptr; if (!Body || !Cars.IsValidIndex(I) || !Cars[I].Rim) return;
	UStaticMesh* const All[Parts] = { Cars[I].Helm.LoadSynchronous(), Driver.HandR, Driver.HandL, Driver.ForeR, Driver.ForeL, Driver.UpperR, Driver.UpperL, Cars[I].Inside.LoadSynchronous() };
	for (int32 Nr = 0; Nr < Parts; ++Nr)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(P); C->SetupAttachment(Body); C->SetMobility(EComponentMobility::Movable); C->SetStaticMesh(All[Nr]); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCanEverAffectNavigation(false); C->SetVisibility(Nr == Wheel || Nr == Inside); C->SetCastShadow(false); C->bReceivesDecals = false; C->RegisterComponent(); if (Nr != Inside) C->SetRelativeTransform(Cars[I].HelmAt); Seat.Add(C);
	}
}

/** One hand: it holds the rim and goes round with it; at the end of its reach it lets go and takes the rim further back, one hand after the other, as in real driving. When the wheel spins back by itself it runs through the open hands. */
void AYerevanMenu::Hold(FGrip& G, const FGrip& Other, float Dt)
{
	const float Turning = FMath::Abs(HelmV), End = (G.At > 0) == (&G == &Grips[1]) ? Up_ : Down_; auto Start = [&](float To) { G.Move = 0; G.From = G.At; G.To = To; };  // clockwise the left hand goes up, the right one down
	if (G.Move >= 0)
	{
		G.Move += Dt / Regrip; const float T = FMath::SmoothStep(0.f, 1.f, FMath::Min(G.Move, 1.f)); G.At = FMath::Lerp(G.From, G.To, T); G.Off = FMath::Sin(FMath::Min(G.Move, 1.f) * UE_PI); if (G.Move >= 1) G.Move = -1; return;
	}
	G.At += HelmV * Dt; G.Open = FMath::FInterpConstantTo(G.Open, Turning > Slip ? 1.f : 0.f, Dt, 9); G.Off = .22f * G.Open;
	if (Turning > Slip) G.At = FMath::FInterpTo(G.At, FMath::Clamp(G.At, -35.f, 35.f), Dt, 12);
	const bool bFree = Other.Move < 0 || Other.Move > .75f;
	if (FMath::Abs(G.At) > End && FMath::Sign(G.At) == FMath::Sign(HelmV) && Turning > 15) { if (bFree) Start(-FMath::Sign(G.At) * 38); }
	G.At = FMath::Clamp(G.At, -End - 14, End + 14);
	G.Still = Turning < 25 ? G.Still + Dt : 0; if (G.Still > (FMath::Abs(Helm) < 12 ? .25f : .7f) && FMath::Abs(G.At) > (FMath::Abs(Helm) < 12 ? 8 : 55) && bFree) { G.Still = 0; Start(FMath::Abs(Helm) < 12 ? 0 : FMath::Sign(G.At) * 20); }
}

/** The view from the driver's seat (Tab): the head gives way to every push and looks into the bend, the hands turn the wheel, the arms follow. */
void AYerevanMenu::Cab(float Dt)
{
	APawn* P = GetOwningPawn(); APlayerController* PC = GetOwningPlayerController(); const int32 I = Get(TEXT("Car")); if (!P || Seat.Num() < Parts || !Cars.IsValidIndex(I) || !IsValid(Seat[Wheel])) return; const FYerevanCar& Q = Cars[I];
	UCameraComponent* Cam = nullptr; TArray<UCameraComponent*> All; P->GetComponents(All); for (UCameraComponent* C : All) if (C->GetName().Contains(TEXT("Front"))) Cam = C; USpringArmComponent* Stick = Cam ? Cast<USpringArmComponent>(Cam->GetAttachParent()) : nullptr; const bool bNow = Cam && Cam->IsActive() && !bInGarage && !bFly;
	const UChaosWheeledVehicleMovementComponent* M = P->FindComponentByClass<UChaosWheeledVehicleMovementComponent>(); const float Turned = M && M->Wheels.Num() && M->Wheels[0] ? M->Wheels[0]->GetSteerAngle() : 0;
	const float Want = FMath::Clamp(Turned * Gear, -Most, Most); for (float Left = Dt; Left > 0; Left -= .004f) { const float H = FMath::Min(Left, .004f); HelmV += ((Want - Helm) * 900 - HelmV * 52) * H; HelmV = FMath::Clamp(HelmV, -1300.f, 1300.f); Helm += HelmV * H; if (bNow) for (int32 Nr = 0; Nr < 2; ++Nr) Hold(Grips[Nr], Grips[1 - Nr], H); }  // a wheel with some weight that follows the front wheels without a stop in the middle
	const FTransform& Base = Q.HelmAt; Seat[Wheel]->SetRelativeTransform(FTransform(FRotator(0, 0, -Helm).Quaternion()) * Base);
	if (Seat[Inside]->GetStaticMesh() && M) { Seat[Inside]->SetCustomPrimitiveDataFloat(0, FMath::Abs(M->GetForwardSpeed()) * .036f); Seat[Inside]->SetCustomPrimitiveDataFloat(1, M->GetEngineRotationSpeed()); }  // the needles
	if (bNow != bInside)
	{
		bInside = bNow; for (int32 Nr = HandRight; Nr < Inside; ++Nr) Seat[Nr]->SetVisibility(bNow); Sway = SwayV = FVector::ZeroVector; LookYaw = LookPitch = 0; Before = P->GetVelocity(); SetNearClipPlaneGlobals(bNow ? 4.f : 10.f);
		if (Stick) { Stick->TargetArmLength = 0; Stick->bEnableCameraLag = Stick->bEnableCameraRotationLag = Stick->bDoCollisionTest = false; Stick->SocketOffset = Stick->TargetOffset = FVector::ZeroVector; } if (Cam) { Cam->SetFieldOfView(90); Cam->SetRelativeTransform(FTransform::Identity); }
	}
	if (!bNow) { for (FGrip& G : Grips) G = FGrip(); for (FGrip& G : Grips) G.At = FMath::Clamp(Helm, -90.f, 90.f); return; }
	for (int32 Nr = 0; Nr < 2; ++Nr)
	{
		const FGrip& G = Grips[Nr]; const float S = Nr ? 1.f : -1.f; const FQuat Hand = FRotator(0, 0, -G.At).Quaternion(); const FVector Out(G.Off * 6.5, S * G.Off * 2.2, 0), At = Hand.RotateVector(FVector(0, S * Q.Rim, 0) + Out);
		if (UStaticMesh* Shape = (G.Move >= 0 || G.Open > .5f) ? (Nr ? Driver.OpenL : Driver.OpenR) : (Nr ? Driver.HandL : Driver.HandR)) if (Seat[HandRight + Nr]->GetStaticMesh() != Shape) Seat[HandRight + Nr]->SetStaticMesh(Shape);
		const FTransform Palm = FTransform(Hand, At) * Base; Seat[HandRight + Nr]->SetRelativeTransform(Palm);
		const float Hinge = FMath::Sign(float(Base.TransformPosition(FVector(0, S, 0)).Y - Base.GetLocation().Y)); const FVector Wrist = Palm.TransformPosition(FVector(Driver.Wrist.X, S * Driver.Wrist.Y, Driver.Wrist.Z)), Shoulder = Q.Eyes + FVector(-6 + Sway.X * .5, Hinge * 19, -23), Elbow = Bend(Wrist, Shoulder, FVector(.1, Hinge * .62, -.78));
		Seat[ForeRight + Nr]->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromXZ(Elbow - Wrist, FMath::Lerp(FVector::UpVector, Palm.TransformVector(FVector::UpVector), .6)).ToQuat(), Wrist)); Seat[UpperRight + Nr]->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromXZ(Shoulder - Elbow, FVector::UpVector).ToQuat(), Elbow));
	}
	const FTransform& X = P->GetActorTransform(); const FVector World = P->GetVelocity(), V = X.InverseTransformVectorNoScale(World); FVector Push = Dt > 0 ? X.InverseTransformVectorNoScale(Before - World) / Dt : FVector::ZeroVector; Before = World; Push = Push.GetClampedToMaxSize(1600);  // the head stays behind
	for (float Left = Dt; Left > 0; Left -= .008f) { const float H = FMath::Min(Left, .008f); SwayV += (Push * .35 - Sway * 190 - SwayV * 20) * H; Sway += SwayV * H; }
	float MX_ = 0, MY_ = 0; if (Page == Driving) { PC->GetInputMouseDelta(MX_, MY_); MX_ += PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX) * 60 * Dt; } if (FMath::Abs(MX_) + FMath::Abs(MY_) > .02f) LookT = 1.5f; else LookT -= Dt;
	LookYaw = FMath::Clamp(LookYaw + MX_ * 1.6f, -130.f, 130.f); LookPitch = FMath::Clamp(LookPitch + MY_ * 1.2f, -40.f, 35.f); if (LookT < 0) { const float Nr = FMath::Exp(-Dt * 4); LookYaw *= Nr; LookPitch *= Nr; }
	const FVector Rim_ = Base.GetLocation() - Q.Eyes; const float Down = -10 - .8f * FMath::Max(0.f, FMath::RadiansToDegrees(FMath::Atan2(float(-Rim_.Z), float(Rim_.X))) - 30);  // over the bus's flat wheel one looks further down
	if (Stick) Stick->SetRelativeLocationAndRotation(Q.Eyes + FVector(FMath::Clamp(Sway.X, -7., 5.), FMath::Clamp(Sway.Y, -6., 6.), FMath::Clamp(Sway.Z, -3., 3.)), FRotator(Down + LookPitch - FMath::Clamp(float(Sway.X) * .3f, -2.f, 2.f), LookYaw + FMath::Clamp(Helm * .038f, -12.f, 12.f) * FMath::Clamp(float(V.X) / 400, 0.f, 1.f), FMath::Clamp(float(Sway.Y) * .5f, -3.f, 3.f)));
}

/** The view from behind: low and close; with speed it opens up, drops, trembles; it falls back when the car pulls and comes near when it brakes, leans with the bends. Nothing here touches the car. */
void AYerevanMenu::Chase(float Dt)
{
	const APawn* P = GetOwningPawn(); if (!P || bInGarage || bInside || Dt <= 0) return;
	if (ChaseOf != P) { ChaseOf = P; ChaseArm = nullptr; ChaseCam = nullptr; for (UActorComponent* C : P->GetComponents()) { if (C->GetName().StartsWith(TEXT("BackSpringArm"))) ChaseArm = Cast<USpringArmComponent>(C); if (C->GetName().StartsWith(TEXT("BackCamera"))) ChaseCam = Cast<UCameraComponent>(C); } ChaseV = FVector::ZeroVector; }
	USpringArmComponent* Arm = ChaseArm.Get(); UCameraComponent* Cam = ChaseCam.Get(); if (!Arm || !Cam || !Cam->IsActive()) return; const USpringArmComponent* Own = CastChecked<USpringArmComponent>(Arm->GetArchetype()); const float Large = Own->TargetArmLength > 1000 ? 1.f : 0.f;  // the bus stays as it is
	const FTransform& X = P->GetActorTransform(); const FVector World = P->GetVelocity() / 100, V = X.InverseTransformVectorNoScale(World), A = (X.InverseTransformVectorNoScale(World - ChaseV) / Dt).GetClampedToMaxSize(25); ChaseV = World; ChaseA = FMath::Lerp(ChaseA, A, 1 - FMath::Exp(-Dt * 5)); const float Kmh = float(V.Size()) * 3.6f, Fast = FMath::Clamp(Kmh / 210, 0.f, 1.f), Quick = Fast * (2 - Fast), T = GetWorld()->GetTimeSeconds();
	const int32 S = Get(TEXT("Camera")); const float Size_ = Own->TargetArmLength * (S == 0 ? .70f : S == 1 ? .84f : 1.15f) * FMath::Lerp(1.f, 1.2f, Large), Wide_ = 76 + 24 * Quick + FMath::Clamp(float(ChaseA.X) * .35f, -2.f, 4.f), Same = FMath::Tan(FMath::DegreesToRadians(38.f)) / FMath::Tan(FMath::DegreesToRadians(Wide_ / 2));  // the car keeps its size on the screen while the street opens up
	ChaseFov = FMath::Lerp(ChaseFov, Wide_, 1 - FMath::Exp(-Dt * 4)); Cam->SetFieldOfView(ChaseFov);
	Arm->TargetArmLength = FMath::FInterpTo(Arm->TargetArmLength, Size_ * FMath::Lerp(1.f, Same, .82f) + FMath::Clamp(float(ChaseA.X) * 5, -45.f, 55.f), Dt, 5); Arm->SocketOffset.Z = Own->SocketOffset.Z * FMath::Lerp(FMath::Lerp(.86f, .62f, Quick), 1.f, Large); Arm->CameraRotationLagSpeed = 3.2f; Arm->bEnableCameraRotationLag = Black < 1; Arm->CameraLagSpeed = 13;
	auto Noise = [T](float F, float O) { return FMath::PerlinNoise1D(T * F + O); }; const float Rough = .25f * Quick + 1.1f * Fast * Fast + FMath::Min(1.f, FMath::Abs(float(ChaseA.Z)) * .05f);
	Cam->SetRelativeLocation(FVector(0, Noise(7, 3) * 1.6f, Noise(9, 11) * 1.8f) * Rough); Cam->SetRelativeRotation(FRotator(FMath::Lerp(-5.f + 1.0f * Quick, -7.f, Large) + Noise(11, 5) * .28f * Rough, Noise(8, 21) * .24f * Rough + FMath::Clamp(Helm * .012f, -3.f, 3.f) * FMath::Min(1.f, Kmh / 60), FMath::Clamp(float(ChaseA.Y) * -.14f, -1.7f, 1.7f) + Noise(10, 33) * .22f * Rough));
}
