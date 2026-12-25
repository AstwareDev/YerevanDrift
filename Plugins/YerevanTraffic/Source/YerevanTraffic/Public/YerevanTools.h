#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "YerevanTools.generated.h"

/** Small helpers for the Python import scripts: things the editor does not open to Python. */
UCLASS()
class YEREVANTRAFFIC_API UYerevanTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** "bone|type|boxes (centre / size)" of every body. */
	UFUNCTION(BlueprintCallable, Category = Yerevan) static TArray<FString> Bodies(class UPhysicsAsset* Asset);
	/** The body of this bone becomes these boxes (centimetres, in the space of the bone). */
	UFUNCTION(BlueprintCallable, Category = Yerevan) static bool SetBoxes(class UPhysicsAsset* Asset, FName Bone, const TArray<FVector>& Centres, const TArray<FVector>& Sizes);
	/** Pull of the engine over its speed: X = revs per minute, Y = share of the highest torque. */
	UFUNCTION(BlueprintCallable, Category = Yerevan) static void SetTorque(class UChaosWheeledVehicleMovementComponent* Car, const TArray<FVector2D>& Points);
	UFUNCTION(BlueprintCallable, Category = Yerevan) static TArray<FVector2D> GetTorque(class UChaosWheeledVehicleMovementComponent* Car);
};
