#---------------------------------------------------------------------+
#|  build.ps1 - сборка Radio-solarography (Windows, mingw-w64)         |
#|  author:     Згода Алексей Викторович (UB3DXV)                      |
#|                                                                     |
#|  Требуется g++/gcc (mingw-w64): либо в PATH, либо каталог тулчейна  |
#|  ключом -ToolchainDir, например:                                    |
#|    powershell -ExecutionPolicy Bypass -File build.ps1 `             |
#|        -ToolchainDir C:\w64devkit\bin                               |
#|                                                                     |
#|  Зависимости лежат в third_party\Library (librtlsdr + libusb +      |
#|  MSVC runtime DLL'ы). Скачивание пакетов - third_party\fetch_deps.py|
#|                                                                     |
#|  Запуск:  powershell -ExecutionPolicy Bypass -File build.ps1        |
#---------------------------------------------------------------------+

#    ВНИМАНИЕ: Continue, а не Stop - иначе PowerShell 5.1 превращает
#    любое сообщение компилятора в stderr (даже warning) в terminating error.
#    Ошибки отслеживаются по $LASTEXITCODE ниже.
param(
    [string]$ToolchainDir   # каталог с g++.exe/gcc.exe (не задан - ищем в PATH)
)

$ErrorActionPreference = "Continue"
#---- Любая незапланированная ошибка (throw) -> явный exit 1
trap { Write-Host "ОШИБКА: $_" -ForegroundColor Red; exit 1 }
$root = $PSScriptRoot
$tp   = Join-Path $root "third_party\Library"

#---- 0. Компилятор: -ToolchainDir или PATH
if ($ToolchainDir) {
    $gxx = Join-Path $ToolchainDir "g++.exe"
    $gcc = Join-Path $ToolchainDir "gcc.exe"
    if (-not (Test-Path $gxx) -or -not (Test-Path $gcc)) {
        throw "В каталоге $ToolchainDir не найдены g++.exe / gcc.exe"
    }
} else {
    $c1 = Get-Command g++ -ErrorAction SilentlyContinue
    $c2 = Get-Command gcc -ErrorAction SilentlyContinue
    if (-not $c1 -or -not $c2) {
        throw "g++/gcc не найдены в PATH. Укажите каталог тулчейна: -ToolchainDir <путь>"
    }
    $gxx = $c1.Source
    $gcc = $c2.Source
}
Write-Host "Компилятор: $gxx"

New-Item -ItemType Directory -Force -Path (Join-Path $root "build") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $root "bin")   | Out-Null

#---- 1. Библиотека ExactFFT (чистый C).
#        -include time.h: в ExactFFT.c используется time() без включения заголовка
& $gcc -c -O2 -include time.h -o (Join-Path $root "build\ExactFFT.o") `
      (Join-Path $root "FFT\ExactFFT.c")
if ($LASTEXITCODE -ne 0) { throw "Ошибка компиляции ExactFFT.c" }

#---- 2. Модули C++
foreach ($src in @("SdrSource", "FftAnalyzer", "SpectrumAggregator", "LsfWriter", "main")) {
    & $gxx -c -O2 -std=c++17 -Wall -Wextra `
           -I (Join-Path $root "src") `
           -I (Join-Path $root "FFT") `
           -I (Join-Path $tp "include") `
           -o (Join-Path $root "build\$src.o") `
           (Join-Path $root "src\$src.cpp")
    if ($LASTEXITCODE -ne 0) { throw "Ошибка компиляции $src.cpp" }
}

#---- 3. Компоновка (librtlsdr из third_party).
#        -static-libgcc/-static-libstdc++ - чтобы exe не требовал
#        DLL самого MinGW-рантайма на целевой машине
& $gxx -O2 -static-libgcc -static-libstdc++ -o (Join-Path $root "bin\radio_solarography.exe") `
      (Join-Path $root "build\ExactFFT.o") `
      (Join-Path $root "build\SdrSource.o") `
      (Join-Path $root "build\FftAnalyzer.o") `
      (Join-Path $root "build\SpectrumAggregator.o") `
      (Join-Path $root "build\LsfWriter.o") `
      (Join-Path $root "build\main.o") `
      -L (Join-Path $tp "lib") -lrtlsdr
if ($LASTEXITCODE -ne 0) { throw "Ошибка компоновки" }

#---- 4. Копирование всех DLL из third_party\Library\bin рядом с exe
#        (rtlsdr.dll, libusb-1.0.dll + MSVC runtime: msvcp140, vcruntime140*)
Copy-Item (Join-Path $tp "bin\*.dll") (Join-Path $root "bin\") -Force

Write-Host "Сборка завершена: bin\radio_solarography.exe" -ForegroundColor Green