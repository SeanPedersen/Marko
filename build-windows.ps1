# Builds marko.exe on Windows from PowerShell. Needs MinGW-w64 with GCC 14 or later on the PATH, for example: winget install BrechtSanders.WinLibs.POSIX.UCRT
# Usage: .\build-windows.ps1 [-Install] [FLAG...]      -Install copies it to your programs and adds it to the start menu; other arguments go to the compiler
param([switch]$Install, [Parameter(ValueFromRemainingArguments)][string[]]$Flags = @())
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
foreach ($tool in 'g++', 'gcc', 'windres') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool was not found. Install MinGW-w64: winget install BrechtSanders.WinLibs.POSIX.UCRT, then open a new terminal." }
}

$out = 'build/windows'
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
New-Item $out -ItemType Directory -Force | Out-Null
& windres -I packaging/windows packaging/windows/marko.rc "$out/resources.o"
if ($LASTEXITCODE) { throw 'windres failed' }

$sources = @('third_party/md4c/md4c.c') + (Get-ChildItem src/*.cpp, src/platform/windows/*.cpp | Resolve-Path -Relative | ForEach-Object { $_ -replace '^\.\\', '' -replace '\\', '/' })
$running = @()
$objects = @("$out/resources.o")
function Wait-Compiler($process) { $process.WaitForExit(); if ($process.ExitCode) { throw 'The compiler reported errors.' } }
foreach ($source in $sources) {
    while (@($running | Where-Object { -not $_.HasExited }).Count -ge [Environment]::ProcessorCount) { Start-Sleep -Milliseconds 30 }
    $object = "$out/" + ($source -replace '/', '_') + '.o'
    $objects += $object
    $compiler, $standard = if ($source.EndsWith('.c')) { 'gcc', 'gnu17' } else { 'g++', 'c++23' }
    $process = Start-Process $compiler -ArgumentList (@("-std=$standard", '-O2', '-ffunction-sections', '-fdata-sections') + $Flags + @('-c', $source, '-o', $object)) -NoNewWindow -PassThru
    $null = $process.Handle # otherwise the exit code is lost
    $running += $process
}
foreach ($process in $running) { Wait-Compiler $process }
& g++ $objects -static -mwindows -s '-Wl,--gc-sections' -ldwmapi -lole32 -lshell32 -luuid -o marko.exe
if ($LASTEXITCODE) { throw 'Linking failed' }
Write-Host 'Built marko.exe'

if (-not $Install) { return }
$directory = Join-Path $env:LOCALAPPDATA 'Programs\marko'
New-Item $directory -ItemType Directory -Force | Out-Null
Copy-Item marko.exe $directory -Force
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath('Programs')) 'marko.lnk'))
$shortcut.TargetPath = Join-Path $directory 'marko.exe'
$shortcut.Save()
Write-Host "Installed $directory\marko.exe with a start menu entry"
