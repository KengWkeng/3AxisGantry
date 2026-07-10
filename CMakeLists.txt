cmake_minimum_required(VERSION 3.16)
project(3AxisGantryController LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt 6.10 (用户本机路径，可被 CMAKE_PREFIX_PATH 覆盖)
if(NOT DEFINED CMAKE_PREFIX_PATH OR CMAKE_PREFIX_PATH STREQUAL "")
    if(DEFINED ENV{CMAKE_PREFIX_PATH})
        # keep env
    elseif(EXISTS "/home/wsk/6.10.0/gcc_64")
        list(APPEND CMAKE_PREFIX_PATH "/home/wsk/6.10.0/gcc_64")
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

# ZeroMQ Remote API C++ 客户端（复用 ZMQtest 中已构建的库）
set(ZMQ_CLIENT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ZMQtest/zmqRemoteApi/clients/cpp"
    CACHE PATH "Path to zmqRemoteApi C++ client sources")
set(ZMQ_CLIENT_BUILD_DIR "${ZMQ_CLIENT_DIR}/build"
    CACHE PATH "Path to zmqRemoteApi C++ client build dir")

if(NOT EXISTS "${ZMQ_CLIENT_BUILD_DIR}/libRemoteAPIClient.a")
    message(FATAL_ERROR
        "libRemoteAPIClient.a not found under ${ZMQ_CLIENT_BUILD_DIR}\n"
        "Build it first:\n"
        "  export COPPELIASIM_ROOT_DIR=/opt/CoppeliaSim\n"
        "  cmake -S ${ZMQ_CLIENT_DIR} -B ${ZMQ_CLIENT_BUILD_DIR} -DCMAKE_BUILD_TYPE=Release\n"
        "  cmake --build ${ZMQ_CLIENT_BUILD_DIR} -j")
endif()

add_executable(3AxisGantryController
    src/main.cpp
    src/GantryController.cpp
    src/MainWindow.cpp
    src/GantryController.h
    src/MainWindow.h
)

target_compile_definitions(3AxisGantryController PRIVATE SIM_REMOTEAPICLIENT_OBJECTS)
target_include_directories(3AxisGantryController PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${ZMQ_CLIENT_DIR}"
    "${ZMQ_CLIENT_BUILD_DIR}/jsoncons/include"
)

target_link_directories(3AxisGantryController PRIVATE "${ZMQ_CLIENT_BUILD_DIR}")
target_link_libraries(3AxisGantryController PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    RemoteAPIClient
    boost_regex
    zmq
    pthread
)

# 便于运行时找到 Qt 插件
set_target_properties(3AxisGantryController PROPERTIES
    BUILD_RPATH "/home/wsk/6.10.0/gcc_64/lib"
    INSTALL_RPATH "/home/wsk/6.10.0/gcc_64/lib"
)
