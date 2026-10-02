[CmdletBinding()]
param([string]$GameRoot = 'D:\SteamLibrary\steamapps\common\Operation Lovecraft Fallen Doll Playtest')
$ErrorActionPreference = 'Stop'
$modName = 'fd_experiment_anywhere'
$root = [IO.Path]::GetFullPath($GameRoot).TrimEnd('\')
$mods = [IO.Path]::GetFullPath((Join-Path $root 'Paralogue\Binaries\Win64\ue4ss\Mods'))
$target = [IO.Path]::GetFullPath((Join-Path $mods $modName))
function Assert-PlainPath([string]$Path) {
    $walk = [IO.Path]::GetFullPath($Path)
    while ($walk) {
        if ((Test-Path -LiteralPath $walk) -and ((Get-Item -LiteralPath $walk -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw ('Refusing redirected path: ' + $walk) }
        $walk = [IO.Path]::GetDirectoryName($walk)
    }
}
Assert-PlainPath $target
$stateFile = Join-Path $target 'install-state.json'
if (!(Test-Path -LiteralPath $stateFile -PathType Leaf)) { throw 'No owned experiment placement Mod installation found.' }
$state = Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json
if ($state.mod_name -ne $modName -or $state.game_root -ne $root -or [IO.Path]::GetDirectoryName($target) -ne $mods -or
    (Resolve-Path -LiteralPath $target).ProviderPath -ne $target) { throw 'Owned installation or resolved target does not match.' }
foreach ($entry in Get-ChildItem -LiteralPath $target -Force -Recurse) {
    if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Owned Mod contains a redirected path; refusing recursive removal.' }
}
$exe = Join-Path $root 'Paralogue\Binaries\Win64\Paralogue-Win64-Shipping.exe'
$running = @(Get-CimInstance Win32_Process -Filter "Name = 'Paralogue-Win64-Shipping.exe'" | Where-Object { $_.ExecutablePath -eq $exe })
if ($running.Count -gt 0) { throw 'Close this game manually before uninstalling. Native callbacks remain active until the process exits.' }
$backupRoot = [IO.Path]::GetFullPath((Join-Path $root 'FDExperimentAnywhere-backups'))
Assert-PlainPath $backupRoot
$backup = Join-Path $backupRoot ('uninstall-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fffffff'))
New-Item -ItemType Directory -Path $backup -Force | Out-Null
Copy-Item -LiteralPath $target -Destination (Join-Path $backup $modName) -Recurse
# The absolute resolved target was verified as this exact owned Mod folder above.
Remove-Item -LiteralPath $target -Recurse -Force
Write-Output ('Removed experiment placement Mod. Logs and installation preserved in ' + $backup)
Write-Output 'Original placement checks return on the next manual launch.'
