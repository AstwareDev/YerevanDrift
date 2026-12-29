#pragma once
#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "GameFramework/Actor.h"
#include "YerevanCrash.generated.h"

class UBoxComponent; class UInstancedStaticMeshComponent; class UMaterialInterface; class UPointLightComponent; class USoundBase; class UStaticMesh; class UStaticMeshComponent;

/** What is left of one kind of car, and the panels that fly off it (tools/blender/fx/wreck.py): where each sits in the car, cm. */
USTRUCT(BlueprintType)
struct FYerevanWreck
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UStaticMesh> Car;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UStaticMesh> Wreck;
	/** The materials of the moving traffic for this car: they know dents and single paint colours. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<UMaterialInterface>> Coat;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<UStaticMesh>> Parts;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<FVector> At;
};

/** What crashes are made of; filled in by tools/unreal/build_fx.py. */
USTRUCT(BlueprintType)
struct FYerevanFx
{
	GENERATED_BODY()
	/** Cards with simulated gas (tools/blender/fx): the blast, and flames with black smoke that run in a circle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UStaticMesh> Card;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Blast;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Fire;
	/** A second, different blast, and a whole car on fire with the wind from the left. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Blast2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Wreck;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Spark;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Leaf;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Ring;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Burnt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Scorch;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<UStaticMesh>> Parts;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<FYerevanWreck> Wrecks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<USoundBase>> Boom;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<USoundBase>> Wood;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<USoundBase>> Metal;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<USoundBase> Burning;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<UMaterialInterface> Rain;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TObjectPtr<USoundBase> RainSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Fx) TArray<TObjectPtr<USoundBase>> Thunder;
};

/** Condition of one car that is not the player's. */
struct FHurt { float Health = 1, Burn = -1, Since = 0; FVector Last = FVector::ZeroVector; bool bWreck = false; };

/** Shakes the picture for a moment. */
UCLASS()
class UYerevanShake : public UCameraModifier
{
	GENERATED_BODY()
public:
	float Force = 0, T = 0;
	virtual bool ModifyCamera(float Dt, struct FMinimalViewInfo& View) override;
};

/** Everything that breaks: cars catch fire and blow up, trees, lamps, signs and parked cars give way to the player's car and are back when nobody looks any more. The player's own car takes no damage. Made by AYerevanMenu. */
UCLASS(NotPlaceable)
class YEREVANTRAFFIC_API AYerevanCrash : public AActor
{
	GENERATED_BODY()
public:
	AYerevanCrash();
	void Setup(const FYerevanFx& What);
	virtual void Tick(float Dt) override;
	static AYerevanCrash* Get(const UObject* In);
	void Clear(const FVector& At, float Radius);

	/** Damage of a knock (difference of speeds, cm/s), then the fire and the blast that may follow; call every frame. True in the moment it blows up. */
	bool Suffer(FHurt& H, UBoxComponent* Box, UStaticMeshComponent* Mesh, float Knock, float Dt);
	UFUNCTION(BlueprintCallable, Category = Crash) void Explode(FVector At, float Size = 1);
	void Forget(const UStaticMeshComponent* Mesh);
	/** Standing or lying things the traffic has to go round: place, direction, half length, half width. */
	void Obstacles(TArray<TTuple<FVector, FVector, float, float>>& Out) const;
	UFUNCTION(BlueprintCallable, Category = Crash) FString Report() const;

private:
	struct FCard { FVector At, Move = FVector::ZeroVector, Off = FVector::ZeroVector; TWeakObjectPtr<UStaticMeshComponent> On; float Wait = 0, Grow = 0, First = 0, Puff = 0, Age = 0, Life = 3.2f, Size = 1500, Fire = 1, Dark = 1; int32 Set = 0; bool bLoop = false, bFlip = false, bStay = false; };
	struct FBit { FVector At, V; float Age = 0, Life = 1, Size = 4, Floor = -1e9f; FVector3f Colour = FVector3f(1, 1, 1); bool bLeaf = false, bEmber = false, bGlass = false, bHot = false; };
	struct FSpot { FVector3f At; int32 Set = 0, I = 0; bool bGone = false; };
	enum EKind : uint8 { Tree, Pole, Small, Parked, Shadow };
	struct FSet { TWeakObjectPtr<UInstancedStaticMeshComponent> C; EKind Kind = Tree; float High = 500, Wide = 25; ECollisionEnabled::Type Solid = ECollisionEnabled::NoCollision; };
	/** One thing off its place: a falling tree or pole, or something loose. */
	struct FItem { UStaticMeshComponent* Mesh = nullptr; UBoxComponent* Box = nullptr; TArray<int32> Spots; TArray<FTransform> Was; EKind Kind = Tree; FVector Base, Axis, Slide; FQuat Rot; float Angle = 0, Spin = 0, High = 500, T = 0, Lift = 0; bool bDown = false; FHurt Hurt; };

