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

$ramps = @($layout.layers.Values | ForEach-Object { $_.ramps } | Where-Object { $_ })
$blockIds = @(0..254 | ForEach-Object { '{0:x2}' -f $_ } |
    Where-Object { !$world.blocks.ContainsKey($_) } | Select-Object -First ($ramps.Count * 3))
if ($blockIds.Count -ne $ramps.Count * 3) {
    throw 'The demo block palette does not have enough free slots for the indoor ramps.'
}
$nextBlock = 0

foreach ($layerId in $layout.layers.Keys) {
    $level = $world.layers | Where-Object { $_.id -eq $layerId } | Select-Object -First 1
    if (!$level) {
        throw "The demo layer '$layerId' was not found."
    }
    $placements = $layout.layers[$layerId]
    foreach ($ramp in $placements.ramps) {
        # Both slopes end at the landing. The neighboring cells stay at the original floor height.
        $sections = @(
            @{ Direction = 'east'; Height = 0; Texture = '97' },
            @{ Direction = $null; Height = $ramp.rise; Texture = '96' },
            @{ Direction = 'west'; Height = 0; Texture = '97' }
        )
        $row = $ramp.row
        $firstColumn = $ramp.westColumn - 1
        $lastColumn = $ramp.westColumn + $sections.Count
        foreach ($column in $firstColumn..$lastColumn) {
            $template = $world.blocks[$level.cells[$row][$column]]
            if (!$template.floor -or $template.floor.height -ne 0 -or $template.walls.Count -ne 0 -or
                $template.door -or $template.ramp -or $template.ceiling.texture -eq 'ff') {
                throw "Expected clear indoor floor and ramp approaches in '$layerId' at row $row, column $column."
            }
        }
        for ($offset = 0; $offset -lt $sections.Count; ++$offset) {
            $column = $ramp.westColumn + $offset
            $template = $world.blocks[$level.cells[$row][$column]]
            $section = $sections[$offset]
            $block = $template | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
            $block.name = "$($level.name) ramp at row $row, column $column"
            $block.floor = @{ texture = $section.Texture; height = $section.Height }
            if ($section.Direction) {
                $block.ramp = @{ uphill = $section.Direction; rise = $ramp.rise }
            }
            $blockId = $blockIds[$nextBlock]
            ++$nextBlock
            $world.blocks[$blockId] = $block
            $level.cells[$row][$column] = $blockId
        }
    }
    if ($placements.models) {
        $level.models = $placements.models
    }
    if ($placements.columns) {
        $level.columns = ($level.columns ?? @()) + $placements.columns
    }
}
$world.name = 'demo - Furnished facility'
$world | ConvertTo-Json -Depth 100 -Compress | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
