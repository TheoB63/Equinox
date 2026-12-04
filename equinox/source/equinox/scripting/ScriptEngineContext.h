#pragma once

#include "equinox/core/diagnostics/Log.h"
#include "equinox/core/time/Time.h"
#include "equinox/core/EditorHooks.h"
#include "equinox/platform/Input.h"
#include "equinox/scripting/ScriptReflection.h"

namespace Equinox
{
    // Shared engine state injected across the EXE <-> ProjectScripts.dll boundary.
    // Because Equinox is compiled as a StaticLib, the DLL receives its own copy of
    // static globals unless bound to the host executable's live state upon LoadLibrary.
    struct ScriptEngineContext
    {
        ScriptRegistry* Registry = nullptr;
        std::shared_ptr<spdlog::logger>* Logger = nullptr;
        Time::State* TimeState = nullptr;
        Input::State* InputState = nullptr;
        IEditorHooks* EditorHooks = nullptr;
    };
}
