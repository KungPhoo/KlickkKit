
add_executable(all-widgets all-widgets.cpp)
target_link_libraries(all-widgets PRIVATE klickkitlib)

add_executable(calculator calculator.cpp)
target_link_libraries(calculator PRIVATE klickkitlib)

add_executable(paint paint.cpp)
target_link_libraries(paint PRIVATE klickkitlib)

add_executable(features features.cpp)
target_link_libraries(features PRIVATE klickkitlib)

add_executable(tree-view tree-view.cpp)
target_link_libraries(tree-view PRIVATE klickkitlib)

add_executable(opengl opengl.cpp)
target_link_libraries(opengl PRIVATE klickkitlib)

if(KLICKKIT_ENABLE_HTML)
    add_executable(html-view html.cpp)
    target_link_libraries(html-view PRIVATE klickkitlib)
endif()
