param(
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$source = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $OutputDirectory) {
    $OutputDirectory = Join-Path $source 'build-windows'
}
$root = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$vendor = Join-Path $root 'vendor'
$juce = Join-Path $vendor 'JUCE-8.0.8'
$build = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
$archive = Join-Path $source 'JUCE-8.0.8.tar.gz'

$expectedHash = '08abd711eb0345972974d589648f5c8829cb478bc513ddb34836664b0b36d152'
if ((Get-FileHash -Algorithm SHA256 $archive).Hash -ne $expectedHash) {
    throw 'The bundled JUCE archive failed its SHA-256 check.'
}
if (-not (Test-Path (Join-Path $juce 'CMakeLists.txt'))) {
    New-Item -ItemType Directory -Force -Path $vendor | Out-Null
    tar -xf $archive -C $vendor
    if ($LASTEXITCODE -ne 0) { throw 'JUCE extraction failed.' }
}

cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 "-DJUCE_DIR=$juce" '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>'
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
cmake --build $build --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Windows compilation failed.' }

$exe = Get-Item (Join-Path $build 'Release/PocketPattern.exe')
New-Item -ItemType Directory -Force -Path $dist | Out-Null
Copy-Item -LiteralPath $exe.FullName -Destination $dist
foreach ($name in @('COPYING', 'JUCE-LICENSE.md', 'assets/Lexend-OFL.txt')) {
    Copy-Item -LiteralPath (Join-Path $source $name) -Destination $dist
}
$asioNotices = Join-Path $dist 'ASIO'
New-Item -ItemType Directory -Force -Path $asioNotices | Out-Null
foreach ($name in @('README.md', 'LICENSE.txt', 'COPYING-GPL-3')) {
    Copy-Item -LiteralPath (Join-Path $source "third_party/asio/$name") -Destination $asioNotices
}
$guide = Join-Path (Split-Path -Parent $source) 'QUICK-START.md'
if (Test-Path $guide) { Copy-Item -LiteralPath $guide -Destination $dist }
Write-Output $dist
