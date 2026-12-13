#Requires -Version 7.0
param(
    [Parameter(Mandatory)]
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
$fixtures = Join-Path $PSScriptRoot 'fixtures/environment-props'
$entries = Get-Content -LiteralPath (Join-Path $fixtures 'placements.json') -Raw | ConvertFrom-Json -AsHashtable
$assets = foreach ($entry in $entries) {
    @{
        Mesh = Get-Content -LiteralPath (Join-Path $fixtures "$($entry.id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
        Image = Get-Item -LiteralPath (Join-Path $fixtures "$($entry.id).png")
        Placement = $entry.placement
    }
}

$worldPath = & (Join-Path $PSScriptRoot 'New-DemoCourtyardRamp.ps1') -OutputDirectory $OutputDirectory -SolidObjects
$world = Get-Content -LiteralPath $worldPath -Raw | ConvertFrom-Json -AsHashtable
$level = $world.layers | Where-Object { $_.id -eq $world.startLayer } | Select-Object -First 1
$textureIds = @(1..254 | ForEach-Object { '{0:x2}' -f $_ } |
    Where-Object { !$world.textures.ContainsKey($_) } | Select-Object -First $assets.Count)
if ($textureIds.Count -ne $assets.Count) {
    throw 'The demo texture palette does not have enough free slots for the environment props.'
}

$textureDirectory = New-Item -ItemType Directory -Path (Join-Path $OutputDirectory 'props')
$world.modelAssets = [ordered]@{}
$level.models = @(
    for ($index = 0; $index -lt $assets.Count; ++$index) {
        $asset = $assets[$index]
        $textureId = $textureIds[$index]
        $textureFile = $asset.Image.Name
        $relativeTexture = "props/$textureFile"
        Copy-Item -LiteralPath $asset.Image.FullName -Destination (Join-Path $textureDirectory.FullName $textureFile)
        $world.textures[$textureId] = @{ name = $asset.Placement.asset; file = $relativeTexture }
        $asset.Mesh.texture = $textureId
        $world.modelAssets[$asset.Placement.asset] = $asset.Mesh
        $asset.Placement
    }
)
$world.name = 'demo - Courtyard and gallery furnishings'
$world | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
