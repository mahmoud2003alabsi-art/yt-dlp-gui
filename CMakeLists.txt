cmake_minimum_required(VERSION 3.15)
project(yt-dlp-gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    # Resource compiler: embeds app.manifest (visual styles + DPI awareness).
    enable_language(RC)

    # The resource file finds app.manifest through this include path.
    if(MSVC)
        set(APP_RC_INCLUDE "/I\"${CMAKE_CURRENT_SOURCE_DIR}/resources\"")
    else()
        set(APP_RC_INCLUDE "-I\"${CMAKE_CURRENT_SOURCE_DIR}/resources\"")
    endif()
    set_source_files_properties(resources/app.rc
        PROPERTIES COMPILE_OPTIONS "${APP_RC_INCLUDE}")

    # GUI application: no console window pops up at startup.
    add_executable(yt-dlp-gui WIN32
        src/main.cpp
        src/downloader.cpp
        src/parser.cpp
        src/tools.cpp
        src/theme.cpp
        src/drive.cpp
        src/http.cpp
        resources/app.rc
    )
    target_link_libraries(yt-dlp-gui PRIVATE
        comctl32
        shell32
        user32
        gdi32
        advapi32
        ole32
        uuid
        urlmon
        winhttp
    )
    if(MINGW)
        target_link_options(yt-dlp-gui PRIVATE -municode)
        # Static libgcc/libstdc++: the EXE runs on any Windows machine
        # without shipping MinGW runtime DLLs.
        target_link_options(yt-dlp-gui PRIVATE -static -static-libgcc -static-libstdc++)
        target_compile_options(yt-dlp-gui PRIVATE -Wall -Wextra)
    endif()
    if(MSVC)
        # Without /utf-8 the Arabic string literals in these UTF-8
        # sources would be decoded with the local ANSI code page.
        target_compile_options(yt-dlp-gui PRIVATE /utf-8 /W3)
    endif()
else()
    message(FATAL_ERROR "This is a Windows GUI application. Configure with a MinGW toolchain, e.g.:
  cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake")
endif()

# ---- unit tests (platform independent) ------------------------------
enable_testing()
add_executable(test_parser tests/test_parser.cpp src/parser.cpp)
add_test(NAME parser COMMAND test_parser)

add_executable(test_drive tests/test_drive.cpp src/drive.cpp)
target_link_libraries(test_drive PRIVATE ole32 uuid)
add_test(NAME drive COMMAND test_drive)
