juce_add_gui_app(NAMProfilingBridge
  PRODUCT_NAME "NAM Profiling Bridge"
  COMPANY_NAME "NAM Profiling Bridge"
  BUNDLE_ID "com.nam-profiling-bridge.app"
  VERSION ${PROJECT_VERSION}
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "Audio input is needed to receive the Kemper PROFILER's profiling signal and to record re-amps."
  HARDENED_RUNTIME_ENABLED TRUE
  HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
  ICON_BIG "${CMAKE_SOURCE_DIR}/apps/desktop/Resources/icon.png")

juce_generate_juce_header(NAMProfilingBridge)

target_sources(NAMProfilingBridge PRIVATE
  Source/Main.cpp
  Source/AppState.cpp
  Source/AudioEngine.cpp
  Source/Ui.cpp
  Source/ImportAnalyzerPages.cpp
  Source/ConversionPages.cpp
  Source/CalibrationABPages.cpp
  Source/LibraryExportPages.cpp)

target_compile_definitions(NAMProfilingBridge PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:NAMProfilingBridge,JUCE_PRODUCT_NAME>"
  JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:NAMProfilingBridge,JUCE_VERSION>"
  JUCE_ASIO=0          # ASIO SDK licence: enable with -DNPB_ENABLE_ASIO=ON and a local SDK
  JUCE_DISPLAY_SPLASH_SCREEN=0)

option(NPB_ENABLE_ASIO "Build Windows ASIO support (requires the Steinberg ASIO SDK)" OFF)
set(NPB_ASIO_SDK_DIR "" CACHE PATH "Path to the ASIO SDK (contains common/iasiodrv.h)")
if(WIN32 AND NPB_ENABLE_ASIO AND NPB_ASIO_SDK_DIR)
  target_compile_definitions(NAMProfilingBridge PRIVATE JUCE_ASIO=1)
  target_include_directories(NAMProfilingBridge PRIVATE "${NPB_ASIO_SDK_DIR}/common")
endif()

# Linux is a development/CI target only (compile check); these keep its header needs minimal.
if(UNIX AND NOT APPLE)
  target_compile_definitions(NAMProfilingBridge PRIVATE JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0
                             JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0)
  if(NPB_LINUX_NO_ALSA)
    target_compile_definitions(NAMProfilingBridge PRIVATE JUCE_ALSA=0)
  endif()
endif()

target_link_libraries(NAMProfilingBridge
  PRIVATE
    npb_core
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)
