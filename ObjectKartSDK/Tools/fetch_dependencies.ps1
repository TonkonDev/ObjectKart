# Downloads the two dependencies that are not part of the engine.
# SDL2 and stb already ship with the repository and are reused as-is.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File Tools/fetch_dependencies.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$third = Join-Path $root "third_party"
New-Item -ItemType Directory -Force -Path $third | Out-Null

$imguiDir = Join-Path $third "imgui"
if (-not (Test-Path (Join-Path $imguiDir "imgui.cpp"))) {
    $zip = Join-Path $env:TEMP "imgui-1.90.9.zip"
    Write-Host "Downloading Dear ImGui 1.90.9..."
    Invoke-WebRequest -Uri "https://github.com/ocornut/imgui/archive/refs/tags/v1.90.9.zip" -OutFile $zip
    Expand-Archive -Path $zip -DestinationPath $third -Force
    Remove-Item $zip -Force
    Move-Item (Join-Path $third "imgui-1.90.9") $imguiDir -Force
} else {
    Write-Host "Dear ImGui already present."
}

$jsonDir = Join-Path $third "nlohmann"
New-Item -ItemType Directory -Force -Path $jsonDir | Out-Null
$jsonFile = Join-Path $jsonDir "json.hpp"
if (-not (Test-Path $jsonFile)) {
    Write-Host "Downloading nlohmann/json 3.11.3..."
    Invoke-WebRequest -Uri "https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp" -OutFile $jsonFile
} else {
    Write-Host "nlohmann/json already present."
}

Write-Host "Dependencies ready."
