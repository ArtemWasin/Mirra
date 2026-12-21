param([string]$Toolchain = '', [string]$OutFile = "$PSScriptRoot\Mirra.exe")
$ErrorActionPreference = 'Stop'
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutFile)
if ($Toolchain) {
    $Toolchain = (Resolve-Path -LiteralPath $Toolchain).Path
    $compiler = Join-Path $Toolchain 'bin\clang++.exe'
    $resource = Join-Path $Toolchain 'bin\x86_64-w64-mingw32-windres.exe'
} else {
    $compiler = (Get-Command 'clang++.exe').Source
    $resource = (Get-Command 'x86_64-w64-mingw32-windres.exe').Source
}
$flags = @('-std=c++17','-DUNICODE','-D_UNICODE','-DNOMINMAX','-D_WIN32_WINNT=0x0A00',
           '-O2','-static','-s','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-Wl,--no-insert-timestamp',
           '-Wall','-Wextra','-Wno-missing-field-initializers')
$ui = @('-ld2d1','-ldwrite','-lgdi32','-luser32','-luuid','-lole32')
$mirror = @('-ld3d11','-ldxgi','-ld3dcompiler','-ladvapi32','-lshcore','-lshell32','-ldwmapi')
Push-Location -LiteralPath $PSScriptRoot
try {
    if (!(Test-Path -LiteralPath 'mirra.ico') -or
        (Get-Item 'icon.cpp').LastWriteTimeUtc -gt (Get-Item 'mirra.ico').LastWriteTimeUtc -or
        (Get-Item 'paint.h').LastWriteTimeUtc -gt (Get-Item 'mirra.ico').LastWriteTimeUtc) {
        & $compiler @flags 'icon.cpp' '-o' 'make-icon.exe' @ui
        if ($LASTEXITCODE) { throw 'Icon compiler failed' }
        & '.\make-icon.exe'
        if ($LASTEXITCODE) { throw 'Icon generation failed' }
    }
    & $resource 'mirra.rc' '-O' 'coff' '-o' 'mirra.res.o'
    if ($LASTEXITCODE) { throw 'Resource compiler failed' }
    & $compiler @flags '-municode' '-mwindows' 'main.cpp' 'mirra.res.o' '-o' $out @ui @mirror
    if ($LASTEXITCODE) { throw 'Mirra build failed' }
    Get-Item -LiteralPath $out
} finally {
    Pop-Location
}
