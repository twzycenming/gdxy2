# Generate the Windows VERSIONINFO resource for was_test.exe from APPVER.
# Usage: gen_app_version_rc.ps1 -AppVer 1.0.3 -Out build_rel/app_version.rc
param(
    [Parameter(Mandatory=$true)][string]$AppVer,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference = 'Stop'

$clean = $AppVer.Trim()
if ($clean -notmatch '^\d+(\.\d+){1,3}$') { throw "invalid APPVER: $AppVer (expected 1.0.3 or 1.0.3.4)" }
$parts = @($clean.Split('.') | ForEach-Object { [int]$_ })
while ($parts.Count -lt 4) { $parts += 0 }
foreach ($p in $parts) { if ($p -lt 0 -or $p -gt 65535) { throw "APPVER component out of range: $AppVer" } }

$comma = ($parts -join ',')
$templatePath = Join-Path $PSScriptRoot 'app_version.rc.in'
$text = [System.IO.File]::ReadAllText($templatePath, [System.Text.Encoding]::UTF8)
$text = $text.Replace('@APPVER_COMMA@', $comma).Replace('@APPVER@', $clean)

$outDir = Split-Path -Parent $Out
if ($outDir -and -not (Test-Path -LiteralPath $outDir)) { New-Item -ItemType Directory -Path $outDir -Force | Out-Null }

# Avoid touching the output when nothing changed, so unchanged builds don't relink needlessly.
# The template is UTF-8, but windres is called with -c 936 (same as src/h264/version.rc),
# so the generated rc must be GBK/codepage 936; otherwise Chinese descriptions become mojibake.
$gbk = [System.Text.Encoding]::GetEncoding(936)
$old = $null
if (Test-Path -LiteralPath $Out) { $old = [System.IO.File]::ReadAllText($Out, $gbk) }
if ($old -ne $text) {
    [System.IO.File]::WriteAllText($Out, $text, $gbk)
    Write-Output "[version] exe version -> $clean"
}