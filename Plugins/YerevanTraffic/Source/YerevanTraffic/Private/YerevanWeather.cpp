#include "YerevanMenu.h"
#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "YerevanTraffic.h"

namespace
{
	enum { Sunny, Cloudy, Wet, Rain, Storm, Snow, Fog, Auto, Live };
	enum { Grey, Damp, Drops, Flakes, White, Mist };  // clouds, wet roads, falling rain, falling snow, snow on the ground, fog
	const TCHAR* Names[] = { TEXT("Sunny"), TEXT("Cloudy"), TEXT("Wet roads"), TEXT("Rain"), TEXT("Thunderstorm"), TEXT("Snow"), TEXT("Fog"), TEXT("Automatic"), TEXT("Yerevan right now") };
	const float Air[][6] = { { 0, 0, 0, 0, 0, 0 }, { 1, 0, 0, 0, 0, .02f }, { 1, 1, 0, 0, 0, .03f }, { 1, 1, .7f, 0, 0, .12f }, { 1, 1, 1, 0, 0, .18f }, { 1, .3f, 0, 1, 1, .3f }, { 1, .35f, 0, 0, 0, 1 } };
}

TArray<FString> AYerevanMenu::Weathers() { TArray<FString> R; for (const TCHAR* N : Names) R.Add(N); return R; }

/** What the weather service said, or that it cannot be reached. */
FString AYerevanMenu::WeatherNow() const { return Get(TEXT("Weather")) != Live ? FString() : LiveSay.IsEmpty() ? FString(TEXT("Asking for the weather in Yerevan\u2026")) : LiveSay; }

/** The real weather in Yerevan (Open-Meteo, free, no key): only the place is sent, and only while "Yerevan right now" is chosen. */
void AYerevanMenu::AskWeather()
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest();
	Q->SetURL(TEXT("https://api.open-meteo.com/v1/forecast?latitude=40.18&longitude=44.51&current=weather_code,temperature_2m,snow_depth")); Q->SetTimeout(15);
	Q->OnProcessRequestComplete().BindWeakLambda(this, [this](FHttpRequestPtr, FHttpResponsePtr A, bool bOk)
	{
		TSharedPtr<FJsonObject> J; const TSharedPtr<FJsonObject>* C = nullptr; double Code = 0, Warm = 0, Deep = 0;
		if (!bOk || !A || A->GetResponseCode() != 200 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(A->GetContentAsString()), J) || !J || !J->TryGetObjectField(TEXT("current"), C) || !(*C)->TryGetNumberField(TEXT("weather_code"), Code) || !(*C)->TryGetNumberField(TEXT("temperature_2m"), Warm))
		{
			LiveT = 60; if (LiveSay.IsEmpty() || LiveNow < 0) LiveSay = TEXT("No connection to the weather service"); return;
		}
		(*C)->TryGetNumberField(TEXT("snow_depth"), Deep); const int32 W = int32(Code);  // WMO weather codes
		LiveNow = W >= 95 ? Storm : W >= 85 || (W >= 71 && W <= 77) ? Snow : W >= 51 ? Rain : W == 45 || W == 48 ? Fog : W == 3 ? Cloudy : Sunny;
		LiveMuch = W >= 95 ? 1 : W == 51 || W == 53 || W == 56 || W == 61 || W == 66 || W == 80 || W == 71 || W == 85 || W == 77 ? .45f : W == 65 || W == 67 || W == 82 || W == 75 || W == 86 ? 1.3f : .8f; LiveWhite = FMath::Clamp(float(Deep) / .03f, 0.f, 1.f);
		LiveSay = FString::Printf(TEXT("Now in Yerevan: %s, %d \u00B0C"), W == 2 ? TEXT("partly cloudy") : *FString(Names[LiveNow]).ToLower(), FMath::RoundToInt32(Warm)); UE_LOG(LogTemp, Display, TEXT("WEATHER %s (code %d)"), *LiveSay, W);
	});
	Q->ProcessRequest();
}

