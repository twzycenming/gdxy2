param(
    [Parameter(Mandatory=$true)][string]$Cmd,
    [long]$RunId = 0,
    [string]$Out = "",
    [string]$Message = "",
    [int]$WaitSec = 0,
    [string[]]$Files = @(),
    [string]$Path = "",
    [string]$Ref = "main"
)
$ErrorActionPreference = 'Stop'
$Repo = "twzycenming/gdxy2"
$RepoDir = "D:\c++\gdxy2"
$git = "C:\Program Files\Git\cmd\git.exe"
$cred = (("protocol=https`nhost=github.com`n`n" | & $git credential fill 2>$null) -join "`n")
$tok  = (($cred -split "`n" | Where-Object { $_ -like 'password=*' }) -replace '^password=','').Trim()
if (-not $tok) { throw "取不到 GitHub token" }
$Api = "https://api.github.com"

$script:client = [System.Net.Http.HttpClient]::new()
$script:client.Timeout = [TimeSpan]::FromSeconds(120)

function ApiSend([string]$Method, [string]$Path, $BodyObj) {
    for ($i = 1; $i -le 6; $i++) {
        try {
            $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::new($Method), "$Api$Path")
            $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
            $req.Headers.Add("User-Agent", "gdxy2-builder")
            $req.Headers.Add("Accept", "application/vnd.github+json")
            if ($null -ne $BodyObj) {
                $json = $BodyObj | ConvertTo-Json -Depth 60 -Compress
                $req.Content = [System.Net.Http.StringContent]::new($json, [Text.Encoding]::UTF8, "application/json")
            }
            $resp = $script:client.SendAsync($req).GetAwaiter().GetResult()
            $text = $resp.Content.ReadAsStringAsync().GetAwaiter().GetResult()
            if ([int]$resp.StatusCode -ge 400) { throw "HTTP $([int]$resp.StatusCode): $($text.Substring(0,[Math]::Min(200,$text.Length)))" }
            return $text
        } catch {
            Write-Host ("    第 {0} 次失败: {1}" -f $i, $_.Exception.Message.Split("`n")[0])
            Start-Sleep -Seconds (2 * $i)
        }
    }
    throw "请求失败: $Method $Path"
}

function GetRuns([int]$n = 5) {
    return (ApiSend 'GET' "/repos/$Repo/actions/workflows/ios.yml/runs?per_page=$n" $null) | ConvertFrom-Json
}

function ShowRun($run) {
    $num = $run.run_number
    Write-Host ("run #{0} status={1} concl={2} id={3} sha={4}" -f $num, $run.status, $run.conclusion, $run.id, ([string]$run.head_sha).Substring(0,7))
    if ($run.status -ne 'completed') {
        $jobs = (ApiSend 'GET' "/repos/$Repo/actions/runs/$($run.id)/jobs" $null) | ConvertFrom-Json
        foreach ($j in $jobs.jobs) {
            Write-Host ("  job {0}: {1}/{2}" -f $j.name, $j.status, $j.conclusion)
            foreach ($s in $j.steps) { Write-Host ("    [{0}] {1}" -f $s.status, $s.name) }
        }
    }
}

