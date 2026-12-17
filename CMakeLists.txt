cmake_minimum_required(VERSION 3.21)

project(AppRoads VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)
qt_standard_project_setup()

qt_add_executable(AppRoads WIN32
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/DrawingView.h
    src/DrawingView.cpp
    src/CommandLine.h
    src/CommandLine.cpp
)

target_link_libraries(AppRoads PRIVATE
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
)

if(MSVC)
    # /utf-8: textos em português com acentos no código-fonte
    target_compile_options(AppRoads PRIVATE /W4 /utf-8 /permissive-)
endif()