/** Every frame: moves the sky towards the chosen weather, lets it rain around the eye. */
void AYerevanMenu::Weather(float Dt)
{
	if (GIsEditor && !GetWorld()->IsGameWorld()) return;
	const int32 Set_ = FMath::Clamp(Get(TEXT("Weather")), 0, int32(Live)); int32 W = Set_; float To[6]; LiveT -= Dt; const bool bStill = GetWorld()->IsPaused();
	if (Set_ == Auto)
	{
		if (AutoNow < 0) AutoNow = FMath::RandRange(0, 2);
		else if (!bStill && (AutoT -= Dt) < 0)
		{
			const bool bWinter = FDateTime::Now().GetMonth() >= 11 || FDateTime::Now().GetMonth() <= 3; const float R = FMath::FRand();
			AutoNow = AutoNow == Sunny ? Cloudy : AutoNow == Cloudy ? (R < .4f ? Sunny : R < .8f ? (bWinter && R < .65f ? Snow : Rain) : Fog) : AutoNow == Rain ? (R < .35f ? Storm : Wet) : AutoNow == Storm ? Rain : R < .5f ? Cloudy : Sunny;
			AutoT = FMath::FRandRange(150.f, 360.f);
		}
		W = AutoNow;
	}
	else if (Set_ == Live) { if (LiveT < 0) { LiveT = 900; AskWeather(); } W = LiveNow < 0 ? Cloudy : LiveNow; }
	else { AutoNow = -1; AutoT = 200; }
	FMemory::Memcpy(To, Air[W], sizeof(To)); if (Set_ == Live && LiveNow >= 0) { To[Drops] *= LiveMuch; To[Flakes] *= LiveMuch; To[White] = FMath::Max(LiveWhite, W == Snow ? .7f : 0.f); }

	if (To[Drops] > 0 && AirNow[Flakes] > 0) To[Drops] = 0; else if (To[Flakes] > 0 && AirNow[Drops] > 0) To[Flakes] = 0;  // one ends before the other begins
	bool bNew = !bAir; const float Speed = !bAir ? 1000.f : Set_ == Auto && Chosen == Set_ ? Dt / 22 : Dt / 3;
	for (int32 I = 0; I < 6; ++I) { const float V = FMath::Clamp(To[I], AirNow[I] - Speed, AirNow[I] + Speed); bNew |= V != AirNow[I]; AirNow[I] = V; }
	if (!bNew || Set_ != Auto) Chosen = Set_;
	bAir = true; float Flash = 0;
	const bool bRun = Get(TEXT("Day")) > 0; const float Asked = Get(TEXT("Hour")) * .5f; if (Clock < 0 || Asked != AskedHour) { Clock = Asked; AskedHour = Asked; bNew = true; }
	if (bRun && !bInGarage && !bStill) { Clock = FMath::Fmod(Clock + Dt / 60 * (Night > .9f ? 2 : 1), 24.f); if ((ClockT -= Dt) < 0) { ClockT = .2f; SkyLate = true; } }  // a day takes about 18 minutes, the night runs faster
	if (SkyLate || bNew) Sun();
	Street(Dt); Lamps();
	if (W == Storm && AirNow[Drops] > .8f && !bInGarage && !bStill)
	{
		if ((FlashT -= Dt) < 0) { if (FlashT < -.7f) { FlashT = FMath::FRandRange(7.f, 24.f); ThunderT = FMath::FRandRange(.4f, 3.2f); } else Flash = FMath::Max(FMath::Exp(FlashT / .045f), FlashT < -.13f ? .8f * FMath::Exp((FlashT + .13f) / .11f) : 0.f); }
	}
	if (!bStill && ThunderT > 0 && (ThunderT -= Dt) <= 0 && Effects.Thunder.Num()) UGameplayStatics::PlaySound2D(this, Effects.Thunder[FMath::RandHelper(Effects.Thunder.Num())], FMath::FRandRange(.6f, 1.f), FMath::FRandRange(.8f, 1.1f));
	if (bNew) SkyLate = true; SkyT -= Dt;
	if ((SkyLate && SkyT < 0) || Flash > 0 || WasFlash > 0) { const bool bCatch = SkyLate && SkyT < 0 && ((!bNew && !bRun) || (Caught -= .1f) < 0); if (bCatch) Caught = bRun ? 1.2f : .6f; if (SkyT < 0) { SkyLate = bNew; SkyT = .1f; } Sky(Flash, bCatch); }
	WasFlash = Flash;

	const APlayerCameraManager* Cam = GetOwningPlayerController()->PlayerCameraManager; if (!Cam || !Effects.Rain || !Effects.Card) return;
	const FVector At = Cam->GetCameraLocation(); EyeLook = Cam->GetCameraRotation().Vector(); FVector Move = (At - EyeAt) / FMath::Max(Dt, .001f); if (Move.Size() > 15000) Move = EyeMove; EyeAt = At; EyeMove = FMath::Lerp(EyeMove, Move, FMath::Min(1.f, Dt * 8));
	const float Much = FMath::Max(AirNow[Drops], AirNow[Flakes]); const bool bSnow = AirNow[Flakes] > AirNow[Drops];
	if ((RoofT -= Dt) < 0) { RoofT = .25f; FHitResult H; FCollisionQueryParams Q(NAME_None, false, GetOwningPawn()); bRoof = GetWorld()->LineTraceSingleByChannel(H, At, At + FVector(0, 0, 4000), ECC_Visibility, Q); }
	Open_ = FMath::FInterpConstantTo(Open_, bRoof || bInGarage ? 0.f : 1.f, Dt, 3);
	if (!Falling && Much > 0)
	{
		Falling = NewObject<UInstancedStaticMeshComponent>(this); Falling->SetStaticMesh(Effects.Card); Falling->SetCollisionEnabled(ECollisionEnabled::NoCollision); Falling->SetCastShadow(false); Falling->SetNumCustomDataFloats(4); Falling->SetBoundsScale(400); Falling->bNeverDistanceCull = true; Falling->SetUsingAbsoluteLocation(true); Falling->RegisterComponent();
		Drop = UMaterialInstanceDynamic::Create(Effects.Rain, this); Falling->SetMaterial(0, Drop); constexpr int32 N = 6000; TArray<FTransform> T; T.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(4)), N); Falling->AddInstances(T, false); FRandomStream R(7);
		for (int32 I = 0; I < N; ++I) { const float D[] = { R.FRand(), R.FRand(), R.FRand(), R.FRand() }; Falling->SetCustomData(I, D, false); } Falling->MarkRenderStateDirty();
	}
	if (Falling)
	{
		const bool bOn = Much * Open_ > .01f; if (Falling->IsVisible() != bOn) Falling->SetVisibility(bOn);
		if (bOn)
		{
			// 2 m ahead: cards that stand exactly at the eye are left out by the engine
			const FVector V = bSnow ? FVector(55, 30, -130) : FVector(150, 90, -880); Fall += V * Dt; Falling->SetWorldLocation(At + Cam->GetCameraRotation().Vector() * 200); auto Put = [this](const TCHAR* N, const FVector& Q) { Drop->SetVectorParameterValue(N, FLinearColor(Q.X, Q.Y, Q.Z, 0)); };
			Put(TEXT("Fall"), Fall); Put(TEXT("Vel"), V - EyeMove); Drop->SetScalarParameterValue(TEXT("Snow"), bSnow ? 1 : 0); Drop->SetScalarParameterValue(TEXT("Amount"), Much * Open_); Drop->SetScalarParameterValue(TEXT("Near"), bInside ? 210 : 60);
		}
	}
	if (AirNow[Drops] > 0 && !Pour && Effects.RainSound) { Pour = UGameplayStatics::CreateSound2D(this, Effects.RainSound, 1, 1, 0, nullptr, false, false); if (Pour) Pour->Play(); }
	if (Pour) { Pour->SetVolumeMultiplier(bInGarage ? .001f : FMath::Max(.001f, AirNow[Drops] * FMath::Lerp(.45f, .8f, Open_) * (bInside ? .7f : 1))); Pour->SetPitchMultiplier(bInside ? .8f : 1); }
}

