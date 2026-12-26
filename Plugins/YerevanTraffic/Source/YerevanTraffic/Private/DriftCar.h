#pragma once
// Tyres, gearbox and hands for real slides. Plain C++ without Unreal, so tools/unreal/drift_test.cpp can drive it on its own.
// Metres, newtons, seconds, radians; X forward, Y right, turning right is plus. Nothing here pushes or turns the body except the four tyres.
#include <algorithm>
#include <cmath>

namespace Drift
{
	inline float Clamp(float X, float A, float B) { return std::min(std::max(X, A), B); }
	inline float Ramp(float X, float A, float B) { const float T = Clamp((X - A) / (B - A), 0, 1); return T * T * (3 - 2 * T); }

	// road tyre on dry asphalt (Pacejka's curve): best grip at 11 % wheel slip or 8 degrees, about 85 % of it once it slides
	constexpr float PeakSpin = .11f, PeakSide = .14f, CurveC = 1.39f;
	constexpr float WheelInertia = 1.2f, EngineInertia = .15f;  // kg m2

	/** How dark a tyre paints the road, 0..1, from the speeds (m/s) it rubs along and across itself and that of the car: a tyre that still grips, however hard, leaves nothing. */
	inline float Paints(float Long, float Wide, float Car) { const float V = std::max(Car, 7.f); return Ramp(std::hypot(Long / V / PeakSpin, Wide / V / PeakSide), 1.5f, 3.2f) * Ramp(std::hypot(Long, Wide), .8f, 3); }

	struct FWheel
	{
		float X = 0, Y = 0, R = .32f, Grip = 1, Share = 0;  // place seen from the centre of mass, radius, friction, part of the engine's torque
		bool bSteer = false;
		float Load = 0, Foot = 0, Hand = 0;                 // N; brake torques, Nm
		float Omega = 0, Angle = 0;
		float Fx = 0, Fy = 0, Vx = 0, Vy = 0;               // result: mean force along the body's axes, speed of the road under the wheel along the wheel's axes
	};

	/** Both forces of a tyre share one budget: a spinning or locked wheel has little left to hold the car sideways. Force for each unit of slip (1 = where the grip is best). */
	inline float Tyre(float Best, float Spin, float Side)
	{
		static const float B = std::tan(3.14159265f / (2 * CurveC));
		const float S = std::max(std::hypot(Spin, Side), 1e-3f); return Best * std::sin(CurveC * std::atan(B * S)) / S;
	}

	struct FCar
	{
		float Mass = 1300, Inertia = 2200, Lock = .9f, Base = 2.5f;
		FWheel W[4];                    // front left, front right, rear left, rear right
		float U = 0, V = 0, Turn = 0;   // speed forward and to the right, rate of turning: the caller sets them every frame
		float Steer = 0, Nose = 0, Swing = 0, Care = 0, Sideways = 0;  // angle of the front wheels; drift angle of the frame before and how fast it grows; 1 = drives straight on, traction control works; the drift angle of the last second or so

		bool bEasy = true;               // slides only when the hand brake has started them; false: the gas alone is enough
		float Loose = 0;                 // 1 = in such a slide, 0 = stability control works and the rear holds better than the front

		float Fore = 0, Aside = 0, Heavy = 1;  // smoothed acceleration, and weight as a share of the resting one
		/** Weight on every wheel: braking moves it to the front, gas to the back, a bend to the outside, a tenth of a second late as on springs. High = centre of mass over the road, Rise = upward acceleration in g. */
		void Weigh(float High, float Rise, float Dt)
		{
			const float K = std::min(1.f, Dt * 10), Len = W[0].X - W[2].X, Wide = W[1].Y + W[3].Y; float FX = 0, FY = 0; for (const FWheel& Q : W) { FX += Q.Fx; FY += Q.Fy; }
			Fore += (FX / Mass - Fore) * K; Aside += (FY / Mass - Aside) * K; Heavy += (Clamp(1 + Rise, 0, 2) - Heavy) * K;
			for (int I = 0; I < 4; ++I) W[I].Load = std::max(0.f, Mass / 2 * (9.81f * Heavy * (I < 2 ? -W[2].X : W[0].X) / Len + (I < 2 ? -1 : 1) * Fore * High / Len + (I & 1 ? -1 : 1) * Aside * High / Wide));
		}

