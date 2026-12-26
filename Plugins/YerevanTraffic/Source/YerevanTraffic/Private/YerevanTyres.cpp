#include "YerevanTyres.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Chaos/Particle/ParticleUtilities.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriftCar.h"
#include "GameFramework/Pawn.h"
#include "PBDRigidsSolver.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

DEFINE_LOG_CATEGORY_STATIC(LogTyres, Log, All);

namespace
{
	/** Unreal's car with four parts exchanged: gearbox, steering, brakes and tyres. Body, springs, air and engine stay. */
	class FDriftCar final : public UChaosWheeledVehicleSimulation
	{
	public:
		static inline TSet<const UChaosVehicleSimulation*> All;  // the simulation has no type information
		Drift::FCar C;

		explicit FDriftCar(UChaosWheeledVehicleSimulation& Old) { Init(Old.PVehicle); ConstraintHandles = Old.ConstraintHandles; World = Old.World; RigidHandle = Old.RigidHandle; All.Add(this); }
		virtual ~FDriftCar() override { All.Remove(this); }

		virtual void ApplyInput(const FControlInputs& In, float Dt) override
		{
			// sideways at speed counts as standing for Unreal: a held brake becomes gas in reverse. It stays the brake until the car really stands.
			Keys = In; const int32 G = PVehicle->GetTransmission().GetTargetGear(); const bool bFast = VehicleState.VehicleWorldVelocity.Size() > 150; bBackwards = G < 0 && bFast && (bBackwards || Before >= 0); Before = G;
			if (bBackwards) { Keys.BrakeInput = FMath::Max(Keys.BrakeInput, Keys.ThrottleInput); Keys.ThrottleInput = 0; }
			UChaosWheeledVehicleSimulation::ApplyInput(Keys, Dt);
			 const FVector Com = Chaos::FParticleUtilitiesGT::GetCoMWorldPosition(RigidHandle), F = VehicleState.VehicleForwardAxis, R = VehicleState.VehicleRightAxis, Up = VehicleState.VehicleUpAxis;
			C.Mass = RigidHandle->M(); C.Inertia = FVector::DotProduct(Up, Chaos::FParticleUtilitiesXR::GetWorldInertia(RigidHandle) * Up) / 1e4f; C.U = (VehicleState.VehicleWorldVelocity | F) / 100; C.V = (VehicleState.VehicleWorldVelocity | R) / 100; C.Turn = VehicleState.VehicleWorldAngularVelocity | Up;
			float Sum = 0; for (const auto& W : PVehicle->Wheels) Sum += W.EngineEnabled ? W.Setup().TorqueRatio : 0;
			for (int32 I = 0; I < 4; ++I)
			{
				const auto& W = PVehicle->Wheels[I]; Drift::FWheel& Q = C.W[I]; const FVector At = WheelState.WheelWorldLocation[I] - Com;
				if (W.InContact()) High = ((Com - WheelState.TraceResult[I].ImpactPoint) | Up) / 100;
				Q.X = (At | F) / 100; Q.Y = (At | R) / 100; Q.R = W.Re / 100; Q.bSteer = W.SteeringEnabled; Q.Share = W.EngineEnabled && Sum > 0 ? W.Setup().TorqueRatio / Sum : 0; Q.Omega = W.Omega;
				Q.Grip = W.FrictionMultiplier * (I < 2 ? .37f : .42f);  // the friction numbers of the wheels are made for Unreal's tyres; this makes 1.1 / 1.0 of the S15's
			}
			C.Lock = FMath::DegreesToRadians(PVehicle->Wheels[0].MaxSteeringAngle); C.Base = C.W[0].X - C.W[2].X;
			if (!bTold) { bTold = true; UE_LOG(LogTyres, Log, TEXT("mass %.0f, turning inertia %.0f, axles %.2f / %.2f, half track %.2f / %.2f, grip %.2f / %.2f, share %.2f / %.2f, lock %.2f, middle of mass %.2f over the road"), C.Mass, C.Inertia, C.W[0].X, C.W[2].X, C.W[1].Y, C.W[3].Y, C.W[0].Grip, C.W[2].Grip, C.W[0].Share, C.W[2].Share, C.Lock, High); }
		}

