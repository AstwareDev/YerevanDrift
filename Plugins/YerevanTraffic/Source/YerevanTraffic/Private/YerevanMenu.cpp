#include "YerevanMenu.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/LightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Engine/Canvas.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Font.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "TextureResource.h"
#include "UnrealClient.h"
#include "YerevanLoading.h"
#include "YerevanMarks.h"
#include "YerevanTraffic.h"
#include "YerevanTyres.h"

static TAutoConsoleVariable<int32> CVarMenu(TEXT("yvn.Menu"), 1, TEXT("0: start driving at once, without the main menu (tests)."));

namespace
{
	const TCHAR* IniSection = TEXT("YerevanDrift");
	struct FChoice { const TCHAR* Name; int32 Default; };
	const FChoice Choices[] = { { TEXT("Car"), 0 }, { TEXT("ShowFps"), 0 }, { TEXT("ShowMap"), 1 }, { TEXT("MapArea"), 1 }, { TEXT("Blur"), 1 }, { TEXT("Volume"), 10 }, { TEXT("Engine"), 0 }, { TEXT("Bright"), 5 }, { TEXT("Reflect"), 2 }, { TEXT("Weather"), 1 }, { TEXT("Traffic"), 2 }, { TEXT("Camera"), 1 }, { TEXT("Handling"), 1 }, { TEXT("Marks"), 1 }, { TEXT("BusRoute"), 0 }, { TEXT("Known"), 0 } };
	bool Kept(const TCHAR* N) { return !FCString::Strcmp(N, TEXT("Car")) || !FCString::Strcmp(N, TEXT("Known")) || !FCString::Strcmp(N, TEXT("BusRoute")); }  // not touched by "Reset to defaults"
	struct FPaint { const TCHAR* Name; FLinearColor C; float Flake; };
	const FPaint PaintList[] = {
		{ TEXT("Factory paint"), FLinearColor(.5f, .5f, .5f), 0 }, { TEXT("Pearl white"), FLinearColor(.55f, .55f, .54f), .1f }, { TEXT("Silver"), FLinearColor(.34f, .35f, .36f), .75f }, { TEXT("Gunmetal"), FLinearColor(.055f, .06f, .066f), .7f },
		{ TEXT("Black"), FLinearColor(.004f, .004f, .005f), .1f }, { TEXT("Racing red"), FLinearColor(.42f, .006f, .008f), .05f }, { TEXT("Candy red"), FLinearColor(.26f, .004f, .012f), .7f }, { TEXT("Orange"), FLinearColor(.62f, .10f, .004f), .3f },
		{ TEXT("Yellow"), FLinearColor(.65f, .36f, .006f), .05f }, { TEXT("Forest green"), FLinearColor(.008f, .055f, .02f), .5f }, { TEXT("Bayside blue"), FLinearColor(.006f, .05f, .32f), .6f }, { TEXT("Midnight purple"), FLinearColor(.035f, .006f, .085f), .75f } };
	const int32 Paints = UE_ARRAY_COUNT(PaintList);  // paint number Paints is the one the player mixes: Hue, Sat, Val, Metal + number of the car
	const FChoice Mixed[] = { { TEXT("Hue"), 184 }, { TEXT("Sat"), 85 }, { TEXT("Val"), 70 }, { TEXT("Metal"), 60 } };
	FLinearColor Hsv(float H, float S, float V) { return FLinearColor::FromSRGBColor(FLinearColor(H, S, V).HSVToLinearRGB().ToFColor(false)); }
	const TArray<FString> QualityNames = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic") };
	FString Name(const TArray<FString>& L, int32 I) { return L.IsValidIndex(I) ? L[I] : FString(TEXT("Custom")); }
	const FLinearColor Accent(FColor(255, 106, 43));  // the orange of the logo
	FLinearColor Ink(float A, float Cov = 0) { return FMath::Lerp(FLinearColor(1, 1, 1, A), FLinearColor(.008f, .009f, .011f, FMath::Max(A, .82f)), Cov); }  // white on the picture, black where the highlight lies
	const float RowH = 54, RowW = 880, Ctl = 300;  // a line of the settings; its control stands in the last 300
	/** The scene's coordinates and those of the map: metres east and north of Republic Square (tools/hud/map_build.py). */
	FVector2f East(const FVector& P) { const double X = P.X / 100 - .209, Y = -P.Y / 100 + 9.012, C = -.7756212083, S = -.6311986543; return FVector2f(C * X + S * Y - 1437.409, -S * X + C * Y + 1900.505); }
	FVector Scene(const FVector2f& M) { const double E = M.X + 1437.409, N = M.Y - 1900.505, C = -.7756212083, S = -.6311986543; return FVector((C * E - S * N + .209) * 100, -(S * E + C * N - 9.012) * 100, 0); }
	const FVector2f PoseMain(-100, 0), PoseGarage(0, 6.5f), PosePage(-190, 0);  // camera in the garage: aside in cm, nose down in degrees
}

float AYerevanMenu::Wide() const { return Canvas ? Canvas->SizeX / K : 1920.f; }
float AYerevanMenu::Tall() const { return Canvas ? Canvas->SizeY / K : 1080.f; }
AYerevanMenu::AYerevanMenu() { PrimaryActorTick.bCanEverTick = true; PrimaryActorTick.bTickEvenWhenPaused = true; PrimaryActorTick.TickGroup = TG_PostUpdateWork; }

int32 AYerevanMenu::Get(const FString& S) const { const int32* V = Values.Find(S); return V ? *V : 0; }
void AYerevanMenu::Set(const FString& S, int32 V) { Values.Add(S, V); Apply(S); Save(); }
void AYerevanMenu::Command(const FString& T) const { UKismetSystemLibrary::ExecuteConsoleCommand(this, T); }

void AYerevanMenu::Save() const
{
	for (const auto& V : Values) GConfig->SetInt(IniSection, *V.Key, V.Value, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void AYerevanMenu::Volume() const
{
	if (!Mix || !Sounds) return;
	const float V = Get(TEXT("Volume")) / 10.f * (bInGarage && Quiet <= 0 ? 0.f : 1.f);  // in the garage only the starting engine is heard
	UGameplayStatics::SetSoundMixClassOverride(this, Mix, Sounds, V * V, 1, bInGarage ? 1.2f : .15f, true); UGameplayStatics::PushSoundMixModifier(this, Mix);
}

void AYerevanMenu::Apply(const FString& S)
{
	const int32 V = Get(S);
	if (S == TEXT("Blur")) Command(V ? TEXT("r.MotionBlurQuality 3") : TEXT("r.MotionBlurQuality 0"));
	else if (S == TEXT("Bright")) { if (IConsoleVariable* E = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ExposureOffset"))) E->Set((V - 5) * .22f, ECVF_SetByConsole); }  // as a command it is a cheat, which the shared game ignores
	else if (S == TEXT("Volume")) Volume();
	else if (S == TEXT("Weather")) Sky(V == 1);
	else if (S == TEXT("Marks")) Command(FString::Printf(TEXT("yvn.Marks %d"), V));
	else if (S == TEXT("Traffic")) Command(FString::Printf(TEXT("yvn.Traffic %d"), V * 20));
	else if (S == TEXT("Reflect") && !GIsEditor)  // the editor would draw all 3800 street mirrors at once
	{
		Command(FString::Printf(TEXT("yvn.CarReflections %d"), FMath::Max(0, V - 1))); Command(FString::Printf(TEXT("r.ReflectionCapture.Runtime.Budget %d"), V < 2 ? 8 : V < 4 ? 14 : 20)); Command(V ? TEXT("r.ReflectionCapture.Runtime 1") : TEXT("r.ReflectionCapture.Runtime 0"));
	}
	else if (S == TEXT("Camera")) { if (const APawn* P = GetOwningPawn()) for (UActorComponent* C : P->GetComponents()) if (USpringArmComponent* A = Cast<USpringArmComponent>(C))
		A->TargetArmLength = CastChecked<USpringArmComponent>(A->GetArchetype())->TargetArmLength * (V == 0 ? .82f : V == 1 ? 1.f : 1.28f); }
	else if (S == TEXT("Engine")) { if (const APawn* P = GetOwningPawn()) for (UActorComponent* C : P->GetComponents()) if (C && C->GetClass()->GetName() == TEXT("BP_CarAudio_C"))  // the switch is a variable of the sound blueprint (tools/unreal/car_audio.py)
		if (const FNumericProperty* Q = FindFProperty<FNumericProperty>(C->GetClass(), TEXT("EngineOn"))) Q->SetFloatingPointPropertyValue(Q->ContainerPtrToValuePtr<void>(C), V); }
	else if (S == TEXT("BusRoute")) { if (const APawn* P = Cars.IsValidIndex(Get(TEXT("Car"))) && Cars[Get(TEXT("Car"))].Routes.Num() ? GetOwningPawn() : nullptr) if (USkeletalMeshComponent* M = P->FindComponentByClass<USkeletalMeshComponent>()) M->SetCustomPrimitiveDataFloat(11, V); }
}

/** Sunny as the level was built, or overcast: grey clouds, soft light, wet roads, lit windows (material number "Wet"). */
void AYerevanMenu::Sky(bool bGrey)
{
	if (GIsEditor && !GetWorld()->IsGameWorld()) return;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* A = *It; auto Was = [&](const TCHAR* N, float V) { const float* O = Lit.Find(A->GetName() + N); return O ? *O : Lit.Add(A->GetName() + N, V); };
		if (A->ActorHasTag(TEXT("Overcast"))) { if (UStaticMeshComponent* C = A->FindComponentByClass<UStaticMeshComponent>()) C->SetVisibility(bGrey); }
		else if (A->IsA<ADirectionalLight>()) { UDirectionalLightComponent* C = A->FindComponentByClass<UDirectionalLightComponent>(); const float I = Was(TEXT("I"), C->Intensity), T = Was(TEXT("T"), C->Temperature); C->SetIntensity(bGrey ? I * .02f : I); C->SetTemperature(bGrey ? 7200 : T); C->SetAtmosphereSunLight(true); }
		else if (A->IsA<AExponentialHeightFog>()) { UExponentialHeightFogComponent* C = A->FindComponentByClass<UExponentialHeightFogComponent>(); const float D = Was(TEXT("D"), C->FogDensity); C->SetFogDensity(bGrey ? D * 2.2f : D); }
		else if (APostProcessVolume* P = Cast<APostProcessVolume>(A)) { const float S = Was(TEXT("S"), float(P->Settings.ColorSaturation.X)); P->Settings.ColorSaturation = FVector4(1, 1, 1, 1) * (bGrey ? S * .84f : S); }
	}
	for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It) { USkyLightComponent* C = It->GetLightComponent(); if (!Lit.Contains(TEXT("Sky"))) { Lit.Add(TEXT("Sky"), C->Intensity); SkyTint = C->GetLightColor(); } C->SetIntensity(bGrey ? 1.25f : Lit[TEXT("Sky")]); C->SetLightColor(bGrey ? FLinearColor(1, .97f, .93f) : SkyTint); C->RecaptureSky(); }
	if (const AYerevanTraffic* T = Roads()) if (T->Shared) UKismetMaterialLibrary::SetScalarParameterValue(this, T->Shared, TEXT("Wet"), bGrey ? 1 : 0);
}

void AYerevanMenu::BeginPlay()
{
	Super::BeginPlay();
	for (const FChoice& D : Choices) { int32 V = D.Default; GConfig->GetInt(IniSection, D.Name, V, GGameUserSettingsIni); Values.Add(D.Name, V); }
	for (int32 I = 0; I < Cars.Num(); ++I) { int32 V = 0; const FString N = FString::Printf(TEXT("Paint%d"), I); GConfig->GetInt(IniSection, *N, V, GGameUserSettingsIni); Values.Add(N, V); }
	for (int32 I = 0; I < Cars.Num(); ++I) for (const FChoice& D : Mixed) { int32 V = D.Default; const FString N = FString::Printf(TEXT("%s%d"), D.Name, I); GConfig->GetInt(IniSection, *N, V, GGameUserSettingsIni); Values.Add(N, V); }
	Values[TEXT("Car")] = Pick = FMath::Clamp(Get(TEXT("Car")), 0, FMath::Max(0, Cars.Num() - 1)); Pose = PoseMain;
	UGameUserSettings* G = UGameUserSettings::GetGameUserSettings();
	if (!Get(TEXT("Known"))) { G->SetOverallScalabilityLevel(1); G->SetShadowQuality(2); G->SetResolutionScaleValueEx(100); G->SaveSettings(); Values[TEXT("Known")] = 1; Save(); }  // first start: what suits a 6 GB card
	if (!GIsEditor) G->ApplyNonResolutionSettings();
	for (const FChoice& D : Choices) Apply(D.Name);
	if (MarkMaterial) GetWorld()->SpawnActor<AYerevanMarks>()->Setup(MarkMaterial);
	if (Effects.Card) GetWorld()->SpawnActor<AYerevanCrash>()->Setup(Effects);
	const FString Ui = FPaths::ProjectContentDir() / TEXT("UI/"); Logo = FImageUtils::ImportFileAsTexture2D(Ui + TEXT("Logo.png")); Fill = FImageUtils::ImportFileAsTexture2D(Ui + TEXT("LogoFill.png"));
	{ TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(Ui + TEXT("Pois.txt"))); for (const FString& Q : Lines) { TArray<FString> F; if (Q.ParseIntoArray(F, TEXT("|")) == 4) Pois.Add({ FVector2f(FCString::Atof(*F[0]), FCString::Atof(*F[1])), uint8(FCString::Atoi(*F[2])), F[3] }); } }
	if (MapMaterial)
	{
		Full = UMaterialInstanceDynamic::Create(MapMaterial, this); Corner = UMaterialInstanceDynamic::Create(MapMaterial, this);
		Corner->SetScalarParameterValue(TEXT("Round"), 1);
	}
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It) if (It->ActorHasTag(TEXT("GarageSpot"))) { Spot = It->GetActorTransform(); bSpot = true; }
}

