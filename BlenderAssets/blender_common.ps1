# Shared helpers for the Nexora Blender scripts. Dot-source this file.

$NexoraRepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

function Resolve-NexoraBlender {
    param([string]$Blender = "")
    if ($Blender) {
        if (-not (Test-Path $Blender)) { throw "Blender not found: $Blender" }
        return (Resolve-Path $Blender).Path
    }
    if ($env:NEXORA_BLENDER) {
        if (-not (Test-Path $env:NEXORA_BLENDER)) { throw "NEXORA_BLENDER does not exist: $env:NEXORA_BLENDER" }
        return $env:NEXORA_BLENDER
    }
    # Newest installed Blender 5.x.
    $root = Join-Path $env:ProgramFiles "Blender Foundation"
    $found = Get-ChildItem $root -Directory -Filter "Blender 5.*" -ErrorAction SilentlyContinue |
        Sort-Object { [version]($_.Name -replace '^Blender ', '') } -Descending |
        ForEach-Object { Join-Path $_.FullName "blender.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $found) { throw "Blender 5.x not found. Install it, pass -Blender or set NEXORA_BLENDER." }
    return $found
}

function Resolve-NexoraTools {
    param([string]$ToolsDir = "")
    if ($ToolsDir) { return $ToolsDir }
    if ($env:NEXORA_TOOLS) { return $env:NEXORA_TOOLS }
    return (Join-Path $env:LOCALAPPDATA "NexoraTools")
}

# Runs a Blender Python script headless in the Nexora profile. Extra arguments follow "--".
function Invoke-NexoraBlender {
    param([string]$Script, [string[]]$ScriptArgs = @(), [string]$Blender = "", [string]$ToolsDir = "", [string]$Log = "")
    $exe = Resolve-NexoraBlender -Blender $Blender
    $env:BLENDER_USER_RESOURCES = Join-Path (Resolve-NexoraTools -ToolsDir $ToolsDir) "blender"
    if (-not (Test-Path (Join-Path $env:BLENDER_USER_RESOURCES "extensions\user_default\mpfb"))) {
        throw "MPFB is not installed in the Nexora profile. Run BlenderAssets\setup_blender_tools.ps1 first."
    }
    $blenderArgs = @("--background", "--python-exit-code", "1", "--python", $Script, "--") + $ScriptArgs
    if (-not $Log) { $Log = Join-Path ([IO.Path]::GetTempPath()) ("nexora-blender-{0}.log" -f [guid]::NewGuid()) }
    # Start-Process with redirect files: Windows PowerShell 5.1 turns a native program's stderr
    # into terminating errors under ErrorActionPreference=Stop, and Blender writes warnings there.
    $quoted = $blenderArgs | ForEach-Object { if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } }
    $out = "$Log.stdout"
    $err = "$Log.stderr"
    $proc = Start-Process -FilePath $exe -ArgumentList $quoted -NoNewWindow -PassThru -Wait `
        -RedirectStandardOutput $out -RedirectStandardError $err
    $null = $proc.Handle
    Get-Content $out, $err -ErrorAction SilentlyContinue | Set-Content -Path $Log -Encoding UTF8
    Remove-Item $out, $err -ErrorAction SilentlyContinue
    return $proc.ExitCode
}
