cmake_minimum_required(VERSION 3.16)

project(fcontext_demo LANGUAGES CXX)

add_executable(fcontext_demo
    src/context.cpp
    src/demo.cpp
)

target_compile_features(fcontext_demo PRIVATE cxx_std_17)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(fcontext_demo PRIVATE
        -O1
        -g
        -Wall
        -Wextra
        -fno-omit-frame-pointer
    )
endif()