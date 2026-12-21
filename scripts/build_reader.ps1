param([string]$IdfPath = "$env:USERPROFILE\esp\esp-idf-v4.4.7",
      [string]$IdfTools = "$env:USERPROFILE\.espressif-idf447",
      [string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$env:IDF_PATH = $IdfPath
$env:IDF_TOOLS_PATH = $IdfTools
$python = Join-Path $IdfTools 'python_env\idf4.4_py3.8_env\Scripts\python.exe'
$bins = @('tools\cmake\3.23.1\bin', 'tools\ninja\1.10.2',
          'tools\xtensa-esp32s3-elf\esp-2021r2-patch5-8.4.0\xtensa-esp32s3-elf\bin')
$env:Path = (($bins | ForEach-Object { Join-Path $IdfTools $_ }) -join ';') + ';' + (Split-Path $python) + ';' + $env:Path
if (!$BuildDirectory) { $BuildDirectory = "$root\build\reader" }
& $python "$IdfPath\tools\idf.py" -C "$root\firmware\Reader" -B $BuildDirectory -D IDF_TARGET=esp32s3 build
exit $LASTEXITCODE
