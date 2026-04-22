cmake_minimum_required(VERSION 3.10)
project(DataRecoveryTool)

set(CMAKE_CXX_STANDARD 17)

# Ensure Win32 GUI application
add_executable(DataRecoveryTool WIN32 
    src/main.cpp
    src/Disk.cpp
    src/Scanner.cpp
    src/Recovery.cpp
    src/UI.cpp
    src/NTFSParser.cpp
    # src/resources.rc
)

target_link_libraries(DataRecoveryTool user32 gdi32 comdlg32 ole32 shell32)
