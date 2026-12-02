cmake_minimum_required(VERSION 3.16)
project(phys3d_test_game VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# OpenGL (toujours présent sur Linux avec pilotes graphiques)
find_package(OpenGL REQUIRED)

# SDL2 : utilise la version système si présente, sinon télécharge & compile SDL2 en local (sans sudo !)
add_library(game_sdl2 INTERFACE)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
endif()

if(TARGET PkgConfig::SDL2)
    message(STATUS "[Phys3D] Utilisation de SDL2 systeme (pkg-config)")
    target_link_libraries(game_sdl2 INTERFACE PkgConfig::SDL2)
else()
    find_package(SDL2 QUIET)
    if(TARGET SDL2::SDL2)
        message(STATUS "[Phys3D] Utilisation de SDL2 systeme (CMake)")
        target_link_libraries(game_sdl2 INTERFACE SDL2::SDL2)
    else()
        message(STATUS "[Phys3D] SDL2 non trouve sur le systeme -> telechargement local via FetchContent (sans sudo)...")
        include(FetchContent)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            sdl2
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG release-2.30.10
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(sdl2)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sdl2_shim")
        file(CREATE_LINK "${sdl2_SOURCE_DIR}/include" "${CMAKE_CURRENT_BINARY_DIR}/sdl2_shim/SDL2" SYMBOLIC)
        target_include_directories(game_sdl2 INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/sdl2_shim")
        target_link_libraries(game_sdl2 INTERFACE SDL2::SDL2-static)
    endif()
endif()

# ENet (vendored dans third_party/enet)
add_subdirectory(third_party/enet EXCLUDE_FROM_ALL)
target_include_directories(enet PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/enet/include")

# Dear ImGui (vendored dans third_party/imgui — embarque son propre loader OpenGL3, zéro GLEW)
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
    game_sdl2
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
    game_sdl2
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
