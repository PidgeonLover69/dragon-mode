# Puts the download together: dist\DragonMode-Windows-v<version>.zip and its SHA-256. First build.bat; assets\dragon.drg has to be there.
param([string]$Version = '1.0.4')
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$stage = Join-Path $here 'build\pack'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force "$stage\DragonMode\licenses", "$here\dist" | Out-Null
Copy-Item "$here\build\DragonMode.asi" $stage
Copy-Item "$here\assets\dragon.drg" "$stage\DragonMode"
Copy-Item "$here\LICENSE" "$stage\DragonMode\licenses\LICENSE.txt"
Copy-Item "$here\CREDITS.md" "$stage\DragonMode\licenses\CREDITS.txt"
Copy-Item "$here\sdk\LICENSE-loader.txt" "$stage\DragonMode\licenses\LICENSE-loader.txt"
Copy-Item "$here\INSTALL.md" "$stage\INSTALL.txt"
$zip = "$here\dist\DragonMode-Windows-v$Version.zip"
if (Test-Path $zip) { Remove-Item $zip }
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
foreach ($f in Get-ChildItem $stage -Recurse -File) {
    $name = $f.FullName.Substring($stage.Length + 1).Replace('\', '/')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $f.FullName, $name, 'Optimal')
}
$archive.Dispose()
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
[IO.File]::WriteAllText("$zip.sha256", "$hash  $(Split-Path $zip -Leaf)`n")   # a line end that sha256sum -c takes
"$zip  $([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB  $hash"
