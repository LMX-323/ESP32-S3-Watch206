$ErrorActionPreference = 'Stop'
$fx = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
Push-Location $PSScriptRoot
try {
    & "$fx\csc.exe" /nologo /codepage:65001 /optimize+ /out:WeixinUI.exe "/r:$fx\WPF\UIAutomationClient.dll" "/r:$fx\WPF\UIAutomationTypes.dll" "/r:$fx\WPF\WindowsBase.dll" /r:System.Web.Extensions.dll Weixin.cs
    if ($LASTEXITCODE) { throw 'WeixinUI build failed' }
} finally { Pop-Location }