/** Where the sun stands over Yerevan at this hour (a day in late October); below the horizon the same lamp is the moon. The picture's exposure is fixed, so the low sun is made stronger instead: that keeps dusk visible and its colours, and lamps and fire as they are. */
void AYerevanMenu::Sun()
{
	constexpr float Lat = .7013f, Tilt = -.2094f; const float H = (Clock - 13.03f) * UE_PI / 12, Up = FMath::Sin(Lat) * FMath::Sin(Tilt) + FMath::Cos(Lat) * FMath::Cos(Tilt) * FMath::Cos(H), E = -FMath::Cos(Tilt) * FMath::Sin(H), N = FMath::Cos(Lat) * FMath::Sin(Tilt) - FMath::Sin(Lat) * FMath::Cos(Tilt) * FMath::Cos(H);
	const float High = FMath::RadiansToDegrees(FMath::Asin(Up)); auto Ray = [](float East_, float North_, float Z) { return -FVector(-.7756212 * East_ + .6311987 * North_, .6311987 * East_ + .7756212 * North_, Z); };
	Dusk = 1 - FMath::SmoothStep(-1.f, 7.f, High); Night = 1 - FMath::SmoothStep(-9.f, -4.f, High); Daylight = High > 12 ? 1.f : FMath::GetMappedRangeValueClamped(FVector2f(0, 12), FVector2f(.52f, 1), High); if (High < 0) Daylight = FMath::Lerp(.52f, .045f, FMath::SmoothStep(0.f, 10.f, -High));
	bMoon = High < -8; static const FVector2f Strong[] = { { -8, 0 }, { -6, 5 }, { -3, 9 }, { 0, 8 }, { 5, 3.2f }, { 10, 1.6f }, { 20, 1.04f }, { 90, 1 } }; Beam = 0; for (int32 I = 1; I < UE_ARRAY_COUNT(Strong); ++I) if (High >= Strong[I - 1].X && High < Strong[I].X) Beam = FMath::Lerp(Strong[I - 1].Y, Strong[I].Y, (High - Strong[I - 1].X) / (Strong[I].X - Strong[I - 1].X));
	if (bMoon) Beam = .03f * FMath::SmoothStep(8.f, 10.f, -High); Rays = (bMoon ? Ray(.55f, -.45f, .72f) : Ray(E, N, Up)).Rotation();
}

