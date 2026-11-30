cmake_minimum_required(VERSION 3.15)
project(yt-dlp-gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    # GUI application: no console window pops up at startup.
    add_executable(yt-dlp-gui WIN32
        src/main.cpp
        src/downloader.cpp
        src/parser.cpp
    )
    target_link_libraries(yt-dlp-gui PRIVATE
        comctl32
        shell32
        user32
        gdi32
        advapi32
        ole32
        uuid
    )
    if(MINGW)
        target_link_options(yt-dlp-gui PRIVATE -municode)
        # Static libgcc/libstdc++: the EXE runs on any Windows machine
        # without shipping MinGW runtime DLLs.
        target_link_options(yt-dlp-gui PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
else()
    message(FATAL_ERROR "This is a Windows GUI application. Configure with a MinGW toolchain, e.g.:
  cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake")
endif()

# ---- unit tests (parser only, platform independent) -----------------
enable_testing()
add_executable(test_parser tests/test_parser.cpp src/parser.cpp)
add_test(NAME parser COMMAND test_parser)
