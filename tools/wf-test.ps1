param([string]$Deps="$PSScriptRoot/../local")
$ErrorActionPreference='Stop'
$cc=(Resolve-Path -LiteralPath "$Deps/llvm-mingw-20250613-ucrt-x86_64/bin").Path
Push-Location "$PSScriptRoot/.."
try {
New-Item -ItemType Directory -Force local | Out-Null
'<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"><application xmlns="urn:schemas-microsoft-com:asm.v3"><windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage></windowsSettings></application></assembly>' | Set-Content local/wf.manifest -Encoding ascii
'1 24 "wf.manifest"'|Set-Content local/wf.rc -Encoding ascii
(Get-Content transfer/radio.inc | Where-Object {$_ -notmatch '^#include'})|Set-Content local/radio-test.inc -Encoding utf8
& "$cc/clang.exe" -O1 -Imusic -Ilocal tools/wf-radio.c -o local/wf-radio.exe
if($LASTEXITCODE){throw 'radio compile'}
& ./local/wf-radio.exe
if($LASTEXITCODE){throw 'radio regression'}
$src=Get-Content transfer/http.c -Raw
$src.Substring($src.IndexOf('static httpd_handle_t'),$src.IndexOf('bool wf_shutdown(')-$src.IndexOf('static httpd_handle_t')) |Set-Content local/auth-test.inc -Encoding utf8
& "$cc/clang.exe" -O1 -Imusic -Itransfer -Ilocal tools/wf-auth.c -o local/wf-auth.exe
if($LASTEXITCODE){throw 'http compile'}
& ./local/wf-auth.exe
if($LASTEXITCODE){throw 'http regression'}
Push-Location local
try{& "$cc/windres.exe" wf.rc -O coff -o wf-res.o; if($LASTEXITCODE){throw "manifest compile"}}finally{Pop-Location}
& "$cc/clang.exe" -O2 tools/wf-host.c transfer/storage.c local/wf-res.o -o local/wf.exe
if($LASTEXITCODE){throw 'host compile'}
node tools/wf-test.cjs
if($LASTEXITCODE){throw 'Web regression'}
}finally{Pop-Location}
