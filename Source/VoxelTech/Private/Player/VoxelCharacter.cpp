#include "Player/VoxelCharacter.h"

#include "Building/VoxelBuildingComponent.h"
#include "Camera/CameraComponent.h"
#include "Chat/VoxelChatScreen.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Entity/VoxelBodyComponent.h"
#include "Entity/VoxelMotionComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Hud/SVoxelHud.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Inventory/VoxelInventoryScreen.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Menu/VoxelMenuScreen.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Settings/VoxelUserSettings.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelPlayer, Log, All);

namespace
{
	/** Above spawn and above the tallest terrain, so the player never starts inside the ground. */
	const FVector WaitingLocation(50.0, 50.0, 60000.0);

	/** Until the player creature's file is read: its eye height, in centimeters. */
	constexpr float DefaultEyeHeight = 162.f;
	constexpr float BehindDistance = 350.f;
	constexpr float FrontDistance = 320.f;
	/** The front view looks a little down at the player. */
	const FRotator FrontRotation(-12.0, 180.0, 0.0);
	/** Two Space presses this close together start or stop flying; two W presses start sprinting. */
	constexpr double DoubleTapSeconds = 0.3;
	/** Crouching (Shift while not flying), the player walks at this share of their walk speed. */
	constexpr float CrouchSpeedShare = 0.3f;
	/** Sprinting widens the field of view by this factor, easing in and out at this rate per second. */
	constexpr float SprintFieldOfViewScale = 1.1f;
	constexpr float FieldOfViewEaseRate = 10.f;
	/** How often the game tells the server where the player is. */
	constexpr double ReportSeconds = 0.1;
	/** The hotbar keys, 1 to 9. */
	const FKey HotbarKeys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};

	UInputAction* MakeAction(UObject& Owner, const TCHAR* Name, EInputActionValueType Type = EInputActionValueType::Boolean)
	{
		UInputAction* Action = Owner.CreateDefaultSubobject<UInputAction>(Name);
		Action->ValueType = Type;
		return Action;
	}
}

AVoxelCharacter::AVoxelCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	// The actor (and the camera behind or in front) turns with where the player looks (APawn does not by default);
	// the drawn body turns on its own, toward where the player walks (UVoxelBodyComponent).
	bUseControllerRotationYaw = true;
	BaseEyeHeight = DefaultEyeHeight;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Feet"));
	Motion = CreateDefaultSubobject<UVoxelMotionComponent>(TEXT("Motion"));
	Motion->SetUpdatedComponent(RootComponent);
	Body = CreateDefaultSubobject<UVoxelBodyComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Building = CreateDefaultSubobject<UVoxelBuildingComponent>(TEXT("Building"));

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, DefaultEyeHeight));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	SetView(EVoxelView::FirstPerson);

	MoveAction = MakeAction(*this, TEXT("Move"), EInputActionValueType::Axis2D);
	LookAction = MakeAction(*this, TEXT("Look"), EInputActionValueType::Axis2D);
	JumpAction = MakeAction(*this, TEXT("Jump"));
	DescendAction = MakeAction(*this, TEXT("Descend"));
	ForwardAction = MakeAction(*this, TEXT("Forward"));
	RunAction = MakeAction(*this, TEXT("Run"));
	ViewAction = MakeAction(*this, TEXT("View"));
	BreakAction = MakeAction(*this, TEXT("Break"));
	PlaceAction = MakeAction(*this, TEXT("Place"));
	ChatAction = MakeAction(*this, TEXT("Chat"));
	CommandAction = MakeAction(*this, TEXT("Command"));
	MenuAction = MakeAction(*this, TEXT("Menu"));
	HotbarScrollAction = MakeAction(*this, TEXT("HotbarScroll"), EInputActionValueType::Axis1D);
	InventoryAction = MakeAction(*this, TEXT("Inventory"));
	PickAction = MakeAction(*this, TEXT("Pick"));
	DropAction = MakeAction(*this, TEXT("Drop"));
	HudAction = MakeAction(*this, TEXT("Hud"));
	ScreenshotAction = MakeAction(*this, TEXT("Screenshot"));
	StatsAction = MakeAction(*this, TEXT("Stats"));
	FullscreenAction = MakeAction(*this, TEXT("Fullscreen"));

	// Move's X is right, Y is forward. W and S feed Y (swizzled), S and A are negated.
	Controls = CreateDefaultSubobject<UInputMappingContext>(TEXT("Controls"));
	UInputModifierSwizzleAxis* ToForward = CreateDefaultSubobject<UInputModifierSwizzleAxis>(TEXT("ToForward"));
	UInputModifierNegate* Backward = CreateDefaultSubobject<UInputModifierNegate>(TEXT("Backward"));
	Controls->MapKey(MoveAction, EKeys::W).Modifiers.Add(ToForward);
	FEnhancedActionKeyMapping& Back = Controls->MapKey(MoveAction, EKeys::S);
	Back.Modifiers.Add(ToForward);
	Back.Modifiers.Add(Backward);
	Controls->MapKey(MoveAction, EKeys::D);
	Controls->MapKey(MoveAction, EKeys::A).Modifiers.Add(Backward);
	Controls->MapKey(LookAction, EKeys::Mouse2D);
	Controls->MapKey(JumpAction, EKeys::SpaceBar);
	Controls->MapKey(DescendAction, EKeys::LeftShift);
	Controls->MapKey(ForwardAction, EKeys::W);
	Controls->MapKey(RunAction, EKeys::LeftControl);
	Controls->MapKey(ViewAction, EKeys::F5);
	Controls->MapKey(BreakAction, EKeys::LeftMouseButton);
	Controls->MapKey(PlaceAction, EKeys::RightMouseButton);
	Controls->MapKey(ChatAction, EKeys::T);
	Controls->MapKey(ChatAction, EKeys::Enter);
	Controls->MapKey(CommandAction, EKeys::Slash);
	Controls->MapKey(MenuAction, EKeys::Escape);
	Controls->MapKey(HotbarScrollAction, EKeys::MouseWheelAxis);
	Controls->MapKey(PickAction, EKeys::MiddleMouseButton);
	Controls->MapKey(DropAction, EKeys::Q);
	Controls->MapKey(HudAction, EKeys::F1);
	Controls->MapKey(ScreenshotAction, EKeys::F2);
	Controls->MapKey(StatsAction, EKeys::F3);
	Controls->MapKey(FullscreenAction, EKeys::F11);
	Controls->MapKey(InventoryAction, EKeys::Tab);
	Controls->MapKey(InventoryAction, EKeys::E);
	for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(HotbarKeys); ++Slot)
	{
		UInputAction* Action = MakeAction(*this, *FString::Printf(TEXT("Hotbar%d"), Slot + 1));
		HotbarSlotActions.Add(Action);
		Controls->MapKey(Action, HotbarKeys[Slot]);
	}
}

