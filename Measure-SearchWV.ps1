param([ValidateRange(1,120)][int]$Samples=5,[switch]$Details)
$ErrorActionPreference='Stop'
$rows = foreach ($sample in 1..$Samples) {
    if ($sample -gt 1) { Start-Sleep -Seconds 2 }
    $sessionId=(Get-Process -Id $PID).SessionId
    $processes=@(Get-CimInstance Win32_Process -Filter "SessionId=$sessionId" -Property ProcessId,ParentProcessId,Name,CreationDate)
    $owners=@{}
    foreach ($p in $processes) {
        if ($p.Name -in 'Search WV.exe','SearchWV.exe') { $owners[$p.ProcessId]='Search WV' }
        if ($p.Name -eq 'librewolf.exe') { $owners[$p.ProcessId]='LibreWolf' }
    }
    if (!$owners.Count) { throw 'Open Search WV or LibreWolf first.' }
    $byId=@{}
    foreach ($p in $processes) { $byId[$p.ProcessId]=$p }
    # Follow only the engine children of Search WV, never unrelated Edge hosts.
    do {
        $added=$false
        foreach ($p in $processes) {
            $family=$owners[$p.ParentProcessId]
            if (!$family -or $owners.ContainsKey($p.ProcessId)) { continue }
            if ($p.CreationDate -lt $byId[$p.ParentProcessId].CreationDate) { continue }
            if (($family -eq 'Search WV' -and $p.Name -eq 'msedgewebview2.exe') -or
                ($family -eq 'LibreWolf' -and $p.Name -in 'firefox.exe','plugin-container.exe','crashreporter.exe')) {
                $owners[$p.ProcessId]=$family
                $added=$true
            }
        }
    } while ($added)
    $perf=@{}
    foreach ($counter in (Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Property IDProcess,WorkingSetPrivate,PrivateBytes)) {
        $perf[[uint32]$counter.IDProcess]=$counter
    }
    foreach ($browser in 'Search WV','LibreWolf') {
        $ids=@($owners.Keys | Where-Object { $owners[$_] -eq $browser })
        if (!$ids.Count) { continue }
        $resident=0L
        $committed=0L
        $working=0L
        $missing=0
        foreach ($id in $ids) {
            $c=$perf[[uint32]$id]
            if ($null -eq $c.WorkingSetPrivate -or $null -eq $c.PrivateBytes) { $missing++; continue }
            $live=Get-Process -Id $id -ErrorAction SilentlyContinue
            if (!$live -or $live.ProcessName -ne [IO.Path]::GetFileNameWithoutExtension($byId[$id].Name)) { $missing++; continue }
            $working+=$live.WorkingSet64
            if ($Details) {
                Write-Host ('{0} PID {1}  private {2:N2} MiB  working set {3:N2} MiB' -f $live.ProcessName,$id,($c.WorkingSetPrivate/1MB),($live.WorkingSet64/1MB))
            }
            $resident+=$c.WorkingSetPrivate
            $committed+=$c.PrivateBytes
        }
        if ($missing) { Write-Warning "Skipped incomplete sample $sample for $browser"; continue }
        if ($sample -eq 1 -and $browser -eq 'LibreWolf' -and $ids.Count -eq 1) {
            Write-Warning 'Only one LibreWolf process detected. Check for a loaded page before comparing.'
        }
        $wv=@($processes | Where-Object { $_.Name -eq 'msedgewebview2.exe' -and $ids -contains $_.ProcessId })
        [pscustomobject]@{
            Browser=$browser
            Sample=$sample
            Processes=$ids.Count
            WebView2=$wv.Count
            PrivateRAM_MiB=[math]::Round($resident/1MB,2)
            WorkingSetSum_MiB=[math]::Round($working/1MB,2)
            Commit_MiB=[math]::Round($committed/1MB,1)
        }
    }
}
if (!$rows) { throw 'No complete samples. Check Windows performance counters and retry.' }
$rows | Format-Table -AutoSize
$rows | Group-Object Browser | ForEach-Object {
    $stats=$_.Group | Measure-Object -Property PrivateRAM_MiB -Average -Maximum
    '{0} private RAM averaged {1:N1} MiB and peaked at {2:N1} MiB across {3} samples.' -f $_.Name,$stats.Average,$stats.Maximum,$stats.Count
}
