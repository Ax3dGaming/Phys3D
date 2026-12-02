add_library(game_camera STATIC
    src/Camera.cpp
)
add_library(game::camera ALIAS game_camera)

target_include_directories(game_camera PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(game_camera PUBLIC phys3d::phys3d)
target_compile_features(game_camera PUBLIC cxx_std_20)