void AVoxelCharacter::BeginPlay()
{
	Super::BeginPlay();
	UVoxelGameplaySubsystem* Gameplay = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>();
	if (Gameplay->GetCore())
	{
		ShowBody();
	}
	else
	{
		GameplayReadyHandle = Gameplay->OnReady.AddUObject(this, &AVoxelCharacter::ShowBody);
	}
	ContainerChangedHandle =
		GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->OnContainerChanged.AddUObject(this, &AVoxelCharacter::HandleContainerChanged);

	// The server moved us (/tp): wait at the new place until its ground loads.
	MovedHandle = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>()->OnMoved.AddWeakLambda(this, [this]() { bArrived = false; });
	// No ground yet: wait high above spawn, looking at the terrain as it loads, until TryArrive places us.
	SetActorLocation(WaitingLocation, false, nullptr, ETeleportType::TeleportPhysics);
}

void AVoxelCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVoxelGameplaySubsystem* Gameplay = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>())
	{
		Gameplay->OnReady.Remove(GameplayReadyHandle);
	}
	if (UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>())
	{
		Items->OnContainerChanged.Remove(ContainerChangedHandle);
	}
	if (UVoxelLocationSubsystem* Locations = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>())
	{
		Locations->OnMoved.Remove(MovedHandle);
	}
	if (Hud && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Hud.ToSharedRef());
		Hud.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void AVoxelCharacter::ArriveAt(const FVector& Location)
{
	Motion->PlaceAt(Location);
	bArrived = true;
	WaitingSince.Reset();
	UE_LOG(LogVoxelPlayer, Log, TEXT("Arrived at %s"), *GetActorLocation().ToString());
}

void AVoxelCharacter::TryArrive()
{
	const UVoxelLocationSubsystem* Locations = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const TOptional<FVector> Spawn = Terrain->GetSpawnLocation();
	if (!Locations->IsReady() || !Spawn || !Core)
	{
		return;
	}
	// In blocks: x east, y up, z south.
	const TOptional<FVector> Saved = Locations->GetLocation(Terrain->GetWorldId());
	if (!Saved)
	{
		ArriveAt(*Spawn);
		return;
	}
	if (Terrain->IsGroundReady(*Saved))
	{
		const FVoxelEntityInfo Hitbox = Core->EntityInfo(Core->PlayerEntity());
		ArriveAt(FVoxelMotion::ToUnreal(Terrain->LiftOutOfGround(*Saved, Hitbox.Width, Hitbox.Height)));
	}
	else
	{
		WaitingSince = WaitingSince.Get(GetWorld()->GetTimeSeconds());
		Motion->HoldAt(FVoxelMotion::ToUnreal(*Saved));
	}
}

void AVoxelCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (ShouldStopFlying())
	{
		Motion->SetFlying(false);
	}
	Motion->SetSpeed(GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->GetSpeedMultiplier());
	UpdateSprint(DeltaSeconds);
	Body->SetSwinging(Building->IsSwinging());
	Body->SetActions((IsCrouching() ? EVoxelAction::Crouch : 0) | (Building->IsPlacing() ? EVoxelAction::Place : 0));
	if (!bArrived)
	{
		TryArrive();
	}
	else if (GetWorld()->GetTimeSeconds() - LastLocationReport >= ReportSeconds)
	{
		ReportLocation();
	}
}

bool AVoxelCharacter::IsCrouching() const
{
	// Shift sinks while flying and crouches otherwise.
	return bDescendHeld && !Motion->IsFlying();
}

bool AVoxelCharacter::CanSprint() const
{
	// As in Minecraft: sprinting lasts while the player goes forward, standing in the world and not crouching
	// or flying; releasing Ctrl does not end it.
	return ForwardInput > 0.f && bArrived && !bDescendHeld && !Motion->IsFlying();
}

void AVoxelCharacter::UpdateSprint(float DeltaSeconds)
{
	Motion->SetSprinting(CanSprint() && (bRunHeld || Motion->IsSprinting()));
	ForwardInput = 0.f;
	const float FieldOfView = UVoxelUserSettings::Get().GetOptions().FieldOfView * (Motion->IsSprinting() ? SprintFieldOfViewScale : 1.f);
	Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, FieldOfView, DeltaSeconds, FieldOfViewEaseRate));
}

bool AVoxelCharacter::ShouldStopFlying() const
{
	// Flying ends on sinking onto the ground, or when the server takes the ability away.
	const bool bLanded = bDescendHeld && Motion->IsOnGround();
	return Motion->IsFlying() && (bLanded || !GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->CanFly());
}

void AVoxelCharacter::ReportLocation()
{
	LastLocationReport = GetWorld()->GetTimeSeconds();
	const uint32 WorldId = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldId();
	UDbConnection* Connection = GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	if (WorldId != 0 && Connection)
	{
		const FVector Feet = Motion->GetBlockPosition();
		const uint32 Moves = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>()->GetMoves();
		Connection->Reducers->ReportLocation(WorldId, Feet.X, Feet.Y, Feet.Z, Moves);
	}
}

void AVoxelCharacter::ShowBody()
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Core)
	{
		return;
	}
	const uint32 Entity = Core->PlayerEntity();
	const UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const TOptional<uint64> Equipment = Items->FindContainer(EContainerKindType::Equipment);
	const TArray<FString> Worn = Equipment ? Items->ItemsIn(*Equipment) : TArray<FString>();
	Body->Show(*Core, Entity, Worn);
	Motion->SetEntity(Entity);
	const float EyeHeight = Core->EntityInfo(Entity).EyeHeight * FVoxelTerrainCore::BlockSize;
	BaseEyeHeight = EyeHeight;
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, EyeHeight));
	UE_LOG(LogVoxelPlayer, Log, TEXT("Wearing %d items: %s"), Worn.Num(), *FString::Join(Worn, TEXT(", ")));
}

void AVoxelCharacter::HandleContainerChanged(uint64 Container)
{
	const TOptional<uint64> Equipment = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->FindContainer(EContainerKindType::Equipment);
	if (Equipment == Container)
	{
		ShowBody();
	}
}

void AVoxelCharacter::SetView(EVoxelView NewView)
{
	View = NewView;
	const bool bFirstPerson = View == EVoxelView::FirstPerson;
	CameraBoom->TargetArmLength = bFirstPerson ? 0.f : View == EVoxelView::Behind ? BehindDistance : FrontDistance;
	CameraBoom->bDoCollisionTest = !bFirstPerson;
	CameraBoom->bUsePawnControlRotation = View != EVoxelView::Front;
	CameraBoom->SetRelativeRotation(View == EVoxelView::Front ? FrontRotation : FRotator::ZeroRotator);
	Body->SetSeenByOwner(!bFirstPerson);
}

void AVoxelCharacter::CycleView()
{
	SetView(View == EVoxelView::FirstPerson ? EVoxelView::Behind : View == EVoxelView::Behind ? EVoxelView::Front : EVoxelView::FirstPerson);
}

