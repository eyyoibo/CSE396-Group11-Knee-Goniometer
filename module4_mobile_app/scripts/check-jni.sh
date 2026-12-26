#!/bin/sh
# Calls every C function of the two local modules from a JVM, without Android.
# The app's tests run the C code as WebAssembly, so a wrong name or type between
# Kotlin and C would only show on a phone. Needs CMake, a JDK, kotlinc and, on
# Linux, zlib1g-dev. Used by the workflows.
#
# Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
set -eu
cd "$(dirname "$0")/../modules"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

check() { # module, package, object with the functions, check file, its class
    cmake -S "$1/android" -B "$work/$1" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_FLAGS="-I$JAVA_HOME/include -I$JAVA_HOME/include/linux"
    cmake --build "$work/$1" --parallel
    kotlinc "$1/android/src/main/java/expo/modules/$2/$3.kt" "$1/android/check/$4.kt" \
        -include-runtime -d "$work/$1.jar"
    java -Xcheck:jni -Djava.library.path="$work/$1" -cp "$work/$1.jar" "expo.modules.$2.$4Kt"
}

check knee-goniometer kneegoniometer LibKg JniCheck
check session-report sessionreport KgReport ReportCheck
