cmake_minimum_required(VERSION 3.16)
project(phys3d_test_game VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Dépendances système
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(GLEW REQUIRED IMPORTED_TARGET glew)
find_package(OpenGL REQUIRED)

# ENet (vendored dans third_party/enet)
add_subdirectory(third_party/enet EXCLUDE_FROM_ALL)
target_include_directories(enet PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/enet/include")

# Dear ImGui (vendored dans third_party/imgui)
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
add_library(imgui_sdl2_gl3 STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(imgui_sdl2_gl3 PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
)
target_link_libraries(imgui_sdl2_gl3 PUBLIC
    PkgConfig::SDL2
    PkgConfig::GLEW
    OpenGL::GL
)

# Moteur physique phys3d
set(PHYS3D_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PHYS3D_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../moteur physique cpp" "${CMAKE_CURRENT_BINARY_DIR}/phys3d_build")

# Bibliothèques modulaires du jeu
add_subdirectory(libs/camera)
add_subdirectory(libs/gravity)
add_subdirectory(libs/input)
add_subdirectory(libs/vitals)
add_subdirectory(libs/map)
add_subdirectory(libs/renderer)
add_subdirectory(libs/player)
add_subdirectory(libs/sim)
add_subdirectory(libs/net)
add_subdirectory(libs/scene)
add_subdirectory(libs/editor)

# Exécutable principal
add_executable(phys3d_game
    app/main.cpp
)

target_compile_definitions(phys3d_game PRIVATE
    PHYS3D_DEFAULT_MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/maps"
)

target_link_libraries(phys3d_game PRIVATE
    game::editor
    game::scene
    game::net
    game::sim
    game::renderer
    game::player
    game::map
    game::gravity
    game::vitals
    game::input
    game::camera
    imgui_sdl2_gl3
    phys3d::phys3d
    PkgConfig::SDL2
    PkgConfig::GLEW
    OpenGL::GL
)

set(GAME_TARGETS
    game_camera game_gravity game_input game_vitals game_map
    game_renderer game_player game_sim game_net game_scene game_editor phys3d_game
)
foreach(t IN LISTS GAME_TARGETS)
    if(MSVC)
        target_compile_options(${t} PRIVATE /W4)
    else()
        target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
