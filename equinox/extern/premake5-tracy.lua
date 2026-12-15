project "Tracy"
   kind "SharedLib"
   language "C++"
   cppdialect "C++20"
   architecture "x86_64"
   
   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")
   
   files { "source/tracy/public/TracyClient.cpp" }
   includedirs { "source/tracy/public" }
   
   filter "configurations:Debug"
      defines { "TRACY_ENABLE", "TRACY_FIBERS", "TRACY_ON_DEMAND", "TRACY_EXPORTS" }
      runtime "Debug"
      symbols "on"

   filter "configurations:Release"
      defines { "TRACY_ENABLE", "TRACY_FIBERS", "TRACY_ON_DEMAND", "TRACY_EXPORTS" }
      runtime "Release"
      optimize "on"

   filter "configurations:Dist"
      kind "StaticLib"
      runtime "Release"
      optimize "on"
      -- Tracy is disabled in Dist, effectively compiling an empty lib
   filter {}
   