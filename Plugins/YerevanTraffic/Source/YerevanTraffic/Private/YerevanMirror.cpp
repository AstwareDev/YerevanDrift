#include "YerevanMirror.h"
#include "Components/SphereReflectionCaptureComponent.h"
#include "Components/SceneCaptureComponentCube.h"
#include "Engine/SceneCaptureCube.h"
#include "Engine/SphereReflectionCapture.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

static TAutoConsoleVariable<int32> CVarCarReflections(TEXT("yvn.CarReflections"), 1, TEXT("Live reflections on the player's car: 0 off, 1 = one of six sides every other frame (about 1.3 ms), 2 = every frame, 3 = two sides, 4 = all six."));
static TAutoConsoleVariable<float> CVarMirrorLod(TEXT("yvn.MirrorLod"), 4, TEXT("How much coarser things are drawn in the live reflections."));
static TAutoConsoleVariable<int32> CVarMirrorShadows(TEXT("yvn.MirrorShadows"), 1, TEXT("Shadows in the live reflections."));

static TAutoConsoleVariable<float> CVarMirrorFar(TEXT("yvn.MirrorFar"), 200, TEXT("How far the live reflections see, metres."));

AYerevanMirror::AYerevanMirror()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;  // after the car has moved
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AYerevanMirror::BeginPlay()
{
	Super::BeginPlay();
	FActorSpawnParameters How; How.bDeferConstruction = true; How.ObjectFlags |= RF_Transient;
	Ball = GetWorld()->SpawnActor<ASphereReflectionCapture>(ASphereReflectionCapture::StaticClass(), FTransform(GetActorLocation()), How);  // an actor of its own: the engine draws from the actor's place, not the component's
	if (!Ball) return;
	USphereReflectionCaptureComponent* C = CastChecked<USphereReflectionCaptureComponent>(Ball->GetCaptureComponent());
	C->SetMobility(EComponentMobility::Movable); C->InfluenceRadius = Radius; C->bRuntimeCapture = true; C->MaxViewDistance = ViewDistance; C->RuntimeSkylightScale = FLinearColor::White;
	Ball->FinishSpawning(FTransform(GetActorLocation()));
}

void AYerevanMirror::Tick(float Dt)
{
	Super::Tick(Dt);
	const APawn* Car = UGameplayStatics::GetPlayerPawn(this, 0);
	static const auto Live = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.ReflectionCapture.Runtime"));
	static IConsoleVariable* Faces = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionCapture.Runtime.Timeslice"));
	const int32 Level = Live && Live->GetValueOnGameThread() ? FMath::Clamp(CVarCarReflections.GetValueOnGameThread(), 0, 4) : 0;
	if (!Ball || !Car) return;
	UReflectionCaptureComponent* C = Ball->GetCaptureComponent();
	if (C->IsVisible() != (Level > 0)) C->SetVisibility(Level > 0);
	if (!Level) return;
	Ball->SetActorLocation(Car->GetActorLocation() + FVector(0, 0, Up));
	if (--Wait > 0) return;
	for (TActorIterator<ASceneCaptureCube> It(GetWorld()); It; ++It)  // the engine's own camera for all of these pictures
	{
		USceneCaptureComponentCube* Eye = It->GetCaptureComponentCube(); Eye->LODDistanceFactor = CVarMirrorLod.GetValueOnGameThread(); Eye->ShowFlags.SetDynamicShadows(CVarMirrorShadows.GetValueOnGameThread() != 0);
	}
	C->MaxViewDistance = CVarMirrorFar.GetValueOnGameThread() * 100;
	static IConsoleVariable* Slow = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionCapture.Runtime.TimesliceSlow"));
	const int32 PerFrame = Level < 3 ? 1 : Level == 3 ? 2 : 6, Frames = Level == 1 ? 14 : Level == 2 ? 7 : 6 / PerFrame;
	if (Faces && Faces->GetInt() != PerFrame) Faces->SetWithCurrentPriority(PerFrame);
	if (Slow && Slow->GetInt() != (Level == 1)) Slow->SetWithCurrentPriority(int32(Level == 1));
	C->RefreshCapture(false, true); ++Pictures;
	Wait = Pictures % 5 ? Frames : Frames * 2;  // now and then the pictures along the street get their turn
}
