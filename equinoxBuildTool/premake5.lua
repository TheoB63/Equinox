project "EquinoxBuildTool"
   kind "ConsoleApp"
   language "C++"
   cppdialect "C++20"

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

   buildoptions { "/utf-8" }
   files { "source/**.h", "source/**.cpp" }

   defines { "GLFW_INCLUDE_NONE", "FMT_HEADER_ONLY=1" }

   includedirs
   {
      "%{wks.location}/equinox/source",
      "%{wks.location}/equinox/extern/source",
      "%{wks.location}/equinox/extern/config-headers",
      IncludeDir["assimp"], IncludeDir["glad"], IncludeDir["glfw"],
      IncludeDir["glm"], IncludeDir["imgui"], IncludeDir["imguizmo"],
      IncludeDir["spdlog"], IncludeDir["vulkan"], IncludeDir["tracy"],
      IncludeDir["spirv_cross"]
   }

   libdirs { LibraryDir["vulkan"] }
   links
   {
      "Equinox",
      "assimp", "glad", "glfw", "glm", "imgui", "ImGuizmo", "Tracy", "spirv-cross",
      "vulkan-1", "shaderc_shared", "ws2_32", "dbghelp"
   }

   filter "configurations:Debug"
      defines { "DEBUG", "TRACY_ENABLE", "TRACY_FIBERS" }
      runtime "Debug"
      symbols "on"
   filter "configurations:Release"
      defines { "RELEASE", "TRACY_ENABLE", "TRACY_FIBERS" }
      runtime "Release"
      optimize "on"
   filter "configurations:Dist"
      defines { "DIST" }
      runtime "Release"
      optimize "on"
   filter {}