		virtual void ProcessMechanicalSimulation(float Dt) override
		{
			auto& E = PVehicle->GetEngine(); auto& T = PVehicle->GetTransmission(); const bool bHand = Keys.HandbrakeInput > .4f; Red = Chaos::RPMToOmega(E.Setup().MaxRPM);
			if (T.Setup().TransmissionType == Chaos::ETransmissionType::Automatic && !T.IsCurrentlyChangingGear() && T.GetCurrentGear() > 0)
			{
				const int32 G = T.GetCurrentGear() + C.Shift(T.GetGearRatio(T.GetCurrentGear()), T.GetGearRatio(T.GetCurrentGear() + 1), E.Setup().MaxTorque * T.Setup().TransmissionEfficiency, Red, Keys.ThrottleInput, bHand);
				if (G > 0 && G <= T.Setup().ForwardRatios.Num() && G != T.GetCurrentGear()) T.SetGear(G);
			}
			T.SetAllowedToChangeGear(false); T.Simulate(Dt);
			const bool bClutch = bHand || T.IsOutOfGear(); const float Full = T.GetGearRatio(T.GetCurrentGear()); Gear = bClutch ? 0 : Full; float Mean = 0; for (const Drift::FWheel& Q : C.W) Mean += Q.Omega * Q.Share;
			E.SetEngineRPM(false, bClutch ? E.Setup().EngineIdleRPM + Keys.ThrottleInput * .8f * E.Setup().MaxRPM : Chaos::OmegaToRPM(FMath::Abs(Mean * Full))); E.Simulate(FMath::Min(Dt * 3, .2f));  // three times as quick as Unreal's, whose needle is a quarter of a second behind
			T.SetEngineRPM(E.GetEngineRPM()); Torque = bClutch ? 0 : T.GetTransmissionTorque(E.GetEngineTorque()) * C.Foot();
			for (int32 I = 0; I < 4; ++I) PVehicle->Wheels[I].SetDriveTorque(Chaos::TorqueMToCm(Torque * C.W[I].Share));
		}

		virtual void ProcessSteering(const FControlInputs& In) override {}

		virtual void ApplyWheelFrictionForces(float Dt) override
		{
			const bool bHold = Keys.ThrottleInput < .02f && FMath::Abs(C.U) < 1.2f; const float Drag = Drift::FCar::EngineBrake(Chaos::RPMToOmega(PVehicle->GetEngine().GetEngineRPM()), Gear, Keys.ThrottleInput);
			C.Weigh(High * .8f, VehicleState.LocalGForce.Z, Dt);  // .8: the boxes the body is made of are as heavy at the top as at the bottom, a real car is not
			for (int32 I = 0; I < 4; ++I)
			{
				const auto& W = PVehicle->Wheels[I]; Drift::FWheel& Q = C.W[I]; const FHitResult& Hit = WheelState.TraceResult[I];
				if (!W.InContact()) Q.Load = 0;
				if (Hit.PhysMaterial.IsValid()) Q.Grip *= Hit.PhysMaterial->Friction / .7f;
				Q.Hand = W.HandbrakeEnabled ? FMath::Max(Keys.HandbrakeInput, float(Keys.ParkingEnabled)) * W.HandbrakeTorque : 0; Q.Foot = W.MaxBrakeTorque * FMath::Max(Keys.BrakeInput, bHold ? .4f : 0.f) + Drag * Q.Share;
			}
			C.Hands(Keys.SteeringInput, Dt); C.Roll(Dt, Torque, Gear, Red); Tell(Dt);
			for (int32 I = 0; I < 4; ++I)
			{
				auto& W = PVehicle->Wheels[I]; const Drift::FWheel& Q = C.W[I]; const FHitResult& Hit = WheelState.TraceResult[I];
				W.SetSteeringAngle(FMath::RadiansToDegrees(Q.Angle)); W.SetAngularVelocity(Q.Omega); Seen(W, W.GetAngularPosition(), Dt); W.SetVehicleGroundSpeed(FVector(Q.Vx, Q.Vy, 0) * 100); W.SlipAngle = FMath::Atan2(Q.Vy, FMath::Abs(Q.Vx));
				W.ForceFromFriction = FVector(Q.Fx, Q.Fy, 0) * 100; if (!W.InContact()) continue;
				const FVector Z = Hit.Normal, X = FVector::CrossProduct(VehicleState.VehicleRightAxis, Z), Y = FVector::CrossProduct(Z, X); AddForceAtPosition((X * Q.Fx + Y * Q.Fy) * 100, Hit.ImpactPoint);
			}
		}

