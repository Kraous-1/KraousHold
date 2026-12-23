cmake_minimum_required(VERSION 3.24)

# v0.4.0 (2026-12-13): the library folder, the source folder and the version can be chosen, so the old MIT build stays buildable.
#   build.bat      : the GPL CommonLibSSE-NG (release 20.1.0, pinned by commit in build.bat) + src   -> SE 1.5.97, AE 1.6.x, AE 1.7.x
#   build_mit.bat  : -DKH_CLIB=extern/CommonLibSSE-NG-MIT -DKH_SRC=src_v032 -DKH_VER=0.3.2   (4.39.3, the last MIT release; v0.3.2)
set(KH_CLIB "extern/CommonLibSSE-NG-GPL" CACHE STRING "CommonLibSSE-NG folder")
set(KH_SRC "src" CACHE STRING "plugin source folder")
set(KH_VER "0.5.1" CACHE STRING "plugin version")
# v0.4.1: KH_VER is a cached value, so a build folder configured for an earlier version keeps the old number. For the current
# source (src) the number below always wins; build_mit.bat (KH_SRC=src_v032) keeps the version it passes. Bump BOTH lines.
if(KH_SRC STREQUAL "src" AND NOT KH_VER STREQUAL "0.5.1")
	set(KH_VER "0.5.1" CACHE STRING "plugin version" FORCE)
endif()

project(KraousHold VERSION ${KH_VER} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)

# one DLL for SE + AE (Address Library); no VR. The library is always built from source with these switches:
# a ready-made library binary would have the all-runtime (VR) layout, which is not the one checked for this plugin.
# Same setup as Lightbringer's plugin (copied 2026-12-12; the GPL library 2026-12-13).
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(COMMONLIB_ENABLE_IPO OFF CACHE BOOL "" FORCE)
set(COMMONLIB_PREBUILT OFF CACHE BOOL "" FORCE)
add_subdirectory(${KH_CLIB} CommonLibSSE EXCLUDE_FROM_ALL)
include(${KH_CLIB}/cmake/CommonLibSSE.cmake)

# NAME is the SKSE plugin name = the sender name of the messages in src/KraousHoldAPI.h ("KraousHold"). Do not change it.
add_commonlibsse_plugin(
	KraousHold
	NAME "KraousHold"
	AUTHOR "Kraous"
	VERSION ${KH_VER}
	USE_ADDRESS_LIBRARY
	SOURCES ${KH_SRC}/main.cpp
)

# settings.json / rules.json (header-only, MIT; nlohmann-json 3.12.0 at the pinned vcpkg baseline)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(KraousHold PRIVATE nlohmann_json::nlohmann_json)

target_precompile_headers(KraousHold PRIVATE ${KH_SRC}/PCH.h)
target_compile_options(KraousHold PRIVATE /Zc:preprocessor /permissive- /utf-8 /EHsc /W3 /MP)
