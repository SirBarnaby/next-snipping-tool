# Installs the app, looks at what starts it, and lets Explorer do what it does at a sign-in.
$ErrorActionPreference = 'Stop'
$setup = (Get-ChildItem build\Release -Filter '*Setup.msi').FullName
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$approved = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run'
$program = "$env:LOCALAPPDATA\Programs\Snipping\Snipping.exe"
function Get-App { Get-CimInstance Win32_Process -Filter "Name = 'Snipping.exe'" | Where-Object ExecutablePath -eq $program }
function Show-App([string]$When) { "$When"; Get-App | ForEach-Object { "    process $($_.ProcessId), started $($_.CreationDate.ToString('HH:mm:ss')), parent $((Get-Process -Id $_.ParentProcessId -ErrorAction SilentlyContinue).Name): $($_.CommandLine)" } }

$process = Start-Process msiexec.exe -ArgumentList '/i', "`"$setup`"", '/qn' -PassThru -Wait
"setup ended with $($process.ExitCode)"
Start-Sleep 5
Show-App 'after setup'
"the entry: $((Get-ItemProperty $run).Snipping)"
"switched off in Task Manager: $($null -ne (Get-ItemProperty $approved -ErrorAction SilentlyContinue).Snipping)"

# What the settings say
& $program
Start-Sleep 8
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$root = [Windows.Automation.AutomationElement]::RootElement
$byName = [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::NameProperty, 'Snipping settings')
$window = $root.FindFirst('Children', $byName)
if ($window) {
    $window.FindAll('Descendants', [Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.Name -like 'Start when I sign in*' } |
        ForEach-Object { "the settings: $($_.Current.ControlType.ProgrammaticName) `"$($_.Current.Name)`"" }
} else { 'the settings are not there' }

# A sign-in as far as it goes without one: the program ends, Explorer starts anew and does its list.
Get-App | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
Get-Process Snipping -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 2
Show-App 'ended'
$session = (Get-Process -Id $PID).SessionId
$info = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\SessionInfo\$session"
Get-ChildItem $info -ErrorAction SilentlyContinue | ForEach-Object { "    $($_.Name)" }
Remove-Item "$info\StartupHasBeenRun" -Force -ErrorAction SilentlyContinue
"Explorer: $((Get-Process explorer -ErrorAction SilentlyContinue).Id)"
Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
Start-Sleep 3
if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe }
$began = Get-Date
while (-not (Get-App) -and ((Get-Date) - $began).TotalSeconds -lt 120) { Start-Sleep -Milliseconds 500 }
"after $([int]((Get-Date) - $began).TotalSeconds) s"
Show-App 'after Explorer has started anew'
Start-Sleep 5
$window = $root.FindFirst('Children', $byName)
"it opened a window: $($null -ne $window)"
exit 0
