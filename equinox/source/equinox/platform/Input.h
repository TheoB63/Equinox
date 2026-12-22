#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/core/types/EquinoxMath.h"
#include "equinox/events/KeyEvent.h"
#include "equinox/events/MouseEvent.h"

#include <array>

namespace Equinox
{
	// Key identifiers used by Input::IsKeyPressed. The values match GLFW keycodes,
	// which is what the platform layer stores in InputState::KeyData. The enum is a
	// convenience for scripts and gameplay code; the raw int overload remains
	// available for call sites that already work with GLFW keycodes.
	enum class Key : u32
	{
		A = 65,
		B = 66,
		C = 67,
		D = 68,
		E = 69,
		F = 70,
		G = 71,
		H = 72,
		I = 73,
		J = 74,
		K = 75,
		L = 76,
		M = 77,
		N = 78,
		O = 79,
		P = 80,
		Q = 81,
		R = 82,
		S = 83,
		T = 84,
		U = 85,
		V = 86,
		W = 87,
		X = 88,
		Y = 89,
		Z = 90,

		Space = 32,
		Escape = 256,
		Enter = 257,
		Tab = 258,
		Backspace = 259,
		Insert = 260,
		Delete = 261,
		Left = 263,
		Right = 262,
		Up = 265,
		Down = 264,

		LeftMouse = 0,
		RightMouse = 1,
		MiddleMouse = 2
	};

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
		static bool IsKeyPressed(Key key) { return IsKeyPressed(static_cast<int>(key)); }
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
