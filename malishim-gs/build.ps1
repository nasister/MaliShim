$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $env:TEMP 'malishimgs_build'
$classes = Join-Path $build 'classes'
$jars = Join-Path $build 'libs'
$jdkHome = $env:JAVA_HOME
if (-not $jdkHome) {
    $javaCmd = Get-Command java.exe -ErrorAction SilentlyContinue
    if ($javaCmd) {
        $line = & $javaCmd.Source -XshowSettings:properties -version 2>&1 |
            Where-Object { $_ -match '^\s*java\.home\s*=\s*(.+)$' } | Select-Object -First 1
        if ($line -match '=\s*(.+)$') { $jdkHome = $Matches[1].Trim() }
    }
}
$javac = if ($jdkHome) { Join-Path $jdkHome 'bin\javac.exe' } else { $null }
if (-not $javac -or -not (Test-Path $javac)) {
    $cmd = Get-Command javac.exe -ErrorAction SilentlyContinue
    if ($cmd) { $javac = $cmd.Source }
}
if (-not $javac) { throw 'javac not found' }
$jarExe = Join-Path (Split-Path -Parent $javac) 'jar.exe'
if (-not (Test-Path $jarExe)) {
    $cmd = Get-Command jar.exe -ErrorAction SilentlyContinue
    if ($cmd) { $jarExe = $cmd.Source }
}
if (-not (Test-Path $jarExe)) { throw 'jar not found' }

if (Test-Path $classes) { Remove-Item -Recurse -Force $classes }
New-Item -ItemType Directory -Force $classes | Out-Null

$cp = @(
    (Join-Path $jars 'mc.jar'),
    (Join-Path $jars 'iris.jar'),
    (Join-Path $jars 'sponge-mixin.jar'),
    (Join-Path $jars 'slf4j-api.jar'),
    (Join-Path $jars 'lwjgl.jar'),
    (Join-Path $jars 'lwjgl-vulkan.jar'),
    (Join-Path $jars 'jspecify.jar'),
    (Join-Path $jars 'fastutil.jar'),
    (Join-Path $jars 'joml.jar')
) -join ';'

$sources = Get-ChildItem (Join-Path $root 'src\main\java') -Recurse -Filter *.java | ForEach-Object { $_.FullName }
& $javac --release 17 -encoding UTF-8 -cp $cp -d $classes @sources
if ($LASTEXITCODE -ne 0) { throw "javac failed ($LASTEXITCODE)" }

Copy-Item (Join-Path $root 'src\main\resources\*') $classes -Force
$version = (Get-Content (Join-Path $classes 'fabric.mod.json') -Raw | ConvertFrom-Json).version
$out = Join-Path $root "dist\malishimgs-$version.jar"
New-Item -ItemType Directory -Force -Path (Join-Path $root 'dist') | Out-Null
if (Test-Path $out) { Remove-Item -Force $out }
& $jarExe --create --file $out -C $classes .
if ($LASTEXITCODE -ne 0) { throw "jar failed ($LASTEXITCODE)" }
Get-Item $out | Select-Object FullName, Length
(Get-FileHash $out -Algorithm SHA256).Hash
