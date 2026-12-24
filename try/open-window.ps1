# Setup while the app has the window for choosing a folder open.
$build = "$PWD\build"
$setup = (Get-ChildItem "$build\Release" -Filter '*Setup.msi').FullName
$name = (Split-Path $setup -Leaf) -replace ' Setup\.msi$', ''
$program = "$env:LOCALAPPDATA\Programs\$name\Snipping.exe"
$newer = "$build\newer.msi"
$newest = "$build\newest.msi"
& "$build\setup\Release\MakeSetup.exe" "$build\Release\Snipping.exe" src\app\App.ico $newer '98.0.0'
& "$build\setup\Release\MakeSetup.exe" "$build\Release\Snipping.exe" src\app\App.ico $newest '99.0.0'
New-Item -ItemType Directory -Force open | Out-Null
function Tell {
    "  listed: $((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue | Where-Object { $_.PSObject.Properties['DisplayName'] -and $_.DisplayName -eq $name }).DisplayVersion -join ', ')"
    "  the program is there: $(Test-Path $program), its folder: $(Test-Path (Split-Path $program))"
    "  running: $((Get-Process Snipping -ErrorAction SilentlyContinue | ForEach-Object { "$($_.Id) $($_.Path)" }) -join ', ')"
    $left = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager' -ErrorAction SilentlyContinue).PendingFileRenameOperations
    "  waits for a restart: $($left -join ' | ')"
    "  own files: $((Get-ChildItem "$env:LOCALAPPDATA\Snipping" -Recurse -ErrorAction SilentlyContinue).FullName -join ', ')"
}
function Install([string]$File) {
    $setsUp = Start-Process msiexec.exe -ArgumentList "/i `"$File`" /qn" -PassThru -Wait
    "installing $(Split-Path $File -Leaf): $($setsUp.ExitCode)"
    Start-Sleep 5
}
function Try-It([string]$What, [string]$Command, [int]$ClosesAfter) {
    ''
    "==== $What"
    $env:SETUP_NAME = $What
    $env:SETUP_COMMAND = "$Command /l*v `"$PWD\open\$What.log`""
    $env:CLOSES_AFTER = $ClosesAfter
    & build\probes\Release\OpenJourney.exe "open\$What" $program
    Tell
    Get-Content "open\$What.log" -ErrorAction SilentlyContinue | Select-String 'Action start.*(EndIt|InstallValidate|RemoveFiles|InstallFiles|InstallFinalize)|Action ended.*(EndIt|InstallValidate|RemoveFiles|InstallFiles|InstallFinalize)|in use|being held|restart|reboot|Return value 3|1603|1610|1611|3010|RESTART MANAGER|RestartManager' | Select-Object -First 60 | ForEach-Object { "    $($_.Line)" }
}
Install $setup
Try-It 'Update, closed after 20 s' "msiexec.exe /i `"$newer`" /qb" 20
Tell
Install $newer
Try-It 'Update, stays open' "msiexec.exe /i `"$newest`" /qb" 0
Install $newest
Try-It 'Removal, closed after 20 s' "msiexec.exe /x `"$newest`" /qb" 20
Install $newest
Try-It 'Removal, stays open' "msiexec.exe /x `"$newest`" /qb" 0
Install $newest
Try-It 'Silent removal, stays open' "msiexec.exe /x `"$newest`" /qn" 0
Get-ChildItem open -Filter *.log | Remove-Item
exit 0
