#pragma once

#include "equinox/core/types/EquinoxMath.h"
#include "equinox/events/KeyEvent.h"
#include "equinox/events/MouseEvent.h"

#include <array>

namespace Equinox
{
	struct InputState
	{
		std::array<bool, 512> KeyData = { false };
		std::array<bool, 8> MouseData = { false };
		Vec2 MousePos = { 0.0f, 0.0f };
	};

	class Input
	{
	public:
		using State = InputState;

		static void Init();

		static State* GetState() { return s_State; }
		static void BindState(State* externalState) { s_State = externalState ? externalState : &s_LocalState; }

		static bool IsKeyPressed(int keycode);
		static bool IsMouseButtonPressed(int button);

		static Vec2 GetMousePosition();
		static float GetMouseX();
		static float GetMouseY();

	private:
		static bool OnKeyPressed(KeyPressedEvent& e);
		static bool OnKeyReleased(KeyReleasedEvent& e);
		static bool OnMouseButtonPressed(MouseButtonPressedEvent& e);
		static bool OnMouseButtonReleased(MouseButtonReleasedEvent& e);
		static bool OnMouseMoved(MouseMovedEvent& e);

		static inline State s_LocalState{};
		static inline State* s_State = &s_LocalState;
	};
}