void AYerevanMenu::EndPlay(const EEndPlayReason::Type Why)
{
	if (GIsEditor) Command(TEXT("r.ExposureOffset 0"));
	Super::EndPlay(Why);
}

/** The colour mixed for this car. */
FLinearColor AYerevanMenu::Own(int32 Car, float* Flake) const
{
	auto V = [&](int32 I) { return float(Get(FString::Printf(TEXT("%s%d"), Mixed[I].Name, Car))); }; if (Flake) *Flake = V(3) * .0075f;
	const FLinearColor C = Hsv(V(0), V(1) / 100, V(2) / 100); return FLinearColor(FMath::Max(C.R * .8f, .004f), FMath::Max(C.G * .8f, .004f), FMath::Max(C.B * .8f, .004f));  // real paint is never pure white or black
}

void AYerevanMenu::Dress(APawn* Car)
{
	bPaintable = false;
	const int32 I = FMath::Clamp(Get(FString::Printf(TEXT("Paint%d"), Get(TEXT("Car")))), 0, Paints); float OwnFlake = 0; const FLinearColor Mine = Own(Get(TEXT("Car")), &OwnFlake);
	TArray<UMeshComponent*> All; Car->GetComponents(All);
	for (UMeshComponent* M : All) for (int32 S = 0; S < M->GetNumMaterials(); ++S)
	{
		UMaterialInterface* Old = M->GetMaterial(S); if (!Old || !Old->GetMaterial() || Old->GetMaterial()->GetFName() != TEXT("M_CarPaint")) continue;
		UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(Old); FLinearColor C = I < Paints ? PaintList[I].C : Mine; float F = I < Paints ? PaintList[I].Flake : OwnFlake;
		if (!bPaintable) (D && D->Parent ? D->Parent.Get() : Old)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Paint")), Factory);
		bPaintable = true; if (!D) { if (!I) continue; D = M->CreateDynamicMaterialInstance(S, Old); }
		if (!I && D->Parent) { D->Parent->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Paint")), C); D->Parent->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Flake")), F); }
		D->SetVectorParameterValue(TEXT("Paint"), C); D->SetScalarParameterValue(TEXT("Flake"), F);
	}
}

APawn* AYerevanMenu::PutCar(const FVector& Pos, float Yaw)
{
	APlayerController* PC = GetOwningPlayerController(); APawn* P = PC->GetPawn(); const int32 I = Get(TEXT("Car"));
	UClass* Want = Cars.IsValidIndex(I) ? Cars[I].Pawn.LoadSynchronous() : nullptr; const FRotator R(0, Yaw, 0);
	if (Want && (!P || P->GetClass() != Want))
	{
		if (P) { P->OnDestroyed.Clear(); PC->UnPossess(); P->Destroy(); }  // the controller would otherwise bring the old car back
		FActorSpawnParameters How; How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		P = GetWorld()->SpawnActor<APawn>(Want, Pos, R, How); if (!P) return nullptr;
		PC->Possess(P);
	}
	else if (P)
	{
		P->SetActorLocationAndRotation(Pos, R, false, nullptr, ETeleportType::TeleportPhysics);
		if (UPrimitiveComponent* B = Cast<UPrimitiveComponent>(P->GetRootComponent())) { B->SetPhysicsLinearVelocity(FVector::ZeroVector); B->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector); }
	}
	if (P) Dress(P);
	return P;
}

void AYerevanMenu::EnterGarage(bool bIn)
{
	APlayerController* PC = GetOwningPlayerController(); bInGarage = bIn; UWorld* W = GetWorld();
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		if (It->IsA<ADirectionalLight>() || It->IsA<ASkyLight>() || It->IsA<AExponentialHeightFog>()) { if (USceneComponent* C = It->GetRootComponent()) C->SetVisibility(!bIn, true); }
		else if (It->ActorHasTag(TEXT("GarageLight"))) { if (USceneComponent* C = It->GetRootComponent()) C->SetVisibility(bIn, true); }
		else if (It->IsA<AYerevanTraffic>()) It->SetActorTickEnabled(!bIn);
	}
	if (bIn)
	{
		if (!Eye) Eye = W->SpawnActor<ACameraActor>(); Eye->GetCameraComponent()->SetFieldOfView(54); Eye->GetCameraComponent()->SetConstraintAspectRatio(false);
		APawn* P = PutCar(Spot.GetLocation() + FVector(0, 0, 45), Spot.Rotator().Yaw); if (P) P->DisableInput(PC);
		PC->SetViewTarget(Eye); Black = 1; Settle = .5f; Quiet = 3.2f; Spin = 0;
	}
	else if (APawn* P = PC->GetPawn()) { P->EnableInput(PC); PC->SetViewTarget(P); Black = 1; Settle = .4f; }
	Volume();
}

void AYerevanMenu::Open(int32 To)
{
	if (To >= 30) { Tab = FMath::Min(To - 30, 4); To = Settings; }
	if (To == Main || To == Garage) { if (!bSpot) To = Pause; else if (!bInGarage) { EnterGarage(true); Pose = To == Main ? PoseMain : PoseGarage; } }
	if (To == Settings || To == Keys) { if (Page == Main || Page == Pause) Back = Page; }
	Page = To; Focus = To == Settings ? 1 : To == Map ? -1 : 0; PanE = PanN = 0; bMark = bPress = false; Al = 0; bFresh = true; bSure = false; Next = nullptr; Rects.Reset(); const bool bOpen = Page != Driving; APlayerController* PC = GetOwningPlayerController();
	UGameplayStatics::SetGamePaused(this, bOpen && !bInGarage); PC->bShowMouseCursor = bOpen;
	if (bOpen) { FInputModeGameAndUI M; M.SetHideCursorDuringCapture(false); M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); PC->SetInputMode(M); }
	else { PC->SetInputMode(FInputModeGameOnly()); }
}

void AYerevanMenu::Teleport(const FYerevanPlace& To)
{
	for (TActorIterator<AYerevanTraffic> It(GetWorld()); It; ++It) It->Clear(To.Pos, 2500);
	const bool bOut = bInGarage; PutCar(To.Pos + FVector(0, 0, 60), To.Yaw); if (bOut) EnterGarage(false); else Settle = .3f; Open(Driving);
}
void AYerevanMenu::StartDriving() { if (Pick != Get(TEXT("Car"))) Set(TEXT("Car"), Pick); Teleport(StartAt); }
void AYerevanMenu::Drive() { Go([this] { StartDriving(); }, true); }
AYerevanTraffic* AYerevanMenu::Roads() const { for (TActorIterator<AYerevanTraffic> It(GetWorld()); It; ++It) return *It; return nullptr; }

/** The steering wheel, and the driver's arms for the view from his seat. */
void AYerevanMenu::Sit()
{
	Seat.Reset(); bInside = false; Helm = 0; APawn* P = GetOwningPawn(); const int32 I = Get(TEXT("Car")); USkeletalMeshComponent* Body = P ? P->FindComponentByClass<USkeletalMeshComponent>() : nullptr; if (!Body || !Cars.IsValidIndex(I) || !Cars[I].Rim) return;
	for (UStaticMesh* M : { Cars[I].Helm.LoadSynchronous(), HandR.Get(), HandL.Get(), Arm.Get(), Arm.Get() })
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(P); C->SetupAttachment(Body); C->SetMobility(EComponentMobility::Movable); C->SetStaticMesh(M); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCanEverAffectNavigation(false); C->SetVisibility(Seat.IsEmpty()); C->SetCastShadow(false); C->bReceivesDecals = false; C->RegisterComponent(); C->SetRelativeTransform(Cars[I].HelmAt); Seat.Add(C);
	}
}

/** The view from the driver's seat (Tab): the head gives way to every push and looks into the bend, the hands turn the wheel, the arms follow. */
void AYerevanMenu::Cab(float Dt)
{
	APawn* P = GetOwningPawn(); APlayerController* PC = GetOwningPlayerController(); const int32 I = Get(TEXT("Car")); if (!P || Seat.Num() < 5 || !Cars.IsValidIndex(I) || !IsValid(Seat[0])) return; const FYerevanCar& Q = Cars[I];
	UCameraComponent* Cam = nullptr; TArray<UCameraComponent*> All; P->GetComponents(All); for (UCameraComponent* C : All) if (C->GetName().Contains(TEXT("Front"))) Cam = C; USpringArmComponent* Stick = Cam ? Cast<USpringArmComponent>(Cam->GetAttachParent()) : nullptr; const bool bNow = Cam && Cam->IsActive() && !bInGarage;
	const UChaosWheeledVehicleMovementComponent* M = P->FindComponentByClass<UChaosWheeledVehicleMovementComponent>(); const float Turned = M && M->Wheels.Num() && M->Wheels[0] ? M->Wheels[0]->GetSteerAngle() : 0; Helm = FMath::Lerp(Helm, FMath::Clamp(Turned * 3.1f, -112.f, 112.f), 1 - FMath::Exp(-Dt * 14));
	const FTransform& Base = Q.HelmAt; const FQuat Turn_ = FRotator(0, 0, -Helm).Quaternion(); Seat[0]->SetRelativeTransform(FTransform(Turn_) * Base);
	if (bNow != bInside)
	{
		bInside = bNow; for (int32 Nr = 1; Nr < 5; ++Nr) Seat[Nr]->SetVisibility(bNow); Sway = SwayV = FVector::ZeroVector; LookYaw = LookPitch = 0; if (IConsoleVariable* N = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SetNearClipPlane"))) N->Set(bNow ? 4.f : 10.f, ECVF_SetByConsole);
		if (Stick) { Stick->TargetArmLength = 0; Stick->bEnableCameraLag = Stick->bEnableCameraRotationLag = Stick->bDoCollisionTest = false; Stick->SocketOffset = Stick->TargetOffset = FVector::ZeroVector; } if (Cam) { Cam->SetFieldOfView(80); Cam->SetRelativeTransform(FTransform::Identity); }
	}
	if (!bNow) return;
	for (int32 Nr = 0; Nr < 2; ++Nr)
	{
		const float S = Nr ? 1.f : -1.f; const FQuat Hand = FRotator(0, 0, -Helm * .84f).Quaternion(); const FVector At = Turn_.RotateVector(FVector(0, S * Q.Rim, 0)), Wrist = At + Hand.RotateVector(FVector(7.4, S * 5, -2.6)), Elbow(37, S * 27, -25), To = Elbow - Wrist;
		Seat[1 + Nr]->SetRelativeTransform(FTransform(Hand, At) * Base); Seat[3 + Nr]->SetRelativeTransform(FTransform(FRotationMatrix::MakeFromXZ(To, FVector::UpVector).ToQuat(), Wrist, FVector(To.Size() / 27.8, 1, 1)) * Base);
	}
	const FVector V = P->GetActorTransform().InverseTransformVectorNoScale(P->GetVelocity()); FVector Push = Dt > 0 ? (Before - V) / Dt : FVector::ZeroVector; Before = V; Push = Push.GetClampedToMaxSize(1600);  // the head stays behind
	for (float Left = Dt; Left > 0; Left -= .008f) { const float H = FMath::Min(Left, .008f); SwayV += (Push * .35 - Sway * 190 - SwayV * 20) * H; Sway += SwayV * H; }
	float MX_ = 0, MY_ = 0; if (Page == Driving) { PC->GetInputMouseDelta(MX_, MY_); MX_ += PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX) * 60 * Dt; } if (FMath::Abs(MX_) + FMath::Abs(MY_) > .02f) LookT = 1.5f; else LookT -= Dt;
	LookYaw = FMath::Clamp(LookYaw + MX_ * 1.6f, -130.f, 130.f); LookPitch = FMath::Clamp(LookPitch + MY_ * 1.2f, -40.f, 35.f); if (LookT < 0) { const float Nr = FMath::Exp(-Dt * 4); LookYaw *= Nr; LookPitch *= Nr; }
	if (Stick) Stick->SetRelativeLocationAndRotation(Q.Eyes + FVector(FMath::Clamp(Sway.X, -7., 5.), FMath::Clamp(Sway.Y, -6., 6.), FMath::Clamp(Sway.Z, -3., 3.)), FRotator(-7 + LookPitch - FMath::Clamp(float(Sway.X) * .3f, -2.f, 2.f), LookYaw + FMath::Clamp(Turned * .32f, -12.f, 12.f) * FMath::Clamp(float(V.X) / 400, 0.f, 1.f), FMath::Clamp(float(Sway.Y) * .5f, -3.f, 3.f)));
}

