#pragma once

#include "equinox/core/types/EquinoxTypes.h"

#include <chrono>

namespace Equinox
{
	struct TimeState
	{
		using Clock = std::chrono::steady_clock;
		using TimePoint = std::chrono::time_point<Clock>;

		bool Initialized = false;
		TimePoint StartTime{};
		TimePoint LastFrameTime{};
		f32 TimeScale = 1.0f;
		f32 DeltaTime = 0.0f;
		f32 UnscaledDeltaTime = 0.0f;
		u32 FrameCount = 0;
	};

	class Time
	{
		using Clock = std::chrono::steady_clock;
		using TimePoint = std::chrono::time_point<Clock>;

	public:
		using State = TimeState;

		static State* GetState() { return s_State; }
		static void BindState(State* externalState) { s_State = externalState ? externalState : &s_LocalState; }

		static void Update()
		{
			const auto now = Clock::now();

			if (!s_State->Initialized)
			{
				s_State->StartTime = now;
				s_State->LastFrameTime = now;
				s_State->Initialized = true;
				return;
			}

			const auto deltaDuration = now - s_State->LastFrameTime;
			s_State->UnscaledDeltaTime = std::chrono::duration<f32>(deltaDuration).count();
			s_State->DeltaTime = s_State->UnscaledDeltaTime * s_State->TimeScale;

			s_State->LastFrameTime = now;
			Tick();
		}

		// Time since engine start in seconds
		static f32 GetTime()
		{
			const auto duration = Clock::now() - s_State->StartTime;
			return std::chrono::duration<f32>(duration).count();
		}

		// Time since engine start in milliseconds
		static f32 GetTimeMS()
		{
			const auto duration = Clock::now() - s_State->StartTime;
			return std::chrono::duration<f32, std::milli>(duration).count();
		}

		// Scaled delta time (affected by time scale)
		static f32 DeltaTime() { return s_State->DeltaTime; }

		// Raw delta time (unaffected by time scale)
		static f32 UnscaledDeltaTime() { return s_State->UnscaledDeltaTime; }

		// Time scale (1.0 = normal, 0.5 = half speed, 2.0 = double speed)
		static f32 GetTimeScale() { return s_State->TimeScale; }
		static void SetTimeScale(f32 scale) { s_State->TimeScale = scale; }

		static u32 GetFrameCount() { return s_State->FrameCount; }
		static void Tick() { s_State->FrameCount++; }

	private:
		inline static State s_LocalState{};
		inline static State* s_State = &s_LocalState;
	};
}
