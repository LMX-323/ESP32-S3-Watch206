param([string]$Deps="$PSScriptRoot/../local")
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try {
    $compiler="$Deps/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe"
    $ui=(Get-ChildItem ui -Filter '*.c' | Where-Object Name -ne 'shell.c').FullName
    $lib="$Deps/runs/B14-ui/desktop/lvgl/lib/liblvgl.a"
    $src=(Get-ChildItem music -Filter "*.c").FullName
    & $compiler -Imusic -DWATCH206_MUSIC=1 @src -DWATCH206_IOS=1 -DWATCH206_DAILY=1 -Iidf/main/motion -DWATCH206_WIRELESS=1 -DWATCH206_MQTT=1 -DLV_CONF_INCLUDE_SIMPLE -Isim -Iui "-I$Deps/lvgl-9.5.0" tools/test_mq_ui.c @ui mcpwatch/wrist_21.c idf/main/motion/gesture_font.c idf/main/motion/daily.c idf/main/motion/aos_step_detect.c $lib -o local/test-mq-ui.exe
    if($LASTEXITCODE){throw 'Panel test compile failed'}
    & ./local/test-mq-ui.exe
    if($LASTEXITCODE){throw 'Panel test failed'}
    Add-Type -AssemblyName System.Drawing
    foreach($name in 'mq-panel','mq-choice','mq-codex','mq-settings','mq-details','mq-off','mq-confirm','mq-edit'){
        $bytes=[IO.File]::ReadAllBytes("$pwd/local/$name.raw")
        $bmp=[Drawing.Bitmap]::new(410,502,[Drawing.Imaging.PixelFormat]::Format16bppRgb565)
        $rect=[Drawing.Rectangle]::new(0,0,410,502)
        $data=$bmp.LockBits($rect,[Drawing.Imaging.ImageLockMode]::WriteOnly,$bmp.PixelFormat)
        [Runtime.InteropServices.Marshal]::Copy($bytes,0,$data.Scan0,$bytes.Length)
        $bmp.UnlockBits($data)
        $bmp.Save("$pwd/local/$name.png",[Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
    }
} finally { Pop-Location }
