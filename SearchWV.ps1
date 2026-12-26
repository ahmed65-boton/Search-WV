param(
    [string]$Project=$PSScriptRoot,
    [string]$WebView2SdkDir=$env:WEBVIEW2_SDK_DIR,
    [string]$Aria2Path,
    [string]$WebView2RuntimeDir,
    [string]$ExportPath,
    [string]$Version='0.1.0',
    [string]$UpdateManifestUrl='',
    [string]$UpdateManifestOut='',
    [string]$UpdatePackageUrl='',
    [string]$UpdateAllowedHost='',
    [string]$CertificateThumbprint='',
    [string]$UpdatePublisherThumbprint='',
    [string]$TimestampUrl='',
    [switch]$Installer,
    [switch]$Export,
    [switch]$NoLaunch,
    [switch]$Clean,
    [switch]$SkipRegistration,
    [switch]$Measure,
    [ValidateRange(1,120)][int]$Samples=5,
    [switch]$Details
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot

function Invoke-SearchWVMeasure {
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
}

if($Measure){
    Invoke-SearchWVMeasure
    return
}

$out=Join-Path $root 'build'
if($Export){$NoLaunch=$true;$SkipRegistration=$true}

# Stop only the Search WV application processes before touching build outputs.
# This is intentionally forceful because a hung WebView can block replacement.
$running=@(Get-Process -Name 'Search WV','SearchWV' -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $PID })
$taskkill=Join-Path $env:WINDIR 'System32\taskkill.exe'
foreach($process in $running){
    Write-Warning "Force-closing Search WV and its child processes (PID $($process.Id)); unsaved work may be lost."
    $killOutput=& $taskkill /PID $process.Id /T /F 2>&1
    $killCode=$LASTEXITCODE
    if($killCode -ne 0){Write-Warning ($killOutput -join [Environment]::NewLine)}
}
$deadline=[DateTime]::UtcNow.AddSeconds(5)
do {
    $remaining=@(Get-Process -Name 'Search WV','SearchWV' -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $PID })
    if(!$remaining.Count){break}
    Start-Sleep -Milliseconds 200
} while([DateTime]::UtcNow -lt $deadline)
if($remaining.Count){throw "Could not close Search WV process(es): $($remaining.Id -join ', ')"}

# Keep the CMake tree for fast incremental builds. Use -Clean to remove build
# outputs, the SDK cache, the system dependency cache, and downloaded archives.
if($Clean){
    foreach($cleanPath in @(
        $out,
        (Join-Path $env:LOCALAPPDATA 'Search WV\Cache'),
        (Join-Path $env:LOCALAPPDATA 'SearchWV-SDK'),
        (Join-Path $env:LOCALAPPDATA 'SearchWV-Cache')
    )){
        if(Test-Path -LiteralPath $cleanPath){
            Write-Host "Cleaning cache: $cleanPath" -ForegroundColor Yellow
            Remove-Item -LiteralPath $cleanPath -Recurse -Force
        }
    }
}
New-Item -ItemType Directory -Force -Path $out | Out-Null

