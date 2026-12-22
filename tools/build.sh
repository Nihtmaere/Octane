#!/bin/sh
# Builds Octane.asi and runs the tests with Zig, for a PC without Visual Studio: ZIG=path/to/zig sh tools/build.sh
# GitHub builds the released file with Visual Studio (CMakeLists.txt).
set -e
cd "$(dirname "$0")/.."
ZIG="${ZIG:-zig}"
FLAGS="-target x86_64-windows-gnu -std=c++17 -O2 -Wall -Wextra -Wshadow-all -Werror -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DUNICODE -D_UNICODE -isystem sdk/inc"
for f in src/*.cpp; do grep -q "$f" CMakeLists.txt || { echo "error: $f is not in CMakeLists.txt"; exit 1; }; done
mkdir -p build
"$ZIG" c++ $FLAGS -DOCTANE_TEST -DVICEHOOK_BUILDING src/*.cpp tests/test.cpp -o build/octane_test.exe -luser32
./build/octane_test.exe "$@"
"$ZIG" dlltool -m i386:x86-64 -d sdk/ViceHook.def -l build/libViceHook.a
"$ZIG" c++ $FLAGS -shared -s src/*.cpp build/libViceHook.a -o build/Octane.asi -luser32
"$ZIG" c++ $FLAGS -shared -s starter/starter.cpp -o build/Octane.dll
echo "build/Octane.asi and build/Octane.dll are ready"
