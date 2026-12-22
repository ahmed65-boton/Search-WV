param([string]$Project='F:\Search WV')
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Project).Path
if ($root -eq $PSScriptRoot) { throw 'Extract the patch separately from the source tree.' }
if (Get-Process -Name 'Search WV','SearchWV' -ErrorAction SilentlyContinue) { throw 'Close Search WV before patching.' }
$original=@{
    'Measure-SearchWV.ps1'=''
    'CMakeLists.txt'='1fa2e527c623d824d792ba2df8a9dbc125f2f74e1df4958867adbde615894f0b'
    'build.ps1'='df5d181b32db719c8d4072665f36137802ffed4a05098b35354797f0744696dd'
    'T440p-Notes.md'=''
    'Remove-SearchWV-Stale.ps1'=''
    'src/swv_vault_ui.cpp'='800502d6992fa7c3065de227aff929e959fa85d73edcf38e266b9ad38ebb2d80'
    'src/login_suggestions.h'='166a13b5a9a1ded101df7df087be05894be2d9a567ff7585f2a3c6bdba26dc09'
    'src/accounts.cpp'='e36665ff22560f7abb2b55c598826b3922a5fe7621ce7e1d8fbe02e9f6b7213f'
    'src/swv_downloads.cpp'='f78084a400c79d78cc1d1146d5b4e54f9ef6ca258dffe7457f2b5d732f47c14f'
    'src/svg_icons.cpp'='eea186678aea48f96a062f55dc3565969e3c84c9e8c9c72dc44847b641cf7b16'
    'src/webview2_adapter.cpp'='35396d7c39b75a91b005dd2caf91b991024e652eee1a900dc86a7cac89f084ff'
    'src/app.c'='30bd756e92b045986d97f6445ae3d2d5b8ad420d45a44c2dc3257a370b6ef3a5'
}
$changes=@{
    'Measure-SearchWV.ps1'='67c859ee786bf079cf0c7d7435bcdcd22f1d6fb21e34a682dd35648e69874729'
    'CMakeLists.txt'='17718c7fb49c8a23c572a320750bcaa997156cff2ad85fb5870e03f098ae2f81'
    'build.ps1'='e5ccf1875fc887ee5778efa7cf155a091df03e2ff7ad93c1a4e60fa6dd72098b'
    'T440p-Notes.md'='1f420b32210de00534beba61cbd4b3ecc615458f6e0ed975b89f22be135c7b3f'
    'Remove-SearchWV-Stale.ps1'='b52217d3c2d051f382d8be62a225d0c9b11c66e28895987b4fb68fe0929e9313'
    'src/swv_vault_ui.cpp'='1ac609b2289aa11cf09b966d4d3b426ca9e6608a197dc696001cea88cc4445df'
    'src/login_suggestions.h'='d20315fb64b47772e864acc1728cf85e581d36cd377c51dda69f63c07b5851e5'
    'src/accounts.cpp'='d54d347413f2bdad243c90834ced0f3a5d91dea91cc4bf6822021e2edc6dd314'
    'src/swv_downloads.cpp'='f30a0ecae3dac059563a7113e0a29580bec363144b469f1cef1749af7081d82c'
    'src/svg_icons.cpp'='4648153e55fb15120bee78e3511eaa1ea7e59e468ef30225d8fca979ab1aadbe'
    'src/webview2_adapter.cpp'='8269d351eac73032009f109e3e33535bcb43c5adf6d483433fb9a9880735ff71'
    'src/app.c'='799c2a9a28bc30c4ba95dc8fe6a28f7d523fd2e7034f29f1cb03e359f157175a'
}
$backup=Join-Path (Split-Path $root -Parent) ('SearchWV-backup-'+[guid]::NewGuid().ToString('N'))
foreach ($file in $changes.Keys) {
    $from=Join-Path $PSScriptRoot $file
    $to=Join-Path $root $file
    if ((Get-FileHash -LiteralPath $from -Algorithm SHA256).Hash -ne $changes[$file]) { throw "Damaged patch file $file" }
    if (Test-Path -LiteralPath $to -PathType Leaf) {
        $hash=(Get-FileHash -LiteralPath $to -Algorithm SHA256).Hash
        if ($hash -ne $changes[$file] -and $hash -ne $original[$file]) {
            throw "Local changes found in $file. Apply this patch to a fresh copy of the uploaded source instead."
        }
    } elseif ($original[$file]) { throw "Missing source $file" }
}
foreach ($file in (@($changes.Keys) + @('app.c','search.goose','webview2_adapter.cpp','src/searchwv.rc','src/svg_generated.inc','src/assets/search_wv.png','src/assets/search_wv.svg'))) {
    $old=Join-Path $root $file
    if (Test-Path -LiteralPath $old -PathType Leaf) {
        $dest=Join-Path $backup $file
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest)) | Out-Null
        Copy-Item -LiteralPath $old -Destination $dest
    }
}
Write-Host "Source backup saved in $backup"
foreach ($file in $changes.Keys) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $root $file) -Force
}
& (Join-Path $root 'build.ps1')
& (Join-Path $root 'Remove-SearchWV-Stale.ps1')
