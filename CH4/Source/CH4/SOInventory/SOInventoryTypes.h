#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SOInventoryTypes.generated.h"

class APlayerState;
class UTexture2D;
class ASOPickupItem;

UENUM(BlueprintType)
enum class EInventoryLockType : uint8
{
	None UMETA(DisplayName = "None"),
	Drag UMETA(DisplayName = "Drag"),

	Work UMETA(DisplayName = "Work"),
};

USTRUCT(BlueprintType)
struct FInventorySlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory")
	FName ItemID = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory")
	int32 Quantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory")
	int32 RemainingAmount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory")
	EInventoryLockType LockType = EInventoryLockType::None;

	// 슬롯을 잠근 플레이어
	UPROPERTY(BlueprintReadOnly, Category = "Inventory")
	TObjectPtr<APlayerState> LockOwner = nullptr;

	bool IsEmpty() const { return ItemID.IsNone(); }

	bool IsLocked() const { return LockType != EInventoryLockType::None; }

	void Clear()
	{
		ItemID = NAME_None;
		Quantity = 0;
		RemainingAmount = 0;
		LockType = EInventoryLockType::None;
		LockOwner = nullptr;
	}

};

USTRUCT(BlueprintType)
struct FSOItemData : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Item")
	TObjectPtr<UTexture2D> Icon = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Item", meta = (ClampMin = "1"))
	int32 MaxStackSize = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Item", meta = (ClampMin = "0"))
	int32 MaxRemainingAmount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Item")
	TSubclassOf<ASOPickupItem> PickupClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint")
	bool bIsJointItem = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint", meta = (EditCondition = "bIsJointItem", ClampMin = "0.1"))
	float JoinHoldTime = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint", meta = (EditCondition = "bIsJointItem", ClampMin = "1"))
	int32 JoinCost = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint", meta = (EditCondition = "bIsJointItem"))
	bool bConsumeRemaining = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint", meta = (EditCondition = "bIsJointItem", ClampMin = "1"))
	float JointMaxDurability = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Joint", meta = (EditCondition = "bIsJointItem"))
	bool bUnbreakable = false;
};