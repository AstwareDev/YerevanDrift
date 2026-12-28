#include "YerevanTraffic.h"
#include "ChaosVehicleMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, YerevanTraffic)
DEFINE_LOG_CATEGORY_STATIC(LogTraffic, Log, All);

/** How far a wheel is seen to turn in one picture: with more than about 17 degrees spokes smear, stand still or run backwards. */
static float Rolls(float A) { return FMath::Clamp(A, -.3f, .3f); }

static TAutoConsoleVariable<int32> CVarTraffic(TEXT("yvn.Traffic"), 40, TEXT("How many cars and buses drive around."));

namespace  // centimetres and seconds
{
	constexpr float Wide = 82.f, WideBus = 118.f;       // an outline closer than this to the line of travel = in the way (half the own width, nearly)
	constexpr float Pull = 215.f, Slow = 260.f, Panic = 850.f;  // accelerations
	constexpr float Near = 6000.f, Far = 26000.f, Gone = 32000.f;
	FVector Right(const FVector& F) { return FVector(-F.Y, F.X, 0).GetSafeNormal(); }
}

AYerevanTraffic::AYerevanTraffic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

bool AYerevanTraffic::Load()
{
	TArray<uint8> Raw;
	if (!FFileHelper::LoadFileToArray(Raw, *(FPaths::ProjectContentDir() / TEXT("Yerevan/Traffic/net.bin"))) || Raw.Num() < 20) return false;
	const int32* H = reinterpret_cast<const int32*>(Raw.GetData());
	const int64 Want = 20 + int64(H[1]) * sizeof(FLane) + int64(H[2]) * sizeof(FPt) + (int64(H[3]) + H[4]) * 4;
	if (H[0] != 0x59545247 || Raw.Num() != Want) return false;
	const uint8* D = Raw.GetData() + 20;
	auto Take = [&D](auto& Out, int32 N) { Out.SetNumUninitialized(N); FMemory::Memcpy(Out.GetData(), D, N * Out.GetTypeSize()); D += N * Out.GetTypeSize(); };
	Take(Lanes, H[1]); Take(Pts, H[2]); Take(Succ, H[3]); Take(Conf, H[4]);
	Held.Init(0, Lanes.Num());
	return true;
}

void AYerevanTraffic::BeginPlay()
{
	Super::BeginPlay();
	Models.RemoveAll([](const FTrafficModel& M) { return !M.Mesh; });
	if (Models.IsEmpty() || !Load()) { UE_LOG(LogTraffic, Error, TEXT("no traffic: cars or net.bin missing")); SetActorTickEnabled(false); return; }
	for (TObjectPtr<UInstancedStaticMeshComponent>* I : { &LampSet, &DigitSet })
	{
		*I = NewObject<UInstancedStaticMeshComponent>(this); (*I)->SetupAttachment(RootComponent); (*I)->SetCollisionEnabled(ECollisionEnabled::NoCollision); (*I)->SetCastShadow(false); (*I)->NumCustomDataFloats = 2;
		(*I)->SetStaticMesh(I == &LampSet ? LampMesh : DigitMesh); (*I)->SetCullDistances(0, I == &LampSet ? 60000 : 12000); (*I)->RegisterComponent();
	}
	TArray<FTransform> Three, One; for (const FTransform& T : HeadAt) { for (const float Z : { 38.f, 0.f, -38.f }) Three.Add(FTransform(T.GetRotation(), T.TransformPosition(FVector(0, 0, Z)), T.GetScale3D())); One.Add(FTransform(T.GetRotation(), T.TransformPosition(FVector(0, 0, 76)), T.GetScale3D())); }
	LampSet->AddInstances(Three, false, true); DigitSet->AddInstances(One, false, true); Shown.Init(-1, HeadAt.Num());
	Cars.SetNum(Count);
	for (FCar& C : Cars)
	{
		auto Add = [this](auto* K, USceneComponent* To) { K->SetupAttachment(To); K->SetMobility(EComponentMobility::Movable); return K; };
		C.Box = Add(NewObject<UBoxComponent>(this), RootComponent); C.Box->SetUsingAbsoluteLocation(true); C.Box->SetUsingAbsoluteRotation(true);
		C.Box->SetCollisionProfileName(TEXT("BlockAllDynamic")); C.Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);  // the camera behind the player does not jump because of them
		 C.Box->SetCanEverAffectNavigation(false); C.Box->RegisterComponent();
		C.Mesh = Add(NewObject<UStaticMeshComponent>(this), C.Box); C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); C.Mesh->RegisterComponent();
		C.Shade = Add(NewObject<UStaticMeshComponent>(this), C.Mesh); C.Shade->SetCollisionEnabled(ECollisionEnabled::NoCollision); C.Shade->SetCastShadow(false); C.Shade->SetStaticMesh(ShadowMesh); C.Shade->RegisterComponent();
		for (UAudioComponent** A : { &C.Sound, &C.Horn })
		{
			*A = NewObject<UAudioComponent>(this); (*A)->SetupAttachment(C.Box); (*A)->bAutoActivate = false; (*A)->bOverrideAttenuation = true;
			(*A)->AttenuationOverrides.bSpatialize = true; (*A)->AttenuationOverrides.AttenuationShapeExtents = FVector(250); (*A)->AttenuationOverrides.FalloffDistance = A == &C.Horn ? 9000 : 4200; (*A)->AttenuationOverrides.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			(*A)->SetSound(A == &C.Horn ? HornSound : DriveSound); (*A)->RegisterComponent();
		}
		Hide(C);
	}
}

void AYerevanTraffic::Hide(FCar& C)
{
	Release(C);
	C.bOn = C.bCrash = C.bBack = false;
	C.Box->SetSimulatePhysics(false); C.Box->SetCollisionEnabled(ECollisionEnabled::NoCollision); C.Box->SetVisibility(false, true); C.Sound->Stop();
	if (C.Hurt.Burn >= 0 || C.Hurt.bWreck) if (AYerevanCrash* X = AYerevanCrash::Get(this)) X->Forget(C.Mesh); C.Hurt = FHurt();
}

/** From here on the car is a loose object. */
void AYerevanTraffic::Loosen(FCar& C, float Knock)
{
	if (!C.bCrash)
	{
		Release(C); C.bCrash = true; C.bBack = false; C.CrashT = 0; C.Pass = C.Off = C.OffTo = C.Slip = C.SideIn = 0; C.Wait = .8f + FMath::FRand() * .8f + FMath::Min(Knock / 900.f, 2.5f); C.Sound->Stop(); C.Box->SetSimulatePhysics(true); C.Box->SetMassOverrideInKg(NAME_None, Models[C.Model].Mass); C.Box->SetCenterOfMass(FVector(0, 0, -C.Lift * .45f)); C.Box->SetPhysicsLinearVelocity(C.Vel); C.Box->SetAngularDamping(.6f); C.Box->SetLinearDamping(.15f);
		C.Mesh->SetCustomPrimitiveDataFloat(10, 1);
	}
	if (AYerevanCrash* X = AYerevanCrash::Get(this)) X->Suffer(C.Hurt, C.Box, C.Mesh, Knock * (C.bBus ? .45f : 1.f), 0);
}

