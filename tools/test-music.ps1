param([string]$SdkRoot='', [switch]$CompileOnly)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try {
    if(!$SdkRoot){$SdkRoot='local'}
    $SdkRoot=(Resolve-Path $SdkRoot).Path
    $compiler="$SdkRoot/llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe"
    $lib="$SdkRoot/runs/B14-ui/desktop/lvgl/lib/liblvgl.a"
    $ui=(Get-ChildItem ui -Filter '*.c').FullName
    $src=(Get-ChildItem music -Filter '*.c').FullName
    $exe="$PWD/local/Watch206-TF.exe"
    & $compiler -O2 -DWATCH206_WIRELESS=1 -DWATCH206_IOS=1 -DWATCH206_DAILY=1 -DWATCH206_MQTT=1 -DWATCH206_MUSIC=1 -DLV_CONF_INCLUDE_SIMPLE `
        -Isim -Iui -Imusic -Iidf/main/motion "-I$SdkRoot/lvgl-9.5.0" sim/desktop.c sim/icons.c sim/dusk_test.c @ui @src `
        mcpwatch/wrist_21.c idf/main/motion/gesture_font.c idf/main/motion/daily.c `
        idf/main/motion/aos_step_detect.c $lib -lgdi32 -luser32 -mwindows -o $exe
    if($LASTEXITCODE){throw 'Music simulator compilation failed'}
    if($CompileOnly){return}
    $run=New-Item -ItemType Directory ("local/tf-test-"+(Get-Date -Format yyyyMMdd-HHmmss-fff))
    $python="$HOME/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe"
    & $python -B -c "import runpy,sys;sys.path.insert(0,'local/encoder');runpy.run_path('music/fixtures.py',run_name='__main__')" "$run/sdcard"
    if($LASTEXITCODE){throw 'Need lameenc 1.8.1 in local/encoder'}
    $before=Get-ChildItem "$run/sdcard" -File -Recurse | Get-FileHash
    $p=Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory $run -ArgumentList '--test-music' -PassThru -Wait
    Get-Content "$run/music-test.txt" -Tail 5
    if($p.ExitCode){throw "Music regression failed $($p.ExitCode)"}
    $after=Get-ChildItem "$run/sdcard" -File -Recurse | Get-FileHash
    if(Compare-Object $before $after -Property Path,Hash){throw 'Media changed'}
    Write-Output "PASS synthetic media unchanged $run"
    $p=Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory $run -ArgumentList '--test-music-seek' -PassThru -Wait
    if($p.ExitCode){throw "VBR PCM comparison failed $($p.ExitCode)"}
    Write-Output "PASS 440 s VBR MP3, 12 random seeks match linear PCM bit-for-bit"
    $edit=New-Item -ItemType Directory "$run/editor"
    Copy-Item -LiteralPath "$run/sdcard" -Destination "$edit/sdcard" -Recurse
    foreach($case in 'sheets','reopen'){
        if($case -eq 'reopen'){
            $queue=Get-ChildItem "$edit/sdcard/Playlists" -Filter '*.m3u8' | Select-Object -First 1
            $saved=Get-Content -LiteralPath $queue.FullName
            if($saved[1] -notlike '../Music/02*' -or $saved[2] -notlike '../Music/01*'){throw 'Unexpected M3U8 order'}
            Rename-Item -LiteralPath $queue.FullName -NewName '电脑编辑.m3u8'
            @('#EXTM3U',$saved[1],'../Music/missing.mp3',$saved[2]) | Set-Content -Encoding utf8BOM "$edit/sdcard/Playlists/电脑编辑.m3u8"
        }
        $p=Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory $edit -ArgumentList "--test-music-$case" -PassThru -Wait
        Get-Content "$edit/$case.txt" -Tail 3
        if($p.ExitCode){throw "Playlist $case failed $($p.ExitCode)"}
        Write-Output "PASS $case"
    }
    foreach($file in $before){
        $candidate=$file.Path.Replace("$run\sdcard","$edit\sdcard")
        if((Get-FileHash -LiteralPath $candidate).Hash -ne $file.Hash){throw 'Modified audio file'}
    }
    Write-Output 'PASS original card files unchanged after all playlist transactions'
    $bounds=New-Item -ItemType Directory "$run/bounds/sdcard"
    foreach($mode in 'empty','cap','move','restore'){
        if($mode -eq 'cap'){
            foreach($n in 1..135){New-Item -ItemType File "$bounds/$n.mp3" | Out-Null}
        }
        $p=Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory $bounds.Parent.FullName -ArgumentList "--test-music-$mode" -PassThru -Wait
        if($p.ExitCode){throw "Music $mode failed"}
        Write-Output "PASS music $mode"
    }
} finally {Pop-Location}
