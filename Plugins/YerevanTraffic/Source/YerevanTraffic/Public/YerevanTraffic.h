#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "YerevanCrash.h"
#include "YerevanTraffic.generated.h"

class UBoxComponent; class UAudioComponent; class USoundBase; class UStaticMeshComponent; class UInstancedStaticMeshComponent; class UMaterialParameterCollection;

USTRUCT(BlueprintType)
struct FTrafficModel
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TObjectPtr<UStaticMesh> Mesh = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TArray<TObjectPtr<UMaterialInterface>> Materials;
	/** Front axle x, rear axle x, wheel radius, inner side of the wheels (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) FVector4 Axles = FVector4(140, -130, 33, 65);
	/** Size of the body for collisions, half of it each way; zero: taken from the mesh (cars). Buses give it, their mirrors stick out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) FVector HalfSize = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) float Mass = 1350;
	/** Stays on streets that are wide enough, drives calmer, keeps its own paint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) bool bBus = false;
};

/** Cars that drive through the city by themselves. Lanes, junction curves and conflicts come from Content/Yerevan/Traffic/net.bin (tools/traffic/net.py). */
UCLASS()
class YEREVANTRAFFIC_API AYerevanTraffic : public AActor
{
	GENERATED_BODY()
public:
	AYerevanTraffic();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TArray<FTrafficModel> Models;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TArray<FLinearColor> Paints;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) int32 Count = 60;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TObjectPtr<UStaticMesh> ShadowMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TObjectPtr<USoundBase> DriveSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) TObjectPtr<USoundBase> HornSound;

	/** Traffic lights: every head (its middle, looking along +X) and the light it belongs to (tools/traffic/net2.py lights(), tools/unreal/place_lights.py). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Lights) TArray<FTransform> HeadAt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Lights) TArray<int32> HeadSig;
	/** One lamp and the field with the seconds; instance data: 0 = on, or the seconds; 1 = colour (0 red, 1 yellow, 2 green). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Lights) TObjectPtr<UStaticMesh> LampMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Lights) TObjectPtr<UStaticMesh> DigitMesh;
	/** Numbers all materials can read: LeafNear = leaves nearer to the eye than this fade away, so that crowns never hide the player's car. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Look) TObjectPtr<UMaterialParameterCollection> Shared;
	/** How many different signs the buses have (tools/blender/bus/routes.json). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Traffic) int32 Routes = 6;

	/** One line per car: x, y, z (cm), speed (km/h), seconds without moving, state (0 driving, 1 knocked away, 2 steering back to the lane), sideways in the lane, lane, direction, front wheels, light ahead (ELight), number of the car. For the tests. */
	UFUNCTION(BlueprintCallable, Category = Traffic) TArray<FString> Report() const;
	/** The nearest spot on a lane, as good as possible in the same direction: to put a stranded car back on the road. */
	bool Nearest(const FVector& From, float Yaw, FVector& Pos, float& OutYaw) const;

	/** The quickest way by road: the line to follow, and its turns (place in the line, 1 left, 2 right, 3 back). False: no road leads there. */
	bool Path(const FVector& From, float Yaw, const FVector& To, TArray<FVector>& Out, TArray<FIntPoint>& Turns) const;

	/** Takes away the cars around a place where the player is about to appear. */
	void Clear(const FVector& At, float Radius);
	/** Something blew up here: cars nearby are thrown aside and damaged. */
	void Hurt(const FVector& At, float Knock);
	void Pressure(const FVector& At, float Radius);

private:
	struct FPt { float X, Y, Z, V, S; };
	struct FLane { int32 First, Num, Curve, Rank, Left, Right, Succ, NumSucc, Conf, NumConf, Bus, Sig, Turn; };  // Sig: crossing * 16 + phases * 4 + own phase, or -1; Turn: 0 straight on, 1 left, 2 right
	struct FCar
	{
		UBoxComponent* Box = nullptr; UStaticMeshComponent* Mesh = nullptr; UStaticMeshComponent* Shade = nullptr; UAudioComponent* Sound = nullptr; UAudioComponent* Horn = nullptr;
		TArray<int32> Route; int32 At = 0, Held = -1, Model = 0; bool bOn = false, bCrash = false, bBack = false, bAsk = false, bBus = false;
		float S = 0, V = 0, A = 0, Off = 0, OffTo = 0, Slip = 0, Pass = 0, Turn = 0, Temper = 1, Blocked = 0, Still = 0, HornIn = 0, CrashT = 0, Half = 230, Lift = 0, Wait = 0, Rest = 0, Reverse = 0, Stuck = 0, Calm = 0, Steer = 0, Lean = 0, Blink = 0, SideIn = 0; int32 SideTo = -1; FHurt Hurt;  // indicates first, then changes to that lane
		FVector Pos = FVector::ZeroVector, Fwd = FVector::ForwardVector, Vel = FVector::ZeroVector;
	};
	struct FBody { FVector Pos, Fwd, Vel; float Half, Side; int32 Car; };  // half length, half width; Car -1 = the player

	TArray<FPt> Pts; TArray<FLane> Lanes; TArray<int32> Succ, Conf, Held; TArray<FCar> Cars; TArray<FBody> Bodies;
	FVector Cam = FVector::ZeroVector, CamFwd = FVector::ForwardVector; float SpawnIn = 0, Fresh = 1.5f; bool bPlayer = false; float LeafNear = 0, Shove = 0;

	bool Load();
	float Len(int32 L) const { return Pts[Lanes[L].First + Lanes[L].Num - 1].S; }
	void Sample(const FCar& C, float Ahead, FVector& P, FVector& T, float& Speed) const;
	void Extend(FCar& C);
	enum ELight : uint8 { Dark, Red, RedYellow, Green, Blinking, Yellow };
	/** What a light shows now and for how many more seconds it lets nobody / everybody through. */
	ELight Light(int32 Sig, float* Left = nullptr) const;
	bool Stops(const FCar& C, int32 Curve, float Dist) const;
	void Lamps();
	void Return(FCar& C, int32 Me, float Dt);
	bool FindLane(FCar& C) const;
	bool MayEnter(FCar& C, int32 Curve, float Dist) const;
	bool Side(FCar& C, int32 To, bool bGo);
	bool RoomToPass(const FCar& C, float Dist, float To) const;
	void Release(FCar& C);
	void Drive(FCar& C, int32 Me, float Dt);
	void Place(FCar& C, float Dt);
	void Snap(FCar& C);
	void Wheels(FCar& C);
	void Spawn();
	void Hide(FCar& C);
	void Loosen(FCar& C, float Knock);
	bool Seen(const FVector& P) const;
	static bool Touch(const FBody& A, const FBody& B, float Room, float Time);
	UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> LampSet; UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DigitSet; TArray<int32> Shown;
};