void AYerevanTraffic::Pressure(const FVector& At, float Radius)
{
	for (FCar& C : Cars) if (C.bOn)
	{
		const FVector To = C.Pos - At; const float F = 1 - float(To.Size()) / Radius; if (F <= 0 || To.Size() < 60) continue; Loosen(C, 0); C.Hurt.Health -= F * .8f; C.Hurt.Last = FVector::ZeroVector;
		C.Box->SetPhysicsLinearVelocity(C.Box->GetPhysicsLinearVelocity() + (To.GetSafeNormal2D() * 700 + FVector(0, 0, 380)) * F * (C.bBus ? .25f : 1.f));
	}
}

/** For tests: the nearest car that is no bus is hit this hard (cm/s). */
void AYerevanTraffic::Hurt(const FVector& At, float Knock)
{
	FCar* Best = nullptr; for (FCar& C : Cars) if (C.bOn && !C.bBus && (!Best || FVector::Dist(C.Pos, At) < FVector::Dist(Best->Pos, At))) Best = &C;
	if (Best) Loosen(*Best, Knock);
}

void AYerevanTraffic::Clear(const FVector& At, float Radius) { for (FCar& C : Cars) if (C.bOn && FVector::Dist(C.Pos, At) < Radius) Hide(C); }

void AYerevanTraffic::Release(FCar& C) { if (C.Held >= 0) { --Held[C.Held]; C.Held = -1; } }

bool AYerevanTraffic::Seen(const FVector& P) const { const FVector D = P - Cam; return D.Size() < 14000 && (D.GetSafeNormal() | CamFwd) > .45f; }

/** Point, direction and speed limit so many cm ahead of (or behind) the middle of the car, along its route. */
void AYerevanTraffic::Sample(const FCar& C, float Ahead, FVector& P, FVector& T, float& Speed) const
{
	int32 I = C.At; float S = C.S + Ahead;
	while (S < 0 && I > 0) S += Len(C.Route[--I]);
	while (S > Len(C.Route[I]) && I + 1 < C.Route.Num()) S -= Len(C.Route[I++]);
	const FLane& L = Lanes[C.Route[I]]; const FPt* A = &Pts[L.First];
	const int32 K = FMath::Clamp(Algo::UpperBoundBy(MakeArrayView(A, L.Num), S, &FPt::S), 1, L.Num - 1);
	const FPt &Q = A[K - 1], &R = A[K]; const float Long = FMath::Max(R.S - Q.S, 1.f), U = (S - Q.S) / Long; const FVector VQ(Q.X, Q.Y, Q.Z), VR(R.X, R.Y, R.Z), D = (VR - VQ) / Long; Speed = FMath::Lerp(Q.V, R.V, FMath::Clamp(U, 0.f, 1.f));
	if (U <= 0 || U >= 1) { T = D.GetSafeNormal(); P = VQ + D * (U * Long); return; }  // beyond the ends it goes straight on
	auto Way = [&](int32 I) { const FPt &B = A[FMath::Max(I - 1, 0)], &E = A[FMath::Min(I + 1, L.Num - 1)]; return FVector(E.X - B.X, E.Y - B.Y, E.Z - B.Z) / FMath::Max(E.S - B.S, 1.f); };
	const FVector MQ = Way(K - 1) * Long, MR = Way(K) * Long; const float U2 = U * U, U3 = U2 * U;  // a curve through the points, not a chain of straight pieces
	P = VQ * (2 * U3 - 3 * U2 + 1) + MQ * (U3 - 2 * U2 + U) + VR * (3 * U2 - 2 * U3) + MR * (U3 - U2); T = ((VQ - VR) * (6 * U2 - 6 * U) + MQ * (3 * U2 - 4 * U + 1) + MR * (3 * U2 - 2 * U)).GetSafeNormal();
}

void AYerevanTraffic::Extend(FCar& C)
{
	while (C.At > 2) { C.Route.RemoveAt(0); --C.At; }
	float Rest = -C.S; for (int32 I = C.At; I < C.Route.Num(); ++I) Rest += Len(C.Route[I]);
	while (Rest < 14000)
	{
		const FLane& L = Lanes[C.Route.Last()]; float Sum = 0, Pick; int32 Next = Succ[L.Succ];
		auto Weight = [this, &C](int32 K) { return C.bBus ? float(Lanes[K].Bus) : 1.f + Lanes[Succ[Lanes[K].Succ]].Rank; };  // rather along the big streets, buses where they fit longest
		for (int32 I = 0; I < L.NumSucc; ++I) Sum += Weight(Succ[L.Succ + I]);
		Pick = FMath::FRand() * Sum;
		for (int32 I = 0; I < L.NumSucc && Pick > 0; ++I) { Next = Succ[L.Succ + I]; Pick -= Weight(Next); }
		C.Route.Add(Next); Rest += Len(Next);
	}
}

/** Do two outlines (length by width) come closer than Room within the given time? */
bool AYerevanTraffic::Touch(const FBody& A, const FBody& B, float Room, float Time)
{
	const FVector D = B.Pos - A.Pos + (B.Vel - A.Vel) * Time, RA = Right(A.Fwd), RB = Right(B.Fwd);
	if (FMath::Abs(D.Z) > 220) return false;
	for (const FVector& X : { A.Fwd, RA, B.Fwd, RB })
		if (FMath::Abs(D | X) > A.Half * FMath::Abs(A.Fwd | X) + A.Side * FMath::Abs(RA | X) + B.Half * FMath::Abs(B.Fwd | X) + B.Side * FMath::Abs(RB | X) + Room) return false;
	return true;
}

/** Every crossing runs through its phases for itself: green (blinking for the last 3 s), 3 s yellow, 2 s red for everybody, of which the next ones see red and yellow. */
AYerevanTraffic::ELight AYerevanTraffic::Light(int32 Sig, float* Left) const
{
	if (Sig < 0) return Dark;
	const int32 N = (Sig / 4) % 4, Me = Sig % 4; const float Long[] = { 26, 17, 17 }; float Round = 0, From = 0; for (int32 I = 0; I < N; ++I) { if (I == Me) From = Round; Round += Long[I] + 5; }
	const float T = FMath::Fmod(float(GetWorld()->GetTimeSeconds()) + (Sig / 16) * 11.3f - From + Round * 2, Round), Go = Long[Me];
	if (Left) *Left = T < Go ? Go - T : Round - T;
	return T < Go - 3 ? Green : T < Go ? Blinking : T < Go + 3 ? Yellow : T > Round - 1.5f ? RedYellow : Red;
}

/** Does this driver stop at the light? On yellow only if that still works without a full braking. */
bool AYerevanTraffic::Stops(const FCar& C, int32 Curve, float Dist) const
{
	const ELight L = Light(Lanes[Curve].Sig);
	return Dist > -60 && (L == Red || L == RedYellow || (L == Yellow && Dist > C.V * C.V / 700));
}

