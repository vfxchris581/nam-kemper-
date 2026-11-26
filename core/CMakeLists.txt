file(GLOB NPB_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(npb_core STATIC ${NPB_CORE_SOURCES})
target_include_directories(npb_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
# NAM registers its architectures through static initialisers; whole-archive linking keeps
# those objects (otherwise the linker drops them and every model fails to load).
target_link_libraries(npb_core PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,nam_core>")
target_compile_definitions(npb_core PUBLIC NPB_VERSION="${PROJECT_VERSION}")

if(MSVC)
  target_compile_options(npb_core PRIVATE /W4 /permissive- /bigobj)
else()
  target_compile_options(npb_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
