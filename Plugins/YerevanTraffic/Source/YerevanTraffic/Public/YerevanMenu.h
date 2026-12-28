#pragma once
#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "GameFramework/HUD.h"
#include "YerevanCrash.h"
#include "YerevanMenu.generated.h"

USTRUCT(BlueprintType)
struct FYerevanPlace
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FVector Pos = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) float Yaw = 0;
};

USTRUCT(BlueprintType)
struct FYerevanCar
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FString Name;
	/** Lines for the garage, "Engine|2.0 turbo". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TArray<FString> Facts;
	/** Only the bus: "18|first stop - last stop|the same in English"; the chosen line is shown on its displays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TArray<FString> Routes;
	/** The driver's seat: steering wheel (a mesh of its own, X = along the column to the driver), its place in the car, radius of the rim, the eyes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TSoftObjectPtr<UStaticMesh> Helm;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FTransform HelmAt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) float Rim = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FVector Eyes = FVector::ZeroVector;
	/** Dashboard, seats, doors from inside (tools/blender/cars/cab_*.py), in the car's own coordinates; its numbers 0 and 1 are km/h and engine turns for the needles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TSoftObjectPtr<UStaticMesh> Inside;
	/** Loaded only when the car is chosen: every car costs graphics memory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TSoftClassPtr<APawn> Pawn;
};

/** The driver's hands (tools/blender/cars/hands2.py): closed round the rim, just letting go, forearms from the wrist to the elbow, upper arms from the elbow to the shoulder. */
USTRUCT(BlueprintType)
struct FYerevanDriver
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> HandL;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> HandR;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> OpenL;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> OpenR;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> ForeL;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> ForeR;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> UpperL;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UStaticMesh> UpperR;
	/** The wrist seen from the middle of the closed hand; Y for the left one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FVector Wrist = FVector(7.4, 5, -2.6);
};

/** Everything on the screen: main menu, garage, pause menu, settings, places, map. Data comes from tools/unreal/build_menu.py, letters from tools/hud/fonts.py (Content/UI), choices are kept in GameUserSettings.ini.
 *  Layout: units of 1/1080 of the height, margin L; four sizes of type; one highlight (white, it glides) for mouse, keys and gamepad alike; one accent colour for what is switched on and for the main button. */
UCLASS()
class YEREVANTRAFFIC_API AYerevanMenu : public AHUD
{
	GENERATED_BODY()
public:
	AYerevanMenu();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Why) override;
	virtual void Tick(float Dt) override;
	virtual void DrawHUD() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TArray<FYerevanCar> Cars;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TArray<FYerevanPlace> Places;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FYerevanPlace StartAt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UMaterialInterface> MapMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<UMaterialInterface> MarkMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FYerevanFx Effects;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) FYerevanDriver Driver;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<class USoundMix> Mix;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Menu) TObjectPtr<class USoundClass> Sounds;

	/** For tests: 0 driving, 1 pause, 2 map, 3 settings, 4 places, 5 main menu, 6 garage, 7 controls, 8 quit?; 30..34 = graphics, display, sound, driving, map. */
	UFUNCTION(BlueprintCallable, Category = Menu) void Open(int32 NewPage);
	UFUNCTION(BlueprintCallable, Category = Menu) void ChooseCar(int32 Index);
	UFUNCTION(BlueprintCallable, Category = Menu) void ChoosePaint(int32 Index);
	UFUNCTION(BlueprintCallable, Category = Menu) void StartDriving();
	UFUNCTION(BlueprintCallable, Category = Menu) int32 Get(const FString& Setting) const;
	UFUNCTION(BlueprintCallable, Category = Menu) void Set(const FString& Setting, int32 Value);
	/** For tests, as console commands: a key ("MenuKey Down"), the mouse at x y in units of the layout (press: 1 click, 2 held), what is chosen now, the camera in the garage held at an angle. */
	UFUNCTION(Exec) void MenuKey(const FString& Key) { Faked.Add(FKey(*Key)); }
	UFUNCTION(Exec) void MenuPoint(float X, float Y, int32 Press) { bFake = true; Fake = FVector2D(X, Y); bFakeHeld = Press > 0; if (Press) Faked.Add(EKeys::LeftMouseButton); }
	UFUNCTION(Exec) void MenuSay();
	/** For tests: drive to a place (Unreal's coordinates), blow something up so many cm ahead of the car. */
	UFUNCTION(Exec) void MenuGoTo(float X, float Y) { Navigate(FVector(X, Y, 0), TEXT("Test")); }
	UFUNCTION(Exec) void MenuBoom(float Ahead);
	UFUNCTION(Exec) void MenuHurt(float Knock);
	UFUNCTION(Exec) void MenuTurn(float Angle) { Turn = Angle; bHold = true; }

