# Compila o InfoModel 3D. Uso (no PowerShell, dentro da pasta do projeto):
#   .\build.ps1
# O programa fica em build\InfoModel 3D.exe

param([string]$BuildDir = 'build', [int]$Jobs = 0, [switch]$Background)
$ErrorActionPreference = 'Stop'
# -Background: compila com prioridade baixa e menos núcleos, para não travar o PC enquanto ele é usado.
if ($Background) {
    [System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'
    if ($Jobs -le 0) { $Jobs = 3 }
}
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

# 3. Se o programa estiver aberto, o .exe fica travado: renomeia o antigo
#    (ele continua rodando) e apaga cópias antigas que já foram fechadas.
$exe = Join-Path $out 'InfoModel 3D.exe'
Get-ChildItem $out -Filter '*.old*.exe' -ErrorAction SilentlyContinue |
    ForEach-Object { Remove-Item $_.FullName -ErrorAction SilentlyContinue }
if (Test-Path $exe) {
    try { [IO.File]::Open($exe, 'Open', 'ReadWrite', 'None').Close() }
    catch { Rename-Item $exe ("InfoModel 3D.old" + (Get-Date -Format 'yyyyMMddHHmmss') + '.exe') }
}

# 4. Configura e compila. Se a pasta do projeto mudou de nome/lugar, o cache antigo
#    do CMake aponta para o caminho velho: apaga só o cache e configura de novo.
$cache = Join-Path $out 'CMakeCache.txt'
if (Test-Path $cache) {
    $home_ = (Select-String -Path $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$' | Select-Object -First 1)
    if ($home_ -and ((Resolve-Path $home_.Matches[0].Groups[1].Value -ErrorAction SilentlyContinue).Path -ne (Resolve-Path $root).Path)) {
        Write-Host 'Pasta do projeto mudou: refazendo a configuração.'
        Remove-Item $cache -Force
        Remove-Item (Join-Path $out 'CMakeFiles') -Recurse -Force -ErrorAction SilentlyContinue
    }
}
cmake -S $root -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$($qt.FullName)"
if ($LASTEXITCODE) { throw 'Falha ao configurar o projeto.' }
if ($Jobs -gt 0) { cmake --build $out -j $Jobs } else { cmake --build $out }
if ($LASTEXITCODE) { throw 'Falha ao compilar.' }

# 5. Copia as DLLs do Qt para junto do .exe
& "$($qt.FullName)\bin\windeployqt.exe" --release --no-translations "$exe" | Out-Null
if ($LASTEXITCODE) { throw 'Falha ao copiar as bibliotecas do Qt.' }

# 6. Atalho na área de trabalho (só na pasta principal): sempre aponta para
#    InfoModel 3D.exe, nunca para uma cópia antiga renomeada.
if ($BuildDir -eq 'build') {
    $desk = [Environment]::GetFolderPath('Desktop')
    # Nome antigo do programa: o atalho velho sai.
    Remove-Item (Join-Path $desk 'AppRoads.lnk') -ErrorAction SilentlyContinue
    $lnk = Join-Path $desk 'InfoModel 3D.lnk'
    $shell = New-Object -ComObject WScript.Shell
    $sc = $shell.CreateShortcut($lnk)
    $sc.TargetPath = $exe
    $sc.WorkingDirectory = $out
    $sc.IconLocation = "$exe,0"
    $sc.Description = 'InfoModel 3D'
    $sc.Save()
}

Write-Host ''
Write-Host "Pronto! Abra o programa em: $BuildDir\InfoModel 3D.exe" -ForegroundColor Green
