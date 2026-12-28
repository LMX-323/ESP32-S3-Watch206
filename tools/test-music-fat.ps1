param([string]$SdkRoot='')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try{
    if(!$SdkRoot){$SdkRoot='local'}
    $compiler="$SdkRoot/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe"
    $fat="$SdkRoot/esp-idf-v5.5.5/components/fatfs/src"
    $cfg='local/build-s3-wireless-daily-ios-music/config'
    $inc='local/tf-fat-host'
    New-Item -ItemType Directory -Force "$inc/sys","$inc/freertos" | Out-Null
    "#define MIN(x,y) ((x)<(y)?(x):(y))`n#define MAX(x,y) ((x)>(y)?(x):(y))" | Set-Content "$inc/sys/param.h"
    '#define portTICK_PERIOD_MS 4' | Set-Content "$inc/freertos/FreeRTOS.h"
    '// Single-threaded host shim' | Set-Content "$inc/freertos/semphr.h"
    & $compiler "-I$cfg" "-I$inc" "-I$fat" "$fat/ff.c" "$fat/ffunicode.c" tools/test_music_fat.c -o "$inc/test-fat.exe"
    if($LASTEXITCODE){throw 'FAT test compilation failed'}
    $media=(Get-ChildItem 'local/tf-test-*' -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
    if(!$media){throw 'Run test-music.ps1 first'}
    & "$inc/test-fat.exe" "$media/sdcard/Z.WAV"
    if($LASTEXITCODE){throw 'FAT regression failed'}
} finally {Pop-Location}
