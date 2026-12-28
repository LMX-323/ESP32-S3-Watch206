param([string]$Deps="$PSScriptRoot/../local",[string]$PC='')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try{
    $cc="$Deps/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe"
    $cj="$Deps/esp-idf-v5.5.5/components/json/cJSON"
    foreach($opt in 1,0){
        & $cc -std=c11 "-DMQ_ALLOW_SLEEP=$opt" -Iui -Iidf/main "-I$cj" tools/test_mq.c "$cj/cJSON.c" -o local/mq-test.exe
        if($LASTEXITCODE){throw "compile failed"}
        & ./local/mq-test.exe
        if($LASTEXITCODE){throw "protocol test failed"}
    }
    & "$Deps/pyidf/Scripts/python.exe" -B -I -X utf8 tools/test_mq_radio.py $Deps
    if($LASTEXITCODE){throw "Radio callbacks failed"}
    if($PC){
        & "$Deps/pyidf/Scripts/python.exe" -B -I -X utf8 tools/test_mq_pc.py $PC
        if($LASTEXITCODE){throw "PC interoperability failed"}
    }
}finally{Pop-Location}