		/** The driver's hands. Gripping: as much lock as the front tyres can use at this speed. Sliding: the wheels follow the road by themselves (caster) and the key leans them a few degrees off it. */
		void Hands(float Key, float Dt)
		{
			const float Fast = std::hypot(U, V), Front = W[0].X, Rear = W[2].X;
			const float Useful = std::min(CityLock + (Lock - CityLock) * Loose, std::atan(Base * W[0].Grip * 9.81f / std::max(Fast * Fast, 1.f)) * (.85f + .15f * Loose) + PeakSide * (.6f + .55f * Loose));
			const float Free = 1 - std::abs(Key); float Want = Key * Useful - Clamp(Turn * StraightOn, -.3f, .3f) * Clamp(U / 2, -1, 1) * Free;  // no key: hold it straight on, backwards too
		 const float Drift = U > 1 ? std::atan2(V, U) : 0, Rate = Clamp((Drift - Nose) / std::max(Dt, .001f), -4, 4); Swing += ((Drift > 0 ? Rate : -Rate) - Swing) * std::min(1.f, Dt * 15); Nose = Drift; Sideways = std::max(std::abs(Drift), Sideways * (1 - std::min(1.f, Dt * .8f)));
			Loose = !bEasy || (W[2].Hand > 0 && Fast > 4) ? 1 : std::abs(Drift) > .12f && Fast > 3 ? Loose : std::max(0.f, Loose - Dt * 1.2f);  // over .8 s straight on: the slide is over
			Care = std::max(Free * (1 - Ramp(std::abs(Drift), .15f, .35f)), 1 - Loose);
			if (U > 2)
			{
				const float Sliding = Ramp(std::abs(std::atan2(V + Turn * Rear, U)), .12f - .08f * Free, .26f - .14f * Free) * Ramp(Fast, 2, 5);
				const float Lean = Clamp((Drift + Key * HoldAngle) * .6f + Rate * HandCalm, -PeakSide * 1.3f, PeakSide * 1.3f);
				Want += (Clamp(std::atan2(V + Turn * Front, U) + Lean, -Lock, Lock) - Want) * Sliding;
			}
			const float Quick = HandSpeed * (.5f + .5f * Loose) * Dt; Steer += Clamp(Want - Steer, -Quick, Quick);
			for (FWheel& Q : W) Q.Angle = Q.bSteer ? Steer : 0;
		}
		static constexpr float CityLock = .55f, StraightOn = .35f, HoldAngle = .78f, HandSpeed = 5.f, HandCalm = .2f, Ease = .8f;  // 45 degrees asked for, about 41 come out; how fast the hands (or the caster) turn the wheels, rad/s
		/** How fast a pressed key counts, 1/s, from one side straight to the other: at once in town, calmer on the motorway, where a jerk would throw the car. */
		static float KeySpeed(float Speed) { return 9 - 6 * Ramp(Speed, 12, 33); }

		/** The driver's foot: eases off when the tail comes round further than the steering can catch. Call after Hands. */
		float Foot() const { return U > 2 ? 1 - Ease * Ramp(std::abs(Nose) + Swing * .15f - HoldAngle, .06f, .32f) : 1; }

