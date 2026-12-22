#include "eqnepch.h"
#include "equinoxEditor/PlayModeController.h"
#include "equinoxEditor/Editor.h"
#include "equinoxEditor/CommandHistory.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/SceneSerializer.h"
#include "equinox/scene/systems/SystemRegistry.h"
#include "equinox/scene/systems/ScriptSystem.h"
#include "equinox/resources/FileSystem.h"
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
		s_SavedScenePath = Editor::GetScenePath();
		CommandHistory::Clear();
		CommandHistory::SetBlocked(true);

		// Open the script play session BEFORE flipping the state: scripts must see a
		// live session on the very first game stage that follows, and they must not
		// run while the editor is still in Edit mode (see ScriptSystem::BeginPlay).
		if (auto* ss = SystemRegistry::GetSystem<ScriptSystem>())
			ss->BeginPlay(scene.get());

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
			// Close the session first: EndPlay stops the update jobs and fires
			// OnDestroy, which has to happen while the played scene is still alive —
			// the snapshot restore just below replaces it wholesale.
			if (auto* ss = SystemRegistry::GetSystem<ScriptSystem>())
				ss->EndPlay(scene.get());
		}

		if (scene && !s_Snapshot.empty())
		{
			if (!SceneSerializer::LoadFromString(*scene, s_Snapshot, /*preserveAssets=*/true))
			{
				EQN_CORE_ERROR("PlayModeController::Stop — failed to restore scene snapshot");
			}
		}
		s_Snapshot.clear();
		Editor::RestoreScenePath(s_SavedScenePath);
		s_SavedScenePath.clear();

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

	void PlayModeController::RequestSceneLoad(const std::filesystem::path& path)
	{
		if (path.empty()) return;
		std::lock_guard<std::mutex> lock(s_SceneRequestMutex);
		s_PendingScenePath = path;
	}

	void PlayModeController::ProcessPendingSceneLoad()
	{
		if (s_State != PlayState::Playing) return;

		std::filesystem::path path;
		{
			std::lock_guard<std::mutex> lock(s_SceneRequestMutex);
			path.swap(s_PendingScenePath);
		}
		if (path.empty()) return;
		if (path.is_relative()) path = FileSystem::ProjectPath(path);
		if (!std::filesystem::exists(path))
		{
			EQN_CORE_ERROR("Play: requested scene '{}' does not exist", path.string());
			return;
		}

		auto scene = Editor::GetActiveScene();
		if (!scene) return;
		auto* scripts = SystemRegistry::GetSystem<ScriptSystem>();
		if (scripts) scripts->EndPlay(scene.get());
		Editor::OpenScene(path);
		if (scripts) scripts->BeginPlay(scene.get());
		EQN_CORE_INFO("Play: switched scene to '{}'", path.filename().string());
	}

	bool PlayModeController::ConsumeStepRequest()
	{
		const bool r = s_StepRequested;
		s_StepRequested = false;
		return r;
	}
}
