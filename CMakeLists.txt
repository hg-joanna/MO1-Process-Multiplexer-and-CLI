cmake_minimum_required(VERSION 3.16)
project(CSOpesyEmulator)

set(CMAKE_CXX_STANDARD 17)

file(GLOB_RECURSE SOURCES "src/*.cpp")

add_executable(csopesy ${SOURCES})

target_include_directories(csopesy PRIVATE include)

find_package(Threads REQUIRED)
target_link_libraries(csopesy Threads::Threads)

# Copy config.txt next to the built executable after every build. Using
# TARGET_FILE_DIR (rather than a hardcoded path) means this lands in the
# right place for both single-config generators (e.g. Makefiles, where the
# exe sits directly in build/) and multi-config generators like Visual
# Studio (where it sits in build/Debug or build/Release depending on which
# configuration you build).
add_custom_command(TARGET csopesy POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config.txt"
        "$<TARGET_FILE_DIR:csopesy>/config.txt"
    COMMENT "Copying config.txt next to the executable"
)