param([switch]$UnitTest)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Tools = Join-Path $Root "tools"
$AndroidDir = Join-Path $Root "android"
$LogDir = Join-Path $AndroidDir "build"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null

$jdk = Get-ChildItem (Join-Path $Tools "jdk17") -Directory | Select-Object -First 1
if (-not $jdk) { throw "JDK 17 not found in tools/jdk17" }
$sdk = Join-Path $Tools "android-sdk"
$gradle = Get-ChildItem (Join-Path $Tools "gradle-dist") -Recurse -Filter gradle.bat |
    Select-Object -First 1
if (-not $gradle) { throw "Gradle not found in tools/gradle-dist" }

$env:JAVA_HOME = $jdk.FullName
$env:ANDROID_HOME = $sdk
$env:ANDROID_SDK_ROOT = $sdk
$env:PATH = "$env:JAVA_HOME\bin;$($gradle.Directory.FullName);$env:PATH"

Push-Location $AndroidDir
try {
    gradle assembleDebug --no-daemon 2>&1 | Tee-Object -FilePath (Join-Path $LogDir "build.log")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($UnitTest) {
        gradle testDebugUnitTest --no-daemon 2>&1 |
            Tee-Object -FilePath (Join-Path $LogDir "unit-test.log")
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $apk = Get-ChildItem (Join-Path $AndroidDir "app/build/outputs/apk/debug") -Filter *.apk |
        Select-Object -First 1
    if (-not $apk) { throw "APK not produced" }
    "[PASS] APK=$($apk.FullName)"
    "[INFO] size=$($apk.Length) sha256=$((Get-FileHash $apk.FullName -Algorithm SHA256).Hash)"
} finally {
    Pop-Location
}
