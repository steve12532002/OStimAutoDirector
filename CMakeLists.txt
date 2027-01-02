cmake_minimum_required(VERSION 3.21)
project(OStimAutoDirector VERSION 1.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(OAD_TESTS "Build the core logic tests" OFF)

find_path(NLOHMANN_INCLUDE_DIR "nlohmann/json.hpp" REQUIRED)
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
file(GLOB GAME_SOURCES CONFIGURE_DEPENDS src/game/*.cpp src/game/*.h)

if(OAD_TESTS)
	enable_testing()
	add_executable(core_tests tests/core_tests.cpp ${CORE_SOURCES})
	target_include_directories(core_tests PRIVATE src ${NLOHMANN_INCLUDE_DIR})
	if(MSVC)
		target_compile_options(core_tests PRIVATE /utf-8 /EHsc)
	endif()
	add_test(NAME core COMMAND core_tests)
endif()

if(NOT WIN32)
	message(STATUS "Not Windows: only the core tests can be built")
	return()
endif()

# 由 build.ps1 下載到此處
set(COMMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSSE-NG" CACHE PATH "CommonLibSSE-NG checkout")
if(NOT EXISTS "${COMMONLIB_DIR}/CMakeLists.txt")
	message(FATAL_ERROR "CommonLibSSE-NG not found at ${COMMONLIB_DIR}. Run build.ps1.")
endif()
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_DIR}" commonlib EXCLUDE_FROM_ALL)
include("${COMMONLIB_DIR}/cmake/CommonLibSSE.cmake")

add_commonlibsse_plugin(${PROJECT_NAME}
	NAME "OStimAutoDirector"
	AUTHOR "OStimAutoDirector"
	SOURCES ${CORE_SOURCES} ${GAME_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE src extern ${NLOHMANN_INCLUDE_DIR})
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
	_SILENCE_ALL_CXX17_DEPRECATION_WARNINGS _SILENCE_ALL_CXX20_DEPRECATION_WARNINGS _SILENCE_ALL_CXX23_DEPRECATION_WARNINGS)
target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /EHsc /permissive- /Zc:preprocessor /bigobj)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/game/PCH.h)
