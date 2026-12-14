#Requires -Version 7.0
param(
    [Parameter(Mandatory)]
    [string] $OutputDirectory,

    [switch] $LandingIntro,

    [switch] $SolarPreview
)

$ErrorActionPreference = 'Stop'
$fixtures = Join-Path $PSScriptRoot 'fixtures/environment-props'
$layout = Get-Content -LiteralPath (Join-Path $fixtures 'placements.json') -Raw | ConvertFrom-Json -AsHashtable
$worldPath = & (Join-Path $PSScriptRoot 'New-DemoCourtyardRamp.ps1') -OutputDirectory $OutputDirectory -SolidObjects
$world = Get-Content -LiteralPath $worldPath -Raw | ConvertFrom-Json -AsHashtable
if ($LandingIntro) {
    $layout.assets += @{
        name = 'Tevy dropship'
        id = 'tevy-dropship'
        material = @{
            metallic = 1.0
            roughness = 1.0
            metallicRoughnessTexture = 'tevy-dropship-orm'
            normalTexture = 'tevy-dropship-normal'
            panoramaReflection = 0.77
        }
    }
    $layout.textures += @(
        @{ name = 'Dropship surface properties'; id = 'tevy-dropship-orm' },
        @{ name = 'Dropship normal map'; id = 'tevy-dropship-normal' }
    )
}
if ($SolarPreview) {
    $layout.textures += @{ name = 'Coastal sky and water mask'; id = 'coastal-sky-mask' }
}
$entries = @($layout.assets) + @($layout.textures)
$textureIds = @(1..254 | ForEach-Object { '{0:x2}' -f $_ } |
    Where-Object { !$world.textures.ContainsKey($_) } | Select-Object -First $entries.Count)
if ($textureIds.Count -ne $entries.Count) {
    throw 'The demo texture palette does not have enough free slots for the environment props.'
}

$textureDirectory = New-Item -ItemType Directory -Path (Join-Path $OutputDirectory 'props')
$textureKeys = @{}
for ($index = 0; $index -lt $entries.Count; ++$index) {
    $entry = $entries[$index]
    $textureId = $textureIds[$index]
    $textureFile = "$($entry.id).png"
    $textureKeys[$entry.id] = $textureId
    Copy-Item -LiteralPath (Join-Path $fixtures $textureFile) -Destination (Join-Path $textureDirectory.FullName $textureFile)
    $world.textures[$textureId] = @{ name = $entry.name; file = "props/$textureFile" }
}

