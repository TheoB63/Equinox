#include "eqnpch.h"
#include "equinox/core/diagnostics/Log.h"

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <KnownFolders.h>
#include <shlobj.h>
#endif

namespace Equinox
{
	std::shared_ptr<spdlog::logger> Log::s_Logger;

	void Log::Init()
	{
		std::vector<spdlog::sink_ptr> sinks;
		sinks.emplace_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());

		// Never write diagnostics into the game's install directory. This avoids
		// polluting the shipped package and works when installed under Program Files.
		std::filesystem::path logPath;
#ifdef _WIN32
		PWSTR localAppData = nullptr;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData)
		{
			wchar_t executablePath[32768]{};
			constexpr DWORD pathCapacity = static_cast<DWORD>(sizeof(executablePath) / sizeof(executablePath[0]));
			const DWORD length = GetModuleFileNameW(nullptr, executablePath, pathCapacity);
			const std::wstring appName = (length > 0 && length < pathCapacity)
				? std::filesystem::path(executablePath).stem().wstring() : L"Equinox";
			logPath = std::filesystem::path(localAppData) / appName / L"Logs" / L"Player.log";
			CoTaskMemFree(localAppData);
		}
#endif
		if (logPath.empty())
			logPath = std::filesystem::temp_directory_path() / "Equinox" / "Logs" / "Player.log";
		std::error_code logError;
		std::filesystem::create_directories(logPath.parent_path(), logError);
		if (!logError)
			sinks.emplace_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true));

		s_Logger = std::make_shared<spdlog::logger>("EQUINOX", begin(sinks), end(sinks));
		spdlog::register_logger(s_Logger);
		s_Logger->set_pattern("%^[%T] %n: %v%$");  // Timestamp, logger name, message
		s_Logger->set_level(spdlog::level::trace);
		s_Logger->flush_on(spdlog::level::trace);
	}
}
