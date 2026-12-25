# Door Path Null Cell Fix - SKSE plugin for Skyrim Special Edition (AE 1.6.x / 1.7.x, SE 1.5.97) and Skyrim VR 1.4.15, one DLL.
# Builds against a CommonLibSSE-NG checkout (alandtse/CommonLibVR, 12.1 or newer, which reads Address Library format 5).
cmake_minimum_required(VERSION 3.24.0)
project(DoorPathNullCellFix VERSION 1.1.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# the shared C runtime (/MD, the Visual C++ Redistributable): a DLL with the C runtime built in takes fiber local
# storage slots, and Windows 7 and 8 have only 128 per process (1.1.0)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(COMMONLIB_PATH "" CACHE PATH "Path to an alandtse/CommonLibVR checkout, 12.1 or newer")
if(NOT COMMONLIB_PATH)
	message(FATAL_ERROR "Pass -DCOMMONLIB_PATH=<CommonLibVR checkout> (see README.md, Building)")
endif()

set(ENABLE_SKYRIM_SE ON  CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON  CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR ON  CACHE BOOL "" FORCE)
set(BUILD_TESTS      OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_PATH}" CommonLibSSE EXCLUDE_FROM_ALL)
include("${COMMONLIB_PATH}/cmake/CommonLibSSE.cmake")

add_commonlibsse_plugin(DoorPathNullCellFix
	NAME DoorPathNullCellFix
	AUTHOR "Dopem"
	VERSION ${PROJECT_VERSION}
	USE_ADDRESS_LIBRARY
	SOURCES src/main.cpp src/Notice.cpp
)
target_precompile_headers(DoorPathNullCellFix PRIVATE src/PCH.h)
target_compile_definitions(DoorPathNullCellFix PRIVATE SKSE_SUPPORT_XBYAK _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX NOGDI UNICODE _UNICODE)
target_compile_options(DoorPathNullCellFix PRIVATE /permissive- /Zc:preprocessor /EHsc /utf-8 /W4 /external:W0 /wd4068 /wd4201 /wd4251 /wd4275 /Zi)
# keep the build machine's folders out of the DLL: source paths relative to the repo, the PDB by file name only
cmake_path(NATIVE_PATH CMAKE_SOURCE_DIR NORMALIZE _src_dir)
cmake_path(NATIVE_PATH COMMONLIB_PATH NORMALIZE _lib_dir)
target_compile_options(DoorPathNullCellFix PRIVATE /d1trimfile:${_src_dir} /d1trimfile:${_lib_dir})
target_compile_options(CommonLibSSE PRIVATE /d1trimfile:${_lib_dir})
# ship a .pdb so crash loggers can name our frames
target_link_options(DoorPathNullCellFix PRIVATE /DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%)
