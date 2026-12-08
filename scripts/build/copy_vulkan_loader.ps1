param([Parameter(Mandatory = $true)][string]$Destination)
$ErrorActionPreference = 'Stop'
# SDK first: its redistributable loader is preferred over an installed system copy.
$candidates = @()
if ($env:VULKAN_SDK) {
    $candidates += (Join-Path $env:VULKAN_SDK 'Bin\vulkan-1.dll')
    $candidates += (Join-Path $env:VULKAN_SDK 'bin\vulkan-1.dll')
}
# Common SDK installations, even when VULKAN_SDK is not set.
if ($env:SystemDrive) {
    $sdkRoot = Join-Path $env:SystemDrive 'VulkanSDK'
    if (Test-Path -LiteralPath $sdkRoot) {
        Get-ChildItem -LiteralPath $sdkRoot -Directory | Sort-Object Name -Descending | ForEach-Object {
            $candidates += (Join-Path $_.FullName 'Bin\vulkan-1.dll')
        }
    }
}
# Sysnative avoids 32-bit process filesystem redirection on 64-bit Windows.
if ($env:windir) {
    $candidates += (Join-Path $env:windir 'Sysnative\vulkan-1.dll')
    $candidates += (Join-Path $env:windir 'System32\vulkan-1.dll')
}
$source = $candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if (-not $source) {
    Write-Error 'vulkan-1.dll not found. Install the Vulkan SDK or a Vulkan driver on the build machine.'
    exit 1
}
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
Copy-Item -LiteralPath $source -Destination (Join-Path $Destination 'vulkan-1.dll') -Force
Write-Host "Vulkan loader: $source -> $Destination"
