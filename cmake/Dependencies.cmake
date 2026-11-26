# Third-party dependencies.
#
# Each dependency can be supplied from a local checkout (fast, offline builds) or
# fetched automatically at a pinned revision:
#   -DNPB_NAM_CORE_DIR=/path/to/NeuralAmpModelerCore
#   -DNPB_EIGEN_DIR=/path/to/eigen
#   -DNPB_JUCE_DIR=/path/to/JUCE
include(FetchContent)

set(NPB_NAM_CORE_DIR "" CACHE PATH "Local NeuralAmpModelerCore checkout (optional)")
set(NPB_EIGEN_DIR    "" CACHE PATH "Local Eigen checkout (optional)")
set(NPB_JUCE_DIR     "" CACHE PATH "Local JUCE checkout (optional)")

# Pinned revisions. Bump deliberately and re-run the full quality suite.
set(NPB_NAM_CORE_REV "d3189ed482ded880c128bf312941266c4fa5ceec")
set(NPB_EIGEN_TAG    "3.4.0")
set(NPB_JUCE_TAG     "8.0.4")

# --- NeuralAmpModelerCore --------------------------------------------------------
if(NPB_NAM_CORE_DIR)
  set(nam_core_SOURCE_DIR "${NPB_NAM_CORE_DIR}")
else()
  # SOURCE_SUBDIR points at a folder without a CMakeLists.txt: download only, we build
  # the sources ourselves below (NAM's own top-level CMake sets global flags).
  FetchContent_Declare(nam_core
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG        ${NPB_NAM_CORE_REV}
    GIT_SUBMODULES ""           # Eigen is fetched separately (GitHub mirror)
    SOURCE_SUBDIR  npb-download-only)
  FetchContent_MakeAvailable(nam_core)
endif()

# --- Eigen (header only) -----------------------------------------------------------
if(NPB_EIGEN_DIR)
  set(eigen_SOURCE_DIR "${NPB_EIGEN_DIR}")
elseif(EXISTS "${nam_core_SOURCE_DIR}/Dependencies/eigen/Eigen/Core")
  set(eigen_SOURCE_DIR "${nam_core_SOURCE_DIR}/Dependencies/eigen")
else()
  FetchContent_Declare(eigen
    GIT_REPOSITORY https://github.com/eigen-mirror/eigen.git
    GIT_TAG        ${NPB_EIGEN_TAG}
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  npb-download-only)
  FetchContent_MakeAvailable(eigen)
endif()

# --- NAM static library ------------------------------------------------------------
file(GLOB NPB_NAM_SOURCES
  "${nam_core_SOURCE_DIR}/NAM/*.cpp"
  "${nam_core_SOURCE_DIR}/NAM/*/*.cpp")
add_library(nam_core STATIC ${NPB_NAM_SOURCES})
target_include_directories(nam_core SYSTEM PUBLIC
  "${nam_core_SOURCE_DIR}"
  "${nam_core_SOURCE_DIR}/NAM"
  "${nam_core_SOURCE_DIR}/Dependencies/nlohmann"
  "${eigen_SOURCE_DIR}")
# Float processing end to end: avoids double<->float copies on the audio thread.
target_compile_definitions(nam_core PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST
  $<$<PLATFORM_ID:Windows>:NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES>)
if(MSVC)
  target_compile_options(nam_core PRIVATE /W0 /bigobj)
else()
  target_compile_options(nam_core PRIVATE -w)
endif()

# --- JUCE --------------------------------------------------------------------------
if(NPB_BUILD_APP)
  if(NPB_JUCE_DIR)
    add_subdirectory("${NPB_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
  else()
    FetchContent_Declare(juce
      GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
      GIT_TAG        ${NPB_JUCE_TAG}
      GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
  endif()
endif()
