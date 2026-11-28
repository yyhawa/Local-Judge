$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force (Join-Path $PSScriptRoot 'build') | Out-Null
$toolBin = Join-Path $PSScriptRoot 'toolchains/mingw64/bin'
$env:Path = "$toolBin;$env:Path"
Push-Location $PSScriptRoot
try {
    & (Join-Path $toolBin 'mingw32-make.exe') -j2
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