/** Back on the nearest road, on its wheels. */
void AYerevanMenu::Rescue() { const APawn* P = GetOwningPawn(); FYerevanPlace To = StartAt; if (const AYerevanTraffic* T = Roads()) if (P) T->Nearest(P->GetActorLocation(), P->GetActorRotation().Yaw, To.Pos, To.Yaw); Teleport(To); }

/** To any place of the map: onto the nearest road, or where there is none near onto the ground. */
void AYerevanMenu::Jump(const FVector& At)
{
	FYerevanPlace To = StartAt; const AYerevanTraffic* T = Roads(); FVector G = At; FHitResult H; if (GetWorld()->LineTraceSingleByObjectType(H, FVector(At.X, At.Y, 60000), FVector(At.X, At.Y, -60000), FCollisionObjectQueryParams(ECC_WorldStatic))) G = H.ImpactPoint;
	if (!T || !T->Nearest(FVector(At.X, At.Y, G.Z), 0, To.Pos, To.Yaw) || (FVector::Dist2D(To.Pos, At) > 9000 && H.bBlockingHit && H.ImpactNormal.Z > .9)) { To.Pos = G; To.Yaw = 0; } Teleport(To);
}

void AYerevanMenu::Navigate(const FVector& To, const FString& Name)
{
	const APawn* P = GetOwningPawn(); const AYerevanTraffic* T = Roads(); Target = To; TargetName = Name; bTarget = P != nullptr; WayAt = 0; LostT = Arrived = 0; if (!P) return;
	if (!T || !T->Path(P->GetActorLocation(), P->GetActorRotation().Yaw, To, Way_, Turns)) { Way_ = { P->GetActorLocation(), To }; Turns.Reset(); }
	Rest = 0; for (int32 I = 1; I < Way_.Num(); ++I) Rest += float(FVector::Dist(Way_[I - 1], Way_[I]));
}

/** Where on the way the car is; off it for two seconds: a new way from here. */
void AYerevanMenu::Follow(float Dt)
{
	Arrived -= Dt; const APawn* P = GetOwningPawn(); if (!bTarget || !P || Way_.Num() < 2 || bInGarage) return; const FVector Me = P->GetActorLocation(); double Best = 1e30; int32 At = WayAt;
	for (int32 I = FMath::Max(0, WayAt - 4); I < FMath::Min(Way_.Num() - 1, WayAt + 60); ++I) { const double D = FMath::PointDistToSegment(FVector(Me.X, Me.Y, 0), FVector(Way_[I].X, Way_[I].Y, 0), FVector(Way_[I + 1].X, Way_[I + 1].Y, 0)); if (D < Best) { Best = D; At = I; } }
	WayAt = At; Rest = float(FVector::Dist2D(Me, Way_[At + 1])); NextTurn = -1; auto Turned = [this](int32 I) { for (const FIntPoint& T : Turns) if (T.X == I) return true; return false; };
	for (int32 I = At + 1; I < Way_.Num(); ++I) { if (NextTurn < 0 && Turned(I)) NextTurn = Rest; if (I + 1 < Way_.Num()) Rest += float(FVector::Dist(Way_[I], Way_[I + 1])); }
	if (Rest < 3500 || FVector::Dist2D(Me, Target) < 2500) { bTarget = false; Way_.Reset(); Arrived = 5; return; }
	LostT = Best > 3500 ? LostT + Dt : 0; if (LostT > 2) { const FString N = TargetName; Navigate(Target, N); }
}

void AYerevanMenu::MenuHurt(float Knock) { if (AYerevanTraffic* T = Roads()) if (const APawn* P = GetOwningPawn()) T->Hurt(P->GetActorLocation() + P->GetActorForwardVector() * 1500, Knock); }
void AYerevanMenu::MenuBoom(float Ahead) { if (AYerevanCrash* C = AYerevanCrash::Get(this)) if (const APawn* P = GetOwningPawn()) C->Explode(P->GetActorLocation() + P->GetActorForwardVector() * Ahead); }
void AYerevanMenu::Quit() { UKismetSystemLibrary::QuitGame(this, GetOwningPlayerController(), EQuitPreference::Quit, false); }
void AYerevanMenu::ChooseCar(int32 I)
{
	if (!Cars.Num()) return;
	Pick = (I + Cars.Num()) % Cars.Num(); Set(TEXT("Car"), Pick); if (!bInGarage) return;
	if (APawn* P = PutCar(Spot.GetLocation() + FVector(0, 0, 45), Spot.Rotator().Yaw)) P->DisableInput(GetOwningPlayerController());
	GetOwningPlayerController()->SetViewTarget(Eye); Black = 1; Settle = .45f; Quiet = 3.2f; Volume();
}
void AYerevanMenu::ChoosePaint(int32 I) { Set(FString::Printf(TEXT("Paint%d"), Get(TEXT("Car"))), I); if (APawn* P = GetOwningPawn()) Dress(P); }

/** Fades the page out and then does it. bInCover: the picture goes dark as well. */
void AYerevanMenu::Go(TFunction<void()> Then, bool bInCover) { if (Next) return; Next = MoveTemp(Then); bCover = bInCover; }

void AYerevanMenu::Tick(float Dt)
{
	Super::Tick(Dt); APlayerController* PC = GetOwningPlayerController(); if (!PC || !PC->GetPawn()) return;
	Real = FMath::Min(FApp::GetDeltaTime(), .1f);
	if (bScreen) { bScreen = false; UGameUserSettings* G = UGameUserSettings::GetGameUserSettings(); G->ApplyResolutionSettings(false); G->ConfirmVideoMode(); G->SaveSettings(); }  // not while drawing: the new window is drawn at once, with the same click, for ever
	if (!bReady)
	{
		bReady = true; const FString F = FYerevanLoading::Picture();
		if (bSpot && CVarMenu.GetValueOnGameThread() && !FParse::Param(FCommandLine::Get(), TEXT("nomenu")))
		{
			Open(Main); Picture = FImageUtils::ImportFileAsTexture2D(F); Settle = 1.4f;  // until the textures are sharp the picture of the loading screen stays
		}
		else { const APawn* P = PC->GetPawn(); PutCar(P->GetActorLocation(), P->GetActorRotation().Yaw); Black = 0; }
		FYerevanLoading::Finished();
	}
	if (Seen != PC->GetPawn()) { Seen = PC->GetPawn(); Dress(PC->GetPawn()); for (const TCHAR* S : { TEXT("Camera"), TEXT("Engine"), TEXT("BusRoute") }) Apply(S); Sit(); }  // a new car, also the one the game brings back after a fall
	FitTyres(PC->GetPawn(), Get(TEXT("Handling")) > 0); Follow(Real); Cab(Real);

	bool bDark = false;
	if (Next)
	{
		Al = FMath::Max(0.f, Al - Real * 10);
		if (Al <= 0)
		{
			if (bCover) { bDark = true; Black = FMath::Min(1.f, Black + Real * 5); }
			if (!bCover || Black >= 1) { TFunction<void()> F = MoveTemp(Next); Next = nullptr; F(); }
		}
	}
	else if (!Picture || Settle < 0) Al = FMath::Min(1.f, Al + Real * 5);
	if (bInGarage && Pick != Get(TEXT("Car")) && !Next && (PickT -= Real) < 0) { bDark = true; if ((Black = FMath::Min(1.f, Black + Real * 6)) >= 1) ChooseCar(Pick); }
	if ((Settle -= Real) < 0 && !bDark && (Black = FMath::Max(0.f, Black - Real * 2.5f)) <= 0) Picture = nullptr;  // the car drops onto its springs behind a black screen
	if (Quiet > 0 && (Quiet -= Real) <= 0 && bInGarage) Volume();
	if (bInGarage && Eye)
	{
		Spin = FMath::Min(1.f, Spin + Real * .4f); if (!bHold && Black <= 0) { Turn = FRotator::NormalizeAxis(Turn); if (Page != Garage) { if (Turn > -30) Way = -1; else if (Turn < -66) Way = 1; } Turn += Real * 3 * FMath::SmoothStep(0.f, 1.f, Spin) * Ease(TEXT("way"), Way, 1); }  // swings where the car looks best; goes all the way round only in the garage
		Pose = FMath::Lerp(Pose, Page == Garage ? PoseGarage : Page == Main ? PoseMain : PosePage, Black >= 1 ? 0.f : 1 - FMath::Exp(-Real * 5));
		const USkeletalMeshComponent* M = PC->GetPawn()->FindComponentByClass<USkeletalMeshComponent>(); const float Large = M ? FMath::Clamp((M->Bounds.BoxExtent.GetMax() - 260) / 180, 0.f, 1.f) : 0;  // 1 = the bus: a wider look from closer to the walls
		Eye->GetCameraComponent()->SetFieldOfView(FMath::Lerp(54.f, 88.f, Large) + 12 * Large * Pose.Y / PoseGarage.Y); const float Far = FMath::Lerp(680.f, 745.f, Large);
		const FVector C = Spot.GetLocation() + FVector(0, 0, FMath::Lerp(62.f, 150.f, Large)); const float A = FMath::DegreesToRadians(Spot.Rotator().Yaw + Turn); const FVector P = C + FVector(FMath::Cos(A) * Far, FMath::Sin(A) * Far, 70);
		FRotator R = (C - P).Rotation(); const FVector Aside = FRotationMatrix(R).GetUnitAxis(EAxis::Y) * Pose.X; R.Pitch -= Pose.Y * FMath::Lerp(1.f, 1.9f, Large);  // the car stands right of the menu, in the garage above it
		Eye->SetActorLocationAndRotation(P + Aside, R);
	}
}

// ---------------------------------------------------------------- drawing: everything in units of the layout, only Tile, Shade and Round know pixels
bool AYerevanMenu::Hit(std::initializer_list<FKey> Any) const { const APlayerController* PC = GetOwningPlayerController(); for (const FKey& Q : Any) if (PC->WasInputKeyJustPressed(Q) || Faked.Contains(Q)) return true; return false; }
bool AYerevanMenu::Down(std::initializer_list<FKey> Any) const { const APlayerController* PC = GetOwningPlayerController(); for (const FKey& Q : Any) if (PC->IsInputKeyDown(Q)) return true; return false; }
float AYerevanMenu::Ease(const FString& Key, float To, float Speed) { float& V = Eased.FindOrAdd(Key, To); if (bFresh) V = To; return V = FMath::Lerp(V, To, 1 - FMath::Exp(-Real * Speed)); }

/** Small white pictures made when they are needed, exactly as large as they are drawn: round corners stay sharp at every resolution. */
UTexture2D* AYerevanMenu::Mask(int32 Key, int32 W, int32 H, TFunctionRef<float(float, float)> A)
{
	TObjectPtr<UTexture2D>& T = Masks.FindOrAdd(Key); if (T) return T;
	T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8); T->SRGB = false; T->Filter = TF_Bilinear; T->AddressX = T->AddressY = TA_Clamp; T->NeverStream = true;
	FTexture2DMipMap& M = T->GetPlatformData()->Mips[0]; FColor* P = static_cast<FColor*>(M.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 Y = 0; Y < H; ++Y) for (int32 X = 0; X < W; ++X) P[Y * W + X] = FColor(255, 255, 255, uint8(FMath::RoundToInt(255 * FMath::Clamp(A(X + .5f, Y + .5f), 0.f, 1.f))));
	M.BulkData.Unlock(); T->UpdateResource(); return T;
}

void AYerevanMenu::Tile(UTexture2D* T, float X, float Y, float W, float H, const FBox2f& UV, FLinearColor C)
{
	C.A *= Al; if (W <= 0 || H <= 0 || C.A <= .002f || !T->GetResource()) return;
	FCanvasTileItem I(FVector2D(X, Y), T->GetResource(), FVector2D(W, H), FVector2D(UV.Min), FVector2D(UV.Max), C); I.BlendMode = SE_BLEND_Translucent; Canvas->DrawItem(I);
}

void AYerevanMenu::Round(float X, float Y, float W, float H, float R, const FLinearColor& C, bool bSoft)
{
	const float X0 = FMath::RoundToFloat(X * K), Y0 = FMath::RoundToFloat(Y * K), X1 = FMath::RoundToFloat((X + W) * K), Y1 = FMath::RoundToFloat((Y + H) * K); const int32 Q = FMath::Clamp(FMath::RoundToInt(R * K), 1, FMath::Max(1, FMath::FloorToInt(FMath::Min(X1 - X0, Y1 - Y0) / 2)));
	UTexture2D* T = Mask(bSoft ? -Q : Q, 2 * Q, 2 * Q, [Q, bSoft](float U, float V) { const float D = FMath::Sqrt(FMath::Square(U - Q) + FMath::Square(V - Q)); return bSoft ? FMath::Square(FMath::SmoothStep(0.f, 1.f, 1 - D / Q)) : Q + .5f - D; });
	const float XX[] = { X0, X0 + Q, X1 - Q, X1 }, YY[] = { Y0, Y0 + Q, Y1 - Q, Y1 }, UU[] = { 0, .5f, .5f, 1 };
	for (int32 I = 0; I < 3; ++I) for (int32 J = 0; J < 3; ++J) Tile(T, XX[I], YY[J], XX[I + 1] - XX[I], YY[J + 1] - YY[J], FBox2f(FVector2f(UU[I], UU[J]), FVector2f(UU[I + 1], UU[J + 1])), C);
}

