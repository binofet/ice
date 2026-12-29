# The renderer half is separate from the program so that a test can draw known scenes with it.
add_library(ice_gltf_scene_view STATIC scene_view.cpp)
target_include_directories(ice_gltf_scene_view PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ice_gltf_scene_view PUBLIC ice::render ice::assets)
ice_strict_target(ice_gltf_scene_view)

add_executable(ice_gltf_viewer main.cpp)
target_link_libraries(ice_gltf_viewer PRIVATE ice_gltf_scene_view)
target_compile_definitions(ice_gltf_viewer PRIVATE
    ICE_GLTF_VIEWER_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}"
    $<$<BOOL:${ICE_BUILD_OPENGL}>:ICE_HAS_OPENGL=1>)
if(TARGET ice::window)
    target_link_libraries(ice_gltf_viewer PRIVATE ice::window)
    target_compile_definitions(ice_gltf_viewer PRIVATE ICE_HAS_DESKTOP=1)
endif()
ice_strict_target(ice_gltf_viewer)
set_target_properties(ice_gltf_viewer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
