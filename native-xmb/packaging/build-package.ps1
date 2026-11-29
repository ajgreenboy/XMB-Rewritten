param(
    [string]$OutputDirectory,
    [string]$PackageDirectory,
    [switch]$Zip,
    # Where a local build finds the pinned ViGEmBus installer instead of downloading it (see fetch-vigem-driver.ps1).
    [string]$DriverCache = $env:XMB_VIGEM_CACHE,
    [switch]$OfflineDriver
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)   # native-xmb/packaging -> repo root
if(-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'out\integration' }
if(-not $PackageDirectory) { $PackageDirectory = Join-Path $repoRoot 'dist\re-ps3' }

$exe = Join-Path $OutputDirectory 're-ps3-native.exe'
if(-not (Test-Path $exe)) { throw "No build at '$OutputDirectory' (re-ps3-native.exe missing). Run native-xmb\build.ps1 first." }

# Verify the build metadata still matches the executable and the sources before
# copying anything. A direct `cmake --build`/Ninja relink refreshes build-info.json
# (see CMakeLists.txt), but a stale or hand-edited file must never be packaged.
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'build-metadata.ps1')
$infoPath = Join-Path $OutputDirectory 'build-info.json'
if(-not (Test-Path -LiteralPath $infoPath -PathType Leaf)) {
    throw "No build-info.json at '$OutputDirectory'. Run native-xmb\build.ps1 first."
}
$info = $null
try {
    $info = Get-Content -LiteralPath $infoPath -Raw | ConvertFrom-Json
} catch {
    throw "build-info.json at '$infoPath' is not valid JSON. Rebuild with native-xmb\build.ps1 before packaging."
}
if(-not $info -or $info.schema -ne 'xmb-build/1') {
    throw "build-info.json at '$infoPath' has an unexpected schema (expected 'xmb-build/1'). Rebuild with native-xmb\build.ps1 before packaging."
}
if($info.executableSha256 -ne (Get-NativeSha256 -LiteralPath $exe)) {
    throw "build-info.json is stale: its executableSha256 does not match $exe. Rebuild with native-xmb\build.ps1 before packaging."
}
if($info.sourceFingerprint -ne (Get-NativeSourceFingerprint -ProjectRoot $repoRoot)) {
    throw "build-info.json is stale: its sourceFingerprint does not match the current sources. Rebuild with native-xmb\build.ps1 before packaging."
}

Write-Host "Packaging '$OutputDirectory' -> '$PackageDirectory'"
New-Item -ItemType Directory -Path $PackageDirectory -Force | Out-Null

# Copy the portable runtime (exes, Qt/FFmpeg DLLs, plugin folders) but none of the build leftovers: debug symbols (*.pdb; with
# -Zip they go to a separate re-ps3-symbols.zip, below), CMake/AutoMoc
# intermediates, the Rust untrusted-edge workspace (rust-edge\: cargo's target dir; the staticlib is linked into
# re-ps3-native.exe, so no Rust DLL is loaded at runtime), static libraries (ViGEmClient.lib and friends), the unit-test
# binaries, their stand-in executables and the dev-only frame extractor. Runtime helpers that stay: re-ps3-native,
# xmb-manager, xmb-updater, xmb-steam-client and xmb-gpu-profile (found next to the app via applicationDirPath(); the last
# one is Force VSync's NVIDIA driver helper, elevated only after the owner confirms in the XMB).
# robocopy exit codes 0-7 are success; 8+ are errors.
robocopy $OutputDirectory $PackageDirectory /E `
    /XD CMakeFiles '*_autogen' rust-edge .cmake .qt `
    /XF build.ninja .ninja_deps .ninja_log CMakeCache.txt cmake_install.cmake CTestTestfile.cmake '*.ilk' '*.lib' '*.exp' '*.obj' '*.a' '*.rsp' '*.pdb' `
        'xmb-*-tests.exe' 'xmb-*-tests.exe.manifest' 'xmb-*-standin.exe' 'xmb-*-standin.exe.manifest' `
        xmb-reference-frames.exe xmb-reference-frames.exe.manifest | Out-Null
if($LASTEXITCODE -ge 8) { throw "robocopy failed (exit code $LASTEXITCODE)." }
# 1-7 mean files were copied; clear it so a caller that exits with $LASTEXITCODE (GitHub Actions' pwsh
# steps do) doesn't report the copy as a failure.
$global:LASTEXITCODE = 0

# Force VSync's helper must be in the package: the Game Settings row elevates it from next to the app. It is part of the robocopy
# above (it matches none of the excluded patterns); this check turns a build that lacks it into a packaging failure.
if(-not (Test-Path -LiteralPath (Join-Path $PackageDirectory 'xmb-gpu-profile.exe') -PathType Leaf)) { throw 'xmb-gpu-profile.exe is missing from the build; not packaging.' }

# The launcher, watchdog, autostart and docs.
foreach($name in 'run-kiosk.ps1','watchdog.ps1','kiosk-launch.vbs','apply-update.ps1','install-autostart.ps1','repack-install.ps1','silence-gamebar-popup.ps1','README.md','xmb-config.example.json') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $PackageDirectory -Force
}

# Controller mode's driver (ViGEmBus), bundled but never committed: fetched from the URL pinned in vigem-driver.json (or the
# local cache) and verified by SHA-256 AND Authenticode signature. Any mismatch fails the whole package.
& (Join-Path $PSScriptRoot 'fetch-vigem-driver.ps1') -Destination (Join-Path $PackageDirectory 'drivers') -CacheDirectory $DriverCache -Offline:$OfflineDriver
if(-not $?) { throw 'The controller driver installer could not be fetched and verified; not packaging.' }
# Third-party notices (ViGEmClient MIT, ViGEmBus BSD-3-Clause, and the rest) ship with the app.
Copy-Item -LiteralPath (Join-Path (Split-Path -Parent $PSScriptRoot) 'THIRD-PARTY.md') -Destination (Join-Path $PackageDirectory 'THIRD-PARTY-NOTICES.md') -Force

Write-Host ''
Write-Host 'Packaged. Contents:'
Get-ChildItem -LiteralPath $PackageDirectory -File | Select-Object Name, @{n='KB';e={[math]::Round($_.Length/1KB)}} | Format-Table -AutoSize

if($Zip) {
    $zipPath = "$PackageDirectory.zip"
    if(Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path (Join-Path $PackageDirectory '*') -DestinationPath $zipPath
    Write-Host "Zipped to $zipPath"

    # The debug symbols stay out of the app package (re-ps3-native.pdb alone is about 100 MB) and ship as their own asset, so a
    # crash.log with raw addresses can still be symbolized later: unzip next to the exe that crashed, or use them in a debugger.
    $symbolsPath = Join-Path (Split-Path -Parent $PackageDirectory) 're-ps3-symbols.zip'
    if(Test-Path $symbolsPath) { Remove-Item $symbolsPath -Force }
    $pdbs = @(Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.pdb' -File)
    if($pdbs.Count -gt 0) {
        Compress-Archive -LiteralPath $pdbs.FullName -DestinationPath $symbolsPath -CompressionLevel Optimal
        Write-Host "Symbols zipped to $symbolsPath ($($pdbs.Count) file(s))"
    } else {
        Write-Host "No .pdb files in '$OutputDirectory'; no symbols zip."
    }
}
Write-Host ''
Write-Host 'Next: copy the folder to the HTPC, write xmb-config.json (firmware + data paths),'
Write-Host 'then run install-autostart.ps1 to register kiosk autostart. See packaging/README.md.'
