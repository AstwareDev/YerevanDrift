#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "YerevanMarks.generated.h"

/** Rubber on the road, from what each wheel of the player's car really does: how fast it rubs and how hot that has made it. Made by AYerevanMenu. Console: yvn.Marks 0/1. */
UCLASS(NotPlaceable)
class YEREVANTRAFFIC_API AYerevanMarks : public AActor
{
	GENERATED_BODY()
public:
	AYerevanMarks();
	void Setup(UMaterialInterface* Mark);
	virtual void Tick(float Dt) override;
	/** For tests: marks laid so far (metres). */
	UFUNCTION(BlueprintCallable, Category = Marks) float Count() const { return Laid / 100; }

private:
	struct FTyre { float Heat = 0, Fade = 0, Way = 0; FVector Last = FVector::ZeroVector; int32 Chunk = -1, Next = 0; bool bLine = false; };
	/** One piece of rubber line: the vertices of one mesh section. */
	struct FChunk { TArray<FVector> P, N; TArray<FVector2D> U; TArray<FLinearColor> C; };

	void Rub(FTyre& T, const FVector& At, const FVector& Up, float Half, float Dark);
	void Point(FTyre& T, const FVector& At, const FVector& Side, const FVector& Up, float Half, float Dark);

	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> Rubber;
	TWeakObjectPtr<const APawn> Car; TArray<FTyre> Tyres; TArray<FChunk> Chunks; TSet<int32> Dirty; int32 Newest = 0; float Laid = 0;
};
