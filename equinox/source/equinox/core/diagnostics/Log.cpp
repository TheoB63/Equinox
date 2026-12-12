#include "eqnpch.h"
#include "equinox/core/diagnostics/Log.h"

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>

namespace Equinox
{
    std::shared_ptr<spdlog::logger> Log::s_Logger;
    std::shared_ptr<spdlog::logger> Log::s_DefaultLogger;

    void Log::Init()
    {
        std::vector<spdlog::sink_ptr> sinks;
        sinks.emplace_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
        sinks.emplace_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>("Equinox.log", true));

        s_Logger = std::make_shared<spdlog::logger>("EQUINOX", begin(sinks), end(sinks));
        spdlog::register_logger(s_Logger);
        s_Logger->set_pattern("%^[%T] %n: %v%$");  // Timestamp, logger name, message
        s_Logger->set_level(spdlog::level::trace);
        s_Logger->flush_on(spdlog::level::trace);

        s_DefaultLogger = s_Logger;
    }

    void Log::SetLogger(const std::shared_ptr<spdlog::logger>& logger)
    {
        // A null argument restores the engine logger instead of leaving a pointer
        // the next EQN_CORE_* macro would dereference.
        s_Logger = logger ? logger : s_DefaultLogger;
    }

    void Log::ResetLogger()
    {
        if (s_DefaultLogger)
            s_Logger = s_DefaultLogger;
    }
}
