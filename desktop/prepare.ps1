# Optional Windows desktop dependencies, no service installation.
param(
    [string]$Lab = (Join-Path $PSScriptRoot '..\lab'),
    [string]$FromCache
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Lab) { throw 'Choose a new -Lab path. Existing files are never overwritten.' }
if ($FromCache) { $FromCache = (Resolve-Path -LiteralPath $FromCache).Path }
$folder = New-Item -ItemType Directory -Path $Lab
function Get-ProbeDependency([string]$Name,[string]$Url,[string]$Sha) {
    if ($FromCache) {
        Copy-Item -LiteralPath (Join-Path $FromCache $Name) -Destination $Name
    } else {
        curl.exe --proto '=https' --proto-redir '=https' --fail --silent --show-error --location --max-time 180 -o $Name $Url
        if ($LASTEXITCODE) { throw "Download failed for $Name" }
    }
    if ((Get-FileHash -LiteralPath $Name).Hash -ne $Sha) { throw "Digest mismatch for $Name" }
}
Push-Location -LiteralPath $folder.FullName
try {
    Get-ProbeDependency mosq.exe 'https://mosquitto.org/files/binary/win64/mosquitto-2.1.4-install-windows-x64.exe' '034017C8F8E3B5B86BDBD971F6C5184370311058E4DE7B96A0F10204BBB9E7C8'
    Get-ProbeDependency 7zip.tgz 'https://registry.npmjs.org/7zip-bin/-/7zip-bin-5.2.0.tgz' '04F9738EE00BE8BE53F5D06254A9E6E4B5117B17F8B74058477D870E62764A7D'
    Get-ProbeDependency full7.exe 'https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe' '9B697F65ECC2D9B0152F5EE96D72DDE522A7827690349D9307935DACF40F42EC'
    Get-ProbeDependency paho.whl 'https://files.pythonhosted.org/packages/c4/cb/00451c3cf31790287768bb12c6bec834f5d292eaf3022afc88e14b8afc94/paho_mqtt-2.1.0-py3-none-any.whl' '6DB9BA9B34ED5BC6B6E3812718C7E06E2FD7444540DF2455D2C51BD58808FEEE'
    tar.exe -xf 7zip.tgz package/win/x64/7za.exe
    if ($LASTEXITCODE) { throw '7za archive' }
    .\package\win\x64\7za.exe x full7.exe -ofull 7z.exe 7z.dll | Out-Null
    if ($LASTEXITCODE) { throw '7-Zip archive' }
    .\full\7z.exe e mosq.exe -obroker mosquitto.exe mosquitto_passwd.exe '*.dll' | Out-Null
    if ($LASTEXITCODE) { throw 'Mosquitto archive' }
    Write-Output "Ready $($folder.FullName)"
} finally { Pop-Location }