void AYerevanTraffic::Lamps()
{
	for (int32 I = 0; I < HeadAt.Num() && LampSet; ++I)
	{
		float Left = 0; const ELight L = Light(HeadSig[I], &Left); const int32 Sec = L == Yellow ? 0 : FMath::CeilToInt(Left); const bool bNow = L != Blinking || FMath::Frac(Left * 1.25f) < .5f; const int32 Look = L * 200 + Sec * 2 + bNow;
		if (Look == Shown[I] || (Shown[I] >= 0 && FVector::DistSquared(HeadAt[I].GetLocation(), Cam) > FMath::Square(65000.))) continue;
		Shown[I] = Look; const bool On[] = { L == Red || L == RedYellow, L == Yellow || L == RedYellow, (L == Green || L == Blinking) && bNow };
		for (int32 K = 0; K < 3; ++K) { LampSet->SetCustomDataValue(I * 3 + K, 0, On[K], true); LampSet->SetCustomDataValue(I * 3 + K, 1, K, true); }
		DigitSet->SetCustomDataValue(I, 0, Sec, true); DigitSet->SetCustomDataValue(I, 1, L == Green || L == Blinking ? 2 : 0, true);
	}
}

bool AYerevanTraffic::MayEnter(FCar& C, int32 Curve, float Dist) const
{
	const FLane& L = Lanes[Curve]; const int32 Out = Succ[L.Succ]; const bool bPatient = C.Still < 8;
	for (const FCar& O : Cars)
	{
		if (&O == &C || !O.bOn || O.bCrash || O.bBack) continue;
		const int32 On = O.Route[O.At];
		if (On == C.Route[C.At] && O.S > C.S && O.Held < 0) return false;  // the queue goes in order, otherwise two queues block each other
		if (O.V < 200 && ((On == Out && O.S < C.Half * 2 + O.Half + 150) || (Lanes[On].Curve && Succ[Lanes[On].Succ] == Out))) return false;  // never stop in the middle of a junction
	}
	C.bAsk = true;  // only the others are in the way now
	const float Mine = (Dist + Len(Curve)) / FMath::Max(C.V, 450.f) + 1;
	for (int32 I = 0; I < L.NumConf; ++I)
	{
		const int32 K = Conf[L.Conf + I];
		if (Held[K] > 0) return false;
		for (const FCar& O : Cars)
		{
			if (&O == &C || !O.bOn || O.bCrash || O.bBack || O.At + 1 >= O.Route.Num() || O.Route[O.At + 1] != K || Stops(O, K, Len(O.Route[O.At]) - O.S - O.Half)) continue;
			const int32 From = O.Route[O.At]; if (O.bAsk && O.Still > 8 && O.Still > C.Still) return false;  // who waits longest goes first
			const int32 Rank = L.Sig >= 0 && Lanes[K].Sig >= 0 ? 0 : Lanes[From].Rank - Lanes[C.Route[C.At]].Rank;  // with lights nobody has the bigger street
			const bool bFirst = Rank > 0 || (Rank == 0 && L.Turn == 1 && Lanes[K].Turn != 1);  // who turns left lets the others pass
			if (bPatient && bFirst && O.V > 150 && (Len(From) - O.S) / O.V < Mine) return false;
		}
	}
	return true;
}

/** Is there room in the lane beside this one? bGo: changes to it. */
bool AYerevanTraffic::Side(FCar& C, int32 To, bool bGo)
{
	if (To < 0 || (C.bBus && !Lanes[To].Bus) || FMath::Abs(C.Off) > 80) return false;  // finishes one lane change before the next
	const FLane& L = Lanes[To]; int32 Best = L.First; double D = 1e30;
	for (int32 I = L.First; I < L.First + L.Num; ++I) { const double Q = FVector::DistSquared2D(FVector(Pts[I].X, Pts[I].Y, 0), C.Pos); if (Q < D) { D = Q; Best = I; } }
	if (Best >= L.First + L.Num - 1 || Len(To) - Pts[Best].S < 3500) return false;
	const FVector P(Pts[Best].X, Pts[Best].Y, Pts[Best].Z), T = FVector(Pts[Best + 1].X - Pts[Best].X, Pts[Best + 1].Y - Pts[Best].Y, 0).GetSafeNormal();
	if ((T | C.Fwd.GetSafeNormal2D()) < .97f || FMath::Abs((C.Pos - P) | Right(T)) > 520) return false;  // the lanes part here
	for (const FBody& B : Bodies)
	{
		const FVector R = B.Pos - P; const double U = R | T, W = FMath::Abs(R | Right(T)), Close = FMath::Max(0., (B.Vel | T) - C.V) * (B.Car < 0 ? 5 : 3.5) + (B.Car < 0 ? 900 : 150);  // nobody has to brake for him, the player least of all
		if (B.Car == int32(&C - Cars.GetData())) continue;
		const bool bThere = Cars.IsValidIndex(B.Car) && !Cars[B.Car].bCrash && Cars[B.Car].Route[Cars[B.Car].At] == To;  // also one that is just coming over from the other side
		if ((W < 190 || bThere) && FMath::Abs(R.Z) < 250 && U > -(C.Half + B.Half + 250 + Close) && U < (B.Vel.Size() < 100 ? 2500 : C.Half + B.Half + 350)) return false;
	}
	if (!bGo) return true;
	Release(C);
	C.Route = { To }; C.At = 0; C.S = Pts[Best].S + ((C.Pos - P) | T); C.Off = (C.Pos - P) | Right(T); C.OffTo = 0; C.Blocked = 0; C.Calm = 14; Extend(C);
	return true;
}

/** Is the other side of the road free for driving round something that does not move? */
bool AYerevanTraffic::RoomToPass(const FCar& C, float Dist, float To) const
{
	FVector P, T, Last = C.Pos + FVector(0, 0, 80); float V; FCollisionQueryParams Q; Q.AddIgnoredComponent(C.Box);
	for (float D = C.Half + 100; D < Dist + 1200; D += 250)
	{
		Sample(C, D, P, T, V); P += FVector(0, 0, 80) + Right(T) * To; FHitResult H;
		if (GetWorld()->SweepSingleByChannel(H, Last, P, FQuat::Identity, ECC_Vehicle, FCollisionShape::MakeSphere(C.bBus ? 90 : 55), Q)) return false;
		Last = P;
		for (const FBody& B : Bodies) { const FVector R = B.Pos - P; if (B.Vel.Size() > 100 && R.Size2D() < 2500 && FMath::Abs(R | Right(T)) < 250 && (B.Vel | T) < 0) return false; }  // somebody is coming
	}
	return true;
}

