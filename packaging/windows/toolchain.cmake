# The windows preset's compiler: llvm-mingw, a clang that builds Windows programs on Linux, with the
# libraries in KF_WINDOWS_LIBRARIES. The builder image has both (packaging/windows/Containerfile);
# scripts/build-windows.sh runs the preset inside it.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-clang)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-clang++)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(KF_WINDOWS_LIBRARIES /opt/win-deps CACHE PATH "Libraries built for Windows: SDL3, Vulkan's headers and helpers")
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KF_WINDOWS_LIBRARIES)
set(CMAKE_FIND_ROOT_PATH ${KF_WINDOWS_LIBRARIES})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
