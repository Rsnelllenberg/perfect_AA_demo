cmake_minimum_required(VERSION 3.10)
project(perfect_aa_demo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use configured packages from vcpkg (configure CMake with -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg.cmake)
find_package(OpenGL REQUIRED)
find_package(GLAD CONFIG REQUIRED)
find_package(glfw3 CONFIG REQUIRED)

add_executable(perfect_aa_demo
    main.cpp
    include/shader_utils.hpp
)

# Project headers
target_include_directories(perfect_aa_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Link OpenGL
target_link_libraries(perfect_aa_demo PRIVATE OpenGL::GL)

# Link GLAD (try the common imported target names)
if (TARGET glad::glad)
    target_link_libraries(perfect_aa_demo PRIVATE glad::glad)
elseif (TARGET GLAD::GLAD)
    target_link_libraries(perfect_aa_demo PRIVATE GLAD::GLAD)
elseif (TARGET glad)
    target_link_libraries(perfect_aa_demo PRIVATE glad)
else()
    message(FATAL_ERROR "GLAD target not found. Ensure glad is installed via vcpkg and CMake was configured with the vcpkg toolchain file.")
endif()

# Link GLFW (try common imported target names)
if (TARGET glfw::glfw)
    target_link_libraries(perfect_aa_demo PRIVATE glfw::glfw)
elseif (TARGET glfw)
    target_link_libraries(perfect_aa_demo PRIVATE glfw)
elseif (TARGET GLFW::GLFW)
    target_link_libraries(perfect_aa_demo PRIVATE GLFW::GLFW)
else()
    message(FATAL_ERROR "GLFW target not found. Ensure glfw3 is installed via vcpkg and CMake was configured with the vcpkg toolchain file.")
endif()

# copy the shaders directory next to the built executable after build
add_custom_command(TARGET perfect_aa_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:perfect_aa_demo>/shaders"
)

# set Visual Studio debugger working directory to the executable folder
set_target_properties(perfect_aa_demo PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:perfect_aa_demo>"
)