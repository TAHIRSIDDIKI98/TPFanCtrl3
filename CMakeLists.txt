cmake_minimum_required(VERSION 3.25)
project(TPFanCtrl3 VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /utf-8 /Zc:__cplusplus)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(tpfanctrl3_core STATIC
    src/core/EcMemoryMap.cpp
    src/core/FileLogger.cpp
    src/core/ModelDatabase.cpp
    src/core/IniConfig.cpp
    src/core/SmartCurveEngine.cpp
    src/hal/VirtualEcTransport.cpp
)
target_include_directories(tpfanctrl3_core PUBLIC src)

if(WIN32)
    add_executable(TPFanCtrl3 WIN32
        src/win/main.cpp
        src/win/TrayIconHost.cpp
        src/win/ClassicDialogWindow.cpp
        src/win/MiniHudWindow.cpp
        src/win/ModernConsoleWindow.cpp
        src/win/ThermalGlitchEffect.cpp
        src/hal/WinAcpiWmiTransport.cpp
        src/hal/DynamicEcPortTransport.cpp
        res/TPFanCtrl3.rc
    )
    target_link_libraries(TPFanCtrl3 PRIVATE
        tpfanctrl3_core
        d2d1
        d3d11
        dxgi
        d3dcompiler
        dxguid
        dwrite
        dwmapi
        wbemuuid
        ole32
        oleaut32
        powrprof
        comctl32
        comdlg32
        advapi32
        shell32
        user32
        gdi32
    )
    set_target_properties(TPFanCtrl3 PROPERTIES
        WIN32_EXECUTABLE TRUE
        OUTPUT_NAME "TPFanCtrl3"
    )
endif()

enable_testing()
add_executable(tpfanctrl3_tests tests/CoreTests.cpp)
target_link_libraries(tpfanctrl3_tests PRIVATE tpfanctrl3_core)
add_test(NAME CoreTests COMMAND tpfanctrl3_tests)
