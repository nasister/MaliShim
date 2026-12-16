param(
    [string]$SdkPath = "",
    [string]$OutputName = "MaliShim_plugin_1.0.apk"
)

$ErrorActionPreference = "Stop"

$proj = $PSScriptRoot
$appDir = Join-Path $proj "app"
$cSource = Join-Path $proj "src\malishim.c"
$manifest = Join-Path $appDir "AndroidManifest.xml"

function Get-LatestVersionDir {
    param([string]$Base, [string]$Filter = "*")
    $dirs = Get-ChildItem -LiteralPath $Base -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like $Filter }
    $dirs | Sort-Object {
        $m = [regex]::Match($_.Name, '\d+(\.\d+)*')
        if ($m.Success) {
            $v = $m.Value
            if ($v -notmatch '\.') { $v = "$v.0" }
            [version]$v
        } else {
            [version]'0.0'
        }
    } -Descending | Select-Object -First 1
}

if (-not $SdkPath) {
    $SdkPath = $env:ANDROID_HOME
    if (-not $SdkPath) { $SdkPath = $env:ANDROID_SDK_ROOT }
    if (-not $SdkPath) { $SdkPath = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
}
if (-not (Test-Path -LiteralPath $SdkPath)) { throw "Android SDK not found: $SdkPath" }

$bt = Get-LatestVersionDir -Base (Join-Path $SdkPath "build-tools")
$ndk = Get-LatestVersionDir -Base (Join-Path $SdkPath "ndk")
$plat = Get-LatestVersionDir -Base (Join-Path $SdkPath "platforms") -Filter "android-*"
if (-not $bt) { throw "No build-tools found under $SdkPath\build-tools" }
if (-not $ndk) { throw "No NDK found under $SdkPath\ndk" }
if (-not $plat) { throw "No platform found under $SdkPath\platforms" }

$aapt2 = Join-Path $bt.FullName "aapt2.exe"
$d8 = Join-Path $bt.FullName "d8.bat"
$zipalign = Join-Path $bt.FullName "zipalign.exe"
$apksigner = Join-Path $bt.FullName "apksigner.bat"
$androidJar = Join-Path $plat.FullName "android.jar"
$clang = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android26-clang.cmd"
foreach ($tool in @($aapt2, $d8, $zipalign, $apksigner, $androidJar, $clang, $cSource, $manifest)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Required file not found: $tool" }
}

$javac = (Get-Command javac -ErrorAction SilentlyContinue).Source
if (-not $javac) { throw "javac not found in PATH" }
function Find-Keytool {
    param([string]$JavacPath)
    $candidates = @()
    if ($env:JAVA_HOME) { $candidates += (Join-Path $env:JAVA_HOME "bin\keytool.exe") }
    $candidates += (Join-Path (Split-Path $JavacPath -Parent) "keytool.exe")
    foreach ($root in @("$env:ProgramFiles\Java", "$env:ProgramFiles\Eclipse Adoptium",
                        "$env:ProgramFiles\Microsoft", "$env:ProgramFiles\Zulu",
                        "$env:ProgramFiles\Android\Android Studio\jbr")) {
        if (Test-Path -LiteralPath $root) {
            $candidates += (Join-Path $root "bin\keytool.exe")
            Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue |
                ForEach-Object { $candidates += (Join-Path $_.FullName "bin\keytool.exe") }
        }
    }
    $found = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
    if (-not $found) {
        $cmd = Get-Command keytool -ErrorAction SilentlyContinue
        if ($cmd) { $found = $cmd.Source }
    }
    return $found
}
$keytool = Find-Keytool -JavacPath $javac
if (-not $keytool) { throw "keytool not found (install a full JDK or set JAVA_HOME)" }

Write-Host ("[env] SDK={0}" -f $SdkPath)
Write-Host ("[env] platform={0}  build-tools={1}  ndk={2}" -f $plat.Name, $bt.Name, $ndk.Name)

$tmp = Join-Path $env:TEMP "malishim-build"
if (Test-Path -LiteralPath $tmp) { Remove-Item -Recurse -Force -LiteralPath $tmp }
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
$buildOut = Join-Path $proj "build"
New-Item -ItemType Directory -Force -Path $buildOut | Out-Null

$srcTmp = Join-Path $tmp "src"
New-Item -ItemType Directory -Force -Path $srcTmp | Out-Null
Copy-Item -LiteralPath $cSource -Destination (Join-Path $srcTmp "malishim.c") -Force
$so = Join-Path $tmp "libmalishim.so"
$env:PATH = "$(Join-Path $ndk.FullName 'toolchains\llvm\prebuilt\windows-x86_64\bin');$env:PATH"
& $clang -shared -fPIC -std=c17 -O3 -Wall -Wextra -Werror -Wno-unused-parameter `
    "-Wl,-soname,libmalishim.so" "-Wl,--build-id=sha1" "-Wl,-z,max-page-size=16384" `
    -o $so (Join-Path $srcTmp "malishim.c") -llog -ldl 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $so)) {
    throw "NDK clang build failed (exit $LASTEXITCODE)"
}
Copy-Item -LiteralPath $so -Destination (Join-Path $buildOut "libmalishim.so") -Force
Write-Host ("[ok] libmalishim.so ({0} bytes)" -f (Get-Item -LiteralPath $so).Length)

