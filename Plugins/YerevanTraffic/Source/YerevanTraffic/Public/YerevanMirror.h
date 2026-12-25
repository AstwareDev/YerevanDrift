#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "YerevanMirror.generated.h"

/**
 * Live reflections for the player's car (and everything close to it): a round reflection picture that travels with the car and is drawn again all the time.
 * Needs r.ReflectionCapture.Runtime 1. Console: yvn.CarReflections 0 off, 1..4 = faster.
 */
UCLASS()
class YEREVANTRAFFIC_API AYerevanMirror : public AActor
{
	GENERATED_BODY()
public:
	AYerevanMirror();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	/** As far as the surroundings are assumed to stand from the car. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mirror) float Radius = 1500;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mirror) float Up = 45;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mirror) float ViewDistance = 20000;
	/** How many pictures have been asked for since the start (for tests). */
	UPROPERTY(BlueprintReadOnly, Category = Mirror) int32 Pictures = 0;
private:
	UPROPERTY(Transient) TObjectPtr<class ASphereReflectionCapture> Ball;
	int32 Wait = 0;
};
