#include "eqnepch.h"
#include "equinoxEditor/PlayModeController.h"
#include "equinoxEditor/Editor.h"
#include "equinoxEditor/CommandHistory.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/SceneSerializer.h"
#include "equinox/scene/systems/SystemRegistry.h"
#include "equinox/scene/systems/ScriptSystem.h"
#include "equinox/scripting/ScriptEngine.h"

namespace Equinox
{
	void PlayModeController::EnterPlay()
	{
		if (s_State != PlayState::Editing) return;

		if (ScriptEngine::IsCompiling())
		{
			EQN_CORE_WARN("PlayModeController::EnterPlay — wait for C++ script compilation to finish");
			return;
		}

		if (ScriptEngine::HasCompileErrors())
		{
			EQN_CORE_ERROR("All C++ script compiler errors must be fixed before entering Play Mode!");
			return;
		}

		auto scene = Editor::GetActiveScene();
		if (!scene)
		{
			EQN_CORE_WARN("PlayModeController::EnterPlay — no active scene");
			return;
		}

		s_Snapshot = SceneSerializer::SaveToString(*scene);
		s_SavedDirtyFlag = Editor::IsDirty();
		CommandHistory::Clear();
		CommandHistory::SetBlocked(true);

		s_State = PlayState::Playing;
		s_StepRequested = false;
		EQN_CORE_INFO("Play: enter");
	}

	void PlayModeController::Pause()
	{
		if (s_State != PlayState::Playing) return;
		s_State = PlayState::Paused;
		EQN_CORE_INFO("Play: pause");
	}

	void PlayModeController::Resume()
	{
		if (s_State != PlayState::Paused) return;
		s_State = PlayState::Playing;
		EQN_CORE_INFO("Play: resume");
	}

	void PlayModeController::Stop()
	{
		if (s_State == PlayState::Editing) return;

		auto scene = Editor::GetActiveScene();
		if (scene)
		{
			if (auto* ss = SystemRegistry::GetSystem<ScriptSystem>())
				ss->OnSceneStop(scene.get());
		}

		if (scene && !s_Snapshot.empty())
		{
			if (!SceneSerializer::LoadFromString(*scene, s_Snapshot, /*preserveAssets=*/true))
			{
				EQN_CORE_ERROR("PlayModeController::Stop — failed to restore scene snapshot");
			}
		}
		s_Snapshot.clear();

		CommandHistory::SetBlocked(false);
		Editor::ResetDirtyState(s_SavedDirtyFlag);
		CommandHistory::Clear();

		s_State = PlayState::Editing;
		s_StepRequested = false;
		EQN_CORE_INFO("Play: stop (scene restored)");
	}

	void PlayModeController::RequestStep()
	{
		if (s_State != PlayState::Paused) return;
		s_StepRequested = true;
	}

	bool PlayModeController::ConsumeStepRequest()
	{
		const bool r = s_StepRequested;
		s_StepRequested = false;
		return r;
	}
}
