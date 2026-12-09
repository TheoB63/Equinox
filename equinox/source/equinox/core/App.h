#pragma once

#include "equinox/core/types/EquinoxTypes.h"
#include "equinox/platform/Window.h"
#include "equinox/events/EventBus.h"
#include "equinox/events/AppEvent.h"
#include "equinox/events/FileDropEvent.h"
#include "equinox/scene/Scene.h"
#include "equinox/core/FrameData.h"

#include <vector>
#include <memory>
#include <string>

namespace Equinox
{
	struct ProjectFile;

	class App
	{
	public:
		App(int argc, char** argv);
		virtual ~App();

		void Run();
		void Close();

		WindowSpec ParseCommandLineArgs(int argc, char** argv);
		Window& GetWindow() { return *m_Window; }

	protected:
		virtual void OnInit() {}
		virtual void OnUpdate() {}
		virtual void OnUIRender() {}
		virtual void OnShutdown() {}

	private:
		void SetAppTitle(WindowSpec& ws);

		void OnWindowResize(WindowResizeEvent& e);
		void OnWindowClose(WindowCloseEvent& e);
		void OnFileDrop(FileDropEvent& e);

		/// Load or switch to a project. Handles FileSystem, AssetDatabase, import, editor refresh.
		void LoadProject(const std::filesystem::path& eqnprojPath);
		void LoadProject(const ProjectFile& project);

		std::shared_ptr<Window> m_Window;
		std::shared_ptr<Scene> m_Scene;

		// Frame Pipelining
		FrameData m_FrameData;

		bool m_Running = true;
		bool m_ProjectLoaded = false;
		bool m_RuntimeLaunch = false;
		std::filesystem::path m_StartupScenePath;
		std::filesystem::path m_PackageDataRoot;
		std::string m_GameName;
		bool m_RuntimeShowFPS = false;
	};

	App* CreateApp(int argc, char** argv);
}