$cmake=(Get-Command cmake.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source
if(!$cmake){
    $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    if(Test-Path $vswhere){
        $cmake=& $vswhere -latest -products '*' -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' | Select-Object -First 1
    }
}
if(!$cmake){throw 'Install CMake 3.24+ and Visual Studio 2022 Desktop development with C++.'}
function Invoke-SearchBuild {
    & $cmake @args
    if($LASTEXITCODE -ne 0){throw "CMake failed ($LASTEXITCODE). See the first error above."}
}
Write-Host 'Using the bundled C search provider.'
function Test-SearchSdk([string]$dir){
    return ($dir -and (Test-Path "$dir\build\native\include\WebView2.h") -and (Select-String -LiteralPath "$dir\build\native\include\WebView2.h" -Pattern "ICoreWebView2_19" -SimpleMatch -Quiet) -and (Test-Path "$dir\build\native\x64\WebView2LoaderStatic.lib"))
}
if(!(Test-SearchSdk $WebView2SdkDir)){
    $WebView2SdkDir=$null
    foreach($folder in @("$env:USERPROFILE\.nuget\packages\microsoft.web.webview2","$env:LOCALAPPDATA\Search WV\Cache\WebView2-SDK","$env:LOCALAPPDATA\SearchWV-SDK","$Project\sdk","$Project\tools","$Project\packages")){
        if(!(Test-Path -LiteralPath $folder)){continue}
        $WebView2SdkDir=Get-ChildItem -LiteralPath $folder -Filter WebView2.h -File -Recurse -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | ForEach-Object { $_.Directory.Parent.Parent.Parent.FullName } | Where-Object {Test-SearchSdk $_} | Select-Object -First 1
        if($WebView2SdkDir){break}
    }
}
if(!$WebView2SdkDir){
    $base='https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2'
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $version=(Invoke-RestMethod "$base/index.json").versions | Where-Object {$_ -match '^\d+\.\d+\.\d+\.\d+$'} | Select-Object -Last 1
    if(!$version){throw 'No stable WebView2 SDK found.'}
    $WebView2SdkDir="$env:LOCALAPPDATA\Search WV\Cache\WebView2-SDK\$version"
    if(!(Test-SearchSdk $WebView2SdkDir)){
        $archive=Join-Path $env:TEMP ("wv2-"+[guid]::NewGuid().ToString()+".zip")
        try{
            Invoke-WebRequest -UseBasicParsing "$base/$version/microsoft.web.webview2.$version.nupkg" -OutFile $archive
            Expand-Archive -LiteralPath $archive -DestinationPath $WebView2SdkDir -Force
        }finally{Remove-Item -LiteralPath $archive -Force -ErrorAction SilentlyContinue}
    }
}
if(!(Test-SearchSdk $WebView2SdkDir)){throw 'Missing WebView2 x64 SDK. Supply -WebView2SdkDir pointing to the package root.'}
Write-Host "WebView2 $WebView2SdkDir"
$ariaPackage=$null
$cacheRoot=Join-Path $env:LOCALAPPDATA 'Search WV\Cache'
New-Item -ItemType Directory -Force -Path $cacheRoot | Out-Null
if($Aria2Path){$ariaPackage=Split-Path -Parent ([IO.Path]::GetFullPath($Aria2Path))}
else{
    $ariaPackage=Join-Path $cacheRoot 'aria2-1.37.0-win-64bit-build1'
    $Aria2Path=Join-Path $ariaPackage 'aria2c.exe'
    if(!(Test-Path -LiteralPath $Aria2Path -PathType Leaf)){
        $archive=Join-Path $cacheRoot 'aria2-1.37.0-win-64bit-build1.zip'
        if(!(Test-Path -LiteralPath $archive -PathType Leaf)){
            Invoke-WebRequest -UseBasicParsing 'https://github.com/aria2/aria2/releases/download/release-1.37.0/aria2-1.37.0-win-64bit-build1.zip' -OutFile $archive
        }
        $hash=(Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
        if($hash -ne '67D015301EEF0B612191212D564C5BB0A14B5B9C4796B76454276A4D28D9B288'){
            Remove-Item -LiteralPath $archive -Force
            throw 'The aria2 release archive did not match its published SHA-256.'
        }
        if(Test-Path -LiteralPath $ariaPackage){Remove-Item -LiteralPath $ariaPackage -Recurse -Force}
        Expand-Archive -LiteralPath $archive -DestinationPath $cacheRoot -Force
        if(!(Test-Path -LiteralPath $Aria2Path -PathType Leaf)){
            throw 'aria2c.exe was missing from the verified release archive.'
        }
    }
}
if(!(Test-Path -LiteralPath $Aria2Path -PathType Leaf)){throw "aria2c.exe not found: $Aria2Path"}
$obj=Join-Path $out 'swv-native'
$exe=Join-Path $out 'Release\Search WV.exe'
function Build-SearchWVRelease{
    Invoke-SearchBuild -S $root -B $obj -G 'Visual Studio 17 2022' -A x64 "-DWEBVIEW2_SDK_DIR:PATH=$WebView2SdkDir" "-DSWV_VERSION:STRING=$Version" "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY:PATH=$out" '-DCMAKE_MSVC_RUNTIME_LIBRARY:STRING=MultiThreaded'
    $parallel=[Math]::Max(2,[Environment]::ProcessorCount)
    Invoke-SearchBuild --build $obj --config Release --target SearchWV SearchWV-Updater SearchWV-Deletion --parallel $parallel
}
Build-SearchWVRelease
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw "Missing $exe"}
Copy-Item -LiteralPath $Aria2Path -Destination (Join-Path (Split-Path $exe) 'aria2c.exe') -Force
$releaseDir=Split-Path $exe
$setupExe=Join-Path $releaseDir 'Search WV Setup.exe'
$updaterExe=Join-Path $releaseDir 'Search WV Updater.exe'
$deletionExe=Join-Path $releaseDir 'Search WV Deletion.exe'
if(!(Test-Path -LiteralPath $updaterExe -PathType Leaf) -or !(Test-Path -LiteralPath $deletionExe -PathType Leaf)){throw 'Missing updater or deletion executable.'}

# Generate RCDATA payload entries only after the release binaries exist, then
# compile Setup with all install payloads embedded in the resulting executable.
$termsPath=Join-Path $obj 'installer_terms.txt'
$terms=Get-Content -LiteralPath (Join-Path $root 'src\installer_terms.txt') -Raw
$ariaLicense=Join-Path (Split-Path -Parent $Aria2Path) 'COPYING'
if(Test-Path -LiteralPath $ariaLicense){$terms+="`r`n`r`n----- aria2 COPYING -----`r`n"+(Get-Content -LiteralPath $ariaLicense -Raw)}
[IO.File]::WriteAllText($termsPath,$terms,[Text.UTF8Encoding]::new($false))
$payloadRc=Join-Path $obj 'installer_payload.rc'
$payloads=@(
    @{Id='IDR_PAYLOAD_SEARCHWV';Path=$exe},
    @{Id='IDR_PAYLOAD_UPDATER';Path=$updaterExe},
    @{Id='IDR_PAYLOAD_ARIA2';Path=(Join-Path $releaseDir 'aria2c.exe')},
    @{Id='IDR_PAYLOAD_DELETION';Path=$deletionExe},
    @{Id='IDR_PAYLOAD_TOS';Path=$termsPath}
)
$rcLines=@('#include "installer_resource.h"')
foreach($payload in $payloads){
    $resourcePath=[IO.Path]::GetFullPath($payload.Path).Replace([char]92,[char]47)
    $rcLines+="$($payload.Id) RCDATA `"$resourcePath`""
}
[IO.File]::WriteAllText($payloadRc,($rcLines -join "`r`n")+"`r`n",[Text.UTF8Encoding]::new($false))
Invoke-SearchBuild -S $root -B $obj -G 'Visual Studio 17 2022' -A x64 "-DWEBVIEW2_SDK_DIR:PATH=$WebView2SdkDir" "-DSWV_VERSION:STRING=$Version" "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY:PATH=$out" '-DCMAKE_MSVC_RUNTIME_LIBRARY:STRING=MultiThreaded'
$parallel=[Math]::Max(2,[Environment]::ProcessorCount)
Invoke-SearchBuild --build $obj --config Release --target SearchWV-Setup --parallel $parallel
if(!(Test-Path -LiteralPath $setupExe -PathType Leaf)){throw 'Missing self-contained setup executable.'}
if($CertificateThumbprint){
    $cert=@(Get-ChildItem Cert:\CurrentUser\My,Cert:\LocalMachine\My -ErrorAction SilentlyContinue | Where-Object { $_.Thumbprint -replace '\s','' -eq ($CertificateThumbprint -replace '\s','') -and $_.HasPrivateKey }) | Select-Object -First 1
    if(!$cert){throw 'The Authenticode certificate/private key was not found.'}
    if(!$UpdatePublisherThumbprint){$UpdatePublisherThumbprint=$cert.Thumbprint}
    foreach($signedFile in @($exe,$setupExe,$updaterExe,$deletionExe)){
        $sigArgs=@{FilePath=$signedFile;Certificate=$cert;HashAlgorithm='SHA256'}
        if($TimestampUrl){$sigArgs.TimestampServer=$TimestampUrl}
        $signature=Set-AuthenticodeSignature @sigArgs
        if($signature.Status -ne 'Valid'){throw ('Authenticode signing failed for '+$signedFile+': '+$signature.StatusMessage)}
    }
    Write-Host 'Signed Search WV executables with Authenticode.' -ForegroundColor Green
}
Write-Host "Built $exe" -ForegroundColor Green
if(!$SkipRegistration){
    function Set-SearchWVString([string]$Subkey,[string]$Name,[string]$Value){
        $k=[Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($Subkey)
        try{$k.SetValue($Name,$Value,[Microsoft.Win32.RegistryValueKind]::String)}
        finally{$k.Dispose()}
    }
    try{
        $command='"'+$exe+'" "%1"'
        $icon='"'+$exe+'",0'
        $base='Software\Clients\StartMenuInternet\SearchWV'
        $caps="$base\Capabilities"
        $class='Software\Classes\SearchWV.URL'
        Set-SearchWVString $class '' 'Search WV Web Link'
        Set-SearchWVString $class 'URL Protocol' ''
        Set-SearchWVString "$class\DefaultIcon" '' $icon
        Set-SearchWVString "$class\shell\open\command" '' $command
        Set-SearchWVString $base '' 'Search WV'
        Set-SearchWVString "$base\DefaultIcon" '' $icon
        Set-SearchWVString "$base\shell\open\command" '' ('"'+$exe+'"')
        Set-SearchWVString $caps 'ApplicationName' 'Search WV'
        Set-SearchWVString $caps 'ApplicationDescription' 'Open web links in Search WV.'
        Set-SearchWVString $caps 'ApplicationIcon' $icon
        Set-SearchWVString "$caps\Startmenu" 'StartMenuInternet' 'SearchWV'
        foreach($scheme in 'http','https'){Set-SearchWVString "$caps\URLAssociations" $scheme 'SearchWV.URL'}
        Set-SearchWVString 'Software\RegisteredApplications' 'Search WV' $caps
        Write-Host 'Registered for HTTP and HTTPS. Windows default choices preserved.'
    }catch{Write-Warning "Browser registration failed. $($_.Exception.Message)"}
}
if($Export){
    if(!$WebView2RuntimeDir){
        $runtimeRoots=@("${env:ProgramFiles(x86)}\Microsoft\EdgeWebView\Application","$env:ProgramFiles\Microsoft\EdgeWebView\Application")
        $WebView2RuntimeDir=$runtimeRoots | Where-Object {Test-Path -LiteralPath $_} | ForEach-Object {
            Get-ChildItem -LiteralPath $_ -Directory | Where-Object {Test-Path -LiteralPath (Join-Path $_.FullName 'msedgewebview2.exe')} | Sort-Object {[version]($_.Name -replace '[^0-9.].*$','')} -Descending | Select-Object -First 1 -ExpandProperty FullName
        } | Select-Object -First 1
    }
    if(!$WebView2RuntimeDir -or !(Test-Path -LiteralPath (Join-Path $WebView2RuntimeDir 'msedgewebview2.exe'))){throw 'A fixed WebView2 runtime folder is required for a self-contained export. Supply -WebView2RuntimeDir.'}
    $portableRoot=Join-Path $out 'portable'
    $stage=Join-Path $portableRoot 'Search WV'
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    Copy-Item -LiteralPath $exe -Destination $stage
    Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'aria2c.exe') -Destination $stage
    Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'Search WV Setup.exe') -Destination $stage
    Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'Search WV Updater.exe') -Destination $stage
    Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'Search WV Deletion.exe') -Destination $stage
    $runtimeMarker=Join-Path $portableRoot '.webview-runtime-source'
    $runtimeTarget=Join-Path $stage 'WebView2Runtime'
    $runtimeReady=(Test-Path -LiteralPath (Join-Path $runtimeTarget 'msedgewebview2.exe')) -and
        (Test-Path -LiteralPath $runtimeMarker) -and
        ((Get-Content -LiteralPath $runtimeMarker -Raw).Trim() -eq [IO.Path]::GetFullPath($WebView2RuntimeDir))
    if(!$runtimeReady){
        if(Test-Path -LiteralPath $runtimeTarget){
            $resolved=(Resolve-Path -LiteralPath $runtimeTarget).Path
            if(!$resolved.StartsWith((Resolve-Path -LiteralPath $stage).Path+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Runtime staging path escaped the portable folder.'}
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
        Copy-Item -LiteralPath $WebView2RuntimeDir -Destination $runtimeTarget -Recurse
        Set-Content -LiteralPath $runtimeMarker -Value ([IO.Path]::GetFullPath($WebView2RuntimeDir)) -Encoding UTF8
    }
    if($ariaPackage -and (Test-Path -LiteralPath (Join-Path $ariaPackage 'COPYING'))){
        Copy-Item -LiteralPath (Join-Path $ariaPackage 'COPYING') -Destination (Join-Path $stage 'aria2-COPYING.txt')
        Copy-Item -LiteralPath (Join-Path $ariaPackage 'LICENSE.OpenSSL') -Destination (Join-Path $stage 'aria2-LICENSE.OpenSSL.txt')
        Copy-Item -LiteralPath (Join-Path $ariaPackage 'AUTHORS') -Destination (Join-Path $stage 'aria2-AUTHORS.txt')
    }
    $sourceArchive=Join-Path $cacheRoot 'aria2-source-release-1.37.0.zip'
    if(!(Test-Path -LiteralPath $sourceArchive)){
        Invoke-WebRequest -UseBasicParsing 'https://github.com/aria2/aria2/archive/refs/tags/release-1.37.0.zip' -OutFile $sourceArchive
    }
    Copy-Item -LiteralPath $sourceArchive -Destination (Join-Path $stage 'aria2-source-release-1.37.0.zip')
    @'
Search WV portable folder

Run "Search WV.exe". The matching fixed WebView2 runtime and aria2c downloader are included beside it.
Downloads are saved to the Windows Downloads folder by default, or to the custom folder chosen in Settings.
The aria2 source archive and license notices are included for redistribution compliance.
'@ | Set-Content -LiteralPath (Join-Path $stage 'PORTABLE-README.txt') -Encoding UTF8
    if(!$ExportPath){$ExportPath=Join-Path $root 'Search WV-portable.zip'}
    $ExportPath=[IO.Path]::GetFullPath($ExportPath)
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $ExportPath -CompressionLevel Optimal -Force
    if($UpdateManifestOut){
        if(!$UpdatePackageUrl){throw '-UpdatePackageUrl is required with -UpdateManifestOut.'}
        $packageUri=[Uri]$UpdatePackageUrl
        if($packageUri.Scheme -ne 'https'){throw 'Update package URLs must use HTTPS.'}
        if(!$UpdateAllowedHost){$UpdateAllowedHost=$packageUri.Host}
        if(!$UpdatePublisherThumbprint){throw '-UpdatePublisherThumbprint is required with -UpdateManifestOut.'}
        $manifest=@{
            version=$Version
            package_url=$UpdatePackageUrl
            allowed_host=$UpdateAllowedHost
            package_sha256=(Get-FileHash -LiteralPath $ExportPath -Algorithm SHA256).Hash.ToLowerInvariant()
            publisher_thumbprint=($UpdatePublisherThumbprint -replace '\s','').ToLowerInvariant()
        } | ConvertTo-Json -Compress
        $UpdateManifestOut=[IO.Path]::GetFullPath($UpdateManifestOut)
        [IO.File]::WriteAllText($UpdateManifestOut,$manifest,(New-Object Text.UTF8Encoding($false)))
        Write-Host "Update manifest: $UpdateManifestOut" -ForegroundColor Green
    }
    Write-Host "Portable ZIP: $ExportPath" -ForegroundColor Green
}
elseif($Installer){
    foreach($requiredFile in @($exe,$setupExe,$updaterExe,$deletionExe,(Join-Path $releaseDir 'aria2c.exe'))){
        if(!(Test-Path -LiteralPath $requiredFile -PathType Leaf)){throw "Offline installer package is missing $requiredFile"}
    }
    $setupArgs=if($UpdateManifestUrl){'/manifest `"'+$UpdateManifestUrl+'`"'}else{''}
    Start-Process -FilePath $setupExe -ArgumentList $setupArgs -WorkingDirectory $releaseDir
}
elseif(!$NoLaunch){Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)}
