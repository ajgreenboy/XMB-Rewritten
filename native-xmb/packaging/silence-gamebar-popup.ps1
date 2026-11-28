<#
.SYNOPSIS
  Stops Windows asking "You'll need a new app to open this ms-gamebar link" when a controller's Guide/Xbox button
  (or Win+G) is pressed on a PC where the Xbox Game Bar app has been uninstalled.

.DESCRIPTION
  Uninstalling Game Bar (Microsoft.XboxGamingOverlay) leaves the ms-gamebar URL protocol registered with no handler, so
  Windows shows the "new app" dialog on every Guide press. This script registers a harmless no-op handler
  (rundll32.exe with no arguments) for ms-gamebar and ms-gamebarservices under HKCU\Software\Classes.

  - Does nothing when the Game Bar package is installed (a working Game Bar is left alone).
  - Idempotent: running it again changes nothing and says so.
  - HKCU only, no administrator rights. Only keys it creates or whose command is exactly its own are touched.
  - -Undo removes what this script created; a protocol key that has any other handler is never removed.

.PARAMETER Undo
  Remove the keys this script created.
.PARAMETER RegistryRoot
  Classes root to write under. Default HKCU:\Software\Classes. For tests, e.g. HKCU:\Software\XmbTest\Classes.
.PARAMETER SkipPackageCheck
  Apply even if the Game Bar package is installed. Test switch; use only with a non-default -RegistryRoot.
#>
[CmdletBinding()]
param(
    [switch]$Undo,
    [string]$RegistryRoot = 'HKCU:\Software\Classes',
    [switch]$SkipPackageCheck
)
$ErrorActionPreference = 'Stop'

if ($RegistryRoot -notmatch '^(HKCU:|HKEY_CURRENT_USER)') { throw "RegistryRoot must be under HKCU (got '$RegistryRoot')." }
if ($SkipPackageCheck -and $RegistryRoot -eq 'HKCU:\Software\Classes') {
    throw '-SkipPackageCheck is a test switch and needs a non-default -RegistryRoot.'
}

$handler = 'rundll32.exe'
$protocols = @(
    @{ Name = 'ms-gamebar';         Full = $true }
    @{ Name = 'ms-gamebarservices'; Full = $true }
)

function Get-Default([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    return (Get-Item -LiteralPath $path).GetValue('')
}

function Get-OwnState([string]$key) {
    # 'ours' when open\command default is exactly our handler, 'other' when something else is registered, 'none' otherwise.
    $cmd = Get-Default (Join-Path $key 'shell\open\command')
    if ($null -eq $cmd -or $cmd -eq '') { return 'none' }
    if ($cmd -eq $handler) { return 'ours' }
    return 'other'
}

if (-not $Undo -and -not $SkipPackageCheck) {
    $pkg = $null
    try { $pkg = Get-AppxPackage -Name 'Microsoft.XboxGamingOverlay' -ErrorAction Stop } catch { $pkg = $null }
    if ($pkg) {
        Write-Host "Game Bar (Microsoft.XboxGamingOverlay $($pkg.Version)) is installed; nothing to do."
        exit 0
    }
}

foreach ($p in $protocols) {
    $key = Join-Path $RegistryRoot $p.Name
    $cmdKey = Join-Path $key 'shell\open\command'
    $state = Get-OwnState $key

    if ($Undo) {
        if ($state -eq 'ours') {
            Remove-Item -LiteralPath $key -Recurse -Force
            Write-Host "Removed $($p.Name)."
        } elseif ($state -eq 'other') {
            Write-Host "Left $($p.Name) alone: it has a handler this script did not create."
        } else {
            Write-Host "$($p.Name): nothing to remove."
        }
        continue
    }

    if ($state -eq 'other') {
        Write-Host "$($p.Name): already has a handler; left alone."
        continue
    }

    $changed = $false
    if (-not (Test-Path -LiteralPath $key)) { New-Item -Path $key -Force | Out-Null; $changed = $true }
    if ($p.Full) {
        $item = Get-Item -LiteralPath $key
        if ($item.GetValue('') -ne "URL:$($p.Name)") { Set-Item -LiteralPath $key -Value "URL:$($p.Name)"; $changed = $true }
        if ($null -eq $item.GetValue('URL Protocol')) { New-ItemProperty -LiteralPath $key -Name 'URL Protocol' -Value '' -PropertyType String | Out-Null; $changed = $true }
    }
    if ($state -ne 'ours') {
        New-Item -Path $cmdKey -Force | Out-Null
        Set-Item -LiteralPath $cmdKey -Value $handler
        $changed = $true
    }
    if ($changed) { Write-Host "Registered a no-op handler for $($p.Name)." } else { Write-Host "$($p.Name): already set; no change." }
}
exit 0
