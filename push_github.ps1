# ===========================================================================
#  push_github.ps1  ── 推送到 GitHub 前，先挑一个当前能用的 github.com IP
#
#  背景：国内网络下 github.com 的 IP 经常被掐（TCP 连得上、TLS 握手被重置，
#        或者慢到几十 KB/s）。固定的 hosts 绑定过几天就会失效。
#        本脚本每次推送前重新扫一批候选 IP，挑最快的一个写进 hosts，
#        再执行 git push。由「推送前自动选IP.bat」调用，也可以直接右键运行。
#
#  用法：
#    powershell -ExecutionPolicy Bypass -File push_github.ps1
#    powershell -ExecutionPolicy Bypass -File push_github.ps1 -RepoDir D:\c++\gdxy2 -Branch main
#    powershell -ExecutionPolicy Bypass -File push_github.ps1 -NoPush      # 只换 IP 不推送
#
#  说明：改 hosts 需要管理员权限，脚本会自动弹一次 UAC 提权。
#        改动前的 hosts 备份在 C:\Windows\System32\drivers\etc\hosts.bak_<日期>
# ===========================================================================
param(
    [string]$RepoDir = 'D:\c++\gdxy2',
    [string]$Branch  = 'main',
    [switch]$NoPush
)

$ErrorActionPreference = 'SilentlyContinue'
$Hosts      = Join-Path $env:SystemRoot 'System32\drivers\etc\hosts'
$ProbeUrl   = 'https://github.com/robots.txt'      # 小文件，够判断通不通 + 比快慢
$GitRepoUrl = 'https://github.com/twzycenming/gdxy2'

# ---- 候选 IP：GitHub 各地边缘节点，失效是常态，多备几个 ----
$Candidates = @(
    '20.27.177.113',  '20.200.245.247', '20.26.156.215',  '20.29.134.23',
    '140.82.116.3',   '140.82.113.3',   '140.82.114.3',   '140.82.112.3',
    '20.205.243.166', '20.233.83.145',  '20.6.7.17',      '20.248.137.48',
    '4.237.22.38',    '20.201.28.151',  '20.112.250.133', '20.26.156.216',
    '20.175.192.147', '140.82.121.3',   '140.82.112.4',   '20.205.243.168'
)

Write-Host ''
Write-Host '===========================================' -ForegroundColor Cyan
Write-Host '  选一个能用的 GitHub IP，然后推送' -ForegroundColor Cyan
Write-Host '===========================================' -ForegroundColor Cyan
Write-Host ''

