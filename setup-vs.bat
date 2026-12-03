@echo off
rem Windows counterpart of setup-xcode.sh: configure an x64 Visual Studio build
rem in build\ (CMake picks the newest Visual Studio installed). Then build with
rem     cmake --build build --config Release
rem or open the .sln in build\. Extra arguments are passed on to cmake.
cmake -S . -B build -A x64 %*