void AYerevanTraffic::Drive(FCar& C, int32 Me, float Dt)
{
	Extend(C);  // every frame: a street can be longer than the part of the route planned ahead
	const float Look = FMath::Clamp(C.V * C.V / 600 + C.V * 1.6f + 1200, 1500.f, 9000.f); float Want = 1e6f, Gap = 1e6f, Lead = 0; int32 By = -2; FVector P, T; float V;  // By: -2 nobody, -1 the player, else a car
	TArray<const FBody*, TInlineAllocator<16>> Around;
	for (const FBody& B : Bodies) { const FVector D = B.Pos - C.Pos; if (B.Car != Me && D.Size2D() < Look + 600 && (D | C.Fwd) > -400 && FMath::Abs(D.Z) < 1200) Around.Add(&B); }
	for (float D = C.Half; D < C.Half + Look && Gap > 1e5f; D += 150)
	{
		Sample(C, D, P, T, V); const float Away = D - C.Half; Want = FMath::Min(Want, FMath::Sqrt(FMath::Square(V * C.Temper) + 2 * 200 * Away)); P += Right(T) * (C.Pass > 0 ? C.OffTo : C.Off);
		for (const FBody* B : Around)
			{
				const bool bCross = FMath::Abs(B->Vel | Right(T)) > 150;  // comes across: where will it be when this car is there?
				const FVector R = B->Pos + (bCross ? B->Vel * FMath::Min(Away / FMath::Max(C.V, 300.f), 1.8f) : FVector::ZeroVector) - P; const double U = FMath::Max(FMath::Abs(R | B->Fwd) - B->Half, 0.), W = FMath::Max(FMath::Abs(R | Right(B->Fwd)) - B->Side, 0.);
				if (FMath::Abs(R.Z) < 250 && U * U + W * W < FMath::Square(C.bBus ? WideBus : Wide)) { const float G = FMath::Max(Away - 60, 1.f); if (G < Gap) { Gap = G; Lead = FMath::Max(0., B->Vel | T); By = B->Car; } }
			}
	}
	if (C.bBus) Want = FMath::Min(Want, 1350.f);
	if (C.Pass > 0) Want = FMath::Min(Want, 420.f);
	// the junction ahead: go only when nobody is in the way, otherwise wait at the end of the lane
	const int32 Lane = C.Route[C.At]; bool bWait = false; C.bAsk = false;
	if (!Lanes[Lane].Curve && C.Route.IsValidIndex(C.At + 1))
	{
		const int32 Next = C.Route[C.At + 1]; const float End = Len(Lane) - C.S - C.Half;
		const bool bRed = Stops(C, Next, End); if (bRed && C.Held == Next) Release(C);
		if (C.Held != Next && End < C.V * C.V / 480 + 900)
		{
			if (End < -C.Half || (!bRed && MayEnter(C, Next, FMath::Max(End, 0.f)))) { Release(C); C.Held = Next; ++Held[Next]; }
			else if (End - 40 < Gap) { Gap = FMath::Max(End - 40, 1.f); Lead = 0; By = -2; bWait = true; }
		}
	}
	// intelligent driver model (Treiber): free road term and distance term
	const bool bStands = By == -1 ? Lead < 30 : By >= Cars.Num() || (By >= 0 && (Cars[By].bCrash || Cars[By].bBack));  // stays further back, so that there is room to steer round it
	const float Star = (bStands ? 850 : 200) + FMath::Max(0.f, C.V * 1.3f / C.Temper + C.V * (C.V - Lead) / (2 * FMath::Sqrt(Pull * Slow)));
	const float Free = FMath::Max(1 - FMath::Pow(C.V / FMath::Max(Want, 50.f), 4), -300 / Pull);
	const float Push = C.bBus ? Pull * .5f : Pull, Goal = FMath::Clamp(Push * C.Temper * (Free - FMath::Square(Star / FMath::Max(Gap, 10.f))), -Panic, Push * C.Temper);
	C.A = FMath::FInterpConstantTo(C.A, Goal, Dt, Goal < -380 ? 5000.f : 650.f);  // no jerks, unless it gets serious
	C.V = FMath::Max(0.f, C.V + C.A * Dt); if (C.V < 8 && C.A < 0) C.V = 0;
	C.S += C.V * Dt; C.Still = C.V < 30 ? C.Still + Dt : 0; C.HornIn -= Dt; C.Calm -= Dt;
	// somebody slow or standing in front: other lane, or round it; the player gets the horn
	C.Blocked = By > -2 && !bWait && Gap < 1200 + C.V * 1.8f && Lead < Want * .8f ? C.Blocked + Dt : 0;  // overtakes who is a good deal slower
	const bool bQueue = bWait || (C.Route.IsValidIndex(C.At + 1) && Len(Lane) - C.S < 7000 && Stops(C, C.Route[C.At + 1], 1e5f));  // a queue at a red light is no reason to change lanes
	if (C.SideIn > 0) { if ((C.SideIn -= Dt) <= 0 && !((Lanes[Lane].Left == C.SideTo || Lanes[Lane].Right == C.SideTo) && Side(C, C.SideTo, true))) C.Calm = 4; }
	else if (!Lanes[Lane].Curve && C.Pass <= 0 && C.Calm <= 0 && !bQueue && C.Blocked > (bStands ? 2.f : 5.f) && Len(Lane) - C.S > 4000)
		for (const int32 To : { Lanes[Lane].Left, Lanes[Lane].Right }) if (Side(C, To, false)) { C.SideTo = To; C.SideIn = 1.6f; break; }
	if (C.SideIn <= 0 && C.Pass <= 0 && !Lanes[C.Route[C.At]].Curve && bStands && !bQueue && C.Blocked > 6 && C.V < 60)
		for (const float To : { C.bBus ? -320.f : -270.f, -450.f }) if (RoomToPass(C, Gap + 500, To)) { C.OffTo = To; C.Pass = Gap + C.Half * 2 + 700; break; }
	if (By == -1 && C.V < 60 && C.Blocked > 2.5f && C.HornIn <= 0) { C.Horn->SetPitchMultiplier(.86f + .3f * FMath::Frac(C.Temper * 97)); C.Horn->Play(); C.HornIn = FMath::FRandRange(4.f, 9.f); }
	if (C.Pass > 0 && (C.Pass -= C.V * Dt) <= 0) C.OffTo = 0;
	// sideways: a bend of 5.5 m radius or 2.5 m/s2 at the tightest, straightening out in time
	const float Bend = FMath::Min(.0018f, 250 / FMath::Max(C.V * C.V, 1.f)), Rest = C.OffTo - C.Off, Aim = FMath::Sign(Rest) * FMath::Min(C.Pass > 0 ? .6f : FMath::Min(.22f, 120 / FMath::Max(C.V, 1.f)), .8f * FMath::Sqrt(2 * Bend * FMath::Abs(Rest)));
	C.Slip += FMath::Clamp(Aim - C.Slip, -Bend * C.V * Dt, Bend * C.V * Dt); C.Off += C.Slip * C.V * Dt; if (FMath::Abs(Rest) < 2 && FMath::Abs(C.Slip) < .02f) { C.Off = C.OffTo; C.Slip = 0; }
	// turn signals: before and in a turn, while changing lanes, all of them after a knock
	const int32 Soon = C.Route[FMath::Min(C.At + 1, C.Route.Num() - 1)]; const FLane& Turning = Lanes[Lanes[Lane].Curve ? Lane : Soon]; const float Over = C.OffTo - C.Off;
	C.Blink = C.Rest > 0 ? 2.f : C.SideIn > 0 ? (Lanes[Lane].Left == C.SideTo ? -1.f : 1.f) : FMath::Abs(Over) > 60 ? FMath::Sign(Over) : Turning.Curve && Turning.Turn && (Lanes[Lane].Curve || Len(Lane) - C.S < 4500) ? (Turning.Turn == 1 ? -1.f : 1.f) : 0.f; C.Rest -= Dt;
	while (C.S > Len(C.Route[C.At]) && C.Route.IsValidIndex(C.At + 1)) { C.S -= Len(C.Route[C.At]); if (C.Held == C.Route[C.At]) Release(C); ++C.At; Extend(C); }
}

