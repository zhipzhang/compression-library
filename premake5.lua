workspace "compression_reader"
architecture "x86_64"
configurations { "Debug", "Release" }
platforms { "macosx64" }

location "build"
objdir "build/obj"
targetdir "bin/%{cfg.buildcfg}"

filter "configurations:Debug"
  defines { "DEBUG" }
  symbols "On"
  optimize "Off"

filter "configurations:Release"
  defines { "NDEBUG" }
  optimize "Speed"

filter {}

local function library_files()
  return {
    "src/**.cpp",
    "include/**.hpp",
  }
end

project "compression_reader"
  kind "SharedLib"
  language "C++"
  cppdialect "C++17"
  files(library_files())
  includedirs { "include" }
  filter "system:macosx"
    links { "c++" }
  filter {}

project "compression_reader_static"
  kind "StaticLib"
  language "C++"
  cppdialect "C++17"
  files(library_files())
  includedirs { "include" }
  filter "system:macosx"
    links { "c++" }
  filter {}

project "tests"
  kind "ConsoleApp"
  language "C++"
  cppdialect "C++17"
  files { "tests/**.cpp" }
  includedirs { "include", "tests/vendor" }
  links { "compression_reader_static" }
  filter "system:macosx"
    links { "c++" }
  filter {}
