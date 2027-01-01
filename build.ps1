# Builds OStimAutoDirector.dll and packages it as dist\OStimAutoDirector.zip
# Needs: Git, and Visual Studio 2022 or newer with "Desktop development with C++".
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$CommonLibTag = 'v22.8.1'

function Invoke-Step([string]$What, [scriptblock]$Run) {
    Write-Host "== $What" -ForegroundColor Cyan
    & $Run
    if ($LASTEXITCODE -ne 0) { throw "$What failed (exit code $LASTEXITCODE)" }
}

if (-not (Get-Command git -ErrorAction SilentlyContinue)) { throw 'Git is not installed: https://git-scm.com/download/win' }

# --- Visual Studio environment (cl, cmake, ninja) ---
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
    if (-not $vs) { throw 'Visual Studio with "Desktop development with C++" was not found.' }
    Write-Host "== Visual Studio: $vs" -ForegroundColor Cyan
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
    }
}
foreach ($tool in 'cl', 'cmake', 'ninja') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool was not found. Add the C++ CMake tools in the Visual Studio Installer." }
}

# --- dependencies ---
if (-not (Test-Path 'extern\CommonLibSSE-NG\CMakeLists.txt')) {
    Invoke-Step "Downloading CommonLibSSE-NG $CommonLibTag" {
        git clone --depth 1 --branch $CommonLibTag --recurse-submodules --shallow-submodules https://github.com/alandtse/CommonLibSSE-NG.git extern/CommonLibSSE-NG
    }
}
# vcvars may point VCPKG_ROOT at Visual Studio's copy, so always use our own
$env:VCPKG_ROOT = Join-Path $PSScriptRoot '.vcpkg'
if (-not (Test-Path "$env:VCPKG_ROOT\bootstrap-vcpkg.bat")) {
    Invoke-Step 'Downloading vcpkg' { git clone https://github.com/microsoft/vcpkg.git .vcpkg }
}
if (-not (Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) {
    Invoke-Step 'Preparing vcpkg' { & "$env:VCPKG_ROOT\bootstrap-vcpkg.bat" -disableMetrics }
}

# --- build ---
Invoke-Step 'Configuring' {
    cmake -S . -B build -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
        -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -DVCPKG_HOST_TRIPLET=x64-windows-static-md `
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL `
        -DCOMMONLIB_PREBUILT=ON -DOAD_TESTS=ON
}
Invoke-Step 'Building' { cmake --build build }
Invoke-Step 'Testing' { ctest --test-dir build --output-on-failure -R core }

# --- package (installable with MO2 / Vortex) ---
$plugins = 'dist\package\SKSE\Plugins'
New-Item -ItemType Directory -Force $plugins | Out-Null
Copy-Item 'build\OStimAutoDirector.dll' $plugins -Force
Compress-Archive -Path 'dist\package\*' -DestinationPath 'dist\OStimAutoDirector.zip' -Force
Write-Host "Done: $PSScriptRoot\dist\OStimAutoDirector.zip" -ForegroundColor Green
