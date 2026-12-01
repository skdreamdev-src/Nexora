<#
.SYNOPSIS
  Sets up the voice service: Python venv with pinned packages, the Kokoro voice model
  (SHA-256 verified) and the Whisper speech-recognition model.

  Models go to %LOCALAPPDATA%\NexoraTools\voice (override with NEXORA_TOOLS), Whisper to the
  Hugging Face cache. Re-running only fetches what is missing or changed.

  Licences: Kokoro-82M weights and voices Apache-2.0 (hexgrad/Kokoro-82M; ONNX export by
  kokoro-onnx, MIT); Whisper "base.en" converted by Systran (faster-whisper-base.en), MIT.
#>
[CmdletBinding()]
param([switch]$SkipVenv)

$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $PSScriptRoot  # VoiceService
$tools = if ($env:NEXORA_TOOLS) { $env:NEXORA_TOOLS } else { Join-Path $env:LOCALAPPDATA "NexoraTools" }
$kokoro = Join-Path $tools "voice\kokoro"
New-Item -ItemType Directory -Force $kokoro | Out-Null

$py = Join-Path $here ".venv\Scripts\python.exe"
if (-not $SkipVenv -and -not (Test-Path $py)) {
    Write-Host "Creating the venv (Python 3.12)..."
    python -m venv (Join-Path $here ".venv")
    & $py -m pip install --upgrade pip -q
    & $py -m pip install -r (Join-Path $here "requirements-dev.txt") -q
    & $py -m pip install -e $here --no-deps -q
}

$base = "https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0"
$files = [ordered]@{
    "kokoro-v1.0.onnx" = "7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5"
    "voices-v1.0.bin"  = "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d"
}
foreach ($name in $files.Keys) {
    $dest = Join-Path $kokoro $name
    $want = $files[$name]
    $ok = (Test-Path $dest) -and ((Get-FileHash $dest -Algorithm SHA256).Hash.ToLower() -eq $want)
    if (-not $ok) {
        Write-Host "Downloading $name ..."
        $tmp = "$dest.part"
        curl.exe -sSL --fail -o $tmp "$base/$name"
        if ($LASTEXITCODE -ne 0) { throw "download failed: $name" }
        $got = (Get-FileHash $tmp -Algorithm SHA256).Hash.ToLower()
        if ($got -ne $want) { Remove-Item $tmp -Force; throw "SHA-256 mismatch for $name (got $got)" }
        Move-Item -Force $tmp $dest
    }
    Write-Host "  $name OK"
}

Write-Host "Fetching the Whisper model (base.en) into the Hugging Face cache..."
& $py -c "from faster_whisper import download_model; print('  whisper:', download_model('base.en'))"
if ($LASTEXITCODE -ne 0) { throw "Whisper model download failed" }
Write-Host "Voice service ready. Try: .venv\Scripts\python -m nexora_voice say `"Hands up.`" --out test.wav"
