[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$WorkspaceRoot,
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [Parameter(Mandatory = $true)][string]$SettingsFile,
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [Parameter(Mandatory = $true)][string]$BuildName
)

$ErrorActionPreference = 'Stop'
$WorkspaceRoot = [IO.Path]::GetFullPath($WorkspaceRoot)
$ProjectRoot = [IO.Path]::GetFullPath($ProjectRoot)
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$EngineRoot = Join-Path $WorkspaceRoot 'equinox'
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$LogPath = Join-Path $OutputDirectory 'EquinoxBuild.log'
$ProgressPath = Join-Path $OutputDirectory 'EquinoxBuildProgress.json'
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$script:CurrentProgressPercent = 0
function Set-BuildProgress([int]$Percent, [string]$Stage) {
    $script:CurrentProgressPercent = $Percent
    $snapshot = @{ percent = $Percent; stage = $Stage; updated = [DateTime]::Now.ToString('o') } | ConvertTo-Json -Compress
    [IO.File]::WriteAllText($ProgressPath, $snapshot, $utf8NoBom)
    Write-Host ("[{0}%] {1}" -f $Percent, $Stage)
}
try {
    # Handshake immediately so the editor can distinguish script startup from
    # a PowerShell process that exists but never entered this build script.
    Set-BuildProgress 1 'PowerShell script entered; loading build settings'

    $SettingsFile = [IO.Path]::GetFullPath($SettingsFile)
    if (-not (Test-Path -LiteralPath $SettingsFile -PathType Leaf)) {
        throw "Build settings file not found: $SettingsFile"
    }
    $buildSettings = Get-Content -LiteralPath $SettingsFile -Raw | ConvertFrom-Json
    $SceneRelativePaths = @($buildSettings.scenes | ForEach-Object { [string]$_ } | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
    if ($SceneRelativePaths.Count -eq 0) { throw 'At least one scene must be included in the build.' }
    $IncludeTracy = [bool]$buildSettings.includeTracy
    $ShowFPS = [bool]$buildSettings.showFPS
    $AssetsRoot = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'assets')).TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
    if ($OutputDirectory.StartsWith($AssetsRoot, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Choose a build output folder outside the project assets directory.'
    }
    $ScenePaths = @()
    foreach ($relativeScene in $SceneRelativePaths) {
        $resolvedScene = [IO.Path]::GetFullPath((Join-Path $ProjectRoot $relativeScene))
        if (-not $resolvedScene.StartsWith($AssetsRoot, [StringComparison]::OrdinalIgnoreCase) -or
            -not (Test-Path -LiteralPath $resolvedScene -PathType Leaf)) {
            throw "Included scene must be an existing file inside the project's assets folder: $resolvedScene"
        }
        $ScenePaths += $resolvedScene
    }
    $StartupScenePath = $ScenePaths[0]

    if (-not (Test-Path -LiteralPath (Join-Path $EngineRoot 'source\equinox\core\App.h'))) {
        throw "Equinox source tree not found under $EngineRoot"
    }
    if (-not (Test-Path -LiteralPath (Join-Path $ProjectRoot 'assets') -PathType Container)) {
        throw "Project has no assets directory: $ProjectRoot"
    }
    Set-BuildProgress 3 'Build settings and project paths validated'
    Write-Host "Equinox Windows x64 build"
    Write-Host "Workspace: $WorkspaceRoot"
    Write-Host "Project:   $ProjectRoot"
    Write-Host "Startup:   $StartupScenePath"
    Write-Host "Scenes:    $($SceneRelativePaths.Count) included"
    Write-Host "Tracy:     $IncludeTracy"
    Write-Host "Show FPS:  $ShowFPS"
    Write-Host "Output:    $OutputDirectory"

    # Regenerate the Visual Studio project graph from the repository's Premake file.
    Set-BuildProgress 6 'Generating Visual Studio projects with Premake'
    $Premake = Join-Path $WorkspaceRoot 'extern\premake\windows\premake5.exe'
    if (-not (Test-Path -LiteralPath $Premake -PathType Leaf)) {
        throw "Bundled Premake executable not found: $Premake"
    }
    Push-Location $WorkspaceRoot
    try {
        $premakeArgs = @('--file=premake5.lua')
        if ($IncludeTracy) { $premakeArgs += '--include-tracy' }
        $premakeArgs += 'vs2022'
        & $Premake @premakeArgs
        if ($LASTEXITCODE -ne 0) { throw "Premake failed with exit code $LASTEXITCODE" }
    }
    finally { Pop-Location }
    Set-BuildProgress 15 'Premake generation complete; locating Visual Studio MSBuild'

    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw 'Visual Studio Installer (vswhere.exe) was not found. Install Visual Studio with Desktop development with C++.'
    }
    $msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    if (-not $msbuild -or -not (Test-Path -LiteralPath $msbuild)) {
        throw 'MSBuild.exe was not found. Install the Visual Studio C++ workload.'
    }

    $runtimeProject = Join-Path $WorkspaceRoot 'equinoxRuntime\EquinoxRuntime.vcxproj'
    $buildToolProject = Join-Path $WorkspaceRoot 'equinoxBuildTool\EquinoxBuildTool.vcxproj'
    if (-not (Test-Path -LiteralPath $runtimeProject) -or -not (Test-Path -LiteralPath $buildToolProject)) {
        throw 'Runtime/build-tool Visual Studio projects were not generated by Premake.'
    }

    Set-BuildProgress 22 'Building EquinoxRuntime and engine dependencies (Dist | x64)'
    Write-Host 'Building runtime (and engine dependencies) in Dist | x64...'
    & $msbuild $runtimeProject /m /nologo /v:normal /p:Configuration=Dist /p:Platform=x64
    if ($LASTEXITCODE -ne 0) { throw "Runtime MSBuild failed with exit code $LASTEXITCODE" }
    Set-BuildProgress 45 'Runtime build complete; building the script compiler tool'
    Write-Host 'Building the project-script build helper (Dist | x64)...'
    & $msbuild $buildToolProject /m /nologo /v:normal /p:Configuration=Dist /p:Platform=x64
    if ($LASTEXITCODE -ne 0) { throw "Build-tool MSBuild failed with exit code $LASTEXITCODE" }
    Set-BuildProgress 63 'Script compiler tool built; checking build outputs'

    $binRoot = Join-Path $WorkspaceRoot 'bin\windows-x86_64\Dist'
    $runtimeExe = Join-Path $binRoot 'EquinoxRuntime\EquinoxRuntime.exe'
    $buildToolExe = Join-Path $binRoot 'EquinoxBuildTool\EquinoxBuildTool.exe'
    if (-not (Test-Path -LiteralPath $runtimeExe -PathType Leaf)) {
        throw "Runtime executable was not produced: $runtimeExe"
    }
    if (-not (Test-Path -LiteralPath $buildToolExe -PathType Leaf)) {
        throw "Script build helper was not produced: $buildToolExe"
    }

    Set-BuildProgress 68 'Compiling project C++ scripts against the Dist engine ABI'
    Write-Host 'Compiling project C++ scripts against the Dist engine ABI...'
    & $buildToolExe --engine-root $EngineRoot --project-root $ProjectRoot
    if ($LASTEXITCODE -ne 0) { throw "Project scripts failed to compile (exit $LASTEXITCODE)" }
    $scriptsDll = Join-Path $ProjectRoot 'Library\ScriptBuild\bin\Dist\ProjectScripts.dll'
    if (-not (Test-Path -LiteralPath $scriptsDll -PathType Leaf)) {
        throw "Compiled ProjectScripts.dll is missing: $scriptsDll"
    }
    Set-BuildProgress 78 'Project scripts compiled; preparing package staging folder'

    $safeName = ($BuildName -replace '[^A-Za-z0-9_-]', '_').Trim('_')
    if ([string]::IsNullOrWhiteSpace($safeName)) { $safeName = 'EquinoxGame' }
    $finalPackage = Join-Path $OutputDirectory $safeName
    $staging = Join-Path $OutputDirectory ($safeName + '.staging-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $staging -Force | Out-Null

    try {
        Set-BuildProgress 80 'Staging runtime files and selected build configuration'
        # Runtime-side DLLs (including the Vulkan loader and shaderc) are produced
        # by the runtime project's post-build copy steps.
        Get-ChildItem -LiteralPath (Split-Path -Parent $runtimeExe) -File |
            Where-Object { $_.Extension -in '.exe', '.dll' } |
            Copy-Item -Destination $staging -Force
        Set-BuildProgress 84 'Runtime executable and DLLs copied; copying engine and project assets'

        $engineAssetsSource = Join-Path $EngineRoot 'assets'
        $engineAssetsDest = Join-Path $staging 'equinox\assets'
        New-Item -ItemType Directory -Path $engineAssetsDest -Force | Out-Null
        Get-ChildItem -LiteralPath $engineAssetsSource -Force |
            Copy-Item -Destination $engineAssetsDest -Recurse -Force

        # Copy the complete project asset tree so UUID/meta references, imported
        # artifacts, scripts and future scene dependencies remain intact.
        $projectAssetsDest = Join-Path $staging 'assets'
        New-Item -ItemType Directory -Path $projectAssetsDest -Force | Out-Null
        Get-ChildItem -LiteralPath (Join-Path $ProjectRoot 'assets') -Force |
            Copy-Item -Destination $projectAssetsDest -Recurse -Force
        Set-BuildProgress 90 'Project and engine assets copied; writing game configuration'

        Copy-Item -LiteralPath $scriptsDll -Destination (Join-Path $staging 'ProjectScripts.dll') -Force

        # Preserve already-imported artifacts and their hashes. The runtime can
        # then load UUID-backed model/material/texture data without reimporting
        # every source asset on first launch.
        $sourceLibrary = Join-Path $ProjectRoot 'Library'
        if (Test-Path -LiteralPath (Join-Path $sourceLibrary 'Artifacts') -PathType Container) {
            New-Item -ItemType Directory -Path (Join-Path $staging 'Library') -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $sourceLibrary 'Artifacts') -Destination (Join-Path $staging 'Library') -Recurse -Force
        }
        if (Test-Path -LiteralPath (Join-Path $sourceLibrary 'State.json') -PathType Leaf) {
            New-Item -ItemType Directory -Path (Join-Path $staging 'Library') -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $sourceLibrary 'State.json') -Destination (Join-Path $staging 'Library\State.json') -Force
        }

        $projectName = Split-Path -Leaf $ProjectRoot
        $sourceProject = Get-ChildItem -LiteralPath $ProjectRoot -Filter '*.eqnproj' -File | Select-Object -First 1
        if ($sourceProject) {
            try {
                $sourceInfo = Get-Content -LiteralPath $sourceProject.FullName -Raw | ConvertFrom-Json
                if ($sourceInfo.name) { $projectName = [string]$sourceInfo.name }
            } catch { Write-Warning "Could not read source project metadata; using '$projectName'." }
        }
        $projectFileName = $safeName + '.eqnproj'
        $projectJson = @{ name = $projectName; version = '1.0.0' } | ConvertTo-Json -Depth 4
        [IO.File]::WriteAllText((Join-Path $staging $projectFileName), $projectJson, $utf8NoBom)

        $sceneListInPackage = @($SceneRelativePaths | ForEach-Object { $_.Replace('\', '/') })
        $configJson = @{
            projectFile = $projectFileName
            scene = $sceneListInPackage[0]
            scenes = $sceneListInPackage
            includeTracy = $IncludeTracy
            showFPS = $ShowFPS
        } | ConvertTo-Json -Depth 4
        [IO.File]::WriteAllText((Join-Path $staging 'GameConfig.json'), $configJson, $utf8NoBom)

        @(
            'Equinox standalone game package',
            '',
            'Launch EquinoxRuntime.exe to start the configured startup scene.',
            'Requires Windows x64, a Vulkan-capable GPU and its current graphics driver.',
            'Visual C++ 2015-2022 x64 Redistributable may be required on a clean PC.'
        ) | Set-Content -LiteralPath (Join-Path $staging 'README.txt') -Encoding UTF8

        Set-BuildProgress 97 'Configuration written; replacing the final package folder'
        if (Test-Path -LiteralPath $finalPackage) {
            Remove-Item -LiteralPath $finalPackage -Recurse -Force
        }
        Move-Item -LiteralPath $staging -Destination $finalPackage
    }
    catch {
        if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
        throw
    }

    Write-Host "Build package ready: $finalPackage"
    Write-Host "Startup scene:      $($sceneListInPackage[0])"
    Write-Host "Included scenes:    $($sceneListInPackage.Count)"
    Set-BuildProgress 100 'Build complete'
}
catch {
    $failureMessage = $_.Exception.Message
    try { Set-BuildProgress $script:CurrentProgressPercent ("FAILED: " + $failureMessage) } catch {}
    Write-Host ("BUILD FAILED: " + $failureMessage)
    throw
}
finally {
    # PowerShell stdout/stderr are redirected to EquinoxBuild.log by the editor.
}
