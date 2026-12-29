$ErrorActionPreference="Stop"
Push-Location $PSScriptRoot
try {
    $deps = if($env:WATCH206_DEPS){$env:WATCH206_DEPS}else{'../local'}
    New-Item -ItemType Directory -Force ../local | Out-Null
    & "$deps/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe" -O2 -shared compare.c -o steps.dll
    if($LASTEXITCODE){throw "DLL build failed"}
    & "$deps/pyidf/Scripts/python.exe" -B -X utf8 test_lab.py
    if($LASTEXITCODE){throw "Tests failed"}
}finally{Pop-Location}
