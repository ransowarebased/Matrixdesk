param(
    [Parameter(Mandatory = $true)][string]$InputExe,
    [string]$Python = 'python',
    [string]$VisualStudio = 'D:\Programacao\Visual Studio 2022'
)
$ErrorActionPreference = 'Stop'
$projectRoot = $PSScriptRoot
$buildDirectory = Join-Path $projectRoot 'builds'
New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null
$environmentCommand = '"' + (Join-Path $VisualStudio 'VC\Auxiliary\Build\vcvars32.bat') + '" >nul && set'
$environmentLines = & cmd.exe /d /s /c $environmentCommand
if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed.' }
foreach ($line in $environmentLines) {
    if ($line -match '^([^=]+)=(.*)$') {
        [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
    }
}
Push-Location $buildDirectory
try {
    $definitionArgument = '/DEF:' + (Join-Path $projectRoot 'src\MatrixUi.def')
    & cl.exe /nologo /LD /std:c++20 /permissive- /W4 /WX /EHsc /MT /O2 /utf-8 `
        (Join-Path $projectRoot 'src\MatrixUi.cpp') `
        /link $definitionArgument /OUT:MatrixUi.dll `
        user32.lib gdi32.lib gdiplus.lib comdlg32.lib shell32.lib comctl32.lib ole32.lib
    if ($LASTEXITCODE -ne 0) { throw 'MatrixUi compilation failed.' }
} finally {
    Pop-Location
}
& $Python (Join-Path $projectRoot 'tools\build.py') --input $InputExe --output $buildDirectory
if ($LASTEXITCODE -ne 0) { throw 'Matrixdesk binary construction failed.' }
