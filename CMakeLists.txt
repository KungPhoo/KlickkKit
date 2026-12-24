cmake_minimum_required(VERSION 3.20)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


project(KlickKitExamples LANGUAGES CXX)

if(MSVC)
    add_compile_options(/Zc:preprocessor)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:preprocessor")
endif()

add_subdirectory(src)
add_subdirectory(examples)

option(KLICKKIT_BUILD_NATIVE_TESTS "Build native Windows widget smoke tests" OFF)
if(WIN32 AND KLICKKIT_BUILD_NATIVE_TESTS)
    enable_testing()
    add_executable(win32_tabs_test tests/win32_tabs.cpp)
    target_link_libraries(win32_tabs_test PRIVATE klickkitlib)
    add_test(NAME win32_tabs COMMAND win32_tabs_test)
endif()
