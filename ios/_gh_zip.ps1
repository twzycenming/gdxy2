param(
    [string]$Repo = "twzycenming/gdxy2",
    [string]$Dest = "D:\c++\gdxy2\ios\gdxy2-ios-new.zip",
    [long]$Expect = 0,
    [long]$RunId = 0
)
$ErrorActionPreference = 'Stop'
$git = "C:\Program Files\Git\cmd\git.exe"
$cred = (("protocol=https`nhost=github.com`n`n" | & $git credential fill 2>$null) -join "`n")
$tok  = (($cred -split "`n" | Where-Object { $_ -like 'password=*' }) -replace '^password=','').Trim()
$client = [System.Net.Http.HttpClient]::new()
$client.Timeout = [TimeSpan]::FromSeconds(600)

function ApiGet($url) {
    $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, $url)
    $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
    $req.Headers.Add("User-Agent", "gdxy2-builder")
    $req.Headers.Add("Accept", "application/vnd.github+json")
    $resp = $client.SendAsync($req).GetAwaiter().GetResult()
    if ([int]$resp.StatusCode -ge 400) { throw "HTTP $([int]$resp.StatusCode)" }
    return $resp.Content.ReadAsStringAsync().GetAwaiter().GetResult()
}

if (-not $RunId) {
    $runs = (ApiGet "https://api.github.com/repos/$Repo/actions/workflows/ios.yml/runs?per_page=10") | ConvertFrom-Json
    $ok = $runs.workflow_runs | Where-Object { $_.status -eq 'completed' -and $_.conclusion -eq 'success' } | Select-Object -First 1
    if (-not $ok) { throw "没有成功的 run" }
    $RunId = $ok.id
    Write-Host ("用 run #{0} sha={1}" -f $ok.run_number, ([string]$ok.head_sha).Substring(0,7))
}
$arts = (ApiGet "https://api.github.com/repos/$Repo/actions/runs/$RunId/artifacts") | ConvertFrom-Json
$a = $arts.artifacts | Where-Object { $_.name -eq 'gdxy2-ios' } | Select-Object -First 1
if (-not $a) { throw "没有 gdxy2-ios 产物" }
$total = [long]$a.size_in_bytes
Write-Host ("产物大小 = {0} 字节" -f $total)
if (-not $Expect) { $Expect = $total }

for ($attempt = 1; $attempt -le 40; $attempt++) {
    $have = 0
    if (Test-Path $Dest) { $have = (Get-Item $Dest).Length }
    if ($have -ge $Expect) { Write-Host "已完整: $have 字节"; break }
    Write-Host ("第 {0} 次: 已有 {1}/{2} 字节，继续下载…" -f $attempt, $have, $Expect)
    try {
        $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, $a.archive_download_url)
        $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
        $req.Headers.Add("User-Agent", "gdxy2-builder")
        if ($have -gt 0) { $req.Headers.Range = [System.Net.Http.Headers.RangeHeaderValue]::new($have, $null) }
        $resp = $client.SendAsync($req, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
        $code = [int]$resp.StatusCode
        if ($code -ne 200 -and $code -ne 206) { Write-Host "  HTTP $code"; Start-Sleep 5; continue }
        $mode = if ($code -eq 206 -and $have -gt 0) { 'append' } else { 'create' }
        $stream = $resp.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
        $fs = if ($mode -eq 'append') { [IO.File]::Open($Dest, [IO.FileMode]::Append, [IO.FileAccess]::Write) } else { [IO.File]::Create($Dest) }
        $buf = New-Object byte[] 262144
        $lastTick = Get-Date
        while (($n = $stream.Read($buf, 0, $buf.Length)) -gt 0) {
            $fs.Write($buf, 0, $n)
            if (((Get-Date) - $lastTick).TotalSeconds -ge 10) {
                $fs.Flush(); $lastTick = Get-Date
                Write-Host ("  … {0} 字节" -f (Get-Item $Dest).Length)
            }
        }
        $fs.Close(); $stream.Close()
        Write-Host ("  本次结束，当前 {0} 字节" -f (Get-Item $Dest).Length)
    } catch {
        Write-Host ("  中断: {0}" -f $_.Exception.Message.Split("`n")[0])
        Start-Sleep 4
    }
}
$final = (Get-Item $Dest).Length
Write-Host ("最终 {0} / {1} 字节" -f $final, $Expect)