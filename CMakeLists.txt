cmake_minimum_required(VERSION 3.12)

# project
project(unicap VERSION 1.0)
set(CMAKE_CXX_STANDARD 11)
add_definitions(-DVERSION=${PROJECT_VERSION})

# make Unix only
if(NOT (UNIX AND NOT APPLE))
    message(FATAL_ERROR "${PROJECT_NAME} only supports Linux, and other UNIX-like operating systems")
endif()

# executable
add_executable(${PROJECT_NAME} main.cpp)

# check libraries
find_package(PkgConfig REQUIRED)

# X11 libraries
pkg_check_modules(X11 REQUIRED x11 xext)

# FFmpeg libraries
set(FFMPEG_COMPONENTS
    libavcodec
    libavformat
    libavutil
    libswscale
)

pkg_check_modules(FFMPEG REQUIRED ${FFMPEG_COMPONENTS})

# link them
target_include_directories(${PROJECT_NAME} PRIVATE
    ${X11_INCLUDE_DIRS}
    ${FFMPEG_INCLUDE_DIRS}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ${X11_LIBRARIES}
    ${FFMPEG_LIBRARIES}
)