#pragma once

// Convenience umbrella header for gameplay scripts. Including this file gives access
// to the scripting base class, reflection attributes, the owner entity, the engine
// clock, the input state, the transform component and the system registry. Individual
// headers remain available when a script only needs a narrower subset.
#include "equinox/scripting/Script.h"
#include "equinox/scripting/ScriptReflection.h"

#include "equinox/core/time/Time.h"
#include "equinox/platform/Input.h"
#include "equinox/scene/Entity.h"
#include "equinox/scene/Scene.h"
#include "equinox/scene/components/Transform.h"
#include "equinox/scene/systems/SystemRegistry.h"
