workspace "compression_handler"
configurations { "Debug", "Release" }
platforms { "macosx64" }

filter "system:macosx"
  architecture "ARM64"
filter {}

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

local zstd_root = os.getenv("ZSTD_ROOT")
local zlib_root = os.getenv("ZLIB_ROOT")

local function brew_prefix(formula)
  local pipe = io.popen("brew --prefix " .. formula .. " 2>/dev/null")
  if pipe == nil then
    return nil
  end
  local prefix = pipe:read("*l")
  pipe:close()
  if prefix == nil or prefix == "" then
    return nil
  end
  return prefix
end

local function apply_codec_deps()
  local zstd = zstd_root
  if zstd == nil or zstd == "" then
    zstd = brew_prefix("zstd")
  end
  if zstd ~= nil and zstd ~= "" then
    includedirs { path.join(zstd, "include") }
    libdirs { path.join(zstd, "lib") }
  end

  local zlib = zlib_root
  if zlib == nil or zlib == "" then
    zlib = brew_prefix("zlib")
  end
  if zlib ~= nil and zlib ~= "" then
    includedirs { path.join(zlib, "include") }
    local zlib_lib = path.join(zlib, "lib")
    if os.isdir(zlib_lib) then
      libdirs { zlib_lib }
    end
  end

  filter "system:macosx"
    libdirs { "/opt/homebrew/lib" }
  filter {}

  links { "zstd", "z" }
end

local function library_files()
  return {
    "src/**.cpp",
    "include/**.hpp",
  }
end

project "compression_handler"
  kind "SharedLib"
  language "C++"
  cppdialect "C++20"
  files(library_files())
  includedirs { "include" }
  apply_codec_deps()

project "compression_handler_static"
  kind "StaticLib"
  language "C++"
  cppdialect "C++20"
  files(library_files())
  includedirs { "include" }
  apply_codec_deps()

project "tests"
  kind "ConsoleApp"
  language "C++"
  cppdialect "C++20"
  files { "tests/**.cpp" }
  includedirs { "include", "tests/vendor" }
  links { "compression_handler_static" }
  apply_codec_deps()

project "benchmark_read"
  kind "ConsoleApp"
  language "C++"
  cppdialect "C++20"
  files { "benchmarks/read_throughput.cpp" }
  includedirs { "include" }
  links { "compression_handler_static" }
  apply_codec_deps()
