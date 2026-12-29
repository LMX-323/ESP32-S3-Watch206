# Compact fixed vocabulary for the launcher and summary cards.
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try{
  python ui/inter.py
  if($LASTEXITCODE){throw 'Inter font preparation failed'}
  $node=if(Test-Path local/node-v22.14.0-win-x64/node.exe){"local/node-v22.14.0-win-x64/node.exe"}else{"node"}
  $font='local/NotoSansCJKsc-Bold.otf'
  if(!(Test-Path $font)){
    curl.exe -fsSL https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Bold.otf -o $font
  }
  if((Get-FileHash $font).Hash -ne 'B5F0D1A190A7F9B43C310A8850630AF12553DF32C4C050543F9059732D9B4C0A'){throw 'Unexpected Noto font'}
  $titles='今日活动计时器闹钟秒表番茄月历盘管理设置'
  $sub='目标步未开始进行中已暂停结束编译手表固件检查显示效果整理测试记录暂无数据上次更新仅一次每天工作日稍后提醒全部关闭秒表休息专注月…'
  foreach($size in 18,20,21){
    $chars=if($size -eq 18){$sub}else{$titles}
    & $node local/fonttools/node_modules/lv_font_conv/lv_font_conv.js --size $size --bpp 4 --format lvgl --no-compress --lv-include lvgl.h --font local/Inter-Semibold.ttf -r '0x20-0x7e' --font $font --symbols $chars -o "ui/card_$size.c"
    if($LASTEXITCODE){throw 'Card font conversion failed'}
  }
}finally{Pop-Location}