		/** Wheels or engine not at rest yet: Unreal would put the standing car to sleep and leave them turning, with their noise. */
		bool Runs() const { for (const Drift::FWheel& Q : C.W) if (FMath::Abs(Q.Omega * Q.R - Q.Vx) > .3f) return true; return PVehicle->GetEngine().GetEngineRPM() > PVehicle->GetEngine().Setup().EngineIdleRPM + 50; }

	private:
		/** The turning one sees, at most 17 degrees a picture: more makes the spokes smear, stand still or run backwards. */
		static void Seen(Chaos::FSimpleWheelSim& W, float Was, float Dt) { W.SetAngularPosition(FMath::Fmod(Was + FMath::Clamp(W.GetAngularVelocity() * Dt, -.3f, .3f), 2 * PI)); }

		/** "Log LogTyres Verbose": the same lines as tools/unreal/drift_test.cpp */
		void Tell(float Dt)
		{
			if ((Told += Dt) < .25f) return; Told = 0; auto& T = PVehicle->GetTransmission();
			UE_LOG(LogTyres, Verbose, TEXT("%5.1f km/h  angle %6.1f  turn %6.1f/s  wheels %6.1f  key %.2f  gas %.2f x %.2f  gear %d rpm %5.0f  rear slip %5.1f m/s  load %4.0f %4.0f %4.0f %4.0f"), FMath::Sqrt(C.U * C.U + C.V * C.V) * 3.6f, FMath::RadiansToDegrees(-FMath::Atan2(C.V, C.U)), C.Turn * 57.3f, C.Steer * 57.3f, Keys.SteeringInput, Keys.ThrottleInput, C.Foot(), T.GetCurrentGear(), PVehicle->GetEngine().GetEngineRPM(), C.W[2].Omega * C.W[2].R - C.W[2].Vx, C.W[0].Load, C.W[1].Load, C.W[2].Load, C.W[3].Load);
		}

		FControlInputs Keys; float Torque = 0, Gear = 0, Red = 700, High = .5f, Told = 0; bool bTold = false, bBackwards = false; int32 Before = 0;
	};

	struct FPeek : UChaosVehicleMovementComponent { using UChaosVehicleMovementComponent::VehicleSimulationPT; using UChaosVehicleMovementComponent::VehicleState; using UChaosVehicleMovementComponent::SteeringInputRate; };  // never made, only opens the protected members
}

void FitTyres(APawn* Pawn, bool bEasy)
{
	UChaosWheeledVehicleMovementComponent* Car = Pawn ? Pawn->FindComponentByClass<UChaosWheeledVehicleMovementComponent>() : nullptr; if (!Car) return;
	TUniquePtr<UChaosVehicleSimulation>& Sim = Car->*(&FPeek::VehicleSimulationPT); if (!Sim || !Sim->PVehicle) return;
	if (!FDriftCar::All.Contains(Sim.Get()))
	{
		if (Sim->PVehicle->Wheels.Num() != 4 || !Sim->PVehicle->HasEngine() || !Sim->PVehicle->HasTransmission()) return;
		Sim = MakeUnique<FDriftCar>(static_cast<UChaosWheeledVehicleSimulation&>(*Sim)); UE_LOG(LogTyres, Log, TEXT("drift tyres on %s"), *Pawn->GetName());  // shortcut: safe only while physics runs inside the frame (project setting "Tick Physics Async" off)
	}
	FDriftCar& Mine = static_cast<FDriftCar&>(*Sim); Mine.C.bEasy = bEasy; if (Mine.Runs()) (Car->*(&FPeek::VehicleState)).SleepCounter = 0;
	FVehicleInputRateConfig& Key = Car->*(&FPeek::SteeringInputRate); Key.RiseRate = Key.FallRate = Drift::FCar::KeySpeed(FMath::Abs(Car->GetForwardSpeed()) / 100); Key.InputCurveFunction = EInputFunctionType::LinearFunction;  // the engine's own easing took .4 s to full lock
}