		/** One frame in steps of 2 ms: wheels, engine side and the car's own movement together, so it behaves the same at 30 and at 144 frames a second. Torque at the wheels in all, Gear = engine turns per wheel turn (0: clutch pressed), Red = engine's top speed, rad/s. */
		void Roll(float Dt, float Torque, float Gear, float Red)
		{
			static const float Still = 9.81f; const int N = int(Clamp(std::ceil(Dt / .002f), 1, 60)); const float H = Dt / N, Usual = Mass * Still / 4;
			float UU = U, VV = V, RR = Turn; for (FWheel& Q : W) Q.Fx = Q.Fy = 0;
			const float Firm = 1 + (std::max(1.f, W[0].Grip * 1.1f / std::max(W[2].Grip, .1f)) - 1) * (1 - Loose);
			for (int I = 0; I < N; ++I)
			{
				float AX = 0, AY = 0, AR = 0, Mean = 0, Long = 0, Wide = 0; for (const FWheel& Q : W) if (Q.Share > 0) { const float Go = std::max(std::abs(Q.Vx), 3.f), Spin = (Q.Omega * Q.R - Q.Vx) / Go; Mean += Q.Share * Q.Omega; Long += bEasy ? Q.Share * Spin : 0; if (!bEasy) Long = std::max(Long, std::abs(Spin)); Wide = std::max(Wide, std::abs(Q.Vy) / Go * PeakSpin / PeakSide * Ramp(std::abs(Q.Vx), 3, 7)); }  // easy: the mean, because in a tight bend a locked axle always slips on one side
				const float Slip = std::hypot(Long, Wide * (1 - Loose));
				const float Push = std::abs(Mean * Gear) > Red ? 0 : Torque * (1 - .95f * Care * Ramp(Slip, .06f - .02f * (1 - Loose), .24f - .09f * (1 - Loose)));
				for (FWheel& Q : W)
				{
					const float C = std::cos(Q.Angle), S = std::sin(Q.Angle), PX = UU - RR * Q.Y, PY = VV + RR * Q.X; Q.Vx = PX * C + PY * S; Q.Vy = PY * C - PX * S;
					const float J = WheelInertia + EngineInertia * Gear * Gear * Q.Share, Slow = std::max(std::abs(Q.Vx), 1.5f);
					float FX = 0, FY = 0, Best = 0, K = 0, Foot = Q.Foot;
					if (Q.Load > 1)
					{
						Best = Q.Grip * (Q.X < 0 ? Firm : 1) * Q.Load * Clamp(1 - .12f * (Q.Load / Usual - 1), .7f, 1.1f);  // twice the weight is less than twice the grip
						const float Spin = (Q.Omega * Q.R - Q.Vx) / Slow, Side = Q.Vy / Slow / PeakSide, Stiff = Tyre(Best, Spin / PeakSpin, Side);
						K = Stiff / (PeakSpin * Slow); FY = -Stiff * Side;
						if (Spin * Q.Vx < -.1f * std::abs(Q.Vx)) Foot *= Clamp(1 - (std::abs(Spin) - .1f) * 7, .1f, 1);  // ABS, foot brake only
					}
					// the wheel's new speed solved together with the force it makes: the tyre is far too stiff to take one after the other
					const float A = 1 / (1 + H * Q.R * Q.R * K / J), Stop = (Foot + Q.Hand) / J * H * A; float O = (Q.Omega + H / J * (Push * Q.Share + Q.R * K * Q.Vx)) * A;
					Q.Omega = O = std::abs(O) <= Stop ? 0 : O - (O > 0 ? Stop : -Stop);
					FX = Clamp(K * (O * Q.R - Q.Vx), -Best, Best) - .012f * Q.Load * std::tanh(Q.Vx * 2);
					const float BX = FX * C - FY * S, BY = FX * S + FY * C; Q.Fx += BX / N; Q.Fy += BY / N; AX += BX; AY += BY; AR += Q.X * BY - Q.Y * BX;
				}
				for (int A = 0; A < 4; A += 2) if (W[A].Share > 0) { const float D = (W[A].Omega - W[A + 1].Omega) * .5f * std::min(1.f, H * (A ? 15 + 65 * Loose : 8.f)); W[A].Omega -= D; W[A + 1].Omega += D; }  // rear axle nearly locked, front one nearly open
				UU += AX / Mass * H; VV += AY / Mass * H; RR += AR / Inertia * H;
			}
		}

		/** What an engine without gas brakes, at the wheels in all. */
		static float EngineBrake(float Omega, float Gear, float Gas) { return (15 + .08f * Omega) * std::abs(Gear) * (1 - Gas); }

		/** Automatic gearbox that goes by the speed of the car, not of its spinning wheels: 1 up, -1 down, 0 stay. In a slide it stays in the gear that can still spin the tyres, close to the red line. Up = ratio of the next gear, Most = best torque of the engine behind all losses. */
		int Shift(float Gear, float Up, float Most, float Red, float Gas, bool bHand) const
		{
			float Mean = 0, Hold = 0; for (const FWheel& Q : W) if (Q.Share > 0) { Mean += Q.Omega * Q.Share; Hold += Q.Grip * Q.R * Mass * 9.81f * .6f * std::abs(W[Q.X > 0 ? 2 : 0].X) / (W[0].X - W[2].X); }  // with the resting weight and a bit for the gas: the weight of the moment would make it change its mind
			const float Car = std::hypot(U, V) / W[2].R * std::abs(Gear) / Red, Wheels = std::abs(Mean * Gear) / Red; const bool bSlide = Sideways > .2f && Gas > .2f;
			return bHand ? 0 : Wheels > .92f && Gas > .2f && Car > (bSlide && Most * std::abs(Up) < Hold * 1.05f ? .88f : .68f) ? 1 : Car < (bSlide && Most * std::abs(Gear) < Hold * 1.05f ? .46f : Gas > .8f ? .33f : .26f) ? -1 : 0;
		}
	};
}
