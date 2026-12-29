param([Parameter(Mandatory)][string]$Csv)
$ErrorActionPreference='Stop'
$source=(Resolve-Path -LiteralPath $Csv).Path
Push-Location "$PSScriptRoot/.."
try{
    & ./local/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe -Wall -Wextra -Werror -Iidf/main/motion `
        tools/replay_steps.c idf/main/motion/daily.c idf/main/motion/aos_step_detect.c -o local/replay-steps.exe
    if($LASTEXITCODE){throw 'Daily step replay compilation failed'}
    Get-Content -LiteralPath $source | & ./local/replay-steps.exe
    if($LASTEXITCODE){throw 'Daily step replay failed'}
}finally{Pop-Location}