/** The player's own lamps: headlights from dusk on (L still switches them), tail lamps that glow. */
void AYerevanMenu::Lamps()
{
	APawn* P = GetOwningPawn(); if (!P) return; const bool bOn = Dusk > .25f && !bInGarage;
	if (bOn != bBeams || BeamsOf != P)
	{
		bBeams = bOn; BeamsOf = P; TArray<USpotLightComponent*> All; P->GetComponents(All);
		for (USpotLightComponent* C : All) if (C->GetName().StartsWith(TEXT("Headlight"))) { C->SetUseInverseSquaredFalloff(false); C->SetLightFalloffExponent(1.5f); C->SetIntensity(30); C->SetAttenuationRadius(7500); C->SetOuterConeAngle(27); C->SetInnerConeAngle(2); C->SetRelativeRotation(FRotator(-4, C->GetRelativeLocation().Y > 0 ? 5 : -5, 0)); C->SetLightColor(FLinearColor(1, .84f, .62f)); C->SetSourceRadius(12); C->SetVisibility(bOn); }
	}
	if (USkeletalMeshComponent* B = P->FindComponentByClass<USkeletalMeshComponent>()) if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(B->GetMaterial(B->GetMaterialIndex(TEXT("red_glass"))))) { float V = 0; if (M->GetScalarParameterValue(FName(TEXT("BrakeLightPower")), V) && V < 150) M->SetScalarParameterValue(TEXT("BrakeLightPower"), FMath::Lerp(4.f, 45.f, FMath::Max(Dusk, .45f * AirNow[Grey]))); }  // 200 = braking, set by the car itself
}

