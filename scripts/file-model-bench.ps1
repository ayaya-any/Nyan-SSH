param(
    [string]$QtRoot = 'D:\Qt\6.12.0\msvc2022_64',
    [string]$OpenSslRoot = $env:OPENSSL_ROOT_DIR,
    [switch]$SkipBuild,
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$BenchArgs
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $root 'build\Release'

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration Release -QtRoot $QtRoot `
        -OpenSslRoot $OpenSslRoot -SkipTests -SkipDeploy
}

$env:PATH = "$QtRoot\bin;$env:PATH"
if ($OpenSslRoot) { $env:PATH = "$OpenSslRoot\bin;$env:PATH" }
$env:QT_PLUGIN_PATH = "$QtRoot\plugins"
$env:QT_QPA_PLATFORM = ''

$exe = Join-Path $buildDir 'nyan_file_model_bench.exe'
if (-not (Test-Path $exe)) { throw "Benchmark executable not found: $exe" }
& $exe @BenchArgs
exit $LASTEXITCODE
