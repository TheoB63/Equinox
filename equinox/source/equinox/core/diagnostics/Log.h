#pragma once

// spdlog active level
#if defined(_DEBUG) || defined(DEBUG)
#define SPDLOG_ACTIVE_LEVEL SPDLOG_LEVEL_TRACE
#else
#define SPDLOG_ACTIVE_LEVEL SPDLOG_LEVEL_INFO
#endif

// Disable NTTP (for pre-C++20)
//#define FMT_USE_NONTYPE_TEMPLATE_ARGS 0
//#define FMT_HEADER_ONLY 1

// Ignore warnings
#pragma warning(push, 0)
#include <spdlog/spdlog.h>
#include <spdlog/fmt/fmt.h>
#include <spdlog/fmt/ostr.h>
#pragma warning(pop)

#include <memory>
#include <cassert>

namespace Equinox
{
	class Log
	{
	public:
		static void Init();
		inline static std::shared_ptr<spdlog::logger>& GetLogger() { return s_Logger; }
		inline static void SetLogger(const std::shared_ptr<spdlog::logger>& logger) { s_Logger = logger; }
		inline static void ResetLogger() { s_Logger.reset(); }

	private:
		static std::shared_ptr<spdlog::logger> s_Logger;
	};
}

// Core logging macros (nullptr-safe across DLL boundaries before context binding)
#define FMT(...) fmt::format(__VA_ARGS__)

#define EQN_CORE_TRACE(...)    do { if (::Equinox::Log::GetLogger()) ::Equinox::Log::GetLogger()->trace(FMT(__VA_ARGS__)); } while(0)
#define EQN_CORE_INFO(...)     do { if (::Equinox::Log::GetLogger()) ::Equinox::Log::GetLogger()->info(FMT(__VA_ARGS__)); } while(0)
#define EQN_CORE_WARN(...)     do { if (::Equinox::Log::GetLogger()) ::Equinox::Log::GetLogger()->warn(FMT(__VA_ARGS__)); } while(0)
#define EQN_CORE_ERROR(...)    do { if (::Equinox::Log::GetLogger()) ::Equinox::Log::GetLogger()->error(FMT(__VA_ARGS__)); } while(0)
#define EQN_CORE_CRITICAL(...) do { if (::Equinox::Log::GetLogger()) ::Equinox::Log::GetLogger()->critical(FMT(__VA_ARGS__)); } while(0)


// Assert
#define EQN_CORE_ASSERT(condition, ...)                              \
	do {                                                            \
		if (!(condition)) {                                         \
			EQN_CORE_CRITICAL("Assertion Failed: {0}", __VA_ARGS__); \
			assert(false && #condition);                            \
		}                                                           \
	} while(0)