private:
	enum EPage { Driving, Pause, Map, Settings, PlacesPage, Main, Garage, Keys, Ask };
	enum EType { Title, Item, Body, Strong, Small, Large, Count_ };
	struct FView { float E = 0, N = 0, Half = 1, X = 0, Y = 0, W = 1, H = 1; bool bRound = false; };  // a map on the screen: what is in its middle (metres east and north), metres to its upper edge, where it is
	struct FPoi { FVector2f At; uint8 Kind = 0; FString Name; };
	struct FHot { bool bOn = false, bHit = false, bOver = false; float Cov = 0; };  // chosen; pressed; the mouse is on it; how much of it the highlight covers
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Corner;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Full;
	UPROPERTY(Transient) TObjectPtr<class ACameraActor> Eye;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> Picture;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> Logo;
	UPROPERTY(Transient) TObjectPtr<class UTexture2D> Fill;
	UPROPERTY(Transient) TArray<TObjectPtr<class UFont>> Letters;
	UPROPERTY(Transient) TMap<int32, TObjectPtr<class UTexture2D>> Masks;
	UPROPERTY(Transient) TArray<TObjectPtr<class UStaticMeshComponent>> Seat;  // steering wheel, hands, forearms, upper arms, interior
	TWeakObjectPtr<APawn> Seen; FVector Before = FVector::ZeroVector, Sway = FVector::ZeroVector, SwayV = FVector::ZeroVector; float Helm = 0, HelmV = 0, LookYaw = 0, LookPitch = 0, LookT = 0; bool bInside = false;
	TMap<FString, int32> Values; TMap<FString, float> Eased; TArray<FIntPoint> Sizes; TArray<FKey> Faked; TArray<FBox2f> Rects; FSlateFontInfo Fonts[Count_]; TArray<FVector> Way_; TArray<FIntPoint> Turns; TArray<FPoi> Pois; FVector Target = FVector::ZeroVector, Mark = FVector::ZeroVector; FString TargetName, MarkName; FTransform Spot; FLinearColor Factory = FLinearColor(.5f, .5f, .5f); FVector2D Fake;
	bool bSpot = false, bInGarage = false, bReady = false, bPaintable = true, bClick = false, bEnter = false, bKeys = false, bScreen = false, bFake = false, bFakeHeld = false, bHeld = false, bFresh = true, bTurning = false, bSure = false, bCover = false, bHold = false, bTarget = false, bMark = false, bPress = false;
	int32 Page = Driving, Tab = 0, Focus = 0, Count = 0, Back = Pause, Step = 0, Pick = 0, WayAt = 0, PlaceAt = 0, FpsShown = 60; TFunction<void()> Next; FString Drag, Tip;
	float K = 1, L = 96, MX = 0, MY = 0, Fps = 60, Turn = -38, Spin = 0, Way = -1, Black = 1, Half = 700, PanE = 0, PanN = 0, Settle = 0, Quiet = 0, Al = 0, Real = 0, Repeat = 0, PickT = 0, Rest = 0, NextTurn = 0, LostT = 0, Arrived = 0, PressX = 0, PressY = 0, GoalR = 0, PillR = 0, FpsT = 0; FBox2f Goal, Pill; FVector2f Pose;

	APawn* PutCar(const FVector& Pos, float Yaw);
	void Dress(APawn* Car);
	void EnterGarage(bool bIn);
	void Teleport(const FYerevanPlace& To);
	void Apply(const FString& Setting);
	void Weather(float Dt);
	void Sky(float Flash, bool bCatch);
	void AskWeather();
	void Sun();
	void Street(float Dt); void Lamps(); bool bBeams = false; TWeakObjectPtr<APawn> BeamsOf;
	float Clock = -1, AskedHour = -1, ClockT = 0, Dusk = 0, Night = 0, Daylight = 1, Beam = 1, LampT = 0; bool bMoon = false, bLampsOn = false; FRotator Rays; FVector EyeLook = FVector::ForwardVector; TArray<FVector3f> LampHeads; TArray<TPair<TWeakObjectPtr<class UInstancedStaticMeshComponent>, int32>> LampOf; int32 LampAt[20] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
	UPROPERTY(Transient) TArray<TObjectPtr<class USpotLightComponent>> LampLights;
	FString WeatherNow() const;
	static TArray<FString> Weathers();
	TMap<FString, float> Lit; FLinearColor SkyTint = FLinearColor::White, SkyLow = FLinearColor::Black; TArray<TWeakObjectPtr<AActor>> SkyThings; FString LiveSay; FVector EyeAt = FVector::ZeroVector, EyeMove = FVector::ZeroVector, Fall = FVector::ZeroVector;
	int32 AutoNow = -1, LiveNow = -1, Chosen = -1; bool bAir = false, bSayTime = false, SkyLate = false, bRoof = false; float AirNow[6] = {}, AutoT = 200, LiveT = 0, LiveMuch = 1, LiveWhite = 0, FlashT = 5, WasFlash = 0, ThunderT = 0, SkyT = 0, Caught = 0, RoofT = 0, Open_ = 1, SayT = 0;
	UPROPERTY(Transient) TObjectPtr<class UInstancedStaticMeshComponent> Falling;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Drop;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> Pour;
	void Volume() const;
	void Command(const FString& Text) const;
	void Save() const;
	void Quit();
	void Drive();
	void Go(TFunction<void()> Then, bool bInCover = false);
	void Sit();
	void Cab(float Dt);
	void Chase(float Dt);
	TWeakObjectPtr<const APawn> ChaseOf; TWeakObjectPtr<class USpringArmComponent> ChaseArm; TWeakObjectPtr<class UCameraComponent> ChaseCam; FVector ChaseV = FVector::ZeroVector, ChaseA = FVector::ZeroVector; float ChaseFov = 80;
	/** A hand on the steering wheel: degrees from its place at 9 or 3 o'clock, how far it is on its way to a new place (-1: it holds), off the rim, open. */
	struct FGrip { float At = 0, Move = -1, From = 0, To = 0, Off = 0, Open = 0, Still = 0; };
	FGrip Grips[2];
	void Hold(FGrip& G, const FGrip& Other, float Dt);
	void Rescue();
	/** Spectator mode: the car stays where it is, the camera flies. */
	void Spectate(bool bOn);
	void Fly(float Dt);
	FTransform Here() const;
	bool bFly = false; FVector FlyV = FVector::ZeroVector; float FlySpeed = 1500, FlyT = 0;
	void Navigate(const FVector& To, const FString& Name);
	void Follow(float Dt);
	void Jump(const FVector& To);
	class AYerevanTraffic* Roads() const;
	FVector2f OnMap(const FView& V, const FVector& P) const;
	void Stroke(FVector2f A, FVector2f B, float W, const FLinearColor& C);
	void DrawWay(const FView& V, float W);
	void DrawPois(const FView& V);
	void Pin(float X, float Y, const FLinearColor& C, float S = 1);
	void Arrow(int32 Turn, float X, float Y, float S);
	void DrawLoading(float A);
	bool Heading(const FString& Label, float X, float& Y);

	float Wide() const;
	float Tall() const;
	bool Hit(std::initializer_list<FKey> Any) const;
	bool Down(std::initializer_list<FKey> Any) const;
	float Ease(const FString& Key, float To, float Speed = 16);
	class UTexture2D* Mask(int32 Key, int32 W, int32 H, TFunctionRef<float(float, float)> Alpha);
	void Tile(class UTexture2D* T, float X, float Y, float W, float H, const FBox2f& UV, FLinearColor C);
	void Round(float X, float Y, float W, float H, float R, const FLinearColor& C, bool bSoft = false);
	void Disc(float X, float Y, float R, const FLinearColor& C) { Round(X - R, Y - R, 2 * R, 2 * R, R, C); }
	void Shade(float X, float Y, float W, float H, float A, bool bUpright = false);
	float Cover(float X, float Y, float W, float H) const;
	float Text(const FString& T, float X, float Y, EType S, const FLinearColor& C, int32 Align = 0);
	float Width(const FString& T, EType S) const;
	bool Over(float X, float Y, float W, float H) const { return MX >= X && MX < X + W && MY >= Y && MY < Y + H; }
	FHot Touch(float X, float Y, float W, float H, float R = 14);
	int32 Seek(FVector2f To) const;
	bool Line(const FString& Label, float X, float Y, float W, EType S = Item);
	bool Chevron(bool bRight, float X, float Y, float Cov, bool bCan);
	FHot Row(const FString& Label, float& Y, const TCHAR* Hint);
	int32 Choice(const FString& Label, const FString& Value, float& Y, bool bLess, bool bMore, const TCHAR* Hint = nullptr);
	bool Toggle(const FString& Label, bool bOn, float& Y, const TCHAR* Hint = nullptr);
	bool Slide(const FString& Label, int32& V, int32 Min, int32 Max, const FString& Value, float& Y, const TCHAR* Hint = nullptr);
	void Mix_(const TCHAR* Label, const FString& Setting, int32 Max, float Y, TFunctionRef<FLinearColor(float)> At);
	FLinearColor Own(int32 Car, float* Flake = nullptr) const;
	void Option(const FString& Label, const FString& Setting, const TArray<FString>& Names, float& Y, const TCHAR* Hint = nullptr);
	void Head(const FString& Name, int32 To);
	void DrawMap(UMaterialInstanceDynamic* M, float X, float Y, float W, float H, const FYerevanPlace* At = nullptr);
	void DrawPause(); void DrawMain(); void DrawGarage(); void DrawSettings(); void DrawPlaces(); void DrawKeys(); void DrawFullMap(float DX, float DY); void DrawMapKeys(); void DrawAsk(); void DrawDriving();
};
