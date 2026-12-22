project "EquinoxApp"
   kind "ConsoleApp"
   language "C++"
   cppdialect "C++20"
   
   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
	objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

   buildoptions { "/utf-8" }

   defines
   {
      "GLFW_INCLUDE_NONE",
      "FMT_HEADER_ONLY=1"
   }

   files
   {
      "source/**.h",
      "source/**.cpp"
   }

   filter "system:windows"
      links { "delayimp" }
      linkoptions { "/DELAYLOAD:vulkan-1.dll" }
      files
      {
         "resource.h",
         "EquinoxApp.rc",
         "icons/Equinox.ico"
      }
   filter {}


   includedirs
   {
      "source",
      "%{wks.location}/equinox/source",
      "%{wks.location}/equinoxEditor/source",
      "%{wks.location}/equinox/extern/source",
      "%{wks.location}/equinox/extern/config-headers",
      IncludeDir["assimp"],
      IncludeDir["glad"],
      IncludeDir["glfw"],
      IncludeDir["glm"],
      IncludeDir["imgui"],
      IncludeDir["spdlog"],
      IncludeDir["tracy"],
      IncludeDir["vulkan"]
   }

   libdirs
   {
      LibraryDir["vulkan"]
   }

   postbuildcommands
   {
      "{COPYFILE} %[" .. LibraryDir["vulkan"] .. "/shaderc_shared.dll] %[%{cfg.targetdir}]",
      'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/scripts/build/copy_vulkan_loader.ps1" -Destination "%{cfg.targetdir}"',
      'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/scripts/build/copy_engine_assets.ps1" -Source "%{wks.location}/equinox/assets" -Destination "%{cfg.targetdir}/equinox/assets"',
      "{COPYFILE} %[%{wks.location}/scripts/build/Equinox-diagnostic.bat] %[%{cfg.targetdir}]"
   }

   links
   {
      "Equinox",
      "EquinoxEditor",
      "vulkan-1",
      "shaderc_shared"
   }

   filter "configurations:Debug or Release"
      links { "Tracy" }
      postbuildcommands
      {
         "{COPYFILE} %[%{wks.location}/bin/" .. outputdir .. "/Tracy/Tracy.dll] %[%{cfg.targetdir}]"
      }
   filter {}

   filter "configurations:Debug"
      defines { "EQN_BUILD_DEBUG", "TRACY_ENABLE", "TRACY_FIBERS", "TRACY_ON_DEMAND", "TRACY_IMPORTS" }
      runtime "Debug"
      symbols "on"

   filter "configurations:Release"
      defines { "EQN_BUILD_RELEASE", "TRACY_ENABLE", "TRACY_FIBERS", "TRACY_ON_DEMAND", "TRACY_IMPORTS" }
      runtime "Release"
      optimize "on"

   filter "configurations:Dist"
      defines { "EQN_BUILD_DIST" }
      runtime "Release"
      optimize "on"
