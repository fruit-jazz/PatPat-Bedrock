# Builds dist/PatPat-Android-<version>.levipack. Needs the Android NDK r28c, CMake and Ninja.
param([string]$Ndk = $env:ANDROID_NDK_HOME)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not $Ndk) { $Ndk = Join-Path (Split-Path -Parent $root) "ndk\android-ndk-r28c" }
if (-not (Test-Path $Ndk)) { throw "Android NDK not found: $Ndk" }

function Find-Tool([string]$name) {
    $command = Get-Command $name -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    # xmake keeps its own copies
    $found = Get-ChildItem "$env:LOCALAPPDATA\.xmake\packages\$($name[0])\$name" -Recurse -Filter "$name.exe" -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($found) { return $found.FullName }
    throw "$name not found"
}
$cmake = Find-Tool "cmake"
$ninja = Find-Tool "ninja"

& $cmake -S $root -B "$root\build" -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" `
    "-DCMAKE_TOOLCHAIN_FILE=$Ndk\build\cmake\android.toolchain.cmake" `
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build "$root\build"
exit $LASTEXITCODE
