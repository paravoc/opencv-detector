param(
    [string]$AdminUser = "postgres",
    [string]$AdminPassword = "postgres",
    [string]$DbHost = "127.0.0.1",
    [int]$Port = 5432,
    [string]$DatabaseName = "opencv_detector",
    [string]$AppUser = "opencv_detector",
    [string]$AppPassword = "opencv_detector",
    [string]$PsqlPath = ""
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
$bootstrapSql = Join-Path $projectRoot "database\bootstrap_postgres.sql"
$schemaSql = Join-Path $projectRoot "database\init_pgvector.sql"
$permissionsSql = Join-Path $projectRoot "database\grant_app_permissions.sql"
$pgVectorRuntimeRoot = Join-Path $projectRoot "database\pgvector_runtime"

function Resolve-PsqlExecutable {
    param([string]$ExplicitPath)

    if ($ExplicitPath) {
        if (-not (Test-Path $ExplicitPath)) {
            throw "Explicit psql path does not exist: $ExplicitPath"
        }
        return (Resolve-Path $ExplicitPath).Path
    }

    $command = Get-Command psql -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }

    $postgresRoot = "C:\Program Files\PostgreSQL"
    if (Test-Path $postgresRoot) {
        $candidate = Get-ChildItem $postgresRoot -Directory |
            Sort-Object Name -Descending |
            ForEach-Object { Join-Path $_.FullName "bin\psql.exe" } |
            Where-Object { Test-Path $_ } |
            Select-Object -First 1

        if ($candidate) {
            return $candidate
        }
    }

    throw "psql.exe was not found. Install PostgreSQL client tools or pass -PsqlPath explicitly."
}

function Invoke-Psql {
    param(
        [string]$Executable,
        [string]$Database,
        [string[]]$Arguments
    )

    & $Executable `
        -h $DbHost `
        -p $Port `
        -U $AdminUser `
        -d $Database `
        -v ON_ERROR_STOP=1 `
        @Arguments

    if ($LASTEXITCODE -ne 0) {
        throw "psql command failed for database '$Database' with exit code $LASTEXITCODE."
    }
}

function Configure-PgVectorRuntime {
    param(
        [string]$Executable,
        [string]$PostgresRoot
    )

    $systemVectorControl = Join-Path $PostgresRoot "share\extension\vector.control"
    if (Test-Path $systemVectorControl) {
        Write-Host "System pgvector detected in PostgreSQL installation."
        return
    }

    $runtimeControl = Join-Path $pgVectorRuntimeRoot "share\postgresql\extension\vector.control"
    $runtimeLib = Join-Path $pgVectorRuntimeRoot "lib\postgresql\vector.dll"

    if (-not (Test-Path $runtimeControl) -or -not (Test-Path $runtimeLib)) {
        throw "pgvector files were not found. Expected either '$systemVectorControl' or a local runtime under '$pgVectorRuntimeRoot'."
    }

    $service = Get-CimInstance Win32_Service -ErrorAction SilentlyContinue |
        Where-Object { $_.PathName -like "*$PostgresRoot*" } |
        Select-Object -First 1

    if ($service -and $service.StartName) {
        $grantTarget = $service.StartName
        if ($grantTarget -eq "NT AUTHORITY\NETWORKSERVICE") {
            $grantTarget = "NT AUTHORITY\NetworkService"
        } elseif ($grantTarget -eq "NT AUTHORITY\LOCALSERVICE") {
            $grantTarget = "NT AUTHORITY\LocalService"
        }

        & icacls $pgVectorRuntimeRoot /grant "${grantTarget}:(OI)(CI)(RX)" /T | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to grant read access on '$pgVectorRuntimeRoot' to PostgreSQL service account '$grantTarget'."
        }
    }

    $shareDir = (Join-Path $pgVectorRuntimeRoot "share\postgresql").Replace("\", "/")
    $libDir = (Join-Path $pgVectorRuntimeRoot "lib\postgresql").Replace("\", "/")

    Invoke-Psql -Executable $Executable -Database "postgres" -Arguments @(
        "-c", ("ALTER SYSTEM SET extension_control_path TO '{0};`$system';" -f $shareDir),
        "-c", ("ALTER SYSTEM SET dynamic_library_path TO '{0};`$libdir';" -f $libDir),
        "-c", "SELECT pg_reload_conf();"
    )

    Write-Host "Configured PostgreSQL to use local pgvector runtime from '$pgVectorRuntimeRoot'."
}

$psql = Resolve-PsqlExecutable -ExplicitPath $PsqlPath
$postgresRoot = Split-Path -Parent (Split-Path -Parent $psql)

$env:PGPASSWORD = $AdminPassword

try {
    Configure-PgVectorRuntime -Executable $psql -PostgresRoot $postgresRoot

    Invoke-Psql -Executable $psql -Database "postgres" -Arguments @(
        "-v", "db_name=$DatabaseName",
        "-v", "app_user=$AppUser",
        "-v", "app_password=$AppPassword",
        "-f", $bootstrapSql
    )

    Invoke-Psql -Executable $psql -Database $DatabaseName -Arguments @(
        "-f", $schemaSql
    )

    Invoke-Psql -Executable $psql -Database $DatabaseName -Arguments @(
        "-v", "app_user=$AppUser",
        "-f", $permissionsSql
    )
}
finally {
    Remove-Item Env:PGPASSWORD -ErrorAction SilentlyContinue
}

Write-Host "PostgreSQL bootstrap completed for database '$DatabaseName' and user '$AppUser'."
