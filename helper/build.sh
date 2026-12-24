#!/bin/sh
# Builds ZCStereo.exe on Linux. Needs g++-mingw-w64-x86-64-posix.
cd "$(dirname "$0")" && x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -s \
  -o ../apps/lua/ZCStereo/ZCStereo.exe main.cpp -lole32 -lavrt -luuid -lruntimeobject