void AYerevanTraffic::Wheels(FCar& C)
{
	const float Data[] = { C.Turn, C.Steer }, Beat = FMath::Frac(GetWorld()->GetTimeSeconds() * 1.4f + C.Temper * 7) < .5f ? C.Blink : 0;
	for (int32 I = 0; I < 2; ++I) C.Mesh->SetCustomPrimitiveDataFloat(4 + I, Data[I]);
	C.Mesh->SetCustomPrimitiveDataFloat(10, C.A < -90 || C.V < 5 ? 1 : 0); C.Mesh->SetCustomPrimitiveDataFloat(12, Beat); C.Mesh->SetCustomPrimitiveDataFloat(13, Rolls(C.V * FMath::Min(GetWorld()->GetDeltaSeconds(), .05f) / Models[C.Model].Axles.Z));
}

/** Stands at once where its route says: only for a car that has just come into being. */
void AYerevanTraffic::Snap(FCar& C)
{
	const FVector4& X = Models[C.Model].Axles; FVector F, R, TF, TR; float V;
	Sample(C, X.X, F, TF, V); Sample(C, X.Y, R, TR, V); F += Right(TF) * (C.Off + C.Slip * X.X); R += Right(TR) * (C.Off + C.Slip * X.Y);
	C.Fwd = (F - R).GetSafeNormal(); C.Pos = R - C.Fwd * X.Y; C.Vel = C.Fwd * C.V; C.Steer = 0;
}

/** Drives along its route with the front wheels only (Stanley's controller): however the route bends, the car turns no faster than its wheels and its speed allow, and not at all when it stands. */
void AYerevanTraffic::Place(FCar& C, float Dt)
{
	const FVector4& X = Models[C.Model].Axles; const float Base = X.X - X.Y; FVector F, R, TF, TR, P, T; float V; const FVector Flat = C.Fwd.GetSafeNormal2D();
	Sample(C, X.X, F, TF, V); F += Right(TF) * (C.Off + C.Slip * X.X); TF = (TF + Right(TF) * C.Slip).GetSafeNormal2D(); const FVector Front = C.Pos + Flat * X.X;
	const float Aside = (F - Front) | Right(TF), Askew = FMath::Atan2(TF | Right(Flat), TF | Flat), Most = FMath::Min(C.bBus ? .75f : .6f, FMath::Atan(Base * 480 / FMath::Max(C.V * C.V, 1.f)));
	const float Want = FMath::Clamp(Askew + FMath::Atan2(3.f * Aside, C.V + 220), -Most, Most); C.Steer = FMath::FInterpConstantTo(C.Steer, Want, Dt, C.V < 5 ? 0.f : 2.f);
	const float Yaw = C.V * Dt * FMath::Tan(C.Steer) / Base, Swing = Dt > 0 ? C.V * Yaw / Dt : 0; const FVector Now = Flat.RotateAngleAxis(FMath::RadiansToDegrees(Yaw), FVector::UpVector), Rear = C.Pos + Flat * (X.Y + C.V * Dt);
	Sample(C, 0, P, T, V); C.S += FMath::Clamp(float((Rear - Now * X.Y - P) | T), -C.V * Dt, C.V * Dt);  // the place on the route follows the car
	Sample(C, X.Y, R, TR, V); C.Pos = Rear - Now * X.Y; C.Pos.Z = FMath::Lerp(R.Z, F.Z, -X.Y / Base); const FVector Fwd = (Now * Base + FVector(0, 0, F.Z - R.Z)).GetSafeNormal();
	C.Fwd = Fwd; C.Vel = Fwd * C.V; C.Turn = FMath::Fmod(C.Turn + Rolls(C.V * Dt / X.Z), 2 * PI);
	if (FMath::Abs(Aside) > 300 || FMath::Abs(Askew) > 1.3f) { Release(C); C.bBack = true; C.Stuck = C.Reverse = 0; C.SideIn = C.Pass = 0; }  // lost its lane: finds back like after a knock
	C.Lean = FMath::FInterpTo(C.Lean, C.A, Dt, 5); FRotator Rot = Fwd.Rotation(); Rot.Pitch += FMath::Clamp(C.Lean * .0026f, -1.1f, .5f); Rot.Roll = FMath::Clamp(Swing * -.0025f, -1.f, 1.f);
	C.Box->SetWorldLocationAndRotation(C.Pos + FVector(0, 0, C.Lift), Rot);
	Wheels(C);
	C.Sound->SetPitchMultiplier((.62f + C.V * .00045f) * (C.bBus ? .66f : 1.f)); C.Sound->SetVolumeMultiplier(FMath::Clamp(.22f + C.V * .00045f + FMath::Max(C.A, 0.f) * .0008f, 0.f, 1.f));
}

/** The lane for a car that stands somewhere after a knock: near, and rather in the direction it looks. */
bool AYerevanTraffic::FindLane(FCar& C) const
{
	double Best = 1e30; int32 Lane = -1; float At = 0;
	for (int32 L = 0; L < Lanes.Num(); ++L)
	{
		if (Lanes[L].Curve || (C.bBus && !Lanes[L].Bus)) continue;
		for (int32 I = Lanes[L].First; I < Lanes[L].First + Lanes[L].Num - 1; ++I)
		{
			const FVector P(Pts[I].X, Pts[I].Y, Pts[I].Z), D = P - C.Pos; if (FMath::Abs(D.X) > 6000 || FMath::Abs(D.Y) > 6000 || Len(L) - Pts[I].S < 900) continue;
			const FVector T(Pts[I + 1].X - Pts[I].X, Pts[I + 1].Y - Pts[I].Y, 0); const double Q = D.Size() + 700 * (1 - (T.GetSafeNormal() | C.Fwd.GetSafeNormal2D()));
			if (Q < Best) { Best = Q; Lane = L; At = Pts[I].S; }
		}
	}
	if (Lane < 0) return false;
	C.Route = { Lane }; C.At = 0; C.S = At; return true;
}

