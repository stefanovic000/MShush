$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot -Parent)
New-Item -ItemType Directory -Force build | Out-Null
g++ -std=c++17 -O3 -shared -static -s -I. Source/MShush.cpp -o build/MShush.vst3 -lcomctl32 -lgdi32 -luser32
if ($LASTEXITCODE) { throw 'Plugin build failed' }
g++ -std=c++17 -O2 -static -I. -ISource Tests/Smoke.cpp -o build/Smoke.exe -lcomctl32 -lgdi32 -luser32
if ($LASTEXITCODE) { throw 'Test build failed' }
Push-Location build
try {
    .\Smoke.exe
    if ($LASTEXITCODE) { throw 'Plugin tests failed' }
} finally {
    Pop-Location
}