/** At dusk the street lamps near the player give real light: a few lights that move from lamp to lamp. */
void AYerevanMenu::Street(float Dt)
{
	if (!LampHeads.Num())  // at the start, while all of them stand
	{
		TSet<FIntPoint> Known;  // one light for lamps that share a pole
		for (TActorIterator<AActor> It(GetWorld()); It; ++It) for (UActorComponent* Q : It->GetComponents()) if (UInstancedStaticMeshComponent* C = Cast<UInstancedStaticMeshComponent>(Q)) if (C->GetStaticMesh() && (C->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Lamp")) || C->GetStaticMesh()->GetName().StartsWith(TEXT("SM_RSQ_M_Lamp")) || C->GetStaticMesh()->GetName().StartsWith(TEXT("SM_BH_P_Lamp"))))
		{
			const FBox B = C->GetStaticMesh()->GetBoundingBox(); const FVector Far(FMath::Abs(B.Min.X) > B.Max.X ? B.Min.X : B.Max.X, FMath::Abs(B.Min.Y) > B.Max.Y ? B.Min.Y : B.Max.Y, B.Max.Z), Head(FMath::Abs(Far.X) > 70 ? Far.X * .85 : 0, FMath::Abs(Far.Y) > 70 ? Far.Y * .85 : 0, Far.Z - 25);
			FTransform T; for (int32 I = 0; I < C->GetInstanceCount(); ++I) if (C->GetInstanceTransform(I, T, true)) { const FVector At = T.TransformPosition(Head); bool bThere; Known.Add(FIntPoint(FMath::RoundToInt32(At.X / 250), FMath::RoundToInt32(At.Y / 250)), &bThere); if (bThere) continue; LampHeads.Add(FVector3f(At)); LampOf.Emplace(C, I); }
		}
		LampHeads.Add(FVector3f(0, 0, -1e6f)); LampOf.Emplace(nullptr, 0); UE_LOG(LogTemp, Display, TEXT("LAMPS %d"), LampHeads.Num());
	}
	if (Dusk < .05f || bInGarage) { if (bLampsOn) for (USpotLightComponent* L_ : LampLights) L_->SetVisibility(false); bLampsOn = false; return; }
	if (!LampLights.Num()) for (int32 I = 0; I < UE_ARRAY_COUNT(LampAt); ++I) { USpotLightComponent* L_ = NewObject<USpotLightComponent>(this); L_->SetMobility(EComponentMobility::Movable); L_->SetUsingAbsoluteLocation(true); L_->SetUsingAbsoluteRotation(true); L_->SetIntensityUnits(ELightUnits::Candelas); L_->SetCastShadows(false); L_->SetOuterConeAngle(68); L_->SetInnerConeAngle(20); L_->SetAttenuationRadius(2300); L_->SetLightColor(FLinearColor(1, .74f, .47f)); L_->SetWorldRotation(FRotator(-90, 0, 0)); L_->SetVisibility(false); L_->RegisterComponent(); LampLights.Add(L_); }
	if ((LampT -= Dt) > 0) return; LampT = .3f; bLampsOn = true;
	const FVector Ahead = EyeAt + EyeLook * 2600; const FVector2f Eye2(float(Ahead.X), float(Ahead.Y)); TArray<TPair<float, int32>> Near; for (int32 I = 0; I < LampHeads.Num(); ++I) { const float D = FVector2f::DistSquared(FVector2f(LampHeads[I].X, LampHeads[I].Y), Eye2); if (D > 9e7f) continue; FTransform T; if (const UInstancedStaticMeshComponent* C = LampOf[I].Key.Get(); C && C->GetInstanceTransform(LampOf[I].Value, T, true) && T.GetLocation().Z > LampHeads[I].Z - 10000) Near.Emplace(D, I); } Near.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	TSet<int32> Want; for (int32 I = 0; I < FMath::Min(Near.Num(), LampLights.Num()); ++I) Want.Add(Near[I].Value);
	for (int32 I = 0; I < LampLights.Num(); ++I) if (Want.Contains(LampAt[I])) Want.Remove(LampAt[I]); else LampAt[I] = -1;  // lights that stand right stay
	for (int32 I = 0; I < LampLights.Num(); ++I) { if (LampAt[I] < 0 && Want.Num()) { LampAt[I] = *Want.CreateConstIterator(); Want.Remove(LampAt[I]); LampLights[I]->SetWorldLocation(FVector(LampHeads[LampAt[I]])); } LampLights[I]->SetVisibility(LampAt[I] >= 0); LampLights[I]->SetIntensity(900 * Dusk); }
}

/** Lamps, fog and the numbers of the materials for the weather of this moment. bCatch: the light of the sky is measured again (takes a moment, so not every frame). */
void AYerevanMenu::Sky(float Flash, bool bCatch)
{
	if (!SkyThings.Num()) for (TActorIterator<AActor> It(GetWorld()); It; ++It) if (It->ActorHasTag(TEXT("Overcast")) || It->IsA<ADirectionalLight>() || It->IsA<AExponentialHeightFog>() || It->IsA<APostProcessVolume>() || It->IsA<ASkyLight>()) SkyThings.Add(*It); else if (It->FindComponentByClass<UVolumetricCloudComponent>()) SkyThings.Add(*It);
	const float G = AirNow[Grey], M = AirNow[Mist], Dark = 1 - .1f * AirNow[Drops]; const FLinearColor Sheen = FMath::Lerp(FMath::Lerp(FLinearColor(.86f, .80f, 1.02f), FLinearColor(.70f, .85f, 1.15f), Night), FLinearColor::White, Daylight) * Daylight;
	for (const TWeakObjectPtr<AActor>& Q : SkyThings)
	{
		AActor* A = Q.Get(); if (!A) continue; auto Was = [&](const TCHAR* N, float V) { const float* O = Lit.Find(A->GetName() + N); return O ? *O : Lit.Add(A->GetName() + N, V); };
		if (A->ActorHasTag(TEXT("Overcast"))) { if (UStaticMeshComponent* C = A->FindComponentByClass<UStaticMeshComponent>()) C->SetVisibility(G > 0 || Night > 0); }
		else if (UVolumetricCloudComponent* Y = A->FindComponentByClass<UVolumetricCloudComponent>()) { if (Y->IsVisible() != (G < .97f && Night < .97f)) Y->SetVisibility(G < .97f && Night < .97f);
			UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(Y->GetMaterial()); if (!D && Y->GetMaterial()) { D = UMaterialInstanceDynamic::Create(Y->GetMaterial(), this); Y->SetMaterial(D); }
			if (D) D->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), Was(TEXT("C"), D->K2_GetScalarParameterValue(TEXT("Cloud_GlobalCoverage"))) + .13f * Dusk);  // more clouds for the low sun to colour
		}
		else if (UDirectionalLightComponent* C = A->FindComponentByClass<UDirectionalLightComponent>()) { const float I = Was(TEXT("I"), C->Intensity), T = Was(TEXT("T"), C->Temperature); C->SetIntensity(I * (Beam * FMath::Pow(.02f, G) + .45f * Flash)); C->SetTemperature(bMoon ? 8800.f : FMath::Lerp(T, 7200.f, G)); C->SetAtmosphereSunLight(!bMoon); C->SetCastShadows(Dusk < .97f); C->SetDynamicShadowDistanceMovableLight(Was(TEXT("R"), C->DynamicShadowDistanceMovableLight) * FMath::Lerp(1.f, .5f, Dusk));  // the long shadows of a low sun cost twice as much
				 C->SetWorldRotation(Rays); }
		else if (UExponentialHeightFogComponent* F = A->FindComponentByClass<UExponentialHeightFogComponent>()) { const float D = Was(TEXT("D"), F->FogDensity), O_ = Was(TEXT("O"), F->FogMaxOpacity); F->SetFogDensity(D + .0315f * M); F->SetFogMaxOpacity(FMath::Lerp(O_, 1.f, FMath::Min(1.f, M * 4))); F->SetFogInscatteringColor((FLinearColor(.50f, .53f, .56f) * G * Dark + FLinearColor(.012f, .016f, .028f) * Night * (1 - G)) * Sheen); }  // without the sun fog has no light of its own and would be black
		else if (APostProcessVolume* V = Cast<APostProcessVolume>(A)) { const float S = Was(TEXT("S"), float(V->Settings.ColorSaturation.X)); V->Settings.ColorSaturation = FVector4(1, 1, 1, 1) * S * FMath::Lerp(.92f, .9f, G) * (1 - .3f * Dusk * (1 - Night) * (1 - G)); V->Settings.ColorContrast = FVector4(1, 1, 1, 1) * Was(TEXT("K"), float(V->Settings.ColorContrast.X)) * FMath::Lerp(1.03f, 1.09f, G * (1 - .5f * M)); V->Settings.AutoExposureBias = Was(TEXT("B"), V->Settings.AutoExposureBias) + .45f * FMath::Max(G, Dusk); }  // only a sunny day is bright enough for the shorter exposure
		else if (ASkyLight* L_ = Cast<ASkyLight>(A))
		{
			USkyLightComponent* K_ = L_->GetLightComponent(); if (!Lit.Contains(TEXT("Sky"))) { Lit.Add(TEXT("Sky"), K_->Intensity); SkyTint = K_->GetLightColor(); SkyLow = K_->LowerHemisphereColor; }
			K_->SetLowerHemisphereColor(SkyLow * (1 - Dusk) * (1 - .6f * G));
			K_->SetIntensity(FMath::Lerp(FMath::Lerp(Lit[TEXT("Sky")], 7.f, Night), 1.12f * Dark, G)); K_->SetLightColor(FMath::Lerp(SkyTint, FLinearColor(1, .97f, .93f), G)); if (bCatch) K_->RecaptureSky();
		}
	}
	if (const AYerevanTraffic* T = Roads()) if (T->Shared) { const TPair<const TCHAR*, float> N[] = { { TEXT("Grey"), G }, { TEXT("Wet"), AirNow[Damp] }, { TEXT("Rain"), FMath::Min(1.f, AirNow[Drops]) }, { TEXT("Snow"), AirNow[White] }, { TEXT("Flash"), Flash }, { TEXT("Day"), Daylight }, { TEXT("Night"), Night }, { TEXT("Glow"), FMath::Max(G * .8f, Dusk) * (1 + .5f * Night) } }; for (const auto& Q : N) UKismetMaterialLibrary::SetScalarParameterValue(this, T->Shared, Q.Key, Q.Value); }
}
