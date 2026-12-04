#include "eqnpch.h"
#include "equinox/platform/Input.h"
#include "equinox/core/EditorHooks.h"
#include "equinox/events/EventBus.h"

namespace Equinox
{
	void Input::Init()
	{
		s_State->KeyData.fill(false);
		s_State->MouseData.fill(false);
		s_State->MousePos = { 0.0f, 0.0f };

		EventBus::Subscribe<KeyPressedEvent>(BusType::MainThread, [](Event& e)
		{
			OnKeyPressed(static_cast<KeyPressedEvent&>(e));
		});

		EventBus::Subscribe<KeyReleasedEvent>(BusType::MainThread, [](Event& e)
		{
			OnKeyReleased(static_cast<KeyReleasedEvent&>(e));
		});

		EventBus::Subscribe<MouseButtonPressedEvent>(BusType::MainThread, [](Event& e)
		{
			OnMouseButtonPressed(static_cast<MouseButtonPressedEvent&>(e));
		});

		EventBus::Subscribe<MouseButtonReleasedEvent>(BusType::MainThread, [](Event& e)
		{
			OnMouseButtonReleased(static_cast<MouseButtonReleasedEvent&>(e));
		});

		EventBus::Subscribe<MouseMovedEvent>(BusType::MainThread, [](Event& e)
		{
			OnMouseMoved(static_cast<MouseMovedEvent&>(e));
		});

		EQN_CORE_INFO("Input System Initialized");
	}

	bool Input::IsKeyPressed(int keycode)
	{
		auto* h = EditorHooks::Get();
		if (h && h->WantCaptureKeyboard()) return false;
		if (keycode >= 0 && keycode < 512)
			return s_State->KeyData[keycode];
		return false;
	}

	bool Input::IsMouseButtonPressed(int button)
	{
		auto* h = EditorHooks::Get();
		if (h && h->WantCaptureMouse()) return false;
		if (button >= 0 && button < 8)
			return s_State->MouseData[button];
		return false;
	}

	Vec2 Input::GetMousePosition()
	{
		return s_State->MousePos;
	}

	float Input::GetMouseX() { return s_State->MousePos.x; }
	float Input::GetMouseY() { return s_State->MousePos.y; }

	bool Input::OnKeyPressed(KeyPressedEvent& e)
	{
		if (e.GetKeyCode() < 512) s_State->KeyData[e.GetKeyCode()] = true;
		return false;
	}
	bool Input::OnKeyReleased(KeyReleasedEvent& e)
	{
		if (e.GetKeyCode() < 512) s_State->KeyData[e.GetKeyCode()] = false;
		return false;
	}
	bool Input::OnMouseButtonPressed(MouseButtonPressedEvent& e)
	{
		if (e.GetButton() < 8) s_State->MouseData[e.GetButton()] = true;
		return false;
	}
	bool Input::OnMouseButtonReleased(MouseButtonReleasedEvent& e)
	{
		if (e.GetButton() < 8) s_State->MouseData[e.GetButton()] = false;
		return false;
	}
	bool Input::OnMouseMoved(MouseMovedEvent& e)
	{
		s_State->MousePos = { e.GetX(), e.GetY() };
		return false;
	}
}