/** Darkness that fades out softly to the right (W < 0: to the left), or upwards (H < 0: downwards). Text stands on it. */
void AYerevanMenu::Shade(float X, float Y, float W, float H, float A, bool bUpright)
{
	auto F = [](float T) { return FMath::Square(1 - T) * (1 + 2 * T); }; UTexture2D* T = bUpright ? Mask(100001, 4, 256, [F](float, float V) { return F(1 - V / 256); }) : Mask(100000, 256, 4, [F](float U, float) { return F(U / 256); });
	Tile(T, X * K, (H < 0 ? Y + H : Y) * K, W * K, FMath::Abs(H) * K, H < 0 ? FBox2f(FVector2f(0, 1), FVector2f(1, 0)) : FBox2f(FVector2f(0, 0), FVector2f(1, 1)), FLinearColor(.0025f, .003f, .004f, A));
}

float AYerevanMenu::Width(const FString& T, EType S) const { return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(T, Fonts[S]).X / K; }

/** Y is the middle of the capital letters. Align 0 left, 1 centre, 2 right. */
float AYerevanMenu::Text(const FString& T, float X, float Y, EType S, const FLinearColor& C, int32 Align)
{
	const FSlateFontInfo& F = Fonts[S]; const TSharedRef<FSlateFontMeasure> M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService(); const float W = Width(T, S);
	const float Top = FMath::RoundToFloat(Y * K + F.Size * 4 / 3 * .3635f) - (M->GetMaxCharacterHeight(F) + M->GetBaseline(F)); FLinearColor Q = C; Q.A *= Al; if (Q.A < .004f) return W;
	FCanvasTextStringViewItem I(FVector2D(FMath::RoundToFloat((X - W * Align * .5f) * K), Top), T, F, Q); Canvas->DrawItem(I); return W;
}

float AYerevanMenu::Cover(float X, float Y, float W, float H) const
{
	if (!Pill.bIsValid || bFresh) return 0; const float A = FMath::Min(X + W, Pill.Max.X) - FMath::Max(X, Pill.Min.X), B = FMath::Min(Y + H, Pill.Max.Y) - FMath::Max(Y, Pill.Min.Y); return A > 0 && B > 0 ? FMath::Min(1.f, A * B / (W * H)) : 0;
}

/** One thing that can be chosen: the mouse over it, the arrow keys and the gamepad all move the same highlight here. */
AYerevanMenu::FHot AYerevanMenu::Touch(float X, float Y, float W, float H, float R)
{
	FHot Q; const int32 Me = Count++; Rects.Add(FBox2f(FVector2f(X, Y), FVector2f(X + W, Y + H))); Q.bOver = Over(X, Y, W, H) && !Next; if (!bKeys && Q.bOver && Drag.IsEmpty() && !bTurning) Focus = Me;
	Q.bOn = Focus == Me; if (Q.bOn) { Goal = Rects.Last(); GoalR = R; } Q.bHit = Q.bOn && ((bClick && Q.bOver) || bEnter); Q.Cov = Cover(X, Y, W, H); if (bClick && Q.bOver) bTurning = false; return Q;
}

/** The nearest thing in a direction; up and down go round at the ends. */
int32 AYerevanMenu::Seek(FVector2f To) const
{
	if (!Rects.IsValidIndex(Focus)) return Focus; const FBox2f& A = Rects[Focus]; const FVector2f Side(FMath::Abs(To.Y), FMath::Abs(To.X)); int32 Best = Focus, Far = Focus; float Least = 1e9f, Most = 0;
	for (int32 I = 0; I < Rects.Num(); ++I) if (I != Focus)
	{
		const FBox2f& B = Rects[I]; const float On = (B.GetCenter() - A.GetCenter()) | To, Gap = FMath::Max(0.f, FMath::Max((B.Min - A.Max) | Side, (A.Min - B.Max) | Side));
		if (On > 6 && On + Gap * 3 < Least) { Least = On + Gap * 3; Best = I; }
		if (To.Y != 0 && -On - Gap * 3 > Most) { Most = -On - Gap * 3; Far = I; }
	}
	return Best != Focus ? Best : Far;
}

bool AYerevanMenu::Line(const FString& T, float X, float Y, float W, EType S) { const FHot H = Touch(X - 20, Y, W + 40, 54); Text(T, X, Y + 27, S, Ink(.94f, H.Cov)); return H.bHit; }

bool AYerevanMenu::Chevron(bool bRight, float X, float Y, float Cov, bool bCan)
{
	const bool b = bCan && Over(X - 24, Y - 24, 48, 48) && !Next; if (b) Disc(X, Y, 18, Ink(.14f, 0) * FLinearColor(1 - Cov, 1 - Cov, 1 - Cov, 1)); FLinearColor C = Ink(b ? 1.f : .62f, Cov); if (!bCan) C.A = .2f; Text(bRight ? TEXT("\u203A") : TEXT("\u2039"), X, Y - 1, Item, C, 1); return b;
}

AYerevanMenu::FHot AYerevanMenu::Row(const FString& T, float& Y, const TCHAR* Hint)
{
	const FHot H = Touch(L - 20, Y, RowW + 40, RowH); const float Under = Cover(L, Y + RowH, RowW, 4) + H.Cov; Text(T, L, Y + RowH / 2, Body, Ink(.94f, H.Cov)); if (H.bOn && Hint) Tip = Hint;
	Y += RowH; Round(L, Y, RowW, 1.01f / K, 1, FLinearColor(1, 1, 1, .11f * FMath::Max(0.f, 1 - Under * 4))); return H;
}

/** A value with arrows; gives -1, +1, or 9 = start again at the first one (click or Enter on the last). */
int32 AYerevanMenu::Choice(const FString& T, const FString& V, float& Y, bool bLess, bool bMore, const TCHAR* Hint)
{
	const float M = Y + RowH / 2, X = L + RowW - Ctl; const FHot H = Row(T, Y, Hint); Text(V, X + Ctl / 2, M, Body, Ink(.94f, H.Cov), 1);
	const bool A = Chevron(false, X + 10, M, H.Cov, bLess), B = Chevron(true, X + Ctl - 10, M, H.Cov, bMore); if (H.bOn && Step) { const int32 D = Step; Step = 0; return D < 0 ? -int32(bLess) : int32(bMore); }
	if (bClick && A) return -1; if (bClick && B) return 1; if (bClick && (Over(X - 14, M - 24, 48, 48) || Over(X + Ctl - 34, M - 24, 48, 48))) return 0; return !H.bHit ? 0 : bMore ? 1 : 9;
}

bool AYerevanMenu::Toggle(const FString& T, bool bOn, float& Y, const TCHAR* Hint)
{
	const float M = Y + RowH / 2, R = L + RowW, E = Ease(TEXT("t") + T, bOn, 22); const FHot H = Row(T, Y, Hint); Text(bOn ? TEXT("On") : TEXT("Off"), R - 68, M, Body, Ink(.94f, H.Cov), 2);
	Round(R - 52, M - 15, 52, 30, 15, FMath::Lerp(FMath::Lerp(FLinearColor(1, 1, 1, .24f), FLinearColor(0, 0, 0, .34f), H.Cov), Accent, E)); Disc(R - 37 + 22 * E, M, 11.5f, FLinearColor(1, 1, 1, 1));
	if (H.bOn && Step) { const bool b = (Step > 0) != bOn; Step = 0; return b; } return H.bHit;
}

bool AYerevanMenu::Slide(const FString& T, int32& V, int32 Min, int32 Max, const FString& Shown, float& Y, const TCHAR* Hint)
{
	const float M = Y + RowH / 2, X = L + RowW - Ctl, W = 204; const FHot H = Row(T, Y, Hint); if (H.bOver && bClick && Over(X - 18, M - 27, W + 36, 54)) Drag = T; const int32 Was = V;
	if (Drag == T) V = FMath::RoundToInt(FMath::Lerp(float(Min), float(Max), FMath::Clamp((MX - X) / W, 0.f, 1.f))); else if (H.bOn && Step) { V = FMath::Clamp(V + Step, Min, Max); Step = 0; }
	const float E = Ease(TEXT("s") + T, float(V - Min) / (Max - Min), 24); Round(X, M - 3, W, 6, 3, FMath::Lerp(FLinearColor(1, 1, 1, .24f), FLinearColor(0, 0, 0, .26f), H.Cov)); Round(X, M - 3, FMath::Max(6.f, W * E), 6, 3, FMath::Lerp(Accent, FLinearColor(.01f, .01f, .012f, 1), H.Cov));
	Disc(X + W * E, M, 11.5f, FMath::Lerp(FLinearColor(1, 1, 1, 1), FLinearColor(.01f, .01f, .012f, 1), H.Cov)); Text(Shown, L + RowW, M, Body, Ink(.94f, H.Cov), 2); return V != Was;
}

/** One slider of the colour mixer: its track shows what it would give. */
void AYerevanMenu::Mix_(const TCHAR* T, const FString& S, int32 Max, float Y, TFunctionRef<FLinearColor(float)> At)
{
	const float X = L + 128, W = 300; const FString Me = TEXT("Own") + S; int32 V = Get(S); const int32 Was = V; const FHot H = Touch(L - 20, Y - 23, W + 168, 46); if (H.bOver && bClick && Over(X - 18, Y - 23, W + 36, 46)) Drag = Me;
	if (Drag == Me) V = FMath::RoundToInt(FMath::Clamp((MX - X) / W, 0.f, 1.f) * Max); else if (H.bOn && Step) { V = FMath::Clamp(V + Step * Max / 50, 0, Max); Step = 0; }
	Text(T, L, Y, Body, Ink(.94f, H.Cov)); Disc(X, Y, 7, At(0)); Disc(X + W, Y, 7, At(1)); const int32 N = 60;
	for (int32 I = 0; I < N; ++I) { FLinearColor C = At((I + .5f) / N); C.A = Al; const float A = FMath::RoundToFloat((X + W * I / N) * K), B = FMath::RoundToFloat((X + W * (I + 1) / N) * K); DrawRect(C, A, FMath::RoundToFloat((Y - 7) * K), B - A, FMath::RoundToFloat(14 * K)); }
	const float E = float(V) / Max; Disc(X + W * E, Y, 15, FLinearColor(0, 0, 0, .35f)); Disc(X + W * E, Y, 13.5f, FLinearColor(1, 1, 1, 1)); Disc(X + W * E, Y, 10, At(E));
	if (V != Was) { Values.Add(S, V); if (Drag.IsEmpty()) Save(); if (APawn* P = GetOwningPawn()) Dress(P); }
}

void AYerevanMenu::Option(const FString& T, const FString& S, const TArray<FString>& N, float& Y, const TCHAR* Hint)
{
	const int32 V = Get(S); if (const int32 D = Choice(T, Name(N, V), Y, V > 0, V < N.Num() - 1, Hint)) Set(S, D == 9 ? 0 : V + D);
}

void AYerevanMenu::Head(const FString& T, int32 To)
{
	Text(T.ToUpper(), L, 112, Title, Ink(1)); const FHot H = Touch(L - 70, 90, 44, 44, 22); Chevron(false, L - 49, 112, H.Cov, true); if (H.bHit) Go([this, To] { Open(To); });
}

void AYerevanMenu::DrawMap(UMaterialInstanceDynamic* M, float X, float Y, float W, float H, const FYerevanPlace* At)
{
	const APawn* P = GetOwningPawn(); if (!M || !P) return; const FVector V = At ? At->Pos : P->GetActorLocation();
	M->SetScalarParameterValue(TEXT("CarX"), V.X); M->SetScalarParameterValue(TEXT("CarY"), V.Y); M->SetScalarParameterValue(TEXT("Yaw"), At ? At->Yaw : P->GetActorRotation().Yaw);
	DrawMaterialSimple(M, X * K, Y * K, W * K, H * K);
}

FVector2f AYerevanMenu::OnMap(const FView& V, const FVector& P) const { const FVector2f E = East(P); return FVector2f(V.X + V.W / 2 + (E.X - V.E) * V.H / (2 * V.Half), V.Y + V.H / 2 - (E.Y - V.N) * V.H / (2 * V.Half)); }

/** A line with soft edges. */
void AYerevanMenu::Stroke(FVector2f A, FVector2f B, float W, const FLinearColor& C)
{
	const FVector2f D = (B - A) * K; const float Long = D.Size(); if (Long < .5f || C.A * Al < .004f) return; const int32 Q = FMath::Max(2, FMath::RoundToInt(W * K)); UTexture2D* T = Mask(200000 + Q, 4, Q + 2, [Q](float, float V) { return FMath::Min(V, Q + 2 - V); }); if (!T->GetResource()) return;
	FLinearColor E = C; E.A *= Al; const float H = Q + 2; FCanvasTileItem I(FVector2D(A.X * K, A.Y * K - H / 2), T->GetResource(), FVector2D(Long, H), FVector2D(0, 0), FVector2D(1, 1), E); I.BlendMode = SE_BLEND_Translucent; I.Rotation = FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)), 0); I.PivotPoint = FVector2D(0, .5); Canvas->DrawItem(I);
}

