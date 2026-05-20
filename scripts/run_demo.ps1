param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [switch]$BootstrapDatabase,
    [string]$AdminUser = "postgres",
    [string]$AdminPassword = "postgres",
    [string]$DbHost = "127.0.0.1",
    [int]$Port = 5432
)

$ErrorActionPreference = "Stop"

try {
    chcp 65001 > $null
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    [Console]::InputEncoding = $utf8
    [Console]::OutputEncoding = $utf8
    $OutputEncoding = $utf8
} catch {
}

$projectRoot = Split-Path -Parent $PSScriptRoot
$configurePreset = if ($Configuration -eq "Release") { "windows-vcpkg-release" } else { "windows-vcpkg-debug" }
$buildPreset = if ($Configuration -eq "Release") { "build-release" } else { "build-debug" }
$buildDir = if ($Configuration -eq "Release") {
    Join-Path $projectRoot "out\build\release\Release"
} else {
    Join-Path $projectRoot "out\build\debug\Debug"
}

function Resolve-WinDeployQt {
    $command = Get-Command windeployqt -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }

    $candidates = @(
        "C:\vcpkg_diploma_installed\x64-windows\tools\Qt6\bin\windeployqt.exe"
    )

    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            return $candidate
        }
    }

    return $null
}

Push-Location $projectRoot
try {
    & cmake --preset $configurePreset
    & cmake --build --preset $buildPreset

    $generatorExe = Join-Path $buildDir "DiplomaDemoDataGenerator.exe"
    if (-not (Test-Path $generatorExe)) {
        throw "Demo data generator was not built: $generatorExe"
    }
    & $generatorExe

    if ($BootstrapDatabase) {
        & (Join-Path $PSScriptRoot "bootstrap_postgres.ps1") `
            -AdminUser $AdminUser `
            -AdminPassword $AdminPassword `
            -DbHost $DbHost `
            -Port $Port
    }

    $appExe = Join-Path $buildDir "DiplomaSurveillance.exe"
    if (-not (Test-Path $appExe)) {
        throw "Application executable was not built: $appExe"
    }

    $winDeployQt = Resolve-WinDeployQt
    if ($winDeployQt) {
        $deployMode = if ($Configuration -eq "Release") { "--release" } else { "--debug" }
        & $winDeployQt $deployMode --no-translations --compiler-runtime $appExe
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "windeployqt returned exit code $LASTEXITCODE. The application may miss Qt runtime plugins."
        }
    } else {
        Write-Warning "windeployqt was not found. The application may miss Qt runtime plugins."
    }

    & $appExe
}
finally {
    Pop-Location
}