$probeSrc = Join-Path $proj "app\jni\vulkan_probe.c"
if (-not (Test-Path -LiteralPath $probeSrc)) { throw "Required file not found: $probeSrc" }
$probeSo = Join-Path $tmp "libmalishim_vkprobe.so"
& $clang -shared -fPIC -std=c17 -O3 -Wall -Wextra -Werror -Wno-unused-parameter `
    "-Wl,-soname,libmalishim_vkprobe.so" "-Wl,--build-id=sha1" "-Wl,-z,max-page-size=16384" `
    -o $probeSo $probeSrc -ldl 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $probeSo)) {
    throw "NDK clang build of vulkan_probe.c failed (exit $LASTEXITCODE)"
}
Copy-Item -LiteralPath $probeSo -Destination (Join-Path $buildOut "libmalishim_vkprobe.so") -Force
Write-Host ("[ok] libmalishim_vkprobe.so ({0} bytes)" -f (Get-Item -LiteralPath $probeSo).Length)

$appTmp = Join-Path $tmp "app"
Copy-Item -LiteralPath $appDir -Destination $appTmp -Recurse -Force
$resZip = Join-Path $tmp "compiled-res.zip"
& $aapt2 compile --dir (Join-Path $appTmp "res") -o $resZip 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $resZip)) { throw "aapt2 compile failed" }

$resApk = Join-Path $tmp "resources.apk"
& $aapt2 link -o $resApk -I $androidJar --manifest (Join-Path $appTmp "AndroidManifest.xml") `
    -R $resZip --auto-add-overlay 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $resApk)) { throw "aapt2 link failed" }
Write-Host "[ok] aapt2 resources linked"

$classesDir = Join-Path $tmp "classes"
New-Item -ItemType Directory -Force -Path $classesDir | Out-Null
$javaFiles = Get-ChildItem -LiteralPath (Join-Path $appTmp "java") -Recurse -Filter "*.java" |
    ForEach-Object { $_.FullName }
if (-not $javaFiles) { throw "No .java files found under app\java" }

& $javac --release 11 -encoding UTF-8 -Xlint:-options -classpath $androidJar -d $classesDir $javaFiles 2>&1 |
    ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0) { throw "javac failed" }

$classFiles = Get-ChildItem -LiteralPath $classesDir -Recurse -Filter "*.class" |
    ForEach-Object { $_.FullName }
$dexDir = Join-Path $tmp "dex"
New-Item -ItemType Directory -Force -Path $dexDir | Out-Null
& $d8 --lib $androidJar --min-api 26 --output $dexDir $classFiles 2>&1 | ForEach-Object { Write-Host "  $_" }
$dex = Join-Path $dexDir "classes.dex"
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dex)) { throw "d8 failed" }
Copy-Item -LiteralPath $dex -Destination (Join-Path $buildOut "classes.dex") -Force
Write-Host ("[ok] classes.dex ({0} bytes)" -f (Get-Item -LiteralPath $dex).Length)

$unsigned = Join-Path $tmp "unsigned.apk"
Copy-Item -LiteralPath $resApk -Destination $unsigned -Force
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open(
    $unsigned, [System.IO.Compression.ZipArchiveMode]::Update)
try {
    $entries = @(
        @{ Entry = "classes.dex"; File = $dex },
        @{ Entry = "lib/arm64-v8a/libmalishim.so"; File = $so },
        @{ Entry = "lib/arm64-v8a/libmalishim_vkprobe.so"; File = $probeSo }
    )
    foreach ($item in $entries) {
        $existing = $zip.GetEntry($item.Entry)
        if ($existing) { $existing.Delete() }
        $entry = $zip.CreateEntry($item.Entry, [System.IO.Compression.CompressionLevel]::Optimal)
        $in = [System.IO.File]::OpenRead($item.File)
        try {
            $out = $entry.Open()
            try { $in.CopyTo($out) } finally { $out.Dispose() }
        } finally { $in.Dispose() }
    }
} finally {
    $zip.Dispose()
}
Write-Host "[ok] APK assembled (unsigned)"

$aligned = Join-Path $tmp "aligned.apk"
$signed = Join-Path $tmp "signed.apk"
& $zipalign -f -p 4 $unsigned $aligned 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $aligned)) { throw "zipalign failed" }

$keyDir = Join-Path $env:USERPROFILE ".malishim"
New-Item -ItemType Directory -Force -Path $keyDir | Out-Null
$jks = Join-Path $keyDir "malishim.jks"
if (-not (Test-Path -LiteralPath $jks)) {
    & $keytool -genkeypair -keystore $jks -alias malishim -keyalg RSA -keysize 2048 -validity 10000 `
        -storepass malishim -keypass malishim -dname "CN=MaliShim Plugin,O=Mali" 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "keytool failed" }
}
& $apksigner sign --ks $jks --ks-key-alias malishim `
    --ks-pass pass:malishim --key-pass pass:malishim `
    --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true `
    --out $signed $aligned 2>&1 |
    Where-Object { $_ -notmatch "WARNING" } | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $signed)) { throw "apksigner sign failed" }
& $apksigner verify --verbose $signed 2>&1 | ForEach-Object { Write-Host "  $_" }
if ($LASTEXITCODE -ne 0) { throw "apksigner verify failed" }

$outApk = Join-Path $buildOut $OutputName
Copy-Item -LiteralPath $signed -Destination $outApk -Force
$sha = (Get-FileHash -LiteralPath $outApk -Algorithm SHA256).Hash.ToLower()
Write-Host ("[ok] {0} ({1} bytes)" -f $outApk, (Get-Item -LiteralPath $outApk).Length)
Write-Host ("     sha256={0}" -f $sha)
