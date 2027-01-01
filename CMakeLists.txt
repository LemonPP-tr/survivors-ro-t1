cmake_minimum_required(VERSION 3.20)
project(SurvivorsRO-Cpp-WGC CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(SurvivorsRO-Cpp-WGC WIN32 src/main.cpp src/app.rc)
target_compile_definitions(SurvivorsRO-Cpp-WGC PRIVATE UNICODE _UNICODE NOMINMAX)

# C++/WinRT 標頭：MSVC 用 Windows SDK 內附的 cppwinrt；
# MinGW/Clang 交叉編譯時用 -DCPPWINRT_INCLUDE=<cppwinrt 產生標頭目錄> 指定
if(DEFINED CPPWINRT_INCLUDE)
    target_include_directories(SurvivorsRO-Cpp-WGC PRIVATE ${CPPWINRT_INCLUDE})
elseif(MSVC)
    file(GLOB SDK_CPPWINRT_DIRS
         "C:/Program Files (x86)/Windows Kits/10/Include/*/cppwinrt")
    if(SDK_CPPWINRT_DIRS)
        list(SORT SDK_CPPWINRT_DIRS)
        list(GET SDK_CPPWINRT_DIRS -1 SDK_CPPWINRT_DIR)
        target_include_directories(SurvivorsRO-Cpp-WGC PRIVATE ${SDK_CPPWINRT_DIR})
        message(STATUS "C++/WinRT headers: ${SDK_CPPWINRT_DIR}")
    else()
        message(FATAL_ERROR "找不到 Windows SDK 的 cppwinrt 標頭，請安裝 Windows 10/11 SDK")
    endif()
    target_compile_options(SurvivorsRO-Cpp-WGC PRIVATE /utf-8 /W3)
endif()

target_link_libraries(SurvivorsRO-Cpp-WGC PRIVATE
    windowsapp d3d11 dxgi dwmapi ole32 uuid comctl32 comdlg32 shell32 gdi32 user32 kernel32)

if(MINGW)
    target_link_options(SurvivorsRO-Cpp-WGC PRIVATE -municode -static)
endif()