$world.modelAssets = [ordered]@{}
foreach ($entry in $layout.assets) {
    $mesh = Get-Content -LiteralPath (Join-Path $fixtures "$($entry.id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
    $mesh.texture = $textureKeys[$entry.id]
    if ($entry.material) {
        $mesh.material = @{
            metallic = $entry.material.metallic
            roughness = $entry.material.roughness
            metallicRoughnessTexture = $textureKeys[$entry.material.metallicRoughnessTexture]
            normalTexture = $textureKeys[$entry.material.normalTexture]
        }
        if ($entry.material.ContainsKey('panoramaReflection')) {
            $mesh.material.panoramaReflection = $entry.material.panoramaReflection
        }
    }
    $world.modelAssets[$entry.name] = $mesh
}

Copy-Item -LiteralPath (Join-Path $fixtures 'coastal-roof.png') -Destination $textureDirectory.FullName
. (Join-Path $PSScriptRoot 'Add-DemoUpperFloors.ps1')
Add-DemoUpperFloors -World $world -LayoutPath (Join-Path $fixtures 'upper-floors.json') -GlassTexture $textureKeys['roof-glass']

$ramps = @($layout.layers.Values | ForEach-Object { $_.ramps } | Where-Object { $_ })
$blockIds = @(0..254 | ForEach-Object { '{0:x2}' -f $_ } |
    Where-Object { !$world.blocks.ContainsKey($_) } | Select-Object -First ($ramps.Count * 3))
if ($blockIds.Count -ne $ramps.Count * 3) {
    throw 'The demo block palette does not have enough free slots for the additional ramps.'
}
$nextBlock = 0
$windowBlocks = @{}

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
            $openSky = !$template.ceiling -or $template.ceiling.texture -eq 'ff'
            if (!$template.floor -or $template.floor.height -ne 0 -or $template.walls.Count -ne 0 -or
                $template.door -or $template.ramp -or $openSky -ne [bool]$ramp.outdoor) {
                throw "Expected a clear floor and ramp approaches in '$layerId' at row $row, column $column."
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
    if ($placements.windows) {
        $level.defaultHorizonImage = 'props/coastal-roof.png'
        $level.panorama360 = $true
        if ($SolarPreview) {
            $level.solarSkyMask = $textureKeys['coastal-sky-mask']
        }
        foreach ($window in $placements.windows) {
            $row, $column = $window
            $lastRow = $level.cells.Count - 1
            $lastColumn = $level.cells[$row].Count - 1
            $insideRow, $insideColumn = $window
            if ($row -eq 0 -and $column -gt 0 -and $column -lt $lastColumn) {
                $face = 'south'
                ++$insideRow
            } elseif ($row -eq $lastRow -and $column -gt 0 -and $column -lt $lastColumn) {
                $face = 'north'
                --$insideRow
            } elseif ($column -eq 0 -and $row -gt 0 -and $row -lt $lastRow) {
                $face = 'east'
                ++$insideColumn
            } elseif ($column -eq $lastColumn -and $row -gt 0 -and $row -lt $lastRow) {
                $face = 'west'
                --$insideColumn
            } else {
                throw "Expected an exterior wall in '$layerId' at row $row, column $column."
            }
            $sourceId = $level.cells[$row][$column]
            $source = $world.blocks[$sourceId]
            $span = $source.walls[0]
            $room = $world.blocks[$level.cells[$insideRow][$insideColumn]]
            if ($source.walls.Count -ne 1 -or $source.door -or $span.kind -ne 'solid' -or $span.bottom -ne 0 -or
                $span.top -lt 432 -or !$room.floor -or !$room.ceiling -or $room.ceiling.texture -eq 'ff' -or $room.walls.Count) {
                throw "Expected a solid outer wall facing a room in '$layerId' at row $row, column $column."
            }
            $cacheKey = "$sourceId/$face"
            if (!$windowBlocks.ContainsKey($cacheKey)) {
                $id = 0..254 | ForEach-Object { '{0:x2}' -f $_ } |
                    Where-Object { $_ -notin $blockIds -and !$world.blocks.ContainsKey($_) } | Select-Object -First 1
                if (!$id) { throw 'The demo block palette does not have enough free slots for the windows.' }
                $block = $source | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
                $block.name = "Coastal window $sourceId ($face)"
                $sill = $span.Clone()
                $sill.top = 100
                $lintel = $span.Clone()
                $lintel.bottom = 432
                $sill.collision = $true
                $lintel.collision = $true
                $paneFaces = @{ north = $false; south = $false; east = $false; west = $false }
                $paneFaces[$face] = $true
                # Align the wall strips with the pane so the old cell depth does not obstruct the view down.
                $sill.facesEnabled = $paneFaces
                $lintel.facesEnabled = $paneFaces
                $block.walls = @($sill, @{
                    kind = 'transparent'
                    texture = $textureKeys['facility-window']
                    bottom = $sill.top
                    top = $lintel.bottom
                    collision = $true
                    facesEnabled = $paneFaces
                }, $lintel)
                $world.blocks[$id] = $block
                $windowBlocks[$cacheKey] = $id
            }
            $level.cells[$row][$column] = $windowBlocks[$cacheKey]
        }
    }
    if ($placements.models) {
        $level.models = $placements.models
    }
    if ($placements.columns) {
        $level.columns = ($level.columns ?? @()) + $placements.columns
    }
}
$world.name = 'demo - Coastal facility'
$roof = $world.layers | Where-Object { $_.id -eq 'level_roof' }
if ($SolarPreview) {
    $roof.solarSkyMask = $textureKeys['coastal-sky-mask']
}
if ($LandingIntro) {
    $landing = Get-Content -LiteralPath (Join-Path $fixtures 'dropship-landing.json') -Raw | ConvertFrom-Json -AsHashtable
    $rampName = 'Tevy dropship ramp'
    $ramp = Get-Content -LiteralPath (Join-Path $fixtures 'tevy-dropship-ramp.mesh.json') -Raw | ConvertFrom-Json -AsHashtable
    $hull = $world.modelAssets[$landing.ship.asset]
    $ramp.texture = $hull.texture
    $ramp.material = $hull.material
    $world.modelAssets[$rampName] = $ramp
    $roof.models = @($roof.models) + @($landing.ship, @{
        asset = $rampName
        xCell = $landing.ship.xCell
        yCell = $landing.ship.yCell
        yawDegrees = $landing.ship.yawDegrees
        scaleCells = $landing.ship.scaleCells
    })
    $roof.playerStart = $landing.playerStart
    $world.startLayer = $roof.id
    $world.landingIntroModel = $landing.ship.asset
    $world.landingIntroRamp = @{
        asset = $rampName
        camera = $landing.introCamera
        hinge = $landing.hinge
    }
}
$world | ConvertTo-Json -Depth 100 -Compress | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
