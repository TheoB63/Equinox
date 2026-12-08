param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Destination
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath (Join-Path $Source 'shaders\pbr.vert') -PathType Leaf)) {
    throw "Engine assets not found in $Source (shaders/pbr.vert is missing)."
}
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
Get-ChildItem -LiteralPath $Source -Force | Copy-Item -Destination $Destination -Recurse -Force
Write-Host "Engine assets copied: $Source -> $Destination"
