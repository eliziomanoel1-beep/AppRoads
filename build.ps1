# Compila o AppRoads. Uso (no PowerShell, dentro da pasta do projeto):
#   .\build.ps1
# O programa fica em build\AppRoads.exe

param([string]$BuildDir = 'build')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$out = Join-Path $root $BuildDir

# 1. Encontra o Visual Studio e carrega o ambiente do compilador C++ (64 bits)
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio não encontrado.' }
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'Visual Studio sem o compilador C++ instalado.' }
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
}

# 2. Encontra o Qt (versão mais nova instalada em C:\Qt)
$qt = Get-ChildItem 'C:\Qt' -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^6\.\d+' } |
    Sort-Object { [version]($_.Name -replace '[^\d\.].*$', '') } -Descending |
    ForEach-Object { Get-ChildItem $_.FullName -Directory -Filter 'msvc*_64' } |
    Select-Object -First 1
if (-not $qt) { throw 'Qt não encontrado em C:\Qt.' }
Write-Host "Usando Qt em $($qt.FullName)"

# 3. Configura e compila
cmake -S $root -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$($qt.FullName)"
if ($LASTEXITCODE) { throw 'Falha ao configurar o projeto.' }
cmake --build $out
if ($LASTEXITCODE) { throw 'Falha ao compilar.' }

# 4. Copia as DLLs do Qt para junto do .exe
& "$($qt.FullName)\bin\windeployqt.exe" --release --no-translations "$out\AppRoads.exe" | Out-Null
if ($LASTEXITCODE) { throw 'Falha ao copiar as bibliotecas do Qt.' }

Write-Host ''
Write-Host "Pronto! Abra o programa em: $BuildDir\AppRoads.exe" -ForegroundColor Green
