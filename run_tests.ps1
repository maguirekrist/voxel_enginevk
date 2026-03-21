param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$Release,
    [switch]$Unity,
    [switch]$NoPch,
    [switch]$Fresh
)

$ErrorActionPreference = "Stop"
$vcvarsPath = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
$cmakeExe = "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ctestExe = "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe"

if ($Release) {
    $Config = "Release"
}

$repoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

function Invoke-InVsDevShell {
    param(
        [string]$Command
    )

    if (-not (Test-Path $vcvarsPath)) {
        throw "Could not find vcvars64.bat at: $vcvarsPath"
    }
    if (-not (Test-Path $cmakeExe)) {
        throw "Could not find cmake.exe at: $cmakeExe"
    }
    if (-not (Test-Path $ctestExe)) {
        throw "Could not find ctest.exe at: $ctestExe"
    }

    $quotedVcvars = "`"$vcvarsPath`""
    $translatedCommand = $Command.Replace("cmake", "`"$cmakeExe`"").Replace("ctest", "`"$ctestExe`"")
    & cmd.exe /c "call $quotedVcvars && $translatedCommand"
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed in Visual Studio developer shell: $Command"
    }
}

function Get-ConfigurePresetName {
    param(
        [string]$ResolvedConfig,
        [bool]$EnableUnity,
        [bool]$DisablePch
    )

    $baseName = if ($ResolvedConfig -eq "Release") { "x64-Release" } elseif ($EnableUnity) { "ninja-debug-unity" } else { "x64-Debug" }
    if ($DisablePch) {
        return "$baseName-no-pch"
    }

    return $baseName
}

$configurePreset = Get-ConfigurePresetName -ResolvedConfig $Config -EnableUnity $Unity.IsPresent -DisablePch $NoPch.IsPresent
$buildDir = Join-Path $repoRoot ("out\build\" + $configurePreset)

if ($Fresh -and (Test-Path $buildDir)) {
    Write-Host "Removing existing preset build directory '$buildDir'..."
    Remove-Item -Path $buildDir -Recurse -Force
}

if (-not (Test-Path (Join-Path $buildDir "CMakeCache.txt"))) {
    Write-Host "Configuring preset '$configurePreset'..."
    Invoke-InVsDevShell "cmake --preset $configurePreset"
}
else {
    Write-Host "Using existing preset build directory '$buildDir'."
}

Write-Host "Building tests for preset '$configurePreset'..."
Invoke-InVsDevShell "cmake --build `"$buildDir`" --target engine_tests"

Write-Host "Running tests for preset '$configurePreset'..."
Invoke-InVsDevShell "ctest --test-dir `"$buildDir`" --output-on-failure"

Write-Host "Tests passed."
