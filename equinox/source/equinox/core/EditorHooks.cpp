#include "eqnpch.h"
#include "equinox/core/EditorHooks.h"

namespace Equinox::EditorHooks
{
    static IEditorHooks* s_Hooks = nullptr;

    void Register(IEditorHooks* hooks) { s_Hooks = hooks; }

    IEditorHooks* Get() { return s_Hooks; }
}