/** Steers back to the lane like a driver: the front wheels aim at a point of the lane ahead; backwards when that lies too far to the side or something is in the way. */
void AYerevanTraffic::Return(FCar& C, int32 Me, float Dt)
{
	const FVector4& X = Models[C.Model].Axles; const float Base = X.X - X.Y, Tight = C.bBus ? 1 / 950.f : 1 / 520.f; FVector P, T, G; float V;
	Extend(C); const FVector Fwd = C.Fwd.GetSafeNormal2D();
	for (int32 I = 0; I < 3; ++I) { Sample(C, 0, P, T, V); C.S = FMath::Max(0.f, C.S + float((C.Pos - P) | T)); while (C.S > Len(C.Route[C.At]) && C.Route.IsValidIndex(C.At + 1)) { C.S -= Len(C.Route[C.At]); ++C.At; Extend(C); } }
	Sample(C, 0, P, T, V); const float Aside = (C.Pos - P) | Right(T), Turned = FMath::Atan2(Fwd | Right(T), Fwd | T);
	if (FMath::Abs(Aside) < 45 && FMath::Abs(Turned) < .14f && C.Reverse <= 0) { C.bBack = false; C.Off = Aside; C.OffTo = 0; C.Slip = FMath::Tan(Turned); C.Rest = 2; Place(C, Dt); return; }
	Sample(C, (C.bBus ? 1100 : 620) + FMath::Abs(Aside) * .7f, G, T, V); const FVector To = (G - C.Pos).GetSafeNormal2D(); const float Angle = FMath::Atan2(To | Right(Fwd), To | Fwd);
	// is there room on the way?
	auto Free = [&](float Dir, float Way) { FHitResult H; FCollisionQueryParams Q; Q.AddIgnoredComponent(C.Box); const FVector A = C.Pos + FVector(0, 0, 85), B = A + Fwd * Dir * (C.Half + Way); return !GetWorld()->SweepSingleByChannel(H, A, B, C.Box->GetComponentQuat(), ECC_Vehicle, FCollisionShape::MakeBox(FVector(20, C.Box->GetScaledBoxExtent().Y - 6, 30)), Q); };
	const bool bAhead = Free(1, 110 + C.V * .7f); C.Stuck += Dt;
	if (C.Reverse > 0) { C.Reverse -= Dt; if (!Free(-1, 90)) C.Reverse = 0; }
	else if ((!bAhead || FMath::Abs(Angle) > 1.75f) && FMath::Abs(C.V) < 40 && Free(-1, 160)) C.Reverse = FMath::FRandRange(1.3f, 2.2f);
	const float Want = C.Reverse > 0 ? -190.f : bAhead ? FMath::Lerp(420.f, 230.f, FMath::Min(FMath::Abs(Angle), 1.f)) : 0.f, Before = C.V; C.V = FMath::FInterpConstantTo(C.V, Want, Dt, bAhead || C.Reverse > 0 ? 170.f : 600.f); C.A = Dt > 0 ? (FMath::Abs(C.V) - FMath::Abs(Before)) / Dt : 0;
	const float Bend = C.Reverse > 0 ? -FMath::Sign(Angle) * Tight : FMath::Clamp(2 * FMath::Sin(Angle) / (C.bBus ? 1100.f : 620.f), -Tight, Tight);
	C.Steer = FMath::FInterpTo(C.Steer, FMath::Atan(Bend * Base), Dt, 5);
	const FVector Now = Fwd.RotateAngleAxis(FMath::RadiansToDegrees(C.V * Dt * FMath::Tan(C.Steer) / Base), FVector::UpVector), Rear = C.Pos + Fwd * X.Y + Fwd * (C.V * Dt);
	// the ground under both axles
	auto Ground = [&](const FVector& At) { FHitResult H; FCollisionQueryParams Q; Q.AddIgnoredActor(this); return GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 130), At - FVector(0, 0, 400), FCollisionObjectQueryParams(ECC_WorldStatic), Q) ? H.ImpactPoint.Z : At.Z; };
	const FVector Front = Rear + Now * Base; const double Zf = Ground(Front), Zr = Ground(Rear); const FVector Along = (Now * Base + FVector(0, 0, Zf - Zr)).GetSafeNormal(); FVector Pos = Rear - Now * X.Y; Pos.Z = FMath::Lerp(Zr, Zf, -X.Y / Base);
	const float K = 1 - FMath::Exp(-7 * Dt); const FQuat Rot = FQuat::Slerp(C.Box->GetComponentQuat(), Along.ToOrientationQuat(), K); Pos.Z = FMath::Lerp(C.Pos.Z, Pos.Z, K);  // the tilt of the crash fades
	C.Pos = Pos; C.Fwd = Now; C.Vel = Now * C.V; C.Turn = FMath::Fmod(C.Turn + Rolls(C.V * Dt / X.Z), 2 * PI); C.Blink = 2; C.Still = FMath::Abs(C.V) < 30 ? C.Still + Dt : 0;
	C.Box->SetWorldLocationAndRotation(C.Pos + Rot.GetUpVector() * C.Lift, Rot, false, nullptr, ETeleportType::TeleportPhysics); Wheels(C);
}

void AYerevanTraffic::Spawn()
{
	int32 On = 0; for (const FCar& Q : Cars) On += Q.bOn; if (On >= CVarTraffic.GetValueOnGameThread()) return;
	FCar* C = Cars.FindByPredicate([](const FCar& Q) { return !Q.bOn; }); if (!C || Lanes.IsEmpty()) return;
	// a random spot in the ring round the player, big streets first
	C->Model = FMath::RandHelper(Models.Num()); const FTrafficModel& M = Models[C->Model]; C->bBus = M.bBus;
	int32 Hits = 0, Lane = -1, Point = -1; const float From = Fresh > 0 ? 2800 : Near;
	for (int32 L = 0; L < Lanes.Num(); ++L)
	{
		const FLane& Q = Lanes[L]; if (Q.Curve || Len(L) < 1500 || (M.bBus && Q.Bus < 500)) continue;
		for (int32 I = Q.First + FMath::RandHelper(8); I < Q.First + Q.Num - 3; I += 8)
		{
			const FVector P(Pts[I].X, Pts[I].Y, Pts[I].Z); const double D = FVector::DistSquared(P, Cam);
			if (D > Far * Far || D < From * From || (Fresh <= 0 && Seen(P))) continue;
			Hits += 1 + Q.Rank; if (FMath::RandHelper(Hits) <= Q.Rank) { Lane = L; Point = I; }
		}
	}
	if (Lane < 0) return;
	const FVector P(Pts[Point].X, Pts[Point].Y, Pts[Point].Z); for (const FBody& B : Bodies) if (FVector::Dist(B.Pos, P) < (M.bBus ? 1900 : 1400)) return;
	const FBox Bounds = M.Mesh->GetBoundingBox(); const FVector E = M.HalfSize.IsZero() ? Bounds.GetExtent() : M.HalfSize;
	C->Mesh->EmptyOverrideMaterials(); C->Mesh->SetStaticMesh(M.Mesh); for (int32 I = 0; I < M.Materials.Num(); ++I) if (M.Materials[I]) C->Mesh->SetMaterial(I, M.Materials[I]);
	const float Hz = E.Z - 3; C->Lift = Hz + 6; C->Box->SetBoxExtent(FVector(E.X - 4, E.Y - 10, Hz)); C->Mesh->SetRelativeLocation(FVector(0, 0, -C->Lift)); C->Half = E.X;
	C->Shade->SetRelativeLocationAndRotation(FVector(M.bBus ? 0 : Bounds.GetCenter().X, M.bBus ? 0 : Bounds.GetCenter().Y, 1), FRotator::ZeroRotator); C->Shade->SetRelativeScale3D(FVector(E.X * .0232, E.Y * .026, 1));
	const FLinearColor Paint = M.bBus ? FLinearColor::White : Paints.IsEmpty() ? FLinearColor(.6f, .6f, .6f) : Paints[FMath::RandHelper(Paints.Num())]; const float Data[] = { Paint.R, Paint.G, Paint.B, 1, 0, 0, float(M.Axles.X), float(M.Axles.Y), float(M.Axles.Z), float(M.Axles.W), 0, float(FMath::RandHelper(FMath::Max(1, Routes))), 0 };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Data); ++I) C->Mesh->SetCustomPrimitiveDataFloat(I, Data[I]);
	if (!M.bBus) C->Mesh->SetCustomPrimitiveDataFloat(14, FMath::FRand());  // which number plate
	for (int32 I = 16; I < 25; ++I) C->Mesh->SetCustomPrimitiveDataFloat(I, 0);  // no dents, not glowing
	C->Route = { Lane }; C->At = 0; C->S = Pts[Point].S; C->V = Pts[Point].V * .8f; C->Temper = FMath::FRandRange(.9f, 1.18f); C->Wait = C->Rest = C->Reverse = C->Stuck = C->Calm = C->Steer = C->Lean = C->Blink = C->SideIn = 0; C->bBack = false; C->A = C->Off = C->OffTo = C->Slip = C->Pass = C->Blocked = C->Still = C->HornIn = C->CrashT = 0; C->Held = -1; C->bOn = true;
	Extend(*C); Snap(*C); Place(*C, 0);
	C->Box->SetWorldLocationAndRotation(C->Box->GetComponentLocation(), C->Box->GetComponentRotation(), false, nullptr, ETeleportType::TeleportPhysics); C->Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); C->Box->SetVisibility(true, true); C->Sound->Play(FMath::FRand());
	Bodies.Add({ C->Pos, C->Fwd, C->Vel, C->Half, float(E.Y), int32(C - Cars.GetData()) });
}

