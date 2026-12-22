param([string]$Project=$PSScriptRoot,[string]$WebView2SdkDir=$env:WEBVIEW2_SDK_DIR,[string]$GooseCompiler=$env:GOOSE_COMPILER,[switch]$NoLaunch,[switch]$SkipRegistration)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$out=Join-Path $root 'build'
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
$caches=@("$out\swv-native\CMakeCache.txt","$root\build\CMakeCache.txt","$Project\build\CMakeCache.txt","$Project\out\build\x64-Release\CMakeCache.txt")
foreach($file in $caches){
    if(!(Test-Path -LiteralPath $file)){continue}
    foreach($line in Get-Content -LiteralPath $file){
        if($line -match '^GOOSE_COMPILER:[^=]+=(.*)$' -and (Test-Path -LiteralPath $Matches[1]) -and !$GooseCompiler){$GooseCompiler=$Matches[1]}
        if($line -match '^WEBVIEW2_SDK_DIR:[^=]+=(.*)$' -and (Test-Path -LiteralPath $Matches[1]) -and !$WebView2SdkDir){$WebView2SdkDir=$Matches[1]}
    }
}
if($GooseCompiler -and !(Test-Path -LiteralPath $GooseCompiler -PathType Leaf)){$GooseCompiler=$null}
if(!$GooseCompiler){
    $GooseCompiler=@("$Project\goose\build\Release\goose.exe","$Project\goose\build\goose.exe","$Project\tools\goose.exe","D:\Programs\Applications\Desktop\ZLauncher\goose\build\Release\goose.exe",(Get-Command goose.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1
}
if(!$GooseCompiler){ $GooseCompiler=''; Write-Host 'Using bundled search provider code.' }
function Test-SearchSdk([string]$dir){
    return ($dir -and (Test-Path "$dir\build\native\include\WebView2.h") -and (Select-String -LiteralPath "$dir\build\native\include\WebView2.h" -Pattern "ICoreWebView2_19" -SimpleMatch -Quiet) -and (Test-Path "$dir\build\native\x64\WebView2LoaderStatic.lib"))
}
if(!(Test-SearchSdk $WebView2SdkDir)){
    $WebView2SdkDir=$null
    foreach($folder in @("$env:USERPROFILE\.nuget\packages\microsoft.web.webview2","$env:LOCALAPPDATA\SearchWV-SDK","$Project\sdk","$Project\tools","$Project\packages")){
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
    $WebView2SdkDir="$env:LOCALAPPDATA\SearchWV-SDK\$version"
    if(!(Test-SearchSdk $WebView2SdkDir)){
        $archive=Join-Path $env:TEMP ("wv2-"+[guid]::NewGuid().ToString()+".zip")
        try{
            Invoke-WebRequest -UseBasicParsing "$base/$version/microsoft.web.webview2.$version.nupkg" -OutFile $archive
            Expand-Archive -LiteralPath $archive -DestinationPath $WebView2SdkDir -Force
        }finally{Remove-Item -LiteralPath $archive -Force -ErrorAction SilentlyContinue}
    }
}
if(!(Test-SearchSdk $WebView2SdkDir)){throw 'Missing WebView2 x64 SDK. Supply -WebView2SdkDir pointing to the package root.'}
Write-Host "Goose $GooseCompiler / WebView2 $WebView2SdkDir"
$obj=Join-Path $out 'swv-native'
$exe=Join-Path $out 'Release\Search WV.exe'
if(Get-Process -Name 'Search WV','SearchWV' -ErrorAction SilentlyContinue){
    throw 'Close Search WV windows before rebuilding. No sessions are force-closed.'
}
function Build-SearchWVRelease([string]$Compiler){
    $compilerArg=if($Compiler){"-DGOOSE_COMPILER:FILEPATH=$Compiler"}else{'-DGOOSE_COMPILER:STRING=OFF'}
    Invoke-SearchBuild -S $root -B $obj -G 'Visual Studio 17 2022' -A x64 "-DWEBVIEW2_SDK_DIR:PATH=$WebView2SdkDir" $compilerArg "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY:PATH=$out"
    Invoke-SearchBuild --build $obj --config Release --target SearchWV --parallel 4
}
try{ Build-SearchWVRelease $GooseCompiler }
catch{
    if(!$GooseCompiler){throw}
    Write-Warning 'Build failed. Retrying with the bundled C provider.'
    Build-SearchWVRelease ''
}
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw "Missing $exe"}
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
if(!$NoLaunch){Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)}
