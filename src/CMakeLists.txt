cmake_minimum_required(VERSION 3.20)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


# project(klickkitlib LANGUAGES CXX)

file(GLOB source_files CONFIGURE_DEPENDS
        "*.h"
        "*.cpp"
        "win32/*.h"
        "win32/*.cpp"
)

add_library(klickkitlib STATIC ${source_files})
if(MSVC)
    add_compile_options(/Zc:preprocessor)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:preprocessor")
endif()

add_compile_definitions(UNICODE=1 _UNICODE=1)

target_include_directories(klickkitlib PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
# target_include_directories(klickkitlib PRIVATE "${CMAKE_CURRENT_LIST_DIR}")

# target_sources(klickkitlib PRIVATE ${source_files})

if(WIN32)
    target_link_libraries(klickkitlib PUBLIC comctl32 opengl32 comdlg32 ole32 shell32 uuid)
endif()
