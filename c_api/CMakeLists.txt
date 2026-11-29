cmake_minimum_required(VERSION 3.16)
project(gitam_campus_api C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED sqlite3)
pkg_check_modules(ZSTD REQUIRED libzstd)
find_package(Threads REQUIRED)

add_executable(gitam-campus-api
    src/main.c
    src/json_buf.c
    src/cdr_decoder.c
    src/bag_reader.c
    src/folder_reader.c
    src/dataset_index.c
    src/http_server.c
)

target_include_directories(gitam-campus-api PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${SQLITE3_INCLUDE_DIRS}
    ${ZSTD_INCLUDE_DIRS}
)

target_compile_definitions(gitam-campus-api PRIVATE
    _POSIX_C_SOURCE=200809L
    GITAM_WEB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/web"
)

target_compile_options(gitam-campus-api PRIVATE
    -Wall -Wextra -Werror -O2
)

target_link_libraries(gitam-campus-api PRIVATE
    ${SQLITE3_LIBRARIES}
    ${ZSTD_LIBRARIES}
    Threads::Threads
    m
)