	void Collect();
	/** The player's car rubs along something hard: sparks. */
	UFUNCTION() void Rub(UPrimitiveComponent* Mine, AActor* Other, UPrimitiveComponent* Its, FVector Push, const FHitResult& Hit);
	void Knock(int32 Spot, const FVector& V);
	void Restore(FItem& M);
	bool Unseen(const FVector& P, float Far) const;
	void Flames(UStaticMeshComponent* On, float Life, float Size, const FVector& Off = FVector::ZeroVector);
	void Smoulder(float Dt);
	void Glass(const FVector& At, const FVector& V, int32 N, float Spread, float Floor);
	/** The bodywork gives way where it was hit (materials M_CR_Drive, numbers 16-23: two dents). */
	void Dent(UBoxComponent* Box, UStaticMeshComponent* Mesh, float Knock, const FVector& Push);
	/** Panels torn off, the burnt shell stays. */
	void Tear(UStaticMeshComponent* Mesh, const FVector& V);
	void Bits(const FVector& At, const FVector& V, int32 N, float Spread, bool bLeaf, float Floor);
	void Play(USoundBase* S, const FVector& At, float Far, float Loud, float Pitch = 1);
	void Shake(float Force);
	void Cards(float Dt);
	UInstancedStaticMeshComponent* Pool(UMaterialInterface* M, int32 N, int32 Data);
	USoundBase* Any(const TArray<TObjectPtr<USoundBase>>& L) const { return L.Num() ? L[FMath::RandHelper(L.Num())].Get() : nullptr; }

	UPROPERTY() FYerevanFx Fx;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> GasSets;  // blast, second blast, small flames, burning car
	 UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SparkSet; UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> LeafSet; UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RingSet;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> Lamps; UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> FireLamps; UPROPERTY() TObjectPtr<UPointLightComponent> RubLamp; UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Scrap; UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Spare; UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Panels; UPROPERTY() TArray<TObjectPtr<class UDecalComponent>> Burns; UPROPERTY() TArray<TObjectPtr<class UAudioComponent>> Crackle;
	TArray<FCard> Gas; TArray<FBit> Dots; TArray<FVector4> Rings; TArray<FSet> Sets; TArray<FSpot> Spots; TMap<FIntPoint, TArray<int32>> Grid; TArray<FItem> Items; TArray<float> Glow, ScrapT, PanelT; TArray<TPair<TWeakObjectPtr<UStaticMeshComponent>, float>> Hot; TArray<TPair<float, FVector>> Late; TArray<TPair<int32, FVector>> Shoved; bool bDrawn = true, bNoCars = false;
	float WreckSize = 1400, WreckAt = .33f;  // cm shown by one picture; where the car stands in it
	TWeakObjectPtr<UPrimitiveComponent> Rubbed; FVector RubAt = FVector::ZeroVector, RubV = FVector::ZeroVector, RubN = FVector::ZeroVector; float RubT = 0, RubOwed = 0, RubGlow = 0;
	FVector Cam = FVector::ZeroVector, CamFwd = FVector::ForwardVector; int32 NextScrap = 0, NextPanel = 0, NextLamp = 0, NextBurn = 0, Blasts = 0, Knocked = 0, Back = 0;
};
