param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$Release,
    [switch]$Unity,
    [switch]$NoPch,
    [switch]$Fresh
)

$ErrorActionPreference = "Stop"

if ($Release) {
    $Config = "Release"
}

$repoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$shaderSourceDir = Join-Path $repoRoot "shaders"
$runtimeDir = Join-Path $repoRoot ("bin\" + $Config)
$runtimeShaderDir = Join-Path $runtimeDir "shaders"
$vcvarsPath = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
$cmakeExe = "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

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

    $quotedVcvars = "`"$vcvarsPath`""
    $quotedCommand = $Command.Replace("cmake", "`"$cmakeExe`"")
    & cmd.exe /c "call $quotedVcvars && $quotedCommand"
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

Write-Host "Building preset '$configurePreset'..."
$buildPreset = switch ($configurePreset) {
    "x64-Debug" { "build-debug" }
    "x64-Release" { "build-release" }
    "ninja-debug-no-pch" { "build-debug-no-pch" }
    "ninja-debug-unity" { "build-debug-unity" }
    "ninja-debug-unity-no-pch" { "build-debug-unity-no-pch" }
    "ninja-release-no-pch" { "build-release-no-pch" }
    default { throw "No build preset mapping for '$configurePreset'." }
}
Invoke-InVsDevShell "cmake --build --preset $buildPreset"

if (-not (Test-Path $runtimeDir)) {
    throw "Runtime output directory not found: $runtimeDir"
}

Write-Host "Refreshing runtime shader directory..."
if (Test-Path $runtimeShaderDir) {
    Remove-Item -Path $runtimeShaderDir -Recurse -Force
}

New-Item -ItemType Directory -Path $runtimeShaderDir | Out-Null
Copy-Item -Path (Join-Path $shaderSourceDir "*") -Destination $runtimeShaderDir -Recurse -Force

Write-Host "Build and shader sync complete."