# ---------------------------------------------------------------------------
#  0. 管理员权限检查（改 hosts 必须有）
# ---------------------------------------------------------------------------
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host '需要管理员权限才能改 hosts，正在提权…（UAC 点"是"）' -ForegroundColor Yellow
    Start-Process powershell -Verb RunAs -ArgumentList @(
        '-NoProfile', '-NoExit', '-ExecutionPolicy', 'Bypass',
        '-File', "`"$PSCommandPath`"",
        '-RepoDir', "`"$RepoDir`"",
        '-Branch',  "`"$Branch`""
    )
    exit 0
}

# ---------------------------------------------------------------------------
#  1. 扫一遍候选 IP
# ---------------------------------------------------------------------------
Write-Host '[1/4] 扫描候选 IP（每个最多 6 秒，共约 1 分钟）…'
$best      = $null
$bestTime  = [double]::MaxValue
$aliveList = @()

foreach ($ip in $Candidates) {
    $raw = (& curl.exe -sS -m 6 --resolve "github.com:443:$ip" -o NUL -w '%{http_code}|%{size_download}|%{time_total}' $ProbeUrl 2>&1) -join ' '
    if ($raw -match '(\d{3})\|(\d+)\|([\d.]+)') {
        $code = [int]$Matches[1]
        $size = [int]$Matches[2]
        $sec  = [double]$Matches[3]
        if ($code -eq 200 -and $size -gt 0) {
            $aliveList += [pscustomobject]@{ IP = $ip; 秒 = [math]::Round($sec,2) }
            Write-Host ("    OK   {0,-16} {1,5:N2}s" -f $ip, $sec) -ForegroundColor Green
            if ($sec -lt $bestTime) { $bestTime = $sec; $best = $ip }
        } else {
            Write-Host ("    死   {0,-16} code={1}" -f $ip, $code) -ForegroundColor DarkGray
        }
    } else {
        Write-Host ("    死   {0,-16} 超时/被重置" -f $ip) -ForegroundColor DarkGray
    }
}

if (-not $best) {
    Write-Host ''
    Write-Host '  × 一个 IP 都不通，说明这条线路现在整体被掐。' -ForegroundColor Red
    Write-Host '    建议：换手机热点 / 开加速器（Watt Toolkit 等）后重跑本脚本。' -ForegroundColor Yellow
    Write-Host ''
    return
}

Write-Host ''
Write-Host ("  选中的 IP：{0}（{1:N2}s）" -f $best, $bestTime) -ForegroundColor Green
Write-Host ''

# ---------------------------------------------------------------------------
#  2. 写进 hosts（先备份）
# ---------------------------------------------------------------------------
Write-Host '[2/4] 写入 hosts…'
$bak = "$Hosts.bak_" + (Get-Date -Format 'yyyyMMdd_HHmmss')
Copy-Item -LiteralPath $Hosts -Destination $bak -Force

$content = Get-Content -LiteralPath $Hosts -Raw
if ($content -match '(?m)^\s*\S+\s+github\.com\s*$') {
    $new = $content -replace '(?m)^\s*\S+\s+github\.com\s*$', "$best github.com"
} else {
    $new = $content.TrimEnd() + "`r`n$best github.com`r`n"
}
Set-Content -LiteralPath $Hosts -Value $new -NoNewline -Encoding utf8
ipconfig /flushdns | Out-Null
Write-Host "    github.com -> $best    （备份：$bak）" -ForegroundColor Green

# ---------------------------------------------------------------------------
#  3. 走系统解析复核一次
# ---------------------------------------------------------------------------
Write-Host '[3/4] 用系统 DNS 复核…'
$code = (& curl.exe -sS -m 20 -o NUL -w '%{http_code}' $ProbeUrl 2>&1) -join ''
if ($code -match '200') {
    Write-Host '    OK，github.com 可以访问了' -ForegroundColor Green
} else {
    Write-Host "    警告：复核返回 $code，可能还是不稳，先继续尝试推送" -ForegroundColor Yellow
}
Write-Host ''

if ($NoPush) {
    Write-Host '已按 -NoPush 退出，hosts 已更新。' -ForegroundColor Cyan
    return
}

# ---------------------------------------------------------------------------
#  4. 推送
# ---------------------------------------------------------------------------
Write-Host '[4/4] 开始 git push（慢链路可能要 20~40 分钟，别关窗口）…'
Write-Host '      如果弹出 GitHub 授权页，登录后点 Authorize，回来这里会自动继续。'
Write-Host ''

Set-Location $RepoDir
$sw = [Diagnostics.Stopwatch]::StartNew()
git -c http.version=HTTP/1.1 `
    -c http.postBuffer=524288000 `
    -c http.lowSpeedLimit=0 `
    -c http.lowSpeedTime=999999 `
    push -u origin $Branch
$rc = $LASTEXITCODE
$sw.Stop()

Write-Host ''
if ($rc -eq 0) {
    Write-Host ("  推送成功，用时 {0:N0} 秒" -f $sw.Elapsed.TotalSeconds) -ForegroundColor Green
    Write-Host "  下一步：打开 $GitRepoUrl/actions 点 Run workflow" -ForegroundColor Cyan
} else {
    Write-Host ("  推送失败（退出码 $rc）" -f $rc) -ForegroundColor Red
    Write-Host '  常见原因：' -ForegroundColor Yellow
    Write-Host '    · IP 又死了      → 重跑一次本脚本'
    Write-Host '    · 没授权          → 浏览器里点完 Authorize 再重跑'
    Write-Host '    · 仓库不存在/名字错 → 确认 github.com/twzycenming/gdxy2 已建好'
}
Write-Host ''