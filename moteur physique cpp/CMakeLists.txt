cmake_minimum_required(VERSION 3.16)
project(phys3d VERSION 1.0.0 LANGUAGES CXX)

option(PHYS3D_BUILD_TESTS "Build phys3d unit and integration tests" ON)
option(PHYS3D_BUILD_EXAMPLES "Build phys3d console example" ON)

add_library(phys3d STATIC
    src/collision/Collider.cpp
    src/collision/Broadphase.cpp
    src/collision/Narrowphase.cpp
    src/collision/Raycast.cpp
    src/dynamics/RigidBody.cpp
    src/dynamics/ContactSolver.cpp
    src/dynamics/PhysicsWorld.cpp
)

add_library(phys3d::phys3d ALIAS phys3d)

target_compile_features(phys3d PUBLIC cxx_std_20)
set_target_properties(phys3d PROPERTIES
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(phys3d
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

if(MSVC)
    target_compile_options(phys3d PRIVATE /W4 /permissive-)
else()
    target_compile_options(phys3d PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion)
endif()

if(PHYS3D_BUILD_TESTS)
    enable_testing()
    add_executable(phys3d_tests
        tests/test_main.cpp
        tests/test_math.cpp
        tests/test_collision.cpp
        tests/test_broadphase.cpp
        tests/test_raycast.cpp
        tests/test_dynamics.cpp
        tests/test_events.cpp
    )
    target_link_libraries(phys3d_tests PRIVATE phys3d)
    target_compile_features(phys3d_tests PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(phys3d_tests PRIVATE /W4)
    else()
        target_compile_options(phys3d_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME phys3d_all_tests COMMAND phys3d_tests)
endif()

if(PHYS3D_BUILD_EXAMPLES)
    add_executable(phys3d_example_console examples/demo_console.cpp)
    target_link_libraries(phys3d_example_console PRIVATE phys3d)
    target_compile_features(phys3d_example_console PRIVATE cxx_std_20)
endif()

