cmake_minimum_required(VERSION 3.11.0)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(APPNAME "klickkit")

project(${APPNAME} LANGUAGES CXX)

add_executable(${APPNAME})
if(MSVC)
    add_compile_options(/Zc:preprocessor)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:preprocessor")
endif()
target_sources(${APPNAME} PUBLIC src/main.cpp src/klickkit.h  "src/klickkit.cpp" "src/klickkit_native.h" "src/win32/kk_win32.h" "src/win32/kk_win32.cpp" "src/klickkit_native.cpp")
