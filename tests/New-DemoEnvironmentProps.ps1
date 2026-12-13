#Requires -Version 7.0
param(
    [Parameter(Mandatory)]
    [string] $OutputDirectory
)

$ErrorActionPreference = 'Stop'
$fixtures = Join-Path $PSScriptRoot 'fixtures/environment-props'
$layout = Get-Content -LiteralPath (Join-Path $fixtures 'placements.json') -Raw | ConvertFrom-Json -AsHashtable
$assets = foreach ($entry in $layout.assets) {
    @{
        Mesh = Get-Content -LiteralPath (Join-Path $fixtures "$($entry.id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
        Image = Get-Item -LiteralPath (Join-Path $fixtures "$($entry.id).png")
        Name = $entry.name
    }
}

$worldPath = & (Join-Path $PSScriptRoot 'New-DemoCourtyardRamp.ps1') -OutputDirectory $OutputDirectory -SolidObjects
$world = Get-Content -LiteralPath $worldPath -Raw | ConvertFrom-Json -AsHashtable
$textureIds = @(1..254 | ForEach-Object { '{0:x2}' -f $_ } |
    Where-Object { !$world.textures.ContainsKey($_) } | Select-Object -First $assets.Count)
if ($textureIds.Count -ne $assets.Count) {
    throw 'The demo texture palette does not have enough free slots for the environment props.'
}

$textureDirectory = New-Item -ItemType Directory -Path (Join-Path $OutputDirectory 'props')
$world.modelAssets = [ordered]@{}
for ($index = 0; $index -lt $assets.Count; ++$index) {
    $asset = $assets[$index]
    $textureId = $textureIds[$index]
    $textureFile = $asset.Image.Name
    $relativeTexture = "props/$textureFile"
    Copy-Item -LiteralPath $asset.Image.FullName -Destination (Join-Path $textureDirectory.FullName $textureFile)
    $world.textures[$textureId] = @{ name = $asset.Name; file = $relativeTexture }
    $asset.Mesh.texture = $textureId
    $world.modelAssets[$asset.Name] = $asset.Mesh
}

foreach ($layerId in $layout.layers.Keys) {
    $level = $world.layers | Where-Object { $_.id -eq $layerId } | Select-Object -First 1
    if (!$level) {
        throw "The demo layer '$layerId' was not found."
    }
    $placements = $layout.layers[$layerId]
    if ($placements.models) {
        $level.models = $placements.models
    }
    if ($placements.columns) {
        $level.columns = ($level.columns ?? @()) + $placements.columns
    }
}
$world.name = 'demo - Furnished levels and courtyard lighting'
$world | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