void AYerevanTraffic::Tick(float Dt)
{
	Super::Tick(Dt); const float Soon = FMath::Max(.04f, Dt * 1.7f); Dt = FMath::Min(Dt, .05f);  // Soon: a hit has to be seen coming before the picture in which the bodies meet
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); const APawn* Pawn = PC ? PC->GetPawn() : nullptr; if (!Pawn) return;
	FVector Eye; FRotator Rot; PC->GetPlayerViewPoint(Eye, Rot); const bool bFree = PC->GetViewTarget() != Pawn;
	if (bFree) { FHitResult H; if (GetWorld()->LineTraceSingleByObjectType(H, Eye, Eye - FVector(0, 0, 200000), FCollisionObjectQueryParams(ECC_WorldStatic))) Eye.Z = FMath::Min(Eye.Z, H.ImpactPoint.Z + 6000); }  // spectator high above: the streets below stay busy
	if (FVector::Dist(Eye, Cam) > 8000) Fresh = 1.5f;  // start or teleport: cars may appear in sight
	Cam = Eye; CamFwd = Rot.Vector(); Fresh -= Dt;
	const USkeletalMeshComponent* Shell = Pawn->FindComponentByClass<USkeletalMeshComponent>(); const FVector Size = Shell ? FVector(Shell->GetLocalBounds().BoxExtent) : FVector::ZeroVector;
	const double Back = FVector::Dist(Eye, Pawn->GetActorLocation()); const float Leaf = !bFree && Back > 350 && Back < 3000 ? float(Back) : 0;  // only while the camera hangs behind the car
	if (Shared && FMath::Abs(Leaf - LeafNear) > 4) UKismetMaterialLibrary::SetScalarParameterValue(this, Shared, TEXT("LeafNear"), LeafNear = Leaf);
	Bodies.Reset(); const FBody Me = { Pawn->GetActorLocation(), Pawn->GetActorForwardVector().GetSafeNormal2D(), Pawn->GetVelocity(), FMath::Max(225.f, float(Size.X) - 10), FMath::Max(92.f, float(Size.Y) - 17), -1 }; Bodies.Add(Me);
	UChaosVehicleMovementComponent* Motor = Pawn->FindComponentByClass<UChaosVehicleMovementComponent>(); Shove = Motor && Motor->GetThrottleInput() > .4f && Me.Vel.Size() < 80 ? Shove + Dt : 0;  // pushes against something
	for (FCar& C : Cars)
	{
		if (!C.bOn) continue;
		if (C.bCrash)
		{
			if (AYerevanCrash* X = AYerevanCrash::Get(this)) { X->Suffer(C.Hurt, C.Box, C.Mesh, 0, Dt); if (C.Hurt.bWreck || C.Hurt.Burn >= 0) C.Wait = 9, C.CrashT = FMath::Min(C.CrashT, 8.f); }  // nobody drives a burning car away
			C.CrashT += Dt; C.Pos = C.Box->GetComponentLocation() - C.Box->GetUpVector() * C.Lift; C.Fwd = C.Box->GetForwardVector(); C.Vel = C.Box->GetPhysicsLinearVelocity();
			const bool bRests = C.Vel.Size() < 60 && C.Box->GetPhysicsAngularVelocityInRadians().Size() < .25f; C.Wait -= bRests ? Dt : 0;
			if ((C.Wait < 0 || C.CrashT > 9) && C.Box->GetUpVector().Z > (C.CrashT > 5 ? -2.f : .8f) && FindLane(C)) { C.bCrash = false; C.bBack = true; C.Stuck = C.Reverse = C.V = C.A = 0; C.Rest = 6; C.Box->SetSimulatePhysics(false); C.Sound->Play(); }  // the driver has collected himself
		}
		const double D = FVector::Dist(C.Pos, Cam); const bool bSeen = Seen(C.Pos);
		if (D > Gone || (!bSeen && ((C.bCrash && (C.CrashT > 12 || C.Hurt.bWreck) && D > (C.Hurt.bWreck ? 12000 : 4000)) || (C.Still > 45 && D > 4000) || (C.bBack && C.Stuck > 12 && D > 2500) || (C.bBus && !C.bCrash && !C.bBack && !Lanes[C.Route[C.At]].Bus)))) { Hide(C); continue; }
		const FBody B = { C.Pos, C.Fwd, C.Vel, C.Half, float(C.Box->GetScaledBoxExtent().Y + 10), int32(&C - Cars.GetData()) }; Bodies.Add(B);
		FBody Tin = B; Tin.Side -= 12;  // without the mirrors
		if (!C.bCrash && ((Me.Vel - C.Vel).Size() > 80 ? Touch(Me, Tin, 4, Soon) : Shove > .5f && Touch(Me, Tin, 12, 0)))  // about to be hit: from here on it is a loose object
		{
			Loosen(C, float((Me.Vel - C.Vel).Size()));
		}
		if (C.bCrash) { C.Blink = C.Hurt.bWreck ? 0 : 2; C.V = 0; Wheels(C); }
	}
	int32 Driving = Bodies.Num() - 1; if (const AYerevanCrash* X = AYerevanCrash::Get(this)) { TArray<TTuple<FVector, FVector, float, float>> L; X->Obstacles(L); for (const auto& O : L) if (FVector::Dist(O.Get<0>(), Cam) < Gone) Bodies.Add({ O.Get<0>(), O.Get<1>(), FVector::ZeroVector, O.Get<2>(), O.Get<3>(), Cars.Num() }); }
	for (int32 I = Cars.Num() - 1, Over = Driving - CVarTraffic.GetValueOnGameThread(); I >= 0 && Over > 0; --I) if (Cars[I].bOn) { Hide(Cars[I]); --Over; }  // fewer wanted in the settings
	for (int32 I = 0; I < Cars.Num(); ++I) if (Cars[I].bOn && !Cars[I].bCrash) { if (Cars[I].bBack) Return(Cars[I], I, Dt); else { Drive(Cars[I], I, Dt); Place(Cars[I], Dt); } }
	Lamps();
	if ((SpawnIn -= Dt) < 0) { SpawnIn = .15f; for (int32 I = Fresh > 0 ? 6 : 1; I > 0; --I) Spawn(); }
}

