# SPDX-License-Identifier: GPL-3.0-only
# The shipped installer with Windows' certificate revocation servers out of reach, as on a network that blocks them:
# the engine checks revocation, and must go on (soft fail) when the answer cannot be had, in good time.
#
#   -Mode refused   the servers' names point at 0.0.0.0 in the hosts file: a connection fails at once
#   -Mode dropped   their names point at 192.0.2.1 (TEST-NET-1, which nothing answers), so what is asked of them
#                   goes unanswered until it times out; and a Windows Firewall rule blocks their real addresses,
#                   for anything that would reach them all the same
#
# The servers are those named in the certificates the installer meets (their CRL distribution points and their
# authority information: OCSP and the issuers' certificates), read here from the live chains. Then smoke-shipped.ps1
# runs as a standard user made for this run, whose profile has no revocation answers cached, without a second try,
# within -LimitSeconds. The hosts file and the rule are put back however it ends.
#
#   installer\host\tests\revocation-offline.ps1 -Exe build\installer\host\PortalLauncherInstaller.exe -Mode dropped
#
# It changes the machine's hosts file and firewall, so it runs only on a CI runner.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][ValidateSet('refused', 'dropped')][string]$Mode,
    [int]$LimitSeconds = 900
)

$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'revocation-offline.ps1 changes the hosts file and the firewall: CI runners only.' }

# The hosts the installer talks to, and the revocation servers their chains name.
$sites = 'api.github.com', 'github.com', 'objects.githubusercontent.com', 'release-assets.githubusercontent.com', 'portallauncher.com'
$servers = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($site in $sites) {
    try {
        $tcp = [Net.Sockets.TcpClient]::new($site, 443)
        $ssl = [Net.Security.SslStream]::new($tcp.GetStream(), $false)
        $ssl.AuthenticateAsClient($site)
        # The chain, built again from the certificate the site gave (its intermediates come from the store and AIA).
        $leaf = [Security.Cryptography.X509Certificates.X509Certificate2]::new($ssl.RemoteCertificate)
        $chain = [Security.Cryptography.X509Certificates.X509Chain]::new()
        $chain.ChainPolicy.RevocationMode = 'NoCheck'
        $null = $chain.Build($leaf)
        foreach ($cert in @($leaf) + @($chain.ChainElements | ForEach-Object Certificate)) {
            foreach ($ext in $cert.Extensions) {
                if ($ext.Oid.Value -in '2.5.29.31', '1.3.6.1.5.5.7.1.1') {
                    foreach ($m in [regex]::Matches($ext.Format($false), 'https?://([^/\s,]+)')) { $null = $servers.Add($m.Groups[1].Value) }
                }
            }
        }
        $ssl.Dispose(); $tcp.Dispose()
    } catch { Write-Host "  (could not read the chain of ${site}: $($_.Exception.Message))" }
}
foreach ($site in $sites) { $null = $servers.Remove($site) }
if ($servers.Count -eq 0) { throw 'no revocation servers were found in the chains: the test would prove nothing' }
Write-Host "revocation servers ($Mode): $($servers -join ', ')"

$hosts = Join-Path $env:SystemRoot 'System32\drivers\etc\hosts'
$saved = [IO.File]::ReadAllBytes($hosts)
$rule = 'PortalInstallerRevocationDrop'
try {
    if ($Mode -eq 'dropped') {
        $addresses = foreach ($s in $servers) {
            foreach ($type in 'A', 'AAAA') { Resolve-DnsName $s -Type $type -ErrorAction SilentlyContinue | Where-Object { $_.IPAddress } | ForEach-Object IPAddress }
        }
        $addresses = @($addresses | Sort-Object -Unique)
        if ($addresses.Count) {
            New-NetFirewallRule -DisplayName $rule -Direction Outbound -Action Block -RemoteAddress $addresses | Out-Null
            Write-Host "blocked: $($addresses -join ', ')"
        }
    }
    $to = if ($Mode -eq 'refused') { '0.0.0.0' } else { '192.0.2.1' }
    $lines = foreach ($s in $servers) { "$to $s" }
    [IO.File]::AppendAllText($hosts, "`r`n# PortalInstallerRevocation`r`n" + ($lines -join "`r`n") + "`r`n")
    ipconfig /flushdns | Out-Null
    # Nothing Windows already knows answers for it: the machine's chain cache is resynced, and the run's user is new,
    # so its own URL cache is empty.
    $null = certutil -setreg chain\ChainCacheResyncFiletime '@now'
    $null = certutil -urlcache * delete

    $started = Get-Date
    & (Join-Path $PSScriptRoot 'as-standard-user.ps1') -Script smoke-shipped.ps1 -Exe $Exe -Out "C:\PortalRevocation-$Mode" `
        -User "portalrv$($Mode.Substring(0, 3))" -Also @{ NoRetry = $true; LimitSeconds = $LimitSeconds }
    $code = $LASTEXITCODE
    $took = [int]((Get-Date) - $started).TotalSeconds
    Write-Host "with the revocation servers $Mode, the shipped installer's smoke test exited $code in $took s"
    exit $code
} finally {
    [IO.File]::WriteAllBytes($hosts, $saved)
    ipconfig /flushdns | Out-Null
    Remove-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue
}
