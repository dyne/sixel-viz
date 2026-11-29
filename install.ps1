# Compatibility entry point for the original GitHub installation URL.
$ErrorActionPreference = 'Stop'
$installer = Join-Path ([IO.Path]::GetTempPath()) ("sixel-viz-{0}.ps1" -f [guid]::NewGuid())
try {
    Invoke-WebRequest -UseBasicParsing 'https://dyne.org/sixel-viz/install.ps1' -OutFile $installer
    & $installer
} finally {
    if (Test-Path -LiteralPath $installer) { Remove-Item -LiteralPath $installer -Force }
}