bool AYerevanTraffic::Nearest(const FVector& From, float Yaw, FVector& Pos, float& OutYaw) const
{
	double Best = 1e30; const FVector F = FRotator(0, Yaw, 0).Vector();
	for (const FLane& L : Lanes) if (!L.Curve) for (int32 I = L.First; I < L.First + L.Num - 1; ++I)
	{
		const FVector P(Pts[I].X, Pts[I].Y, Pts[I].Z), T = (FVector(Pts[I + 1].X, Pts[I + 1].Y, Pts[I + 1].Z) - P).GetSafeNormal2D(); const double D = FVector::Dist(P, From) + ((T | F) < 0 ? 900 : 0);
		if (D < Best) { Best = D; Pos = P; OutYaw = T.Rotation().Yaw; }
	}
	return Best < 1e29;
}

bool AYerevanTraffic::Path(const FVector& From, float Yaw, const FVector& To, TArray<FVector>& Out, TArray<FIntPoint>& Turns) const
{
	Out.Reset(); Turns.Reset(); if (Lanes.IsEmpty()) return false; const FVector F = FRotator(0, Yaw, 0).Vector(); int32 A = -1, R = -1, PA = 0, PR = 0, PB = 0; double Da = 1e30, Dr = 3000, Db = 1e30; TArray<TPair<double, int32>> Ends; TArray<int32> At; At.Init(-1, Lanes.Num());
	for (int32 L = 0; L < Lanes.Num(); ++L)
	{
		double Best = 1e30; for (int32 I = Lanes[L].First; I < Lanes[L].First + Lanes[L].Num - 1; ++I)
		{
			const FVector Q(Pts[I].X, Pts[I].Y, Pts[I].Z), T = FVector(Pts[I + 1].X - Pts[I].X, Pts[I + 1].Y - Pts[I].Y, 0).GetSafeNormal(); const double D = FVector::Dist(Q, From) + 900 * (1 - (T | F)); if (D < Da) { Da = D; A = L; PA = I; } if ((T | F) < -.5 && FVector::Dist(Q, From) < Dr) { Dr = FVector::Dist(Q, From); R = L; PR = I; }
			if (!Lanes[L].Curve) { const double E = FVector::Dist2D(Q, To); if (E < Best) { Best = E; At[L] = I; } }
		}
		if (Best < 1e29) { Ends.Add({ Best, L }); Db = FMath::Min(Db, Best); }
	}
	if (A < 0 || Db > 60000) return false; TSet<int32> Goal; for (const auto& E : Ends) if (E.Key < Db + 1200) Goal.Add(E.Value);  // either side of the street will do
	TArray<float> Cost; Cost.Init(1e30f, Lanes.Num()); TArray<int32> Came; Came.Init(-1, Lanes.Num()); struct FOpen { float C; int32 L; bool operator<(const FOpen& O) const { return C < O.C; } }; TArray<FOpen> Heap; auto Time = [this](int32 L) { const FLane& Q = Lanes[L]; return Len(L) / FMath::Max(300.f, Pts[Q.First + Q.Num / 2].V) + (Q.Curve ? (Q.Sig >= 0 ? 7.f : 1.f) + (Q.Turn ? 3.f : 0.f) : 0.f); };
	int32 End = -1; Cost[A] = 0; Heap.HeapPush({ 0, A }); if (R >= 0 && R != A) { Cost[R] = 14; Heap.HeapPush({ 14, R }); }  /* turning round at once is allowed when it saves more than that */ auto Try = [&](int32 L, int32 To_, float C) { if (To_ >= 0 && C < Cost[To_]) { Cost[To_] = C; Came[To_] = L; Heap.HeapPush({ C, To_ }); } };
	while (Heap.Num()) { FOpen Q; Heap.HeapPop(Q, EAllowShrinking::No); if (Q.C > Cost[Q.L]) continue; if (Goal.Contains(Q.L) && (Q.L != A || At[Q.L] >= PA) && (Q.L != R || Came[R] >= 0 || At[Q.L] >= PR)) { End = Q.L; break; } Try(Q.L, Lanes[Q.L].Left, Q.C + 1); Try(Q.L, Lanes[Q.L].Right, Q.C + 1); for (int32 I = 0; I < Lanes[Q.L].NumSucc; ++I) { const int32 N = Succ[Lanes[Q.L].Succ + I]; Try(Q.L, N, Q.C + Time(N)); } }
	if (End < 0) return false; PB = At[End]; TArray<int32> Way; for (int32 L = End; L >= 0; L = Came[L]) Way.Insert(L, 0); if (Way[0] == R) { A = R; PA = PR; Out.Add(From); Turns.Add(FIntPoint(1, 3)); }
	for (int32 K = 0; K < Way.Num(); ++K)
	{
		const FLane& L = Lanes[Way[K]]; if (K + 1 < Way.Num() && (L.Left == Way[K + 1] || L.Right == Way[K + 1])) continue;  // over to the lane beside it: only the last one of them counts
		if (L.Curve && L.Turn) Turns.Add(FIntPoint(Out.Num(), L.Turn));
		for (int32 I = (K == 0 || (K > 0 && Way[K - 1] == A && (Lanes[A].Left == Way[K] || Lanes[A].Right == Way[K]))) ? FMath::Clamp(L.First + PA - Lanes[A].First, L.First, L.First + L.Num - 1) : L.First; I < L.First + L.Num && (Way[K] != End || I <= PB); ++I) { const FVector Q(Pts[I].X, Pts[I].Y, Pts[I].Z); if (Out.IsEmpty() || FVector::Dist(Out.Last(), Q) > 150) Out.Add(Q); }
	}
	return Out.Num() > 1;
}

TArray<FString> AYerevanTraffic::Report() const
{
	TArray<FString> Out;
	for (const FCar& C : Cars) if (C.bOn) Out.Add(FString::Printf(TEXT("%.0f,%.0f,%.0f,%.1f,%.1f,%d,%.0f,%d,%.1f,%.2f,%d,%d,%d"), C.Pos.X, C.Pos.Y, C.Pos.Z, C.V * .036f, C.Still, C.bCrash ? 1 : C.bBack ? 2 : 0, C.Off, C.Route[C.At], C.Fwd.Rotation().Yaw, C.Steer, int32(Light(Lanes[C.Route[C.At]].Curve ? -1 : Lanes[C.Route[FMath::Min(C.At + 1, C.Route.Num() - 1)]].Sig)), int32(&C - Cars.GetData()), C.Model));
	return Out;
}
