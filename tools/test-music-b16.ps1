param([string]$SdkRoot='')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try {
    if(!$SdkRoot){$SdkRoot='local'}
    $compiler="$SdkRoot/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe"
    $lib="$SdkRoot/runs/B14-ui/desktop/lvgl/lib/liblvgl.a"
    $music=(Get-ChildItem music -Filter '*.c').FullName
    $ui=(Get-ChildItem ui -Filter '*.c').FullName
    $motion=@('idf/main/motion/daily.c','idf/main/motion/gesture_font.c','idf/main/motion/aos_step_detect.c')
    $argsCommon=@('-DWATCH206_MUSIC=1','-DWATCH206_WIRELESS=1','-DWATCH206_IOS=1','-DLV_CONF_INCLUDE_SIMPLE','-Isim','-Iui','-Imusic',"-I$SdkRoot/lvgl-9.5.0",'mcpwatch/wrist_21.c')
    & $compiler @argsCommon -DWATCH206_DAILY=1 -Iidf/main/motion tools/test_wrist.c @ui @motion @music $lib -o local/tf-wrist.exe
    if($LASTEXITCODE){throw 'Wrist build failed'}
    & ./local/tf-wrist.exe
    if($LASTEXITCODE){throw 'Wrist regression failed'}
    $ui=$ui | Where-Object {$_ -notlike '*\shell.c'}
    & $compiler @argsCommon tools/test_wireless_ui.c @ui @music $lib -o local/tf-wireless.exe
    if($LASTEXITCODE){throw 'Wireless build failed'}
    & ./local/tf-wireless.exe
    if($LASTEXITCODE){throw 'Wireless regression failed'}
} finally {Pop-Location}
