# Runs one of the built test programs in Windows Sandbox and shows its results.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^\w+$')][string]$Program,
    [int]$TimeoutSeconds = 420
)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
$programs = Join-Path $root 'build\probes\Release'
$results = Join-Path $root 'results'
if (-not (Test-Path (Join-Path $programs "$Program.exe"))) { throw "$Program is not built. Run .\Build.ps1 first." }
if (-not (Test-Path "$env:WINDIR\System32\WindowsSandbox.exe")) { throw 'Windows Sandbox is not turned on, or the PC has not been restarted since.' }
if (Get-Process 'WindowsSandbox*' -ErrorAction SilentlyContinue) { throw 'A Sandbox is already open.' }

New-Item -ItemType Directory -Force $results | Out-Null
$result = Join-Path $results "$Program.txt"
if (Test-Path $result) { Remove-Item $result }
$configuration = Join-Path $results "$Program.wsb"
@"
<Configuration>
  <Networking>Disable</Networking>
  <ClipboardRedirection>Disable</ClipboardRedirection>
  <AudioInput>Disable</AudioInput>
  <VideoInput>Disable</VideoInput>
  <PrinterRedirection>Disable</PrinterRedirection>
  <MappedFolders>
    <MappedFolder><HostFolder>$programs</HostFolder><SandboxFolder>C:\Programs</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>
    <MappedFolder><HostFolder>$results</HostFolder><SandboxFolder>C:\Results</SandboxFolder><ReadOnly>false</ReadOnly></MappedFolder>
  </MappedFolders>
  <LogonCommand><Command>cmd.exe /c "C:\Programs\$Program.exe C:\Results\$Program.txt &amp; shutdown /s /t 5"</Command></LogonCommand>
</Configuration>
"@ | Set-Content -Encoding utf8 $configuration
Start-Process $configuration

$end = (Get-Date).AddSeconds($TimeoutSeconds)
do {
    Start-Sleep -Seconds 2
    $finished = (Test-Path $result) -and ((Get-Content $result -Tail 1 -ErrorAction SilentlyContinue) -eq 'done')
} until ($finished -or (Get-Date) -gt $end)
if (Test-Path $result) { Get-Content $result }
if (-not $finished) { throw "$Program did not finish within $TimeoutSeconds seconds." }
