
add_executable(all-widgets all-widgets.cpp)
target_link_libraries(all-widgets PRIVATE klickkitlib)

add_executable(calculator calculator.cpp)
target_link_libraries(calculator PRIVATE klickkitlib)

add_executable(paint paint.cpp)
target_link_libraries(paint PRIVATE klickkitlib)
