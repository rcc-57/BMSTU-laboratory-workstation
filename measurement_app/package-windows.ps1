param([string]$BuildDirectory)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$BuildDirectory) {
    & (Join-Path $PSScriptRoot 'build-windows.ps1')
    $BuildDirectory = Join-Path $root 'build/measurement-windows'
}

$exe = Join-Path $BuildDirectory 'Release/measurement_control.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Release executable not found: $exe" }
$output = Join-Path $root 'build/portable'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$app = Join-Path $output 'LaboratoryWorkstation.exe'
$guide = Join-Path $output 'LAB_GUIDE.md'
$functions = Join-Path $output 'INSTRUMENT_FUNCTIONS.md'
$notices = Join-Path $output 'LICENSES.txt'
Copy-Item -LiteralPath $exe -Destination $app -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'LAB_GUIDE.md') -Destination $guide -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'INSTRUMENT_FUNCTIONS.md') -Destination $functions -Force

$cache = Join-Path $BuildDirectory 'CMakeCache.txt'
$glfw = Select-String -Path $cache -Pattern '^FETCHCONTENT_SOURCE_DIR_GLFW:PATH=(.+)$' | Select-Object -First 1
$glfwSource = Join-Path $BuildDirectory '_deps/glfw-src'
if ($glfw) { $glfwSource = $glfw.Matches[0].Groups[1].Value }
$licenses = [ordered]@{
    'cimgui' = Join-Path $root 'LICENSE'
    'Dear ImGui' = Join-Path $root 'imgui/LICENSE.txt'
    'GLFW' = Join-Path $glfwSource 'LICENSE.md'
}
$licenseText = foreach ($entry in $licenses.GetEnumerator()) {
    $entry.Key
    Get-Content -LiteralPath $entry.Value
    ''
}
Set-Content -LiteralPath $notices -Value $licenseText -Encoding UTF8
$archive = Join-Path $output 'LaboratoryWorkstation-Windows-x64.zip'
Compress-Archive -LiteralPath @($app, $guide, $functions, $notices) -DestinationPath $archive -Force
Write-Output $archive
