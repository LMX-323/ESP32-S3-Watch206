param([ValidateRange(1,32)][int]$Jobs=8, [string]$ClangCl, [switch]$Run, [switch]$Legacy,
      [string]$BuildDir="build/sim")
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot/..").Path
$out = Join-Path $root $BuildDir
$lv = "$root/local/lvgl-9.5.0"
if (!(Test-Path "$lv/lvgl.h")) {
    $lv = "$root/local/lvgl-idf-9.5.0"
    if (!(Test-Path "$lv/src/lv_init.c")) {
        $zip = "$root/local/lvgl-idf.zip"
        New-Item -ItemType Directory -Force $lv | Out-Null
        if (!(Test-Path $zip)) {
            curl.exe --fail --location --show-error --retry 2 https://components-file.espressif.com/components/lvgl/lvgl/9.5.0/lvgl__lvgl-v9.5.0.zip -o $zip
            if ($LASTEXITCODE) {throw "LVGL download failed"}
        }
        if ((Get-FileHash -LiteralPath $zip).Hash -ne "95BD2126BDCC8CCD3407EFF7C9E76687E41A8A4312BAC1538B3D644B461C07FB") {
            throw "Unexpected LVGL archive hash. Verify $zip before use."
        }
        tar.exe -xf $zip -C $lv src env_support CMakeLists.txt lvgl.h lvgl_private.h lv_version.h lv_version.h.in lvgl.pc.in LICENCE.txt
        if ($LASTEXITCODE) {throw "LVGL extraction failed"}
    }
}
$vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {throw "Install the Visual Studio x64 C++ build tools and Windows SDK."}
$vc = "$vs\VC\Auxiliary\Build\vcvars64.bat"
# Import the x64 build environment into this PowerShell process only.
$vars = & cmd.exe /d /c "call `"$vc`" >nul && set"
if ($LASTEXITCODE) {throw "vcvars64 failed"}
foreach ($line in $vars) {
    if ($line -match '^([^=]+)=(.*)$') {Set-Item -LiteralPath "Env:$($Matches[1])" -Value $Matches[2]}
}
if (!$ClangCl) {
    $ClangCl = @((Get-Command clang-cl.exe -ErrorAction SilentlyContinue).Source,
        "$vs/VC/Tools/Llvm/x64/bin/clang-cl.exe",
        "$env:ProgramFiles/LLVM/bin/clang-cl.exe",
        "$env:ProgramFiles/Huawei/DevEco Studio/sdk/default/openharmony/native/llvm/bin/clang-cl.exe"
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
}
if (!$ClangCl) {throw "Install LLVM or provide -ClangCl <path to clang-cl.exe>."}
$env:CC = $env:CXX = (Resolve-Path -LiteralPath $ClangCl).Path
cmake.exe -S "$root/sim" -B $out -G Ninja "-DWATCH_LVGL=$lv" -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) {throw "CMake configure failed"}
$targets = @("Watch206")
if ($Legacy) {$targets += "Watch206Legacy"}
cmake.exe --build $out --parallel $Jobs --target @targets
if ($LASTEXITCODE) {throw "Simulator build failed. Close any running copy before rebuilding."}
if ($Run) {Start-Process -FilePath "$out/Watch206.exe" -WorkingDirectory $out}
