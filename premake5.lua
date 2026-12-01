include "dependencies.lua"

workspace "Equinox"
   architecture "x86_64"
   startproject "EquinoxApp"

   buildoptions { "/utf-8" }

   filter "action:vs*"
      editandcontinue "Off"
   filter {}

   configurations
   {
      "Debug",
      "Release",
      "Dist"
   }

   multiprocessorcompile "On"

outputdir = "%{cfg.system}-%{cfg.architecture}/%{cfg.buildcfg}"

group "Equinox"
   include "equinox"
group ""

group "Equinox/Extern"
   include "equinox/extern/premake5-assimp"
   include "equinox/extern/premake5-glad"
   include "equinox/extern/premake5-glfw"
   include "equinox/extern/premake5-glm"
   include "equinox/extern/premake5-imgui"
   include "equinox/extern/premake5-imguizmo"
   include "equinox/extern/premake5-tracy"
   include "equinox/extern/premake5-spirv-cross"
group ""

group "EquinoxEditor"
   include "equinoxEditor"
   include "equinoxApp"
group ""

group "Tools"
   include "extern/premake"
group ""
