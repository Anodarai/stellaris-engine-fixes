$ErrorActionPreference = 'Stop'
$build = Join-Path (Split-Path -Parent $PSScriptRoot) 'build/winmm'
New-Item -ItemType Directory -Force -Path $build | Out-Null
$reporter = Join-Path $build 'sef-crash-reporter.exe'
$compiler = Join-Path $env:SystemRoot 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ /warnaserror+ "/out:$reporter" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll (Join-Path $PSScriptRoot 'CrashReporter.cs') `
    (Join-Path $PSScriptRoot 'CrashReporterSelfTest.cs')
if ($LASTEXITCODE -ne 0) {
    throw 'Crash reporter build failed'
}
if ((Start-Process -FilePath $reporter -ArgumentList '--self-test' -PassThru -Wait -WindowStyle Hidden).ExitCode -ne 0) {
    throw 'Crash reporter self-test failed'
}
