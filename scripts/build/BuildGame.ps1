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
    if ([string]::IsNullOrWhiteSpace($safeName)) { $safeName = 'Game' }
    $finalPackage = Join-Path $OutputDirectory $safeName
    $staging = Join-Path $OutputDirectory ($safeName + '.staging-' + [guid]::NewGuid().ToString('N'))
    $dataName = $safeName + '_Data'
    $dataRoot = Join-Path $staging $dataName
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    New-Item -ItemType Directory -Path $dataRoot -Force | Out-Null

    function Get-AssetTypeCode([string]$Path) {
        switch ([IO.Path]::GetExtension($Path).ToLowerInvariant()) {
            { $_ -in '.png', '.jpg', '.tga' } { return 1 } # Texture
            { $_ -in '.fbx', '.obj', '.gltf', '.glb', '.dae', '.blend', '.md5mesh' } { return 2 } # Model
            '.mat' { return 3 } # Material
            { $_ -in '.glsl', '.vert', '.frag', '.comp' } { return 4 } # Shader
            default { return 0 }
        }
    }

    function Get-RelativePathString([string]$BasePath, [string]$TargetPath) {
        $base = [IO.Path]::GetFullPath($BasePath).TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
        $target = [IO.Path]::GetFullPath($TargetPath)
        $baseUri = [Uri]$base
        $targetUri = [Uri]$target
        return [Uri]::UnescapeDataString($baseUri.MakeRelativeUri($targetUri).ToString()).Replace('/', [IO.Path]::DirectorySeparatorChar)
    }

    function Add-UUIDReference([object]$Value, [System.Collections.Generic.List[string]]$References, [bool]$IncludeGenericUUID = $false) {
        if ($null -eq $Value) { return }
        if ($Value -is [System.Collections.IDictionary]) {
            foreach ($key in $Value.Keys) {
                if ([string]$key -match '(?i)(modeluuid|materialuuid|shaderuuid|textureuuid|shader)$' -or ($IncludeGenericUUID -and [string]$key -ieq 'uuid')) {
                    $candidate = [string]$Value[$key]
                    if ($candidate -match '^[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}$' -and $candidate -notmatch '^0{8}-0{4}-0{4}-0{4}-0{12}$') { $References.Add($candidate.ToLowerInvariant()) }
                }
                Add-UUIDReference $Value[$key] $References $IncludeGenericUUID
            }
            return
        }
        if ($Value -is [System.Management.Automation.PSCustomObject]) {
            foreach ($property in $Value.PSObject.Properties) {
                if ($property.Name -match '(?i)(modeluuid|materialuuid|shaderuuid|textureuuid|shader)$' -or ($IncludeGenericUUID -and $property.Name -ieq 'uuid')) {
                    $candidate = [string]$property.Value
                    if ($candidate -match '^[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}$' -and $candidate -notmatch '^0{8}-0{4}-0{4}-0{4}-0{12}$') { $References.Add($candidate.ToLowerInvariant()) }
                }
                Add-UUIDReference $property.Value $References $IncludeGenericUUID
            }
            return
        }
        if ($Value -is [System.Collections.IEnumerable] -and $Value -isnot [string]) {
            foreach ($item in $Value) { Add-UUIDReference $item $References $IncludeGenericUUID }
        }
    }

    function Get-ModelMaterialUUIDs([string]$ArtifactPath) {
        $result = [System.Collections.Generic.List[string]]::new()
        $bytes = [IO.File]::ReadAllBytes($ArtifactPath)
        # AssetHeader (12 bytes), then ModelHeader. Material UUIDs follow at byte 32.
        if ($bytes.Length -lt 32 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne 'LUTH') { return $result }
        $materialCount = [BitConverter]::ToUInt32($bytes, 16)
        $offset = 32
        if ($materialCount -gt 100000 -or ($offset + [int64]$materialCount * 16) -gt $bytes.Length) { throw "Invalid model artifact layout: $ArtifactPath" }
        for ($i = 0; $i -lt $materialCount; ++$i) {
            $parts = [System.Collections.Generic.List[string]]::new()
            for ($b = 0; $b -lt 16; ++$b) {
                $parts.Add($bytes[$offset + ($i * 16) + $b].ToString('x2'))
                if ($b -in 3, 5, 7, 9) { $parts.Add('-') }
            }
            $uuid = $parts -join ''
            if ($uuid -ne '00000000-0000-0000-0000-000000000000') { $result.Add($uuid) }
        }
        return $result
    }

    try {
        Set-BuildProgress 80 'Staging named player executable and runtime dependencies'
        $runtimeFolder = Split-Path -Parent $runtimeExe
        Copy-Item -LiteralPath $runtimeExe -Destination (Join-Path $staging ($safeName + '.exe')) -Force
        # Vulkan's loader is installed with Vulkan-capable Windows graphics drivers;
        # do not ship a second copy that can mask the machine's driver loader.
        Get-ChildItem -LiteralPath $runtimeFolder -File -Filter '*.dll' |
            Where-Object { $_.Name -ine 'vulkan-1.dll' -and $_.Name -ine 'shaderc_shared.dll' } |
            Copy-Item -Destination $staging -Force
        $shadercDll = Join-Path $runtimeFolder 'shaderc_shared.dll'
        if (-not (Test-Path -LiteralPath $shadercDll -PathType Leaf)) { throw "Required shader compiler runtime is missing: $shadercDll" }
        $runtimeBinaries = Join-Path $dataRoot 'Binaries'
        New-Item -ItemType Directory -Path $runtimeBinaries -Force | Out-Null
        Copy-Item -LiteralPath $shadercDll -Destination $runtimeBinaries -Force
        Copy-Item -LiteralPath $scriptsDll -Destination (Join-Path $dataRoot 'ProjectScripts.dll') -Force

        Set-BuildProgress 83 'Preparing the private engine runtime data'
        $engineAssetsSource = Join-Path $EngineRoot 'assets'
        $engineAssetsDest = Join-Path $dataRoot 'Engine\assets'
        $engineUUIDs = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        $engineAssetExtensions = @('.vert', '.frag', '.comp', '.glsl', '.ttf')
        foreach ($engineFile in Get-ChildItem -LiteralPath $engineAssetsSource -File -Recurse -Force) {
            if ($engineAssetExtensions -contains $engineFile.Extension.ToLowerInvariant()) {
                if (-not (Test-Path -LiteralPath ($engineFile.FullName + '.meta') -PathType Leaf)) {
                    throw "Engine runtime asset has no stable UUID metadata: $($engineFile.FullName)"
                }
            }
            if (($engineAssetExtensions -contains $engineFile.Extension.ToLowerInvariant()) -or
                ($engineFile.Name.EndsWith('.meta', [StringComparison]::OrdinalIgnoreCase) -and
                 $engineAssetExtensions -contains [IO.Path]::GetExtension($engineFile.Name.Substring(0, $engineFile.Name.Length - 5)).ToLowerInvariant())) {
                $relative = (Get-RelativePathString $engineAssetsSource $engineFile.FullName)
                $destination = Join-Path $engineAssetsDest $relative
                New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
                Copy-Item -LiteralPath $engineFile.FullName -Destination $destination -Force
                if ($engineFile.Name.EndsWith('.meta', [StringComparison]::OrdinalIgnoreCase)) {
                    $engineMeta = Get-Content -LiteralPath $engineFile.FullName -Raw | ConvertFrom-Json
                    $engineUUID = ([string]$engineMeta.uuid).ToLowerInvariant()
                    if ([int]$engineMeta.version -ne 1 -or $engineUUID -notmatch '^[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}$') {
                        throw "Engine asset metadata is invalid: $($engineFile.FullName)"
                    }
                    [void]$engineUUIDs.Add($engineUUID)
                }
            }
        }

        Set-BuildProgress 86 'Resolving selected scenes and their asset dependency graph'
        $projectAssetsRoot = Join-Path $ProjectRoot 'assets'
        $uuidToSource = @{}
        foreach ($metaPath in Get-ChildItem -LiteralPath $projectAssetsRoot -File -Filter '*.meta' -Recurse -Force) {
            try {
                $meta = Get-Content -LiteralPath $metaPath.FullName -Raw | ConvertFrom-Json
                $uuid = ([string]$meta.uuid).ToLowerInvariant()
                if ($uuid -match '^[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}$') {
                    $sourcePath = $metaPath.FullName.Substring(0, $metaPath.FullName.Length - 5)
                    if (Test-Path -LiteralPath $sourcePath -PathType Leaf) { $uuidToSource[$uuid] = $sourcePath }
                }
            } catch { throw "Invalid asset metadata file: $($metaPath.FullName) ($($_.Exception.Message))" }
        }

        $pendingUUIDs = [System.Collections.Generic.Queue[string]]::new()
        $visitedUUIDs = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        $sceneDestinations = @()
        foreach ($scenePath in $ScenePaths) {
            $relativeScene = (Get-RelativePathString $ProjectRoot $scenePath)
            $sceneDestination = Join-Path $dataRoot $relativeScene
            New-Item -ItemType Directory -Path (Split-Path -Parent $sceneDestination) -Force | Out-Null
            Copy-Item -LiteralPath $scenePath -Destination $sceneDestination -Force
            $sceneDestinations += $relativeScene.Replace('\', '/')
            $sceneJson = Get-Content -LiteralPath $scenePath -Raw | ConvertFrom-Json
            $references = [System.Collections.Generic.List[string]]::new()
            Add-UUIDReference $sceneJson $references
            foreach ($reference in $references) { $pendingUUIDs.Enqueue($reference) }
        }

        $cookedAssets = [System.Collections.Generic.List[object]]::new()
        $artifactSourceRoot = Join-Path $ProjectRoot 'Library\Artifacts'
        while ($pendingUUIDs.Count -gt 0) {
            $uuid = $pendingUUIDs.Dequeue().ToLowerInvariant()
            if (-not $visitedUUIDs.Add($uuid)) { continue }
            # UUIDs not in project metadata belong to engine assets; those are
            # packaged separately from the engine asset tree.
            if (-not $uuidToSource.ContainsKey($uuid)) {
                if (-not $engineUUIDs.Contains($uuid)) { throw "A selected scene or dependency references unknown asset UUID '$uuid'. Check its .meta file and reimport it." }
                continue
            }
            $sourcePath = $uuidToSource[$uuid]
            $assetType = Get-AssetTypeCode $sourcePath
            if ($assetType -eq 0) { continue } # gameplay source is compiled into ProjectScripts.dll
            $artifactSource = Join-Path $artifactSourceRoot ($uuid + '.equinox')
            if (-not (Test-Path -LiteralPath $artifactSource -PathType Leaf)) {
                throw "Required cooked artifact is missing for '$sourcePath' ($uuid). Reimport this asset in the editor before building."
            }
            $artifactRelative = 'Assets/' + $uuid + '.equinox'
            $artifactDestination = Join-Path $dataRoot ($artifactRelative.Replace('/', '\'))
            New-Item -ItemType Directory -Path (Split-Path -Parent $artifactDestination) -Force | Out-Null
            Copy-Item -LiteralPath $artifactSource -Destination $artifactDestination -Force
            $cookedAssets.Add(@{ uuid = $uuid; type = $assetType; artifact = $artifactRelative })

            $metaPath = $sourcePath + '.meta'
            if (Test-Path -LiteralPath $metaPath -PathType Leaf) {
                $meta = Get-Content -LiteralPath $metaPath -Raw | ConvertFrom-Json
                foreach ($dependency in @($meta.dependencies)) {
                    $depUuid = ([string]$dependency).ToLowerInvariant()
                    if ($depUuid -match '^[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}$' -and $depUuid -notmatch '^0{8}-0{4}-0{4}-0{4}-0{12}$') { $pendingUUIDs.Enqueue($depUuid) }
                }
            }
            if ([IO.Path]::GetExtension($sourcePath).Equals('.mat', [StringComparison]::OrdinalIgnoreCase)) {
                $materialJson = Get-Content -LiteralPath $sourcePath -Raw | ConvertFrom-Json
                $materialRefs = [System.Collections.Generic.List[string]]::new()
                Add-UUIDReference $materialJson $materialRefs $true
                foreach ($reference in $materialRefs) { $pendingUUIDs.Enqueue($reference) }
            }
            if ($assetType -eq 2) {
                foreach ($materialUUID in Get-ModelMaterialUUIDs $artifactSource) { $pendingUUIDs.Enqueue($materialUUID) }
            }
        }

        $manifest = @{ version = 1; assets = $cookedAssets.ToArray() } | ConvertTo-Json -Depth 6
        [IO.File]::WriteAllText((Join-Path $dataRoot 'AssetManifest.json'), $manifest, $utf8NoBom)

        $configJson = @{
            name = $BuildName
            scene = $sceneDestinations[0]
            scenes = $sceneDestinations
            includeTracy = $IncludeTracy
            showFPS = $ShowFPS
        } | ConvertTo-Json -Depth 4
        [IO.File]::WriteAllText((Join-Path $dataRoot 'GameConfig.json'), $configJson, $utf8NoBom)

        Set-BuildProgress 96 'Validating player package layout'
        if (-not (Test-Path -LiteralPath (Join-Path $staging ($safeName + '.exe')) -PathType Leaf)) { throw 'Named game executable is missing from package staging.' }
        if (-not (Test-Path -LiteralPath (Join-Path $dataRoot 'Engine\assets\shaders\pbr.vert') -PathType Leaf)) { throw 'Required engine shaders were not staged.' }
        if (-not (Test-Path -LiteralPath (Join-Path $dataRoot 'ProjectScripts.dll') -PathType Leaf)) { throw 'Compiled gameplay scripts are missing from package staging.' }

        Set-BuildProgress 98 'Replacing the previous game package atomically'
        if (Test-Path -LiteralPath $finalPackage) { Remove-Item -LiteralPath $finalPackage -Recurse -Force }
        Move-Item -LiteralPath $staging -Destination $finalPackage
    }
    catch {
        if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
        throw
    }

    Write-Host "Game package ready:  $finalPackage"
    Write-Host "Executable:         $safeName.exe"
    Write-Host "Startup scene:      $($sceneDestinations[0])"
    Write-Host "Included scenes:    $($sceneDestinations.Count)"
    Write-Host "Cooked assets:      $($cookedAssets.Count)"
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
