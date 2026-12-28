param([switch]$TextOnly)
# Run after installing lv_font_conv 1.5.3 under local/fonttools.
$ErrorActionPreference="Stop"
Push-Location "$PSScriptRoot/.."
try {
  $font='local/NotoSansCJKsc-Medium.otf'
  if(!(Test-Path $font)){
    curl.exe -fsSL https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Medium.otf -o $font
  }
  if((Get-FileHash $font).Hash -ne 'CA094F6B0001FB048CA39DDD797A0CDB0179E1E55C6561E111C49C3E6A61D7B7'){throw 'Unexpected Noto medium font'}
  $base="local/lvgl-9.5.0/scripts/built_in_font"
  $sym="°…—↑✓一二三四五六日周月步数活动计时器暂停开始继续重置返回设置连接已未完成进行中等待确认剩余额度任务编译固件上次更新分钟前刚刚目标今日专注倒秒模拟状态表盘屏幕提醒亮度通知收到条来自当前本地消息无数据使用窗口小时总计距离千米卡路里每日达成训练行走点按查看每在运行离线工作区结束再来分钟手表天累计步数点此切换演示断开电量脉动星轨留白霓虹选择应用编辑组件左侧右侧顶部底部上方下方取消保存自定义长按更换轻触当前使用中表盘中心打开列表今日进度返回样式配色切换完成目标专注剩余系统简约数字模拟此处可调整顺序空关闭时钟更改拖动添加任务显示每日管理器已选第项数据表盘配置恢复默认重置保存失败可用短按预览点选点击"
  $sources=Get-ChildItem ui -File | Where-Object Name -Match '^(?!watch_\d|dial_\d|metric_\d|card_\d).*\.(c|h|inc)$'
  $chars = (Get-Content -Raw -Encoding utf8 -Path ($sources.FullName + @('sim/desktop.c','sim/ancs.h'))) -join ''
  $sym += ([regex]::Matches($chars,'[\u3000-\u9fff\uff01-\uffef]') | ForEach-Object Value | Sort-Object -Unique) -join ''
  $node=if(Test-Path local/node-v22.14.0-win-x64/node.exe){"local/node-v22.14.0-win-x64/node.exe"}else{"node"}
  $sizes=if($TextOnly){17,22}else{17,22,34,82,108}
  foreach($s in $sizes){
    $params=@('--font',"$base/Montserrat-Medium.ttf",'-r','0x20-0x7e')
    if($s -gt 34){$params=@('--font',"$base/Montserrat-Medium.ttf",'-r','0x30-0x3a')}
    if($s -lt 34){$params+=@('--font','local/NotoSansCJKsc-Medium.otf','--symbols',$sym)}
    & $node local/fonttools/node_modules/lv_font_conv/lv_font_conv.js --size $s --bpp 4 --format lvgl --no-compress --lv-include lvgl.h @params -o "ui/watch_$s.c"
    if($LASTEXITCODE){throw 'Font conversion failed'}
  }
  & $node local/fonttools/node_modules/lv_font_conv/lv_font_conv.js --size 28 --bpp 4 --format lvgl --no-compress --lv-include lvgl.h --font "$base/Montserrat-Medium.ttf" -r '0x2c-0x2d,0x30-0x39,0x43,0xb0' -o "ui/metric_28.c"
  if($LASTEXITCODE){throw 'Mono data font conversion failed'}
  foreach($s in 17,31){
    $params=@('--font','local/lvgl-9.5.0/tests/src/test_files/fonts/Montserrat-Bold.ttf','-r','0x20,0x2c-0x2d,0x30-0x3a')
    if($s -eq 31){$params+=@('--font','local/NotoSansCJKsc-Medium.otf','--symbols','—未知运行中等待用户失败已完成断开数据过期日')}
    & $node local/fonttools/node_modules/lv_font_conv/lv_font_conv.js --size $s --bpp 4 --format lvgl --no-compress --lv-include lvgl.h @params -o "ui/metric_$s.c"
    if($LASTEXITCODE){throw 'Metric font conversion failed'}
  }
  if($TextOnly){return}
  foreach($s in 48,102,126,150){
    $range=if($s -eq 48){'0x2c,0x30-0x3a'}else{'0x30-0x3a'}
    & $node local/fonttools/node_modules/lv_font_conv/lv_font_conv.js --size $s --bpp 4 --format lvgl --no-compress --lv-include lvgl.h --font local/lvgl-9.5.0/tests/src/test_files/fonts/Montserrat-Bold.ttf -r $range -o "ui/dial_$s.c"
    if($LASTEXITCODE){throw 'Digit conversion failed'}
  }
  $dial = Get-Content ui/dial_126.c -Raw
  $dial.Replace('box_h = 70, .ofs_x = 4, .ofs_y = -1','box_h = 70, .ofs_x = 4, .ofs_y = 9') | Set-Content ui/dial_126.c -NoNewline -Encoding utf8
  Copy-Item "$base/font_license/Montserrat/OFL.txt" ui/Montserrat-OFL.txt
  Copy-Item "$base/font_license/SourceHanSansSC/LICENSE.txt" ui/SourceHanSansSC-LICENSE.txt
} finally {Pop-Location}
