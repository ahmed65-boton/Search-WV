[CmdletBinding(SupportsShouldProcess)]
param()
$ErrorActionPreference='Stop'
$manifest=@{
    'app.c'='f270c0fbcf74cd0c13b9140637aff66d63a6fa2621d0dbab974a4682e0d88afa'
    'webview2_adapter.cpp'='32a3fae894b506d8096d344d85c568d5b458dc88e86a2cb80efdde460d6e7d99'
    'search.goose'='e5daa1c5f68071c7ac12fac86e6be271845dc454c399c98005371c80ee5d3701'
}
$cmake=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'CMakeLists.txt'))
foreach ($name in $manifest.Keys) {
    $path=Join-Path $PSScriptRoot $name
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { continue }
    $source="src/$name"
    if ($name -eq 'search.goose') { $source='src/goose/search.goose' }
    if (!$cmake.Contains($source) -or !(Test-Path -LiteralPath (Join-Path $PSScriptRoot $source) -PathType Leaf)) {
        throw "Cannot confirm active source $source"
    }
    if (((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $manifest[$name]) {
        Write-Warning "Kept changed file or link $path"
        continue
    }
    if ($PSCmdlet.ShouldProcess($path,'Remove unused root copy')) {
        Remove-Item -LiteralPath $path -Verbose
    }
}
