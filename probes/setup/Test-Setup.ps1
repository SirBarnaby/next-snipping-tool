# Installs the app for real, puts a newer version in its place, refuses an older one and removes it.
# It changes the PC that it runs on, so it runs only on a machine of GitHub's that is thrown away
# afterwards, or in Windows Sandbox.
#
#   .\Test-Setup.ps1 <folder with the build>
param([Parameter(Mandatory)][string]$Build, [string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$isThrownAway = ($env:GITHUB_ACTIONS -eq 'true' -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted') -or $env:USERNAME -eq 'WDAGUtilityAccount'
if (-not $isThrownAway) { throw 'This installs the app, so it runs only on a machine that is thrown away afterwards.' }

$failures = 0
function Expect([bool]$Holds, [string]$What) {
    if (-not $Holds) { $script:failures++ }
    '  {0}  {1}' -f $(if ($Holds) { 'pass' } else { 'FAIL' }), $What | Out-Host
}
function Wait-For([scriptblock]$Holds, [int]$Seconds = 20) {
    for ($i = 0; $i -lt $Seconds * 10; $i++) { if (& $Holds) { return $true }; Start-Sleep -Milliseconds 100 }
    return $false
}
function Invoke-Setup([string]$How, [string]$File) {
    $log = Join-Path $Build 'setup.log'
    $process = Start-Process msiexec.exe -ArgumentList $How, "`"$File`"", '/qn', '/l*v', "`"$log`"" -PassThru -Wait
    if ($process.ExitCode -ne 0) { Get-Content $log | Select-String 'Return value 3|Error|1720|1721|1722' | Select-Object -First 20 | Out-Host }
    return $process.ExitCode
}
$setup = (Get-ChildItem (Join-Path $Build $Configuration) -Filter '*Setup.msi').FullName
$name = (Split-Path $setup -Leaf) -replace ' Setup\.msi$', ''
$folder = "$env:LOCALAPPDATA\Programs\$name"
$program = "$folder\Snipping.exe"
$start = "$([Environment]::GetFolderPath('Programs'))\$name.lnk"
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
function Get-Running { Get-Process Snipping -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $program } }
# As Windows' settings list it
function Get-Listed { Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue | Where-Object { $_.PSObject.Properties['DisplayName'] -and $_.DisplayName -eq $name } }
function Test-SignIn { $null -ne (Get-Item $run -ErrorAction SilentlyContinue) -and (Get-Item $run).GetValueNames() -contains 'Snipping' }

'Installing'
Expect ((Invoke-Setup '/i' $setup) -eq 0) 'it installs'
Expect (Test-Path $program) 'the program is in the folder for programs of one person'
Expect (Test-Path $start) 'it is in Start'
Expect (@(Get-Listed).Count -eq 1) "Windows' settings list it once"
Expect (Wait-For { Get-Running }) 'it runs'
Expect (Wait-For { Test-SignIn }) 'and will again after signing in'
$first = @(Get-Running).Id

'A newer version'
$newer = Join-Path $Build 'newer.msi'
& (Join-Path $Build "setup\$Configuration\MakeSetup.exe") (Join-Path $Build "$Configuration\Snipping.exe") "$PSScriptRoot\..\..\src\app\App.ico" $newer '99.0.0'
New-Item 'HKCU:\Software\Snipping\Test' -Force | Out-Null  # stands for what a person has set
Expect ((Invoke-Setup '/i' $newer) -eq 0) 'it installs over the one before'
Expect (@(Get-Listed).Count -eq 1 -and (Get-Listed).DisplayVersion -eq '99.0.0') 'only the new one is listed'
Expect (Wait-For { $now = @(Get-Running).Id; $now.Count -eq 1 -and $now -ne $first }) 'it runs again'
Expect ((Test-SignIn) -and (Test-Path 'HKCU:\Software\Snipping\Test')) 'the settings are still there'

'An older version'
Expect ((Invoke-Setup '/i' $setup) -ne 0) 'it is refused'
Expect ((Get-Listed).DisplayVersion -eq '99.0.0' -and (Test-Path $program)) 'and the newer one stays'

'Removing'
$pictures = [Environment]::GetFolderPath('MyPictures')
New-Item -ItemType Directory -Force "$pictures\Screenshots" | Out-Null
Set-Content "$pictures\Screenshots\Screenshot of mine.png" 'mine'
Expect ((Invoke-Setup '/x' $newer) -eq 0) 'it goes'
Expect (-not (Get-Running)) 'it no longer runs'
Expect (-not (Test-Path $folder)) 'its folder is gone'
Expect (-not (Test-Path $start)) 'it is gone from Start'
Expect (@(Get-Listed).Count -eq 0) "and from Windows' settings"
Expect (-not (Test-SignIn)) 'it no longer starts at sign-in'
Expect (-not (Test-Path 'HKCU:\Software\Classes\Directory\shell\SnippingSaveHere')) 'it is gone from the menu of File Explorer'
Expect (-not (Test-Path 'HKCU:\Software\Snipping')) 'its settings are gone'
Expect (-not (Test-Path "$env:LOCALAPPDATA\Snipping")) 'so are its own files'
Expect (Test-Path "$pictures\Screenshots\Screenshot of mine.png") 'and saved snips are still there'
"$failures failed"
exit $(if ($failures) { 1 } else { 0 })
