param([ValidateRange(1,24)][int]$Jobs=8,[switch]$MCPWatch,[switch]$Voice,
      [switch]$Smooth,[switch]$FrameTest,[string]$ReferenceDir='',[switch]$Wireless,[switch]$Daily,[switch]$iPhone,[switch]$Music,[string]$SdkRoot='',
      [ValidateSet(40,60,80)][int]$QspiMHz=40,[ValidateSet(20,32,36,38,40,48,60)][int]$DmaRows=40,[switch]$PanelBlank,[switch]$AodLightSleep,[switch]$UnusedRails,[switch]$PanelSleep)
$ErrorActionPreference='Stop'
if($Music){$iPhone=$true}
if($iPhone){$Daily=$true;$Wireless=$true}
if($Daily){
    if($FrameTest -or $ReferenceDir){throw 'Daily uses live sources without frame tests'}
    $Smooth=$true
}
if($Wireless){
    if($FrameTest -or $ReferenceDir){throw 'Wireless requires the live sources and a non-test build'}
    $Smooth=$true
}
$root=(Resolve-Path "$PSScriptRoot/..").Path
$local="$root/local"
if(!$SdkRoot){$SdkRoot=$local}
$SdkRoot=(Resolve-Path -LiteralPath $SdkRoot).Path
if($ReferenceDir){
    $ReferenceDir=(Resolve-Path -LiteralPath $ReferenceDir).Path.Replace('\','/')
    foreach($file in 'wrist.inc','faces.c'){
        if(!(Test-Path -LiteralPath "$ReferenceDir/$file")){throw "Missing reference file $file"}
    }
}
$env:IDF_PATH="$SdkRoot/esp-idf-v5.5.5"
$env:IDF_TOOLS_PATH="$local/idf-tools"
$env:IDF_PYTHON_ENV_PATH=(Resolve-Path "$SdkRoot/pyidf").Path
$env:ESP_ROM_ELF_DIR=$SdkRoot
$env:ESP_IDF_VERSION="5.5.5"
$env:IDF_TARGET='esp32s3'
$env:IDF_VERSION='5.5.5'
$env:IDF_COMPONENT_CHECK_NEW_VERSION='0'
$env:PYTHONUTF8='1'
$env:IDF_COMPONENT_CACHE_PATH="$local/idf-cache"
$env:Path="$SdkRoot/pyidf/Scripts;$SdkRoot/xtensa-esp-elf/bin;$SdkRoot/cmake-3.31.6-windows-x86_64/bin;$SdkRoot;$env:Path"
New-Item -ItemType Directory -Force $env:IDF_TOOLS_PATH | Out-Null
Copy-Item "$SdkRoot/constraints.txt" "$env:IDF_TOOLS_PATH/espidf.constraints.v5.5.txt"
Push-Location "$root/idf"
try{
    $build="$local/build-s3"
    $extra=@('-D','WATCH206_MCP=OFF')
    if($Smooth -or $FrameTest){
        $profile=if($Smooth){'smooth'}else{'reference'}
        if($Wireless){$profile='wireless'}
        if($Daily){$profile+='-daily'}
        if($iPhone){$profile+='-ios'}
        if($Music){$profile+='-music'}
        if($FrameTest -and !$Smooth){$profile+='-test'}
        $build="$local/build-s3-$profile"
        $config="$local/$profile-sdkconfig"
        $cfg=Get-Content "$root/idf/sdkconfig"
        if($Smooth){
            # IDF regenerates legacy aliases from the selected options.
            $cfg=$cfg | Where-Object {$_ -notmatch '^(# )?CONFIG_(OPTIMIZATION_LEVEL_|COMPILER_OPTIMIZATION_(DEBUG|PERF|LEVEL_|DEFAULT)|ESP32S3_DEFAULT_CPU_FREQ|ESP_DEFAULT_CPU_FREQ|PM_ENABLE|FREERTOS_HZ|LV_DEF_REFR_PERIOD|LV_OS_|LV_USE_FREERTOS_TASK_NOTIFY|LV_DRAW_THREAD_)'}
            $cfg+=Get-Content "$root/idf/sdkconfig.smooth"
        }
        if($Wireless){
            $cfg=$cfg | Where-Object {$_ -notmatch '^(# )?CONFIG_BT_'}
            $cfg+=Get-Content "$root/idf/sdkconfig.wireless"
        }
        if($iPhone){
            $ios=Get-Content "$root/idf/sdkconfig.ios"
            $keys=$ios | ForEach-Object {($_ -split '=')[0]}
            $cfg=$cfg | Where-Object {(($_ -replace '^# ','') -split '[ =]')[0] -notin $keys}
            $cfg+=$ios
        }
        if($Music){
            $cfg=$cfg | Where-Object {$_ -notmatch '^(# )?CONFIG_(LV_USE_QRCODE|LWIP_TCP_WND_DEFAULT|LWIP_TCP_SND_BUF_DEFAULT|TCP_WND_DEFAULT|TCP_SND_BUF_DEFAULT|FATFS_LFN_|FATFS_MAX_LFN|FATFS_API_ENCODING_|BSP_SD_FORMAT_ON_MOUNT_FAIL)'}
            $cfg+=Get-Content "$root/idf/sdkconfig.music"
        }
        $cfg | Set-Content $config -Encoding ascii
        $extra=@('-D','WATCH206_MCP=ON','-D','WATCH206_VOICE=ON','-D',"SDKCONFIG=$config",
                 '-D',"WATCH206_REFERENCE_DIR=$ReferenceDir",
                 '-D',"WATCH206_WIRELESS=$([int]$Wireless.IsPresent)",
                 '-D',"WATCH206_SMOOTH=$([int]$Smooth.IsPresent)",'-D',"WATCH206_FRAME_TEST=$([int]$FrameTest.IsPresent)")
    }elseif($Voice){
        $build="$local/build-s3-voice"
        if(!(Test-Path "$local/voice-sdkconfig")){Copy-Item sdkconfig "$local/voice-sdkconfig"}
        $extra=@('-D','WATCH206_MCP=ON','-D','WATCH206_VOICE=ON','-D',"SDKCONFIG=$local/voice-sdkconfig")
    }elseif($MCPWatch){
        $build="$local/build-s3-mcp"
        if(!(Test-Path "$local/mcp-sdkconfig")){Copy-Item sdkconfig "$local/mcp-sdkconfig"}
        $extra=@('-D','WATCH206_MCP=ON','-D',"SDKCONFIG=$local/mcp-sdkconfig")
    }
    & "$SdkRoot/pyidf/Scripts/python.exe" "$env:IDF_PATH/tools/idf.py" -B $build -D IDF_TARGET=esp32s3 -D "WATCH206_IOS=$([int]$iPhone.IsPresent)" -D "WATCH206_DAILY=$([int]$Daily.IsPresent)" -D "WATCH206_MQTT=1" -D "WATCH206_MUSIC=$([int]$Music.IsPresent)" -D "WATCH206_QSPI_HZ=$($QspiMHz*1000000)" -D "WATCH206_DMA_ROWS=$DmaRows" -D "WATCH206_PANEL_BLANK=$([int]$PanelBlank.IsPresent)" -D "WATCH206_AOD_LIGHT_SLEEP=$([int]$AodLightSleep.IsPresent)" -D "WATCH206_UNUSED_RAILS=$([int]$UnusedRails.IsPresent)" -D "WATCH206_PANEL_SLEEP=$([int]$PanelSleep.IsPresent)" @extra reconfigure
    if($LASTEXITCODE){throw "idf.py build returned $LASTEXITCODE"}
    & "$SdkRoot/ninja.exe" -C $build -j $Jobs
    if($LASTEXITCODE){throw "Ninja returned $LASTEXITCODE"}
}finally{Pop-Location}
