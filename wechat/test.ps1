$ErrorActionPreference = 'Stop'
$fx = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
Push-Location $PSScriptRoot
try {
    & ./build.ps1
    $dst = '../local/wechat-tests'
    New-Item -ItemType Directory -Force -Path $dst | Out-Null
    $refs = @("/r:$fx\WPF\UIAutomationClient.dll","/r:$fx\WPF\UIAutomationTypes.dll","/r:$fx\WPF\WindowsBase.dll")
    & "$fx\csc.exe" /nologo /codepage:65001 /define:FIXTURE "/out:$dst\TestUI.exe" @refs /r:System.Web.Extensions.dll Weixin.cs
    if ($LASTEXITCODE) { throw 'TestUI build failed' }
    & "$fx\csc.exe" /nologo /codepage:65001 "/out:$dst\MockChat.exe" @refs "/r:$fx\WPF\UIAutomationProvider.dll" "/r:$fx\WPF\PresentationFramework.dll" "/r:$fx\WPF\PresentationCore.dll" /r:System.Xaml.dll MockChat.cs
    if ($LASTEXITCODE) { throw 'MockChat build failed' }
    $deps = if($env:WATCH206_DEPS){$env:WATCH206_DEPS}else{'../local'}
    & "$deps/pyidf/Scripts/python.exe" -I -B -X utf8 test_relay.py
    if ($LASTEXITCODE) { throw 'Tests failed' }
} finally { Pop-Location }
