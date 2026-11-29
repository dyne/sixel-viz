$ErrorActionPreference = 'Stop'
if ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
    throw 'The Windows release requires x86-64.'
}

$asset = 'si-windows-x86_64.zip'
$url = 'https://github.com/dyne/sixel-viz/releases/latest/download'
$prefix = if ($env:SI_PREFIX) { $env:SI_PREFIX } else { Join-Path $env:LOCALAPPDATA 'sixel-viz' }
$temp = Join-Path $prefix ('.si-' + [guid]::NewGuid())
$zip = Join-Path $temp $asset
New-Item -ItemType Directory -Path $temp -Force | Out-Null
$installed = $false
try {
    $checksums = Join-Path $temp 'SHA256SUMS.txt'
    Invoke-WebRequest -UseBasicParsing -TimeoutSec 30 "$url/SHA256SUMS.txt" -OutFile $checksums
    Invoke-WebRequest -UseBasicParsing -TimeoutSec 180 "$url/$asset" -OutFile $zip
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
    if ((Get-Content -LiteralPath $checksums -Raw) -notmatch "(?m)^$hash[ \t]+$([regex]::Escape($asset))\r?$") {
        throw "SHA-256 verification failed for $asset."
    }

    $bundle = Join-Path $prefix 'current'
    $exe = Join-Path $bundle 'si.exe'
    $package = Join-Path $temp 'package'
    Expand-Archive -LiteralPath $zip -DestinationPath $package
    if (-not (Test-Path -LiteralPath (Join-Path $package 'si.exe') -PathType Leaf)) {
        throw "Missing si.exe in $asset."
    }
    [IO.File]::WriteAllText((Join-Path $package '.si-managed'), '')
    $lockPath = Join-Path $prefix '.install-lock'
    $lock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        $previous = Join-Path $temp 'previous'
        if (Test-Path -LiteralPath $bundle) {
            $item = Get-Item -LiteralPath $bundle -Force
            if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                -not (Test-Path -LiteralPath (Join-Path $bundle '.si-managed') -PathType Leaf)) {
                throw "Unrecognised installation at $bundle."
            }
            [IO.Directory]::Move($bundle, $previous)
        }
        try {
            [IO.Directory]::Move($package, $bundle)
        } catch {
            if ([IO.Directory]::Exists($previous)) { [IO.Directory]::Move($previous, $bundle) }
            throw
        }
        $installed = $true
        Get-ChildItem -LiteralPath $prefix -Directory | Where-Object {
            $_.Name -cmatch '^[0-9a-f]{64}$' -and
            -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
            (Test-Path -LiteralPath (Join-Path $_.FullName 'si.exe') -PathType Leaf)
        } | ForEach-Object {
            $old = $_.FullName
            $extra = Get-ChildItem -LiteralPath $old -Force | Where-Object {
                $_.PSIsContainer -or ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                ($_.Name -ne 'si.exe' -and $_.Extension -ne '.dll')
            }
            if (-not $extra) { Remove-Item -LiteralPath $old -Recurse -Force }
        }
        Write-Output "Installed $exe"
    } finally {
        $lock.Dispose()
    }
} finally {
    # Leave the previous installation available if a rollback failed.
    if ($installed -or -not (Test-Path -LiteralPath (Join-Path $temp 'previous'))) {
        Remove-Item -LiteralPath $temp -Recurse -Force
    }
}
