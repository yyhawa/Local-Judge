param(
    [string]$InnoSetupCompiler,
    [switch]$Lite
)

$ErrorActionPreference = 'Stop'
if (-not $InnoSetupCompiler) {
    $portableCompiler = Join-Path $PSScriptRoot 'build/installer-tools/InnoSetup/ISCC.exe'
    if (Test-Path -LiteralPath $portableCompiler -PathType Leaf) { $InnoSetupCompiler = $portableCompiler }
}
if (-not $InnoSetupCompiler) {
    $compilerOnPath = Get-Command ISCC.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($compilerOnPath) { $InnoSetupCompiler = $compilerOnPath.Source }
}
if (-not $InnoSetupCompiler) {
    foreach ($base in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        if (-not $base) { continue }
        foreach ($version in @('7', '6')) {
            $candidate = Join-Path $base "Inno Setup $version/ISCC.exe"
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $InnoSetupCompiler = $candidate
                break
            }
        }
        if ($InnoSetupCompiler) { break }
    }
}
if (-not $InnoSetupCompiler) {
    throw 'Inno Setup 6.5 or newer is required. Pass the path to ISCC.exe with -InnoSetupCompiler.'
}
$compiler = (Resolve-Path -LiteralPath $InnoSetupCompiler).Path
$windowsPowerShell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
& $windowsPowerShell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exampleFiles = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'examples') -Filter '*.json' -File | Sort-Object Name)
if (!$exampleFiles.Count) { throw 'No example problems found.' }
$seedStatements = @("INSERT INTO collections(id,name) VALUES(1,'Sample Problems');")
foreach ($file in $exampleFiles) {
    $document = [IO.File]::ReadAllText($file.FullName)
    $problem = ConvertFrom-Json -InputObject $document
    $title = $problem.title.Replace("'", "''")
    $difficulty = [int][Math]::Round($problem.difficulty * 100)
    $document = $document.Replace("'", "''")
    $seedStatements += "INSERT INTO problems(collection,title,document,difficulty) VALUES(1,'$title','$document',$difficulty);"
}
$seedPath = Join-Path $PSScriptRoot 'build/demo-library.sql'
[IO.File]::WriteAllLines($seedPath, [string[]]$seedStatements, [Text.UTF8Encoding]::new($false))

$compilerArgs = @('/Qp')
if ($Lite) { $compilerArgs += '/DLJLite=1' }
& $compiler @compilerArgs (Join-Path $PSScriptRoot 'installer/installer.iss')
exit $LASTEXITCODE