/** The way ahead on a map; on the round one only what lies inside the circle. */
void AYerevanMenu::DrawWay(const FView& V, float W)
{
	if (!bTarget || Way_.Num() < 2) return; const FVector2f C(V.X + V.W / 2, V.Y + V.H / 2); const float R = V.W / 2 - W / 2; TArray<FVector2f> P; const APawn* Me = GetOwningPawn(); if (Me) P.Add(OnMap(V, Me->GetActorLocation()));
	for (int32 I = WayAt + 1; I < Way_.Num(); ++I) { const FVector2f Q = OnMap(V, Way_[I]); if (P.IsEmpty() || FVector2f::Distance(P.Last(), Q) > 3 || I + 1 == Way_.Num()) P.Add(Q); }
	for (int32 Pass = 0; Pass < 2; ++Pass) for (int32 I = 1; I < P.Num(); ++I)
	{
		FVector2f A = P[I - 1], B = P[I]; if (V.bRound)
		{
			const FVector2f D = B - A, F = A - C; const float a = D | D, b = F | D, c = (F | F) - R * R, Q = b * b - a * c; if (a < 1e-6f || Q <= 0) continue; const float S = FMath::Sqrt(Q), T0 = FMath::Max(0.f, (-b - S) / a), T1 = FMath::Min(1.f, (-b + S) / a); if (T0 >= T1) continue; B = A + D * T1; A = A + D * T0;
		}
		else if ((A.X < -40 && B.X < -40) || (A.Y < -40 && B.Y < -40) || (A.X > V.W + 40 && B.X > V.W + 40) || (A.Y > V.H + 40 && B.Y > V.H + 40)) continue;
		const float X = Pass ? W : W + 4; const FLinearColor Q = Pass ? Accent : FLinearColor(.16f, .03f, .005f, 1); Stroke(A, B, X, Q); Disc(B.X, B.Y, X / 2, Q);
	}
}

void AYerevanMenu::Pin(float X, float Y, const FLinearColor& C, float S)
{
	Round(X - 16 * S, Y - 8 * S, 32 * S, 16 * S, 8 * S, FLinearColor(0, 0, 0, .45f), true); for (int32 I = 0; I < 9; ++I) { const float T = I / 9.f, W = 13 * S * T; Disc(X, Y - 26 * S * T - 1, FMath::Max(1.5f, W), C); } Disc(X, Y - 30 * S, 15 * S, C); Disc(X, Y - 30 * S, 5.5f * S, FLinearColor::White);
}

/** 0 straight on, 1 left, 2 right, 3 back. */
void AYerevanMenu::Arrow(int32 T, float X, float Y, float S)
{
	const FLinearColor C(.01f, .01f, .012f, 1); auto Head = [&](FVector2f P, FVector2f D) { const FVector2f N(-D.Y, D.X); for (const float Q : { 1.f, -1.f }) { const FVector2f E = P - D * S * .62f + N * S * .62f * Q; Stroke(P, E, S * .3f, C); Disc(E.X, E.Y, S * .15f, C); } Disc(P.X, P.Y, S * .15f, C); };
	if (!T) { Stroke(FVector2f(X, Y + S * .9f), FVector2f(X, Y - S * .8f), S * .3f, C); Head(FVector2f(X, Y - S * .9f), FVector2f(0, -1)); return; }
	const float M = T == 2 ? 1.f : -1.f; Stroke(FVector2f(X - M * S * .55f, Y + S * .9f), FVector2f(X - M * S * .55f, Y - S * .3f), S * .3f, C); Disc(X - M * S * .55f, Y - S * .3f, S * .15f, C); Stroke(FVector2f(X - M * S * .55f, Y - S * .3f), FVector2f(X + M * S * .8f, Y - S * .3f), S * .3f, C); Head(FVector2f(X + M * S * .9f, Y - S * .3f), FVector2f(M, 0));
}

/** Shops, supermarkets, gyms and the like, when one looks closely enough. */
void AYerevanMenu::DrawPois(const FView& V)
{
	if (V.Half > 900) return; static const FColor Tint[] = { FColor(34, 139, 74), FColor(214, 63, 90), FColor(224, 122, 28), FColor(40, 110, 205), FColor(122, 82, 190), FColor(90, 96, 108) }; TArray<FBox2f> Taken; const bool bNames = V.Half < 420;  // market, sport, food, health, money and service, other shops
	for (const FPoi& Q : Pois)
	{
		const float X = V.X + V.W / 2 + (Q.At.X - V.E) * V.H / (2 * V.Half), Y = V.Y + V.H / 2 - (Q.At.Y - V.N) * V.H / (2 * V.Half); if (X < -20 || Y < -20 || X > V.W + 20 || Y > V.H + 20) continue; const FLinearColor C(Tint[FMath::Min<int32>(Q.Kind, 5)]);
		Disc(X, Y, 8, FLinearColor::White); Disc(X, Y, 6, C); if (!bNames) continue; const float W = Width(Q.Name, Small); const FBox2f B(FVector2f(X - 8, Y - 12), FVector2f(X + 18 + W, Y + 12)); bool bFree = true; for (const FBox2f& T : Taken) bFree &= !T.Intersect(B); if (!bFree) continue; Taken.Add(B);
		for (const FVector2f& O : { FVector2f(1.3f, 0), FVector2f(-1.3f, 0), FVector2f(0, 1.3f), FVector2f(0, -1.3f) }) Text(Q.Name, X + 13 + O.X, Y + O.Y, Small, FLinearColor(1, 1, 1, .9f)); Text(Q.Name, X + 13, Y, Small, C * FLinearColor(.45f, .45f, .45f, 1));
	}
}

/** The loading screen once more, while the garage gets ready behind it, then fading. */
void AYerevanMenu::DrawLoading(float A)
{
	using Q = FYerevanLoading; const float Keep = Al, W = Wide(), T = Tall(), PX = Picture->GetSizeX(), PY = Picture->GetSizeY(), F = FMath::Max(Canvas->SizeX / PX, Canvas->SizeY / PY) * Q::Zoom(); Al = A; DrawRect(FLinearColor(0, 0, 0, A), 0, 0, Canvas->SizeX, Canvas->SizeY);
	DrawTexture(Picture, (Canvas->SizeX - PX * F) / 2, (Canvas->SizeY - PY * F) / 2, PX * F, PY * F, 0, 0, 1, 1, FLinearColor(1, 1, 1, A), BLEND_Translucent); const FBox2f All(FVector2f(0, 0), FVector2f(1, 1)); const float Y = T - Q::LogoUp, H = Q::LogoW * Q::LogoRatio;
	if (Logo) Tile(Logo, L * K, Y * K, Q::LogoW * K, H * K, All, FLinearColor::White); if (Fill) Tile(Fill, L * K, Y * K, Q::LogoW * Q::FillX * K, H * K, FBox2f(FVector2f(0, 0), FVector2f(Q::FillX, 1)), FLinearColor::White);
	Text(Q::Tip(), L, T - Q::LineUp - 44, Strong, Ink(.8f)); Text(TEXT("40.1776\u00B0 N   44.5126\u00B0 E"), W - L, 70, Small, Ink(.7f), 2); Text(TEXT("Republic Square, Yerevan"), L, 70, Small, Ink(.7f)); DrawRect(FLinearColor(1, 1, 1, A), L * K, (T - Q::LineUp) * K, (W - 2 * L) * K, Q::LineH * K); Al = Keep;
}

/** One line of the large menus, as in the first Yerevan Drift: the chosen one is white, steps aside for a dash and says what it does. */
bool AYerevanMenu::Heading(const FString& T, const TCHAR* Hint, float X, float& Y)
{
	const float W = Width(T.ToUpper(), Large); const FHot H = Touch(X - 20, Y, W + 90, 74, 8); const float E = Ease(TEXT("h") + T, H.bOn, 18), M = Y + 37; if (E > .02f) DrawRect(Accent * FLinearColor(1, 1, 1, E * Al), X * K, (M - 3) * K, 38 * E * K, 6 * K);
	Text(T.ToUpper(), X + 56 * E, M, Large, Ink(FMath::Lerp(.5f, 1.f, E))); if (*Hint) Text(Hint, X + 56 * E + W + 24, M + 2, Small, Ink(.8f * E)); Y += 74; return H.bHit;
}

