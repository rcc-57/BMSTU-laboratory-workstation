param([string]$BuildDirectory, [Alias('ForReview')][switch]$WithManual, [string]$Python = 'python')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$BuildDirectory) {
    & (Join-Path $PSScriptRoot 'build-windows.ps1')
    $BuildDirectory = Join-Path $root 'build/measurement-windows'
}

$exe = Join-Path $BuildDirectory 'Release/measurement_control.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Release executable not found: $exe" }
$output = Join-Path $root 'build/portable'
if ($WithManual) { $output = Join-Path $root 'build/manuals' }
New-Item -ItemType Directory -Force -Path $output | Out-Null
$app = Join-Path $output 'LaboratoryWorkstation.exe'
$notices = Join-Path $output 'LICENSES.txt'
Copy-Item -LiteralPath $exe -Destination $app -Force
$manuals = Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.md' -File
$files = @($app, $notices)
foreach ($manual in $manuals) {
    $target = Join-Path $output $manual.Name
    Copy-Item -LiteralPath $manual.FullName -Destination $target -Force
    $files += $target
}
$figures = Join-Path $output 'docs/gui'
New-Item -ItemType Directory -Force -Path $figures | Out-Null
Copy-Item -Path (Join-Path $PSScriptRoot 'docs/gui/*.png') -Destination $figures -Force
$files += Join-Path $output 'docs'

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
if ($WithManual) {
    & $Python (Join-Path $PSScriptRoot 'docs/reference.py') --check
    if ($LASTEXITCODE -ne 0) { throw 'Check the instrument function reference.' }
    & $Python (Join-Path $PSScriptRoot 'docs/publish.py') $output $glfwSource
    if ($LASTEXITCODE -ne 0) { throw 'Could not produce the manual.' }
    foreach ($name in @('Manual.html', 'Manual.pdf', 'Manual.docx')) {
        $files += Join-Path $output $name
    }
    $documents = @($files | Where-Object { $_ -ne $app -and $_ -ne $notices })
    $manualArchive = Join-Path $output 'LaboratoryWorkstation-Manuals.zip'
    Compress-Archive -LiteralPath $documents -DestinationPath $manualArchive -Force
    Write-Output $manualArchive
    $files += Join-Path $output 'Source.zip'
}
Compress-Archive -LiteralPath $files -DestinationPath $archive -Force
Write-Output $archive
