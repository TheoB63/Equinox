project "Tracy"
   kind "StaticLib"
   language "C++"
   cppdialect "C++20"
   architecture "x86_64"
   
   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")
   
   files { "source/tracy/public/TracyClient.cpp" }
   includedirs { "source/tracy/public" }
   
   filter "configurations:Debug"
      defines { "TRACY_ENABLE", "TRACY_FIBERS" }
      runtime "Debug"
      symbols "on"

   filter "configurations:Release"
      defines { "TRACY_ENABLE", "TRACY_FIBERS" }
      runtime "Release"
      optimize "on"

   filter "configurations:Dist"
      runtime "Release"
      optimize "on"
      -- Dist remains an empty client unless the workspace opts into Tracy via --include-tracy.
   filter {}
   