switch ($Cmd) {
    'poll' {
        $deadline = (Get-Date).AddSeconds($WaitSec)
        while ($true) {
            $runs = GetRuns 3
            $r = $runs.workflow_runs[0]
            ShowRun $r
            if ($r.status -eq 'completed') { break }
            if ((Get-Date) -ge $deadline) { Write-Host "(还没完)"; break }
            Start-Sleep -Seconds 25
        }
    }
    'log' {
        if (-not $RunId) { $RunId = (GetRuns 1).workflow_runs[0].id }
        $jobs = (ApiSend 'GET' "/repos/$Repo/actions/runs/$RunId/jobs" $null) | ConvertFrom-Json
        $job = $jobs.jobs[0]
        Write-Host ("job={0} {1} {2}" -f $job.id, $job.name, $job.conclusion)
        $dest = if ($Out) { $Out } else { Join-Path $RepoDir "ios\_joblog.zip" }
        $url = "https://api.github.com/repos/$Repo/actions/jobs/$($job.id)/logs"
        $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, $url)
        $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
        $req.Headers.Add("User-Agent", "gdxy2-builder")
        $resp = $script:client.SendAsync($req).GetAwaiter().GetResult()
        Write-Host ("logs HTTP {0}" -f [int]$resp.StatusCode)
        $bytes = $resp.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
        [IO.File]::WriteAllBytes($dest, $bytes)
        Write-Host ("日志 {0} 字节 -> {1}" -f $bytes.Length, $dest)
    }
    'art' {
        # 下载最近一次成功 run 的 gdxy2-ios 产物
        $runs = (GetRuns 10).workflow_runs
        $ok = $runs | Where-Object { $_.status -eq 'completed' -and $_.conclusion -eq 'success' } | Select-Object -First 1
        if (-not $ok) { throw "没有成功的 run" }
        Write-Host ("用 run #{0} id={1} sha={2} 的产物" -f $ok.run_number, $ok.id, ([string]$ok.head_sha).Substring(0,7))
        $arts = (ApiSend 'GET' "/repos/$Repo/actions/runs/$($ok.id)/artifacts" $null) | ConvertFrom-Json
        $a = $arts.artifacts | Where-Object { $_.name -eq 'gdxy2-ios' } | Select-Object -First 1
        if (-not $a) { throw "该 run 没有 gdxy2-ios 产物" }
        Write-Host ("产物 {0} {1} 字节" -f $a.name, $a.size_in_bytes)
        $dest = if ($Out) { $Out } else { Join-Path $RepoDir "ios\gdxy2-ios-new.zip" }
        $url = $a.archive_download_url
        for ($k = 1; $k -le 20; $k++) {
            try {
                $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, $url)
                $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
                $req.Headers.Add("User-Agent", "gdxy2-builder")
                $resp = $script:client.SendAsync($req, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
                if ([int]$resp.StatusCode -ne 200) { Write-Host ("第 {0} 次 HTTP {1}" -f $k, [int]$resp.StatusCode); Start-Sleep -Seconds 4; continue }
                $ms = $resp.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
                $fs = [IO.File]::Create($dest)
                $ms.CopyTo($fs); $fs.Close(); $ms.Close()
                Write-Host ("下载完成 {0} 字节 -> {1}" -f (Get-Item $dest).Length, $dest)
                break
            } catch {
                Write-Host ("第 {0} 次中断: {1}" -f $k, $_.Exception.Message.Split("`n")[0])
                Start-Sleep -Seconds 4
            }
        }
    }
    'push' {
        $refInfo = (ApiSend 'GET' "/repos/$Repo/git/ref/heads/main" $null) | ConvertFrom-Json
        $headSha = [string]$refInfo.object.sha
        $headCommit = (ApiSend 'GET' "/repos/$Repo/git/commits/$headSha" $null) | ConvertFrom-Json
        $baseTree = [string]$headCommit.tree.sha
        Write-Host "远端 head = $headSha"
        Write-Host "base tree = $baseTree"
        $entries = @()
        foreach ($f in $Files) {
            $abs = Join-Path $RepoDir ($f -replace '/','\')
            $bytes = [IO.File]::ReadAllBytes($abs)
            $blob = (ApiSend 'POST' "/repos/$Repo/git/blobs" @{ content = [Convert]::ToBase64String($bytes); encoding = 'base64' }) | ConvertFrom-Json
            $bsha = [string]$blob.sha
            if (-not $bsha) { throw "建 blob 失败: $f" }
            Write-Host ("  blob {0}  {1}  ({2} 字节)" -f $bsha.Substring(0,8), $f, $bytes.Length)
            $entries += @{ path = $f; mode = '100644'; type = 'blob'; sha = $bsha }
        }
        $tree = (ApiSend 'POST' "/repos/$Repo/git/trees" @{ base_tree = $baseTree; tree = $entries }) | ConvertFrom-Json
        $treeSha = [string]$tree.sha
        $commit = (ApiSend 'POST' "/repos/$Repo/git/commits" @{ message = $Message; tree = $treeSha; parents = @($headSha) }) | ConvertFrom-Json
        $commitSha = [string]$commit.sha
        $patched = (ApiSend 'PATCH' "/repos/$Repo/git/refs/heads/main" @{ sha = $commitSha; force = $false }) | ConvertFrom-Json
        Write-Host ""
        Write-Host "已推送: $commitSha"
    }
    'file' {
        # 取远端单个文件到本地（用于核对远端现状）
        if (-not $Out) { $Out = Join-Path $RepoDir ("_remote_check\" + ($Path -replace '/','\')) }
        $dir = Split-Path -Parent $Out
        if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
        $url = "https://api.github.com/repos/$Repo/contents/$Path" + "?ref=$Ref"
        for ($k = 1; $k -le 20; $k++) {
            try {
                $req = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, $url)
                $req.Headers.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $tok)
                $req.Headers.Add("User-Agent", "gdxy2-builder")
                $req.Headers.Add("Accept", "application/vnd.github.raw")
                $resp = $script:client.SendAsync($req, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
                if ([int]$resp.StatusCode -ne 200) { Write-Host ("第 {0} 次 HTTP {1}" -f $k, [int]$resp.StatusCode); Start-Sleep -Seconds 4; continue }
                $bytes = $resp.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
                [IO.File]::WriteAllBytes($Out, $bytes)
                Write-Host ("OK {0} ({1} 字节)" -f $Out, $bytes.Length)
                break
            } catch {
                Write-Host ("第 {0} 次中断: {1}" -f $k, $_.Exception.Message.Split("`n")[0])
                Start-Sleep -Seconds 4
            }
        }
    }
    default { throw "未知命令: $Cmd" }
}