void AYerevanMenu::DrawHUD()
{
	Super::DrawHUD(); APlayerController* PC = GetOwningPlayerController(); if (!PC || !Canvas || !FSlateApplication::IsInitialized()) return;
	const float Was = K; K = FYerevanLoading::Scale(Canvas->SizeX, Canvas->SizeY); L = FYerevanLoading::Margin(Wide());
	if (K != Was || !Fonts[0].HasValidFont())
	{
		const FString D = FPaths::ProjectContentDir() / TEXT("UI/Yerevan-"); struct { const TCHAR* F; float S; } Q[Count_] = { { TEXT("Black"), 58 }, { TEXT("Medium"), 28 }, { TEXT("Regular"), 23 }, { TEXT("Medium"), 23 }, { TEXT("Regular"), 18 }, { TEXT("Black"), 50 } };
		Letters.SetNum(Count_);
		for (int32 I = 0; I < Count_; ++I) { if (!Letters[I]) { Letters[I] = NewObject<UFont>(this); Letters[I]->FontCacheType = EFontCacheType::Runtime; Letters[I]->GetMutableInternalCompositeFont() = FCompositeFont(NAME_None, D + Q[I].F + TEXT(".ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad); } Fonts[I] = FSlateFontInfo(Letters[I].Get(), FMath::RoundToFloat(Q[I].S * K) * .75f); }  // whole pixels: sharp letters
	}
	float X = MX * K, Y = MY * K; if (bFake) { X = Fake.X * K; Y = Fake.Y * K; } else PC->GetMousePosition(X, Y);
	const float DX = X / K - MX, DY = Y / K - MY; if (FMath::Abs(DX) + FMath::Abs(DY) > 1.5f) bKeys = false; MX = X / K; MY = Y / K;
	const bool bAct = Page != Driving && !Next && (Al > .3f || !Picture); bClick = bAct && Hit({ EKeys::LeftMouseButton }); bEnter = bAct && Hit({ EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom }); if (bClick) bKeys = false; Step = 0;
	if (!Down({ EKeys::LeftMouseButton }) && !bFakeHeld && !bClick) { if (Drag.StartsWith(TEXT("Own"))) Save(); Drag.Reset(); bTurning = false; }
	if (bAct)
	{
		const std::initializer_list<FKey> DU = { EKeys::Up, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up }, DD = { EKeys::Down, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down }, DL = { EKeys::Left, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left }, DR = { EKeys::Right, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right };
		bool bAgain = false; if (Down(DU) || Down(DD) || Down(DL) || Down(DR)) { if ((Repeat += Real) > .42f) { Repeat -= .075f; bAgain = true; } } else Repeat = 0;  // held: goes on by itself
		auto Go1 = [&](const std::initializer_list<FKey>& Q) { return int32(Hit(Q) || (bAgain && Down(Q))); }; const int32 V = Go1(DD) - Go1(DU); Step = Go1(DR) - Go1(DL); if (V || Step || bEnter) bKeys = true;
		if (V && Count && Page != Map) { Focus = Page == Garage ? (Focus + V + Count) % Count : Seek(FVector2f(0, V)); bSure = false; }
	}
	Count = 0; Rects.Reset(); Tip.Reset(); const bool bCancel = Hit({ EKeys::Escape, EKeys::Gamepad_FaceButton_Right });
	if (Page == Driving && !Next) { if (Hit({ EKeys::Escape, EKeys::P, EKeys::Gamepad_Special_Right })) Open(Pause); else if (Hit({ EKeys::M })) Open(Map); else if (Hit({ EKeys::R }) && !Next) Go([this] { Rescue(); }, true); }
	else if (bAct && (bCancel || (Page == Pause && Hit({ EKeys::P, EKeys::Gamepad_Special_Right })) || (Page == Map && Hit({ EKeys::M }))))
	{
		const int32 To = Page == Pause || Page == Map ? Driving : Page == Garage ? Main : Page == Settings || Page == Keys ? Back : Page == PlacesPage || Page == Ask ? Pause : -1; if (To >= 0) Go([this, To] { Open(To); });
	}
	const int32 Shown = Page; const float W = Wide(), T = Tall();
	if (Picture && Black > 0) DrawLoading(Black);
	else if (Black > 0) DrawRect(FLinearColor(0, 0, 0, Black), 0, 0, Canvas->SizeX, Canvas->SizeY);
	if (Shown == Garage) { Shade(0, T - 660, W, 660, .97f, true); Shade(0, T - 520, W, 520, .92f, true); Shade(0, 300, W, -300, .6f, true); }
	else if (Shown == Main) Shade(0, 0, L + 900, T, .9f);
	else if (Shown != Driving && Shown != Map) { if (!bInGarage) DrawRect(FLinearColor(.0025f, .003f, .004f, .45f * Al), 0, 0, Canvas->SizeX, Canvas->SizeY); Shade(0, 0, L + (Shown == Settings || Shown == Keys ? 1650 : 1250), T, .97f); }
	if (Shown == Map) DrawFullMap(DX, DY);
	if (Pill.bIsValid && Goal.bIsValid && !bFresh)
	{
		const float F = 1 - FMath::Exp(-Real * 24); Pill.Min = FMath::Lerp(Pill.Min, Goal.Min, F); Pill.Max = FMath::Lerp(Pill.Max, Goal.Max, F); PillR = FMath::Lerp(PillR, GoalR, F);
		if (Shown != Driving && Shown != Pause && Shown != Main && Shown != Ask) Round(Pill.Min.X, Pill.Min.Y, Pill.GetSize().X, Pill.GetSize().Y, PillR, FLinearColor(1, 1, 1, .95f));
	}
	else if (!Goal.bIsValid) Pill.bIsValid = false;
	Goal.bIsValid = false;
	switch (Shown)
	{
	case Driving: DrawDriving(); break; case Pause: DrawPause(); break; case Map: DrawMapKeys(); break; case Settings: DrawSettings(); break; case PlacesPage: DrawPlaces(); break; case Main: DrawMain(); break; case Garage: DrawGarage(); break; case Keys: DrawKeys(); break; case Ask: DrawAsk(); break;
	}
	if (Count && Focus >= Count) Focus = Count - 1;
	if (Step && Count && Shown != Map) Focus = Seek(FVector2f(Step, 0));
	if (Goal.bIsValid && (bFresh || !Pill.bIsValid)) { Pill = Goal; PillR = GoalR; } if (Page == Shown) bFresh = false;
	if (Shown == Garage)  // the empty part of the picture turns the car, so does the right stick
	{
		if (bClick && Drag.IsEmpty() && !Rects.ContainsByPredicate([this](const FBox2f& B) { return B.IsInside(FVector2f(MX, MY)); })) bTurning = true; const float Stick = PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
		if (bTurning || PC->IsInputKeyDown(EKeys::RightMouseButton) || FMath::Abs(Stick) > .2f) { Turn -= DX * .22f + (FMath::Abs(Stick) > .2f ? Stick * 90 * Real : 0); Spin = -1; }
	}
	Fps = FMath::Lerp(Fps, 1.f / FMath::Max(float(FApp::GetDeltaTime()), .001f), .05f);
	if (Get(TEXT("ShowFps")))
	{
		if ((FpsT -= FApp::GetDeltaTime()) < 0) { FpsT = .4f; FpsShown = FMath::RoundToInt(Fps); } const float Keep = Al; Al = 1; const FString N = FString::Printf(TEXT("%d fps"), FpsShown); const float Q = Width(N, Small) + 28;
		Round(W - 40 - Q, 40, Q, 36, 18, FLinearColor(0, 0, 0, .55f)); Text(N, W - 54, 58, Small, Ink(1), 2); Al = Keep;
	}
	Faked.Reset();
}

void AYerevanMenu::MenuSay()
{
	const FBox2f B = Rects.IsValidIndex(Focus) ? Rects[Focus] : FBox2f(); UE_LOG(LogTemp, Display, TEXT("MENU page %d tab %d focus %d of %d at %.0f %.0f size %.0f %.0f keys %d turn %.1f car %d paint %d route %d black %.2f"), Page, Tab, Focus, Rects.Num(), B.Min.X, B.Min.Y, B.GetSize().X, B.GetSize().Y, bKeys, Turn, Get(TEXT("Car")), Get(FString::Printf(TEXT("Paint%d"), Get(TEXT("Car")))), Get(TEXT("BusRoute")), Black);
}

void AYerevanMenu::DrawDriving()
{
	const float S = 264, X = 40, Y = 40; const APawn* P = GetOwningPawn(); float Under = Y;
	if (Get(TEXT("ShowMap")) && Corner && P)
	{
		static const float Areas[] = { 160, 260, 430 }; const float H = Areas[FMath::Clamp(Get(TEXT("MapArea")), 0, 2)]; Corner->SetScalarParameterValue(TEXT("Half"), H); Corner->SetScalarParameterValue(TEXT("Arrow"), 1.6f);
		Round(X - 22, Y - 18, S + 44, S + 44, S, FLinearColor(0, 0, 0, .5f), true); Disc(X + S / 2, Y + S / 2, S / 2 + 3, FLinearColor(0, 0, 0, .5f)); DrawMap(Corner, X, Y, S, S); const FVector2f C = East(P->GetActorLocation()); DrawWay({ C.X, C.Y, H, X, Y, S, S, true }, 6); Under = Y + S + 16;
	}
	auto Far = [](float D) { D /= 100; return D < 1000 ? FString::Printf(TEXT("%d m"), FMath::Max(10, FMath::RoundToInt(D / 10) * 10)) : FString::Printf(TEXT("%.1f km"), D / 1000); };
	if (bTarget)
	{
		int32 T = 0; for (const FIntPoint& Q : Turns) if (Q.X > WayAt) { T = Q.Y; break; } const bool bNear = T && NextTurn >= 0 && NextTurn < 40000; const FString A = bNear ? Far(NextTurn) : Far(Rest), B = !bNear ? TargetName : T == 1 ? TEXT("Turn left") : T == 2 ? TEXT("Turn right") : TEXT("Turn round");
		const float W = FMath::Max(S, 96 + FMath::Max(Width(A, Item), Width(B, Small)) + 28); Round(X, Under, W, 84, 20, FLinearColor(.006f, .0065f, .008f, .82f)); Disc(X + 44, Under + 42, 27, Accent); Arrow(bNear ? T : 0, X + 44, Under + 42, 15); Text(A, X + 88, Under + 30, Item, Ink(1)); Text(B, X + 88, Under + 60, Small, Ink(.8f));
	}
	else if (Arrived > 0) { const float W = 88 + Width(TEXT("You have arrived"), Strong) + 28; Round(X, Under, W, 64, 20, FLinearColor(.006f, .0065f, .008f, .82f)); Pin(X + 44, Under + 48, Accent); Text(TEXT("You have arrived"), X + 80, Under + 32, Strong, Ink(1)); }
}

void AYerevanMenu::DrawMain()
{
	const float T = Tall(), W = 560; if (Logo) Tile(Logo, L * K, 96 * K, W * K, W * FYerevanLoading::LogoRatio * K, FBox2f(FVector2f(0, 0), FVector2f(1, 1)), FLinearColor::White);
	if (Fill) Tile(Fill, L * K, 96 * K, W * FYerevanLoading::FillX * K, W * FYerevanLoading::LogoRatio * K, FBox2f(FVector2f(0, 0), FVector2f(FYerevanLoading::FillX, 1)), FLinearColor::White);
	float Y = T - 96 - 5 * 74; const FString Car = Cars.IsValidIndex(Pick) ? Cars[Pick].Name : FString();
	if (Heading(TEXT("Drive"), *Car, L, Y)) Drive();
	if (Heading(TEXT("Garage"), TEXT("Cars and paint"), L, Y)) Go([this] { Open(Garage); });
	if (Heading(TEXT("Settings"), TEXT("Graphics, sound, driving"), L, Y)) Go([this] { Open(Settings); });
	if (Heading(TEXT("Controls"), TEXT("Keyboard and gamepad"), L, Y)) Go([this] { Open(Keys); });
	if (Heading(TEXT("Quit"), TEXT(""), L, Y)) Go([this] { Quit(); }, true);
}

void AYerevanMenu::DrawPause()
{
	Text(TEXT("PAUSED"), L, 112, Title, Ink(1)); float Y = 176;
	if (Heading(TEXT("Resume"), TEXT("Esc"), L, Y)) Go([this] { Open(Driving); });
	if (Heading(TEXT("Map"), TEXT("Drive or teleport anywhere"), L, Y)) Go([this] { Open(Map); });
	if (Heading(TEXT("Places"), TEXT("Sights and streets"), L, Y)) Go([this] { Open(PlacesPage); });
	if (Heading(TEXT("Back to the road"), TEXT("R"), L, Y)) Go([this] { Rescue(); }, true);
	Y += 18;
	if (Heading(TEXT("Garage"), TEXT("Change the car"), L, Y)) Go([this] { Open(Garage); }, true);
	if (Heading(TEXT("Settings"), TEXT(""), L, Y)) Go([this] { Open(Settings); });
	if (Heading(TEXT("Controls"), TEXT(""), L, Y)) Go([this] { Open(Keys); });
	Y += 18;
	if (Heading(TEXT("Main menu"), TEXT(""), L, Y)) Go([this] { Open(Main); }, true);
	if (Heading(TEXT("Quit"), TEXT(""), L, Y)) Go([this] { Open(Ask); });
}

void AYerevanMenu::DrawAsk()
{
	Text(TEXT("QUIT THE GAME?"), L, 112, Title, Ink(1)); float Y = 176;
	if (Heading(TEXT("Keep driving"), TEXT(""), L, Y)) Go([this] { Open(Driving); });
	if (Heading(TEXT("Quit"), TEXT(""), L, Y)) Go([this] { Quit(); }, true);
}

void AYerevanMenu::DrawGarage()
{
	if (!Cars.IsValidIndex(Pick)) { Head(TEXT("Garage"), Main); return; }
	const float R = Wide() - L, T = Tall(); const FYerevanCar& C = Cars[Pick]; auto Choose = [this](int32 I) { I = FMath::Clamp(I, 0, Cars.Num() - 1); if (I != Pick) { PickT = .3f; Pick = I; } };
	{  // the cars side by side; more than fit slide along
		const float Y = T - 372, H = 54, See = R - L + 20; TArray<float> At; float X = 0; for (const FYerevanCar& Q : Cars) { At.Add(X); X += Width(Q.Name, Strong) + 48; } At.Add(X);
		int32 First = 0; while (First < Pick && At[FMath::Min(Pick + 2, Cars.Num())] - 48 - At[First] > See) ++First; const float Off = Ease(TEXT("strip"), At[First], 14); int32 On = Pick, Click = -1;
		auto Seen_ = [&](int32 I) { return FMath::Clamp(FMath::Min(At[I] - Off + 24, See - (At[I + 1] - 48 - Off) + 24) / 24, 0.f, 1.f); };  // one that does not fit is not shown
		for (int32 I = 0; I < Cars.Num(); ++I) if (Seen_(I) > .9f && Over(L + At[I] - Off - 24, Y, At[I + 1] - At[I], H)) On = I;
		if (bKeys) On = Pick; const float W = At[On + 1] - At[On] - 48; const FHot Q = Touch(L + At[On] - Off - 20, Y, W + 40, H); if (Q.bHit && !bEnter) Click = On; if (Q.bOn && Step) { Click = Pick + Step; Step = 0; }
		for (int32 I = 0; I < Cars.Num(); ++I)
		{
			const float XX = L + At[I] - Off, WW = At[I + 1] - At[I] - 48, Cov = Cover(XX - 20, Y, WW + 40, H), S = Seen_(I); if (I == Pick) Round(XX - 20, Y, WW + 40, H, 14, FLinearColor(1, 1, 1, .17f * (1 - Cov) * S));
			FLinearColor Q2 = Ink(I == Pick ? 1.f : .74f, Cov); Q2.A *= S; Text(Cars[I].Name, XX, Y + H / 2, Strong, Q2);
		}
		if (Chevron(false, L - 49, Y + H / 2, 0, Pick > 0) && bClick) Click = Pick - 1; if (Chevron(true, R + 49, Y + H / 2, 0, Pick < Cars.Num() - 1) && bClick) Click = Pick + 1;
		if (Hit({ EKeys::Q, EKeys::Gamepad_LeftShoulder })) Click = Pick - 1; if (Hit({ EKeys::E, EKeys::Gamepad_RightShoulder })) Click = Pick + 1; if (Click >= 0) Choose(Click); if (Q.bHit && bEnter) { Drive(); return; }
	}
	float X = L; for (const FString& F : C.Facts) { FString A, B; if (!F.Split(TEXT("|"), &A, &B)) A = F; X += Text(A, X, T - 284, Small, Ink(.74f)) + 10; X += Text(B, X, T - 284, Body, Ink(.94f)) + 36; }
	const float Y = T - 214; const int32 Has = FMath::Clamp(Get(FString::Printf(TEXT("Paint%d"), Pick)), 0, Paints);
	if (bPaintable)
	{
		int32 On = Has, Click = -1; for (int32 I = 0; I <= Paints; ++I) if (!bKeys && Over(L - 4 + 48 * I, Y - 26, 48, 52)) On = I;
		const FHot Q = Touch(L - 4 + 48 * On, Y - 24, 48, 48, 24); if (Q.bHit && !bEnter) Click = On; if (Q.bOn && Step) { Click = FMath::Clamp(Has + Step, 0, Paints); Step = 0; }
		for (int32 I = 0; I <= Paints; ++I)
		{
			const float XX = L + 20 + 48 * I; FLinearColor P = I == Paints ? Own(Pick) : I ? PaintList[I].C : Factory; P.A = 1; if (I == Has) { Disc(XX, Y, 22, Accent * FLinearColor(1, 1, 1, 1 - Cover(XX - 24, Y - 24, 48, 48))); Disc(XX, Y, 19, FLinearColor(.004f, .0045f, .006f, 1)); } Disc(XX, Y, 16, FLinearColor(1, 1, 1, .34f)); Disc(XX, Y, 15, P);
			if (I == Paints) { for (int32 N = 0; N < 18; ++N) Disc(XX + 12 * FMath::Cos(N * PI / 9), Y + 12 * FMath::Sin(N * PI / 9), 3.6f, Hsv(N * 20, 1, 1)); }
		}
		const int32 Show = Q.bOn && !bKeys ? On : Has; Text(Show < Paints ? PaintList[Show].Name : TEXT("Your own colour"), L + 48 * Paints + 62, Y, Body, Ink(.94f)); if (Click >= 0 && Click != Has && Pick == Get(TEXT("Car"))) ChoosePaint(Click);
	}
	else Text(TEXT("Wears its own old paint"), L, Y, Body, Ink(.74f));
	if (C.Routes.Num())
	{
		const float X0 = L + 48 * Paints + 278; const int32 V = FMath::Clamp(Get(TEXT("BusRoute")), 0, C.Routes.Num() - 1); TArray<FString> P; C.Routes[V].ParseIntoArray(P, TEXT("|")); const FHot Q = Touch(X0, Y - 27, 220, 54);
		Text(TEXT("Route"), X0 + 20, Y, Body, Ink(.74f, Q.Cov)); if (P.Num()) Text(P[0], X0 + 154, Y, Strong, Ink(1, Q.Cov), 1); const bool A = Chevron(false, X0 + 112, Y, Q.Cov, true), B = Chevron(true, X0 + 196, Y, Q.Cov, true); int32 D = Q.bOn ? Step : 0; if (D) Step = 0;
		if (!D && Q.bHit) D = bClick && Over(X0 + 88, Y - 24, 46, 48) ? -1 : 1; if (D) Set(TEXT("BusRoute"), (V + D + C.Routes.Num()) % C.Routes.Num());
		if (P.Num() > 1) Text(P[1], X0 + 244, Y - (P.Num() > 2 ? 13 : 0), Body, Ink(.94f)); if (P.Num() > 2) Text(P[2], X0 + 244, Y + 16, Small, Ink(.74f));
	}
	{ const FHot Q = Touch(L, T - 150, 200, 58, 16); Round(L, T - 150, 200, 58, 16, Accent * FLinearColor(1, 1, 1, 1 - Q.Cov)); Text(TEXT("Drive"), L + 100, T - 121, Item, Ink(1, 1), 1); if (Q.bHit) Drive(); }
Head(TEXT("Garage"), Main);
	if (bPaintable && Has == Paints && Pick == Get(TEXT("Car")))
	{
		float Z = T - 610; auto Key = [this](int32 I) { return FString::Printf(TEXT("%s%d"), Mixed[I].Name, Pick); }; const float Hue = Get(Key(0)), Sat = Get(Key(1)) / 100.f, Val = Get(Key(2)) / 100.f; const FLinearColor Now = Own(Pick);
		Round(L - 32, Z - 40, 492, 218, 18, FLinearColor(.0025f, .003f, .004f, .66f));
		Mix_(TEXT("Colour"), Key(0), 360, Z, [](float A) { return Hsv(A * 359.9f, 1, 1); }); Mix_(TEXT("Strength"), Key(1), 100, Z + 46, [=](float A) { return Hsv(Hue, A, FMath::Max(Val, .35f)); });
		Mix_(TEXT("Brightness"), Key(2), 100, Z + 92, [=](float A) { return Hsv(Hue, Sat, A); }); Mix_(TEXT("Metallic"), Key(3), 100, Z + 138, [=](float A) { return FMath::Lerp(Now * .5f, Now * .5f + FLinearColor(.45f, .45f, .45f), A) * FLinearColor(1, 1, 1, 0) + FLinearColor(0, 0, 0, 1); });
	}
}

void AYerevanMenu::DrawSettings()
{
	UGameUserSettings* G = UGameUserSettings::GetGameUserSettings(); const TCHAR* Tabs[] = { TEXT("Graphics"), TEXT("Display"), TEXT("Sound"), TEXT("Driving"), TEXT("Map") }; bool bDirty = false;
	{
		float At[6] = { L - 20 }; for (int32 I = 0; I < 5; ++I) At[I + 1] = At[I] + Width(Tabs[I], Strong) + 48; int32 On = Tab, New = Tab; for (int32 I = 0; I < 5; ++I) if (!bKeys && Over(At[I], 176, At[I + 1] - At[I], 48)) On = I;
		const FHot Q = Touch(At[On], 176, At[On + 1] - At[On], 48); if (Q.bHit) New = On; if (Q.bOn && Step) { New = Tab + Step; Step = 0; } if (Hit({ EKeys::Q, EKeys::Gamepad_LeftShoulder })) New = Tab - 1; if (Hit({ EKeys::E, EKeys::Gamepad_RightShoulder })) New = Tab + 1;
		for (int32 I = 0; I < 5; ++I) { const float W = At[I + 1] - At[I], C = Cover(At[I], 176, W, 48); if (I == Tab) Round(At[I], 176, W, 48, 14, FLinearColor(1, 1, 1, .17f * (1 - C))); Text(Tabs[I], At[I] + W / 2, 200, Strong, Ink(I == Tab ? 1.f : .74f, C), 1); }
		New = FMath::Clamp(New, 0, 4); if (New != Tab) { Tab = New; bSure = false; Eased.Add(TEXT("tab"), 0); if (Focus > 0) Focus = 1; }
	}
	const float Keep = Al; Al *= Ease(TEXT("tab"), 1, 14); float Y = 250;
	const bool bGiven = G->GetShadowQuality() == 2 && G->GetTextureQuality() == 1 && G->GetFoliageQuality() == 1 && G->GetViewDistanceQuality() == 1 && G->GetVisualEffectQuality() == 1 && G->GetAntiAliasingQuality() == 1 && G->GetPostProcessingQuality() == 1;
	auto Quality = [&](const TCHAR* T, int32 V, TFunctionRef<void(int32)> Put, const TCHAR* Hint = nullptr) { if (const int32 D = Choice(T, V < 0 && bGiven ? FString(TEXT("Recommended")) : Name(QualityNames, V), Y, V > 0, V < 3, Hint)) { Put(D == 9 ? 0 : FMath::Clamp(FMath::Max(V, 0) + D, 0, 3)); bDirty = true; } };
	if (Tab == 0)
	{
		Quality(TEXT("Overall quality"), G->GetOverallScalabilityLevel(), [G, this](int32 V) { G->SetOverallScalabilityLevel(V); Set(TEXT("Reflect"), V + 1); }, TEXT("Sets everything below at once. Medium suits a graphics card with 6 GB."));
		Quality(TEXT("Textures"), G->GetTextureQuality(), [G](int32 V) { G->SetTextureQuality(V); }, TEXT("High and Epic need more than 6 GB of graphics memory."));
		Quality(TEXT("Shadows"), G->GetShadowQuality(), [G](int32 V) { G->SetShadowQuality(V); });
		Option(TEXT("Weather"), TEXT("Weather"), { TEXT("Sunny"), TEXT("Overcast, wet roads") }, Y);
		Option(TEXT("Reflections"), TEXT("Reflect"), { TEXT("Off"), TEXT("Low"), TEXT("Live"), TEXT("Live, high"), TEXT("Live, epic") }, Y, TEXT("Live: the paint mirrors the street around the car."));
		Quality(TEXT("Trees and grass"), G->GetFoliageQuality(), [G](int32 V) { G->SetFoliageQuality(V); });
		Quality(TEXT("View distance"), G->GetViewDistanceQuality(), [G](int32 V) { G->SetViewDistanceQuality(V); });
		Quality(TEXT("Effects"), G->GetVisualEffectQuality(), [G](int32 V) { G->SetVisualEffectQuality(V); });
		Quality(TEXT("Smooth edges"), G->GetAntiAliasingQuality(), [G](int32 V) { G->SetAntiAliasingQuality(V); });
		Quality(TEXT("Glow and lens"), G->GetPostProcessingQuality(), [G](int32 V) { G->SetPostProcessingQuality(V); });
		if (Toggle(TEXT("Motion blur"), Get(TEXT("Blur")) > 0, Y)) Set(TEXT("Blur"), !Get(TEXT("Blur")));
	}
	else if (Tab == 1)
	{
		const int32 M = G->GetFullscreenMode(); const FIntPoint R = G->GetScreenResolution(); const TArray<FString> Modes = { TEXT("Full screen"), TEXT("Borderless"), TEXT("Window") };
		if (const int32 D = Choice(TEXT("Window"), Name(Modes, M), Y, M > 0, M < 2)) { G->SetFullscreenMode(EWindowMode::Type(D == 9 ? 0 : M + D)); bScreen = true; }
		const int32 At = Sizes.IndexOfByKey(R), N = Sizes.Num(); if (const int32 D = Choice(TEXT("Resolution"), FString::Printf(TEXT("%d \u00D7 %d"), R.X, R.Y), Y, N && At != 0, N && At < N - 1)) if (N) { G->SetScreenResolution(Sizes[D == 9 ? 0 : At == INDEX_NONE ? N - 1 : FMath::Clamp(At + D, 0, N - 1)]); bScreen = true; }
		float U, S, A, B; G->GetResolutionScaleInformationEx(U, S, A, B); int32 V = FMath::Clamp(FMath::RoundToInt(S / 5), 10, 20); if (Slide(TEXT("Picture sharpness"), V, 10, 20, FString::Printf(TEXT("%d %%"), V * 5), Y, TEXT("Lower is faster and softer."))) { G->SetResolutionScaleValueEx(V * 5); bDirty = true; }
		const float Limits[] = { 30, 60, 75, 120, 144, 0 }; int32 I = 5; for (int32 J = 0; J < 5; ++J) if (FMath::IsNearlyEqual(G->GetFrameRateLimit(), Limits[J], 1.f)) I = J;
		if (const int32 D = Choice(TEXT("Frame rate limit"), I == 5 ? FString(TEXT("None")) : FString::Printf(TEXT("%d fps"), int32(Limits[I])), Y, I > 0, I < 5)) { G->SetFrameRateLimit(Limits[D == 9 ? 0 : I + D]); bDirty = true; }
		if (Toggle(TEXT("V-Sync"), G->IsVSyncEnabled(), Y, TEXT("No torn pictures, but the controls answer a little later."))) { G->SetVSyncEnabled(!G->IsVSyncEnabled()); bDirty = true; }
		int32 Q = Get(TEXT("Bright")); if (Slide(TEXT("Brightness"), Q, 0, 10, Q == 5 ? FString(TEXT("Normal")) : FString::Printf(TEXT("%s%d"), Q > 5 ? TEXT("+") : TEXT("\u2212"), FMath::Abs(Q - 5)), Y)) Set(TEXT("Bright"), Q);
		if (Toggle(TEXT("Show frame rate"), Get(TEXT("ShowFps")) > 0, Y)) Set(TEXT("ShowFps"), !Get(TEXT("ShowFps")));
	}
	else if (Tab == 2)
	{
		int32 V = Get(TEXT("Volume")); if (Slide(TEXT("Volume"), V, 0, 10, V ? FString::Printf(TEXT("%d %%"), V * 10) : FString(TEXT("Mute")), Y)) Set(TEXT("Volume"), V);
		if (Toggle(TEXT("Engine sound"), Get(TEXT("Engine")) > 0, Y, TEXT("Off: only tyres, wind and the city are heard."))) Set(TEXT("Engine"), !Get(TEXT("Engine")));
	}
	else if (Tab == 3)
	{
		Option(TEXT("Handling"), TEXT("Handling"), { TEXT("Loose"), TEXT("Normal") }, Y, Get(TEXT("Handling")) ? TEXT("The car grips. The hand brake starts a drift, gas and steering hold it.") : TEXT("For experts: the gas alone breaks the rear loose."));
		Option(TEXT("Camera"), TEXT("Camera"), { TEXT("Near"), TEXT("Normal"), TEXT("Far") }, Y);
		Option(TEXT("Traffic"), TEXT("Traffic"), { TEXT("None"), TEXT("Light"), TEXT("Normal"), TEXT("Heavy") }, Y);
		if (Toggle(TEXT("Skid marks"), Get(TEXT("Marks")) > 0, Y)) Set(TEXT("Marks"), !Get(TEXT("Marks")));
	}
	else
	{
		if (Toggle(TEXT("Map while driving"), Get(TEXT("ShowMap")) > 0, Y)) Set(TEXT("ShowMap"), !Get(TEXT("ShowMap")));
		Option(TEXT("Map area"), TEXT("MapArea"), { TEXT("Close"), TEXT("Normal"), TEXT("Wide") }, Y);
	}
	if (bDirty) { G->ApplyNonResolutionSettings(); Apply(TEXT("Blur")); G->SaveSettings(); }  // the quality level resets the blur
	Y += 26; const FString R = bSure ? TEXT("Press again to reset every setting") : TEXT("Reset to defaults"); const FHot Q = Touch(L - 20, Y, Ease(TEXT("reset"), Width(R, Body)) + 40, RowH); Text(R, L, Y + RowH / 2, Body, Ink(.94f, Q.Cov)); if (!Q.bOn) bSure = false;
	if (Q.bHit && !bSure) bSure = true;
	else if (Q.bHit)
	{
		bSure = false; for (const FChoice& D : Choices) if (!Kept(D.Name)) Values[D.Name] = D.Default;
		G->SetOverallScalabilityLevel(1); G->SetShadowQuality(2); G->SetResolutionScaleValueEx(100); G->SetFrameRateLimit(0); G->SetVSyncEnabled(false); G->ApplyNonResolutionSettings(); G->SaveSettings(); for (const FChoice& D : Choices) Apply(D.Name); Save();
	}
	if (!Tip.IsEmpty()) Text(Tip, L, Tall() - 70, Small, Ink(.74f)); Al = Keep; Head(TEXT("Settings"), Back);
}

void AYerevanMenu::DrawPlaces()
{
	const int32 Rows = FMath::Max(9, (Places.Num() + 1) / 2);
	for (int32 I = 0; I < Places.Num(); ++I) if (Line(Places[I].Name, L + 340 * (I / Rows), 180 + 56 * (I % Rows), 290, Body)) { const FYerevanPlace To = Places[I]; Go([this, To] { Teleport(To); }, true); }
	if (Corner && Places.Num())  // where the chosen place is
	{
		if (Focus < Places.Num()) PlaceAt = Focus; FYerevanPlace P = Places[FMath::Clamp(PlaceAt, 0, Places.Num() - 1)]; P.Pos.X = Ease(TEXT("px"), P.Pos.X, 9); P.Pos.Y = Ease(TEXT("py"), P.Pos.Y, 9);
		const float X0 = L + 340 * FMath::DivideAndRoundUp(Places.Num(), Rows) + 20, X1 = Wide() - L, R = FMath::Min((X1 - X0) / 2, Tall() / 2 - 150), X = FMath::Max(X1 - R, (X0 + X1) / 2), Y = Tall() / 2 + 30; Corner->SetScalarParameterValue(TEXT("Half"), 620); Corner->SetScalarParameterValue(TEXT("Arrow"), .9f); if (Al > .5f) DrawMap(Corner, X - R, Y - R, 2 * R, 2 * R, &P);
	}
	Head(TEXT("Places"), Pause);
}

void AYerevanMenu::DrawKeys()
{
	const TCHAR* Q[][3] = { { TEXT("Accelerate"), TEXT("W"), TEXT("RT") }, { TEXT("Brake and reverse"), TEXT("S"), TEXT("LT") }, { TEXT("Steer"), TEXT("A|D"), TEXT("Left stick") }, { TEXT("Handbrake"), TEXT("Space"), TEXT("LB") }, { TEXT("Horn"), TEXT("H"), TEXT("") }, { TEXT("Change camera"), TEXT("Tab"), TEXT("View") }, { TEXT("Look around"), TEXT("Mouse"), TEXT("Right stick") }, { TEXT("Back on the road"), TEXT("R"), TEXT("D-pad up") }, { TEXT("Map"), TEXT("M"), TEXT("") }, { TEXT("Menu"), TEXT("Esc|P"), TEXT("Menu") } };
	const float A = L + 460, B = L + 700; Text(TEXT("Keyboard"), A, 196, Small, Ink(.74f)); Text(TEXT("Gamepad"), B, 196, Small, Ink(.74f)); float Y = 226;
	for (const auto& R : Q)
	{
		Text(R[0], L, Y + RowH / 2, Body, Ink(.94f)); for (int32 C = 1; C < 3; ++C) { TArray<FString> P; FString(R[C]).ParseIntoArray(P, TEXT("|")); float X = C == 1 ? A : B; for (const FString& S : P) { const float W = FMath::Max(38.f, Width(S, Small) + 24); Round(X, Y + 8, W, 38, 9, FLinearColor(1, 1, 1, .15f)); Text(S, X + W / 2, Y + RowH / 2, Small, Ink(1), 1); X += W + 8; } }
		Y += RowH; Round(L, Y, RowW, 1.01f / K, 1, FLinearColor(1, 1, 1, .11f));
	}
	Head(TEXT("Controls"), Back);
}

void AYerevanMenu::DrawFullMap(float DX, float DY)
{
	const APlayerController* PC = GetOwningPlayerController(); if (!Full) return; const float H = Tall(); float Zoom = 0; auto Stick = [PC](const FKey& Q) { const float V = PC->GetInputAnalogKeyState(Q); return FMath::Abs(V) > .2f ? V : 0.f; };
	if (Hit({ EKeys::MouseScrollUp })) Zoom = -1; if (Hit({ EKeys::MouseScrollDown })) Zoom = 1; Half = FMath::Clamp(Half * FMath::Pow(1.25f, Zoom + Real * 5 * (float(Down({ EKeys::Subtract, EKeys::Hyphen, EKeys::Gamepad_LeftTrigger })) - float(Down({ EKeys::Add, EKeys::Equals, EKeys::Gamepad_RightTrigger })))), 120.f, 4400.f); const float See = Ease(TEXT("half"), Half, 14);
	if (bTurning && !bClick) { PanE -= DX * 2 * See / H; PanN += DY * 2 * See / H; }
	PanE += Real * See * 1.4f * (float(Down({ EKeys::Right, EKeys::Gamepad_DPad_Right })) - float(Down({ EKeys::Left, EKeys::Gamepad_DPad_Left })) + Stick(EKeys::Gamepad_LeftX)); PanN += Real * See * 1.4f * (float(Down({ EKeys::Up, EKeys::Gamepad_DPad_Up })) - float(Down({ EKeys::Down, EKeys::Gamepad_DPad_Down })) + Stick(EKeys::Gamepad_LeftY));
	Full->SetScalarParameterValue(TEXT("Half"), See); Full->SetScalarParameterValue(TEXT("PanE"), PanE); Full->SetScalarParameterValue(TEXT("PanN"), PanN); Full->SetScalarParameterValue(TEXT("Aspect"), Wide() / H);
	DrawMap(Full, 0, 0, Wide(), H); if (Al < 1) DrawRect(FLinearColor(0, 0, 0, 1 - Al), 0, 0, Canvas->SizeX, Canvas->SizeY);
}

void AYerevanMenu::DrawMapKeys()
{
	const float R = Wide() - 40, B = Tall() - 40; const FLinearColor Plate(.006f, .0065f, .008f, .86f); bool bOn = false; const APawn* P = GetOwningPawn(); if (!P) return;
	const FVector2f Me = East(P->GetActorLocation()); const FView V{ Me.X + PanE, Me.Y + PanN, Eased.FindRef(TEXT("half")), 0, 0, Wide(), Tall(), false }; DrawPois(V); DrawWay(V, 9);
	auto Knob = [&](float X, float Y, bool bRight) { Round(X - 40, Y - 36, 80, 80, 40, FLinearColor(0, 0, 0, .4f), true); Disc(X, Y, 28, Plate * FLinearColor(1, 1, 1, 1 - Cover(X - 28, Y - 28, 56, 56))); const FHot H = Touch(X - 28, Y - 28, 56, 56, 28); bOn |= H.bOver; return H; };
	auto Button = [&](const TCHAR* T, const TCHAR* Key, float X, float Y, float W, bool bMain) { const FHot H = Touch(X, Y, W, 54, 14); bOn |= H.bOver; Round(X, Y, W, 54, 14, (bMain ? Accent : FLinearColor(1, 1, 1, .15f)) * FLinearColor(1, 1, 1, 1 - H.Cov)); const float A = Width(T, Strong), K0 = Width(Key, Small); const float X0 = X + (W - A - 12 - K0) / 2; Text(T, X0, Y + 27, Strong, Ink(1, bMain ? 1.f : H.Cov)); Text(Key, X0 + A + 12, Y + 27, Small, Ink(.6f, bMain ? 1.f : H.Cov)); return H.bHit; };
	{ const float W = Width(TEXT("Map"), Item) + 96; Round(28, 32, W + 24, 80, 40, FLinearColor(0, 0, 0, .4f), true); Round(40, 40, W, 56, 28, Plate * FLinearColor(1, 1, 1, 1 - Cover(40, 40, W, 56))); const FHot H = Touch(40, 40, W, 56, 28); bOn |= H.bOver; Text(TEXT("\u2039"), 70, 66, Item, Ink(.94f, H.Cov), 1); Text(TEXT("Map"), 94, 68, Item, Ink(1, H.Cov)); if (H.bHit && bClick) Go([this] { Open(Driving); }); }
	for (int32 I = 0; I < 2; ++I) { const float X = R - 28, Y = B - 28 - 66 * (1 - I); const FHot H = Knob(X, Y, I > 0); const FLinearColor C = Ink(1, H.Cov); Round(X - 9, Y - 1.5f, 18, 3, 1.5f, C); if (!I) Round(X - 1.5f, Y - 9, 3, 18, 1.5f, C); if (H.bHit && bClick) Half = FMath::Clamp(Half * (I ? 1.5f : 1 / 1.5f), 120.f, 4400.f); }
	const FString N = TEXT("Map data: OpenStreetMap contributors"); const float W = Width(N, Small) + 28; Round(40, B - 34, W, 34, 17, Plate); Text(N, 54, B - 17, Small, Ink(.86f));
	auto Put = [&](float X, float Y) { const FVector2f E(V.E + (X - V.W / 2) * 2 * V.Half / V.H, V.N - (Y - V.H / 2) * 2 * V.Half / V.H); Mark = Scene(E); Mark.Z = P->GetActorLocation().Z; MarkName = TEXT("Marked place"); float Best = 26 * 2 * V.Half / V.H; for (const FPoi& Q : Pois) if (V.Half < 900 && FVector2f::Distance(Q.At, E) < Best) { Best = FVector2f::Distance(Q.At, E); MarkName = Q.Name; Mark = Scene(Q.At); } for (const FYerevanPlace& Q : Places) if (FVector2f::Distance(East(Q.Pos), E) < Best) { Best = FVector2f::Distance(East(Q.Pos), E); MarkName = Q.Name; Mark = Q.Pos; } bMark = true; };
	if (bTarget) { const FVector2f T = OnMap(V, Target); Pin(T.X, T.Y, Accent, 1.1f); }
	const float CW = 470, CX = (Wide() - CW) / 2, CY = B - 172;
	if (bMark)
	{
		const FVector2f T = OnMap(V, Mark); Pin(T.X, T.Y, FLinearColor(.02f, .022f, .028f, 1), 1.1f); Round(CX - 30, CY - 22, CW + 60, 172 + 60, 40, FLinearColor(0, 0, 0, .45f), true); Round(CX, CY, CW, 172, 26, Plate); bOn |= Over(CX, CY, CW, 172);
		const float D = float(FVector::Dist2D(Mark, P->GetActorLocation())) / 100; Text(MarkName, CX + 28, CY + 38, Item, Ink(1)); Text(D < 1000 ? FString::Printf(TEXT("%d m away"), FMath::RoundToInt(D)) : FString::Printf(TEXT("%.1f km away"), D / 1000), CX + 28, CY + 72, Small, Ink(.74f));
		const FVector To = Mark; const FString Name_ = MarkName; if (Button(TEXT("Drive there"), TEXT("Enter"), CX + 24, CY + 98, 214, true) || Hit({ EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom })) { bMark = false; Navigate(To, Name_); Go([this] { Open(Driving); }); }
		else if (Button(TEXT("Teleport"), TEXT("T"), CX + 248, CY + 98, 198, false) || Hit({ EKeys::T, EKeys::Gamepad_FaceButton_Top })) { bMark = false; Go([this, To] { Jump(To); }, true); }
	}
	else if (bTarget) { const float X = CX + 60, W2 = CW - 120; if (Button(TEXT("Stop navigation"), TEXT("X"), X, B - 54, W2, false) || Hit({ EKeys::X, EKeys::Gamepad_FaceButton_Left })) { bTarget = false; Way_.Reset(); } }
	else { const FString H = TEXT("Click a place to drive there or teleport"); const float W2 = Width(H, Small) + 36; Round((Wide() - W2) / 2, B - 40, W2, 40, 20, Plate); Text(H, Wide() / 2, B - 20, Small, Ink(.94f), 1); if (bKeys) { Round(Wide() / 2 - 12, Tall() / 2 - 1.5f, 24, 3, 1.5f, FLinearColor(0, 0, 0, .8f)); Round(Wide() / 2 - 1.5f, Tall() / 2 - 12, 3, 24, 1.5f, FLinearColor(0, 0, 0, .8f)); } if (bEnter) Put(Wide() / 2, Tall() / 2); }
	if (bClick && !bOn) { bTurning = bPress = true; PressX = MX; PressY = MY; }
	else if (bPress && !Down({ EKeys::LeftMouseButton }) && !bFakeHeld) { bPress = false; if (FMath::Abs(MX - PressX) + FMath::Abs(MY - PressY) < 9) Put(MX, MY); }
}
