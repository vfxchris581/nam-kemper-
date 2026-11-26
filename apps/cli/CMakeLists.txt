add_executable(npb main.cpp)
target_link_libraries(npb PRIVATE npb_core)
set_target_properties(npb PROPERTIES OUTPUT_NAME npb)
install(TARGETS npb RUNTIME DESTINATION bin)
