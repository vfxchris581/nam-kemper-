cmake_minimum_required(VERSION 3.24)

project(NAMProfilingBridge
        VERSION 0.1.0
        DESCRIPTION "Turn Neural Amp Modeler models into genuine Kemper Profiles via the Kemper profiling loop"
        LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(APPLE)
  # Universal binary (Apple Silicon + Intel) unless the caller overrides it.
  if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  endif()
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

option(NPB_BUILD_APP   "Build the JUCE desktop application" ON)
option(NPB_BUILD_CLI   "Build the npb command-line tool"   ON)
option(NPB_BUILD_TESTS "Build automated tests"             ON)

include(cmake/Dependencies.cmake)

add_subdirectory(core)

if(NPB_BUILD_CLI)
  add_subdirectory(apps/cli)
endif()

if(NPB_BUILD_APP)
  add_subdirectory(apps/desktop)
endif()

if(NPB_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
