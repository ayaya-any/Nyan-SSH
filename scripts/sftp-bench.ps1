param(
    [string]$QtRoot = 'D:\Qt\6.12.0\msvc2022_64',
    [string]$OpenSslRoot = $env:OPENSSL_ROOT_DIR,
    [int]$Port = 2222,
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $root 'build\Release'
$serverScript = Join-Path $root 'tests\server\test_ssh_server.py'
$serverProcess = $null

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration Release -QtRoot $QtRoot `
        -OpenSslRoot $OpenSslRoot -SkipTests -SkipDeploy
}

$env:PATH = "$QtRoot\bin;$env:PATH"
if ($OpenSslRoot) { $env:PATH = "$OpenSslRoot\bin;$env:PATH" }
$env:QT_PLUGIN_PATH = "$QtRoot\plugins"
$env:QT_QPA_PLATFORM = ''

$client = [System.Net.Sockets.TcpClient]::new()
try { $client.Connect('127.0.0.1', $Port); $running = $true } catch { $running = $false } finally { $client.Dispose() }
if (-not $running) {
    $serverProcess = Start-Process -FilePath 'python' -ArgumentList '-u', $serverScript, '--port', $Port `
        -PassThru -WindowStyle Hidden
    Start-Sleep -Milliseconds 800
}

try {
    $exe = Join-Path $buildDir 'nyan_sftp_bench.exe'
    if (-not (Test-Path $exe)) { throw "Benchmark executable not found: $exe" }
    & $exe --host 127.0.0.1 --port $Port
    exit $LASTEXITCODE
} finally {
    if ($serverProcess -and -not $serverProcess.HasExited) {
        Stop-Process -Id $serverProcess.Id -Force
    }
}