ULocalPlayer* AVoxelCharacter::FindLocalPlayer() const
{
	const APlayerController* Player = Cast<APlayerController>(Controller);
	return Player ? Player->GetLocalPlayer() : nullptr;
}

void AVoxelCharacter::OpenInventory()
{
	// The screen closes on its own keys (Tab and E).
	if (ULocalPlayer* LocalPlayer = FindLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>()->Open(MakeShared<FVoxelInventoryScreen>(*GetWorld(), Building), FKey());
	}
}

void AVoxelCharacter::OpenChat(FString Start)
{
	if (ULocalPlayer* LocalPlayer = FindLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>()->Open(MakeShared<FVoxelChatScreen>(*GetWorld(), *LocalPlayer, Start), FKey());
	}
}

void AVoxelCharacter::OpenMenu()
{
	if (ULocalPlayer* LocalPlayer = FindLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>()->Open(MakeShared<FVoxelMenuScreen>(*LocalPlayer, EVoxelMenu::Game), FKey());
	}
}

void AVoxelCharacter::SelectHotbarSlot(int32 Slot)
{
	Building->SelectSlot(Slot);
}

void AVoxelCharacter::ScrollHotbar(const FInputActionValue& Value)
{
	// Scrolling down moves right along the hotbar, as in Minecraft.
	Building->CycleSlot(Value.Get<float>() > 0.f ? -1 : 1);
}

void AVoxelCharacter::PickBlock()
{
	Building->PickBlock();
}

void AVoxelCharacter::DropHeld()
{
	// As in Minecraft: Q throws one of the item in hand where the player looks, Ctrl+Q the whole stack.
	const APlayerController* Player = Cast<APlayerController>(Controller);
	const bool bWholeStack = Player && (Player->IsInputKeyDown(EKeys::LeftControl) || Player->IsInputKeyDown(EKeys::RightControl));
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->DropFromHotbar(Building->GetSelectedSlot(), bWholeStack, GetControlRotation().Yaw);
}

void AVoxelCharacter::ToggleHud()
{
	if (ULocalPlayer* LocalPlayer = FindLocalPlayer())
	{
		LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>()->ToggleHud();
	}
}

void AVoxelCharacter::TakeScreenshot()
{
	// Unreal names it (ScreenShot00000.png and up) in Saved/Screenshots/<platform>/, with the HUD as shown.
	FScreenshotRequest::RequestScreenshot(true);
	UE_LOG(LogVoxelPlayer, Log, TEXT("Screenshot requested"));
}

void AVoxelCharacter::ToggleStats()
{
	// Minecraft's F3 screen is mostly the look-at panel here (voxel.Hud.LookInfo); F3 adds the frame rate and thread times.
	if (APlayerController* Player = Cast<APlayerController>(Controller))
	{
		Player->ConsoleCommand(TEXT("stat fps"));
		Player->ConsoleCommand(TEXT("stat unit"));
	}
}

void AVoxelCharacter::ToggleFullscreen()
{
	UVoxelUserSettings::Get().ToggleFullscreen();
}

void AVoxelCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();
	const APlayerController* Player = Cast<APlayerController>(Controller);
	UEnhancedInputLocalPlayerSubsystem* Input = Player
		? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer())
		: nullptr;
	if (Input)
	{
		Input->AddMappingContext(Controls, 0);
		ShowHud();
	}
}

void AVoxelCharacter::ShowHud()
{
	const APlayerController* Player = Cast<APlayerController>(Controller);
	ULocalPlayer* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	if (Hud || !LocalPlayer || !LocalPlayer->ViewportClient)
	{
		return;
	}
	Hud = SNew(SVoxelHud).World(GetWorld()).Player(LocalPlayer).Building(Building);
	LocalPlayer->ViewportClient->AddViewportWidgetContent(Hud.ToSharedRef(), 1);
}

void AVoxelCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AVoxelCharacter::Move);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AVoxelCharacter::Look);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &AVoxelCharacter::StartJump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &AVoxelCharacter::StopJump);
	Input->BindAction(DescendAction, ETriggerEvent::Started, this, &AVoxelCharacter::SetDescend, true);
	Input->BindAction(DescendAction, ETriggerEvent::Completed, this, &AVoxelCharacter::SetDescend, false);
	Input->BindAction(ForwardAction, ETriggerEvent::Started, this, &AVoxelCharacter::TapForward);
	Input->BindAction(RunAction, ETriggerEvent::Started, this, &AVoxelCharacter::SetRunHeld, true);
	Input->BindAction(RunAction, ETriggerEvent::Completed, this, &AVoxelCharacter::SetRunHeld, false);
	Input->BindAction(ViewAction, ETriggerEvent::Started, this, &AVoxelCharacter::CycleView);
	Input->BindAction(BreakAction, ETriggerEvent::Started, Building.Get(), &UVoxelBuildingComponent::SetBreakHeld, true);
	Input->BindAction(BreakAction, ETriggerEvent::Completed, Building.Get(), &UVoxelBuildingComponent::SetBreakHeld, false);
	Input->BindAction(PlaceAction, ETriggerEvent::Started, Building.Get(), &UVoxelBuildingComponent::SetPlaceHeld, true);
	Input->BindAction(PlaceAction, ETriggerEvent::Completed, Building.Get(), &UVoxelBuildingComponent::SetPlaceHeld, false);
	// The chat opens when its key is released, so the key's own letter is not typed into it.
	Input->BindAction(ChatAction, ETriggerEvent::Completed, this, &AVoxelCharacter::OpenChat, FString());
	Input->BindAction(CommandAction, ETriggerEvent::Completed, this, &AVoxelCharacter::OpenChat, FString(TEXT("/")));
	Input->BindAction(MenuAction, ETriggerEvent::Started, this, &AVoxelCharacter::OpenMenu);
	Input->BindAction(HotbarScrollAction, ETriggerEvent::Triggered, this, &AVoxelCharacter::ScrollHotbar);
	Input->BindAction(PickAction, ETriggerEvent::Started, this, &AVoxelCharacter::PickBlock);
	Input->BindAction(DropAction, ETriggerEvent::Started, this, &AVoxelCharacter::DropHeld);
	Input->BindAction(HudAction, ETriggerEvent::Started, this, &AVoxelCharacter::ToggleHud);
	Input->BindAction(ScreenshotAction, ETriggerEvent::Started, this, &AVoxelCharacter::TakeScreenshot);
	Input->BindAction(StatsAction, ETriggerEvent::Started, this, &AVoxelCharacter::ToggleStats);
	Input->BindAction(FullscreenAction, ETriggerEvent::Started, this, &AVoxelCharacter::ToggleFullscreen);
	Input->BindAction(InventoryAction, ETriggerEvent::Started, this, &AVoxelCharacter::OpenInventory);
	for (int32 Slot = 0; Slot < HotbarSlotActions.Num(); ++Slot)
	{
		Input->BindAction(HotbarSlotActions[Slot], ETriggerEvent::Started, this, &AVoxelCharacter::SelectHotbarSlot, Slot);
	}
}

void AVoxelCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	const FRotator Yaw(0.0, GetControlRotation().Yaw, 0.0);
	ForwardInput = Axis.Y;
	const float Share = IsCrouching() ? CrouchSpeedShare : 1.f;
	AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), Axis.Y * Share);
	AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), Axis.X * Share);
}

void AVoxelCharacter::Look(const FInputActionValue& Value)
{
	const FVoxelGameOptions& Options = UVoxelUserSettings::Get().GetOptions();
	const FVector2D Axis = Value.Get<FVector2D>() * Options.MouseSensitivity;
	AddControllerYawInput(Axis.X);
	AddControllerPitchInput(Options.bInvertMouse ? Axis.Y : -Axis.Y);
}

void AVoxelCharacter::StartJump()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->CanFly() && Now - LastJumpPress < DoubleTapSeconds)
	{
		Motion->SetFlying(!Motion->IsFlying());
		LastJumpPress = -1.0;
	}
	else
	{
		LastJumpPress = Now;
	}
	bJumpHeld = true;
	Motion->SetJumpHeld(true);
	UpdateRise();
}

void AVoxelCharacter::StopJump()
{
	bJumpHeld = false;
	Motion->SetJumpHeld(false);
	UpdateRise();
}

void AVoxelCharacter::TapForward()
{
	// Sprinting itself starts or holds in UpdateSprint, which still needs the player going forward.
	const double Now = GetWorld()->GetTimeSeconds();
	Motion->SetSprinting(Motion->IsSprinting() || Now - LastForwardPress < DoubleTapSeconds);
	LastForwardPress = Now;
}

void AVoxelCharacter::SetRunHeld(bool bHeld)
{
	bRunHeld = bHeld;
}

void AVoxelCharacter::SetDescend(bool bHeld)
{
	bDescendHeld = bHeld;
	UpdateRise();
}

void AVoxelCharacter::UpdateRise()
{
	Motion->SetRise((bJumpHeld ? 1.f : 0.f) - (bDescendHeld ? 1.f : 0.f));
}
