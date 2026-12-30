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
$worldPath = & (Join-Path $PSScriptRoot 'New-DemoCourtyardRamp.ps1') -OutputDirectory $OutputDirectory -SolidObjects -SkipPropsJunction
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
    $layout.assets += @{
        name = 'Helipad marking'
        id = 'helipad'
        material = @{ metallic = 0.0; roughness = 0.85; emissiveTexture = 'helipad-glow' }
    }
    $layout.assets += @{
        name = 'Dropship cockpit'
        id = 'dropship-cockpit'
        material = @{ metallic = 0.25; roughness = 0.5; emissiveTexture = 'dropship-cockpit-glow'; instruments = 'dropship-cockpit' }
    }
    $layout.textures += @(
        @{ name = 'Dropship surface properties'; id = 'tevy-dropship-orm' },
        @{ name = 'Dropship normal map'; id = 'tevy-dropship-normal' },
        @{ name = 'Dropship instruments'; id = 'dropship-cockpit-glow' },
        @{ name = 'Dropship moving instruments'; id = 'dropship-cockpit-parts' },
        @{ name = 'Helipad lights'; id = 'helipad-glow' }
    )
}
if ($SolarPreview) {
    $layout.assets += @{
        name = 'City blocks'
        id = 'city-blocks'
        material = @{
            metallic = 1.0
            roughness = 1.0
            metallicRoughnessTexture = 'city-blocks-material'
            normalTexture = 'city-blocks-normal'
            emissiveTexture = 'city-blocks-glow'
            panoramaReflection = 0.6
        }
    }
    $layout.assets += @{
        name = 'City streets'
        id = 'city-streets'
        material = @{ metallic = 0.0; roughness = 0.9; emissiveTexture = 'city-streets-glow'; instruments = 'city-streets' }
    }
    $layout.textures += @(
        @{ name = 'City sky and lights'; id = 'city-sky-mask' },
        @{ name = 'City block lights'; id = 'city-blocks-glow' },
        @{ name = 'City block surface properties'; id = 'city-blocks-material' },
        @{ name = 'City block normal map'; id = 'city-blocks-normal' },
        @{ name = 'City street lights'; id = 'city-streets-glow' },
        @{ name = 'City traffic and signs'; id = 'city-streets-parts' }
    )
}
# These objects replace their sprites with meshes. Breakable ones add flying pieces and settled debris.
$breakables = Get-Content -LiteralPath (Join-Path $fixtures 'sprite-models.json') -Raw | ConvertFrom-Json -AsHashtable
$layout.assets += @(
    @{
        name = 'Ammo box'
        id = 'ammo-box'
        material = @{
            metallic = 1.0
            roughness = 1.0
            metallicRoughnessTexture = 'ammo-box-material'
            normalTexture = 'ammo-box-normal'
        }
    },
    @{ name = 'Potted plant'; id = 'potted-plant' },
    @{ name = 'Map computer'; id = 'map-computer' },
    @{ name = 'Medikit'; id = 'medikit' },
    @{ name = 'Oxygen tank'; id = 'oxygen-tank' },
    @{ name = 'Toolbox'; id = 'toolbox' },
    @{ name = 'Supply crate'; id = 'supply-crate' },
    @{ name = 'Wire spool'; id = 'wire-spool' },
    @{ name = 'Office copier'; id = 'office-copier' },
    @{
        name = 'Hazard barrel'
        id = 'hazard-barrel'
        material = @{
            metallic = 1.0
            roughness = 1.0
            metallicRoughnessTexture = 'hazard-barrel-material'
            normalTexture = 'hazard-barrel-normal'
        }
    }
)
$layout.textures += @(
    @{ name = 'Ammo box surface properties'; id = 'ammo-box-material' },
    @{ name = 'Ammo box normal map'; id = 'ammo-box-normal' },
    @{ name = 'Hazard barrel surface properties'; id = 'hazard-barrel-material' },
    @{ name = 'Hazard barrel normal map'; id = 'hazard-barrel-normal' },
    @{ name = 'Ash and scorched metal'; id = 'burnt-debris' }
)
# Enemies whose skeleton or moving parts deform one mesh. Their debris shares the same textures.
$enemies = Get-Content -LiteralPath (Join-Path $fixtures 'enemy-models.json') -Raw | ConvertFrom-Json -AsHashtable
$riggedEnemies = [ordered]@{
    sheet_brute = 'brute'
    missile_brute = 'gunner'
    soldier = 'soldier'
    guide_robot = 'guide-robot'
    hover_sentinel = 'sentinel'
    argine07 = 'argine07'
    rifleman = 'rifleman'
}
foreach ($spriteSet in $riggedEnemies.Keys) {
    $id = $riggedEnemies[$spriteSet]
    $name = $enemies.spriteModels[$spriteSet].asset
    $layout.assets += @{
        name = $name
        id = $id
        material = @{
            metallic = 1.0
            roughness = 1.0
            metallicRoughnessTexture = "$id-material"
            normalTexture = "$id-normal"
            emissiveTexture = "$id-glow"
        }
    }
    $layout.textures += @(
        @{ name = "$name surface properties"; id = "$id-material" },
        @{ name = "$name normal map"; id = "$id-normal" },
        @{ name = "$name lights"; id = "$id-glow" }
    )
}
# The lanterns shine even where no other light reaches them.
($layout.assets | Where-Object id -EQ 'street-lamp').material = @{ metallic = 0.0; roughness = 0.8; emissiveTexture = 'street-lamp-glow' }
$layout.textures += @{ name = 'Street lamp light'; id = 'street-lamp-glow' }
$modelEntries = @($layout.assets) + @($layout.characterAssets) + @($layout.lightingAssets)
$entries = @($layout.assets) + @($layout.textures) + @($layout.characterAssets) + @($layout.characterTextures) + @($layout.lightingAssets)
foreach ($finish in 'lockers','blue','ochre','medical') {
    $entries += @{ name = "Armory $finish"; id = "armory-$finish" }
}
# Poly Haven scans and how many times each repeats across a 3 m cell.
$scans = [ordered]@{
    concrete_wall_001 = 1; worn_tile_floor = 1
    factory_brick = 2; rusty_metal_grid = 1; rusty_metal_04 = 1; corrugated_iron_02 = 1
}
foreach ($scan in $scans.Keys) {
    foreach ($channel in 'diff','nor_gl','arm') {
        $entries += @{ name = "$scan $channel"; id = "${scan}_${channel}_1k" }
    }
}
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
    if (!(Test-Path -LiteralPath (Join-Path $fixtures $textureFile))) { $textureFile = "$($entry.id).jpg" }
    $textureKeys[$entry.id] = $textureId
    Copy-Item -LiteralPath (Join-Path $fixtures $textureFile) -Destination (Join-Path $textureDirectory.FullName $textureFile)
    $world.textures[$textureId] = @{ name = $entry.name; file = "props/$textureFile" }
}

foreach ($scan in $scans.Keys) {
    $world.textures[$textureKeys["${scan}_diff_1k"]].surfaceMaterial = @{
        normalTexture = $textureKeys["${scan}_nor_gl_1k"]
        armTexture = $textureKeys["${scan}_arm_1k"]
        repeat = $scans[$scan]
    }
}

# Painted surfaces are dielectric. Roughness, relief strength and panel count
# drive the renderer's packed tangent-normal and roughness texture.
$finishes = @{
    lockers = @(0.32, 1.35, 3)
    blue    = @(0.55, 1.10, 4)
    ochre   = @(0.59, 1.20, 4)
    medical = @(0.62, 1.00, 4)
}
foreach ($finish in $finishes.Keys) {
    $roughness, $relief, $panels = $finishes[$finish]
    $world.textures[$textureKeys["armory-$finish"]].wallMaterial = @{
        roughness = $roughness; relief = $relief; panels = $panels
    }
}

# A light bulb is painted on the wall behind the red key of the Laboratory. A real one hangs there,
# so the wall takes the tiles of the walls beside it, and the panels of the Laboratory on the other side.
$laboratory = $world.layers | Where-Object id -EQ 'level_0'
$paintedBulb = $world.blocks[$laboratory.cells[7][8]].walls[0]
if ($world.textures[$paintedBulb.texture].file -notlike '*specimen_tank_alt*') { throw 'The painted light bulb was not found.' }
$paintedBulb.texture = $world.blocks[$laboratory.cells[8][7]].walls[0].texture
$paintedBulb.faceTextures = @{ north = $world.blocks[$laboratory.cells[7][7]].walls[0].texture }

$world.modelAssets = [ordered]@{}
foreach ($entry in $modelEntries) {
    $mesh = Get-Content -LiteralPath (Join-Path $fixtures "$($entry.id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
    $mesh.texture = $textureKeys[$entry.id]
    if ($entry.material) {
        $mesh.material = @{
            metallic = $entry.material.metallic
            roughness = $entry.material.roughness
        }
        foreach ($map in 'metallicRoughnessTexture', 'normalTexture') {
            if ($entry.material[$map]) { $mesh.material[$map] = $textureKeys[$entry.material[$map]] }
        }
        if ($entry.material.ContainsKey('panoramaReflection')) {
            $mesh.material.panoramaReflection = $entry.material.panoramaReflection
        }
        if ($entry.material.emissiveTexture) {
            $mesh.material.emissiveTexture = $textureKeys[$entry.material.emissiveTexture]
        }
        if ($entry.material.instruments) {
            $panel = Get-Content -LiteralPath (Join-Path $fixtures "$($entry.material.instruments)-instruments.json") -Raw | ConvertFrom-Json -AsHashtable
            $panel.texture = $textureKeys["$($entry.material.instruments)-parts"]
            $mesh.material.instruments = $panel
        }
    }
    $world.modelAssets[$entry.name] = $mesh
}
foreach ($name in $breakables.assets.Keys) {
    $mesh = $breakables.assets[$name]
    $mesh.texture = $textureKeys[$mesh.texture]
    $world.modelAssets[$name] = $mesh
}
$world.spriteModels = $breakables.spriteModels
foreach ($name in $enemies.assets.Keys) {
    $piece = $enemies.assets[$name]
    $source = $layout.assets | Where-Object { $_.id -eq $piece.texture }
    $piece.texture = $textureKeys[$piece.texture]
    $piece.material = $world.modelAssets[$source.name].material
    $world.modelAssets[$name] = $piece
}
foreach ($spriteSet in $enemies.spriteModels.Keys) {
    $world.spriteModels[$spriteSet] = $enemies.spriteModels[$spriteSet]
    if ($riggedEnemies.Contains($spriteSet)) {
        $rigPath = Join-Path $fixtures "$($riggedEnemies[$spriteSet]).rig.json"
        $world.spriteModels[$spriteSet].rig = Get-Content -LiteralPath $rigPath -Raw | ConvertFrom-Json -AsHashtable
    }
}
function Get-DemoCries($Directory, $Event, $Count, $Volume) {
    return , @(1..$Count | ForEach-Object { @{ file = "effects/enemies/$Directory/$Event-$_.wav"; volume = $Volume } })
}

# Shots break the windows. The bars of the prison have no glass.
function Set-DemoGlass($World) {
    $panes = @($World.textures.Keys | Where-Object { $World.textures[$_].file -match '(facility-window|roof-glass|office-glass)\.png$' })
    foreach ($wall in $World.blocks.Values.walls) {
        if ($wall -and $wall.kind -eq 'transparent' -and $wall.texture -in $panes) { $wall.glass = $true }
    }
}

# The feet touch the ground at the start and in the middle of the 24-frame walking cycle.
foreach ($monster in @(
    @{ spriteSet = 'sheet_brute'; directory = 'brute'; attack = 'attack'; attackVolume = 80; stepVolume = 78 },
    @{ spriteSet = 'missile_brute'; directory = 'gunner'; attack = 'launch'; attackVolume = 100; stepVolume = 90 },
    # Without sounds of its own, the attack plays the engine's machine-gun burst.
    @{ spriteSet = 'soldier'; directory = 'soldier'; stepVolume = 62 }
)) {
    $sounds = "effects/enemies/$($monster.directory)"
    $model = $world.spriteModels[$monster.spriteSet]
    $model.walkSounds = @(
        @{ frame = 0; file = "$sounds/step-1.ogg"; volume = $monster.stepVolume },
        @{ frame = 12; file = "$sounds/step-2.ogg"; volume = $monster.stepVolume }
    )
    # People get hurt with a voice of their own. The brutes growl.
    $human = $monster.spriteSet -eq 'soldier'
    $model.sounds = @{
        hurt = $human ? (Get-DemoCries 'soldier' 'hurt' 3 90) : @(1..2 | ForEach-Object { @{ file = "$sounds/hurt-$_.ogg"; volume = 85 } })
        death = $human ? (Get-DemoCries 'soldier' 'death' 2 100) : @(, @{ file = "$sounds/death.ogg"; volume = 100 })
        voice = @(1..7 | ForEach-Object { @{ file = "$sounds/line-$_.ogg"; volume = 100 } })
        alert = @(1..3 | ForEach-Object { @{ file = "$sounds/alert-$_.ogg"; volume = 100 } })
    }
    if ($monster.attack) {
        $model.sounds.attack = @(1..2 | ForEach-Object { @{ file = "$sounds/$($monster.attack)-$_.ogg"; volume = $monster.attackVolume } })
    }
}
# Every shot of the burst has its own sound, sharp enough to be heard from another room.
$world.spriteModels.hover_sentinel.sounds = @{
    attack = @(1..2 | ForEach-Object { @{ file = "effects/enemies/sentinel/gun-$_.wav"; volume = 100 } })
}
# Argine's stride has 40 intervals. The single shot replaces the default burst.
$argine = $world.spriteModels.argine07
$argine.walkSounds = @(
    @{ frame = 0; file = 'effects/enemies/argine07/step-1.wav'; volume = 62 },
    @{ frame = 20; file = 'effects/enemies/argine07/step-2.wav'; volume = 62 }
)
$argine.sounds = @{
    hurt = Get-DemoCries 'argine07' 'hurt' 3 90
    death = Get-DemoCries 'argine07' 'death' 2 100
    attack = @(, @{ file = 'effects/enemies/argine07/rifle.wav'; volume = 75 })
}
$world.spriteSets += 'sprites/argine07/argine07.sprite.json'
$rifleman = $world.spriteModels.rifleman
$rifleman.walkSounds = $world.spriteModels.soldier.walkSounds
$rifleman.sounds = @{
    hurt = Get-DemoCries 'rifleman' 'hurt' 3 90
    death = Get-DemoCries 'rifleman' 'death' 2 100
}
$world.spriteSets += 'sprites/rifleman/rifleman.sprite.json'

$world.spriteModels.cyborg_guard = @{
    asset = 'Cyborg guard'
    yawDegrees = -90
    rig = Get-Content -LiteralPath (Join-Path $fixtures 'cyborg-guard.rig.json') -Raw | ConvertFrom-Json -AsHashtable
    walkSounds = @(
        @{ frame = 2; file = 'effects/enemies/cyborg/servo-1.ogg'; volume = 43 },
        @{ frame = 6; file = 'effects/enemies/cyborg/step-1.ogg'; volume = 72 },
        @{ frame = 14; file = 'effects/enemies/cyborg/servo-2.ogg'; volume = 43 },
        @{ frame = 18; file = 'effects/enemies/cyborg/step-2.ogg'; volume = 72 }
    )
    debris = 'cyborg_guard_debris'
    sounds = @{ hurt = Get-DemoCries 'cyborg' 'hurt' 3 90 }
}
# The guard breaks into pieces of its own model.
$shards = Get-Content -LiteralPath (Join-Path $fixtures 'cyborg-debris-models.json') -Raw | ConvertFrom-Json -AsHashtable
foreach ($name in $shards.assets.Keys) {
    $shards.assets[$name].texture = $world.modelAssets['Cyborg guard'].texture
    $shards.assets[$name].material = $world.modelAssets['Cyborg guard'].material
    $world.modelAssets[$name] = $shards.assets[$name]
}
$world.spriteModels.cyborg_guard_debris = $shards.spriteModels.cyborg_guard_debris
$world.spriteModels.cyborg_guard_debris.sounds = @{
    death = Get-DemoCries 'cyborg' 'death' 2 100
}
$world.spriteSets += 'sprites/cyborg_guard/cyborg_guard.sprite.json'
if ($LandingIntro) {
    # The pilot is the same cyborg, seated. Its sprite is empty, like the ship in the classic renderer.
    $world.spriteModels.cyborg_pilot = @{
        asset = 'Cyborg guard'
        yawDegrees = -90
        rig = Get-Content -LiteralPath (Join-Path $fixtures 'cyborg-pilot.rig.json') -Raw | ConvertFrom-Json -AsHashtable
    }
    $world.spriteSets += 'sprites/cyborg_pilot/cyborg_pilot.sprite.json'
}

Copy-Item -LiteralPath (Join-Path $fixtures 'city-panorama.jpg') -Destination $textureDirectory.FullName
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
$thinWallBlocks = @{}

function Get-DemoWallFootprint($Face, [double]$Near, [double]$Far, [double]$Start = 0, [double]$End = 1) {
    if ($Face -in 'north', 'south') {
        return @{ minX = $Start; minZ = $Near; maxX = $End; maxZ = $Far }
    }
    return @{ minX = $Near; minZ = $Start; maxX = $Far; maxZ = $End }
}

function Get-DemoFreeWallBlock {
    $id = 0..254 | ForEach-Object { '{0:x2}' -f $_ } |
        Where-Object { $_ -notin $blockIds -and !$world.blocks.ContainsKey($_) } | Select-Object -First 1
    if (!$id) { throw 'The demo block palette does not have enough free wall slots.' }
    return $id
}

$facadeTexture = '9e' # Neutral precast concrete from the demo palette.
# Console, medical/armory equipment, service fixtures, and elevator cabinet finishes.
$equipmentTextures = @(
    '0e', '30', '3b', '3c', '3d', '3e', '3f', '40', '41',
    '91', '93', '98', '99', '9a', '9b', '9c', '9d', 'ea'
)
$facadeBlocks = @{}
$facadeVariants = @{}

function Get-DemoFacadeBlock([string]$SourceId, [string[]]$OutsideFaces) {
    $source = $world.blocks[$SourceId]
    if (!$source.walls -or $source.door) { return $SourceId }

    $cabin = $source.name -eq 'Elevator cabin metal wall'
    $variant = $SourceId
    if ($cabin) { $variant += "/$($OutsideFaces -join ',')" }
    if ($facadeVariants.ContainsKey($variant)) { return $facadeVariants[$variant] }

    $block = $source | ConvertTo-Json -Compress -Depth 100 | ConvertFrom-Json -AsHashtable
    $changed = $false
    foreach ($wall in $block.walls) {
        if ($wall.kind -ne 'solid') { continue }
        if ($cabin) {
            # The cabin's inward faces still use its steel wall finish.
            if (!$wall.faceTextures) { $wall.faceTextures = @{} }
            foreach ($face in $OutsideFaces) { $wall.faceTextures[$face] = $facadeTexture }
            $changed = $true
        } else {
            if ($wall.texture -in $equipmentTextures) {
                $wall.texture = $facadeTexture
                $changed = $true
            }
            foreach ($face in @($wall.faceTextures.Keys)) {
                if ($face -and $wall.faceTextures[$face] -in $equipmentTextures) {
                    $wall.faceTextures[$face] = $facadeTexture
                    $changed = $true
                }
            }
        }
    }

    $id = $SourceId
    if ($changed) {
        # Reuse equivalent walls to stay within the world block palette.
        $block.name = 'Precast concrete facade'
        if ($cabin) { $block.name = 'Elevator cabin with concrete exterior' }
        $signature = ConvertTo-Json -InputObject $block -Compress -Depth 100
        if (!$facadeBlocks.ContainsKey($signature)) {
            $id = Get-DemoFreeWallBlock
            $world.blocks[$id] = $block
            $facadeBlocks[$signature] = $id
        }
        $id = $facadeBlocks[$signature]
    }
    $facadeVariants[$variant] = $id
    return $id
}

$oppositeFace = @{ north = 'south'; south = 'north'; east = 'west'; west = 'east' }
$roomOffsets = @{ north = @(-1, 0); south = @(1, 0); east = @(0, 1); west = @(0, -1) }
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
        $level.defaultHorizonImage = 'props/city-panorama.jpg'
        $level.panorama360 = $true
        if ($SolarPreview) {
            $level.solarSkyMask = $textureKeys['city-sky-mask']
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
            $roomId = $level.cells[$insideRow][$insideColumn]
            $room = $world.blocks[$roomId]
            if ($source.walls.Count -ne 1 -or $source.door -or $span.kind -ne 'solid' -or $span.bottom -ne 0 -or
                $span.top -lt 432 -or !$room.floor -or !$room.ceiling -or $room.ceiling.texture -eq 'ff' -or $room.walls.Count) {
                throw "Expected a solid outer wall facing a room in '$layerId' at row $row, column $column."
            }
            $insideTexture = $span.texture
            if ($span.faceTextures -and $span.faceTextures[$face]) {
                $insideTexture = $span.faceTextures[$face]
            }
            if ($insideTexture -in $equipmentTextures) { $insideTexture = $facadeTexture }
            $cacheKey = "$($span.top)/$face/$roomId/$insideTexture"
            if (!$windowBlocks.ContainsKey($cacheKey)) {
                $id = Get-DemoFreeWallBlock
                $wallStrip = Get-DemoWallFootprint $face 0.34 0.66
                $pane = Get-DemoWallFootprint $face 0.494 0.50
                if ($face -in 'north', 'west') { $pane = Get-DemoWallFootprint $face 0.50 0.506 }
                $paneFaces = @{ north = $false; south = $false; east = $false; west = $false }
                $paneFaces[$face] = $true
                $trim = $textureKeys['facility-window-trim']
                $wallTextures = @{ $face = $insideTexture }
                $wallTextures[$oppositeFace[$face]] = $facadeTexture
                $world.blocks[$id] = @{
                    name = "Coastal window ($face)"
                    floor = $room.floor
                    ceiling = $room.ceiling
                    walls = @(
                        @{ kind = 'solid'; texture = $trim; faceTextures = $wallTextures; bottom = 0; top = 96; footprint = $wallStrip },
                        @{ kind = 'transparent'; texture = $textureKeys['facility-window']; bottom = 96; top = 416
                            footprint = $pane; collision = $true; facesEnabled = $paneFaces },
                        @{ kind = 'solid'; texture = $trim; faceTextures = $wallTextures; bottom = 416; top = $span.top; footprint = $wallStrip },
                        @{ kind = 'solid'; texture = $trim; faceTextures = $wallTextures; bottom = 96; top = 416
                            collision = $false; footprint = (Get-DemoWallFootprint $face 0.34 0.66 0 0.027) },
                        @{ kind = 'solid'; texture = $trim; faceTextures = $wallTextures; bottom = 96; top = 416
                            collision = $false; footprint = (Get-DemoWallFootprint $face 0.34 0.66 0.973 1) }
                    )
                }
                $windowBlocks[$cacheKey] = $id
            }
            $level.cells[$row][$column] = $windowBlocks[$cacheKey]
        }
    }
    foreach ($thinWall in $placements.thinWalls) {
        $row, $column, $face = $thinWall
        $deltaRow, $deltaColumn = $roomOffsets[$face]
        $roomId = $level.cells[$row + $deltaRow][$column + $deltaColumn]
        $room = $world.blocks[$roomId]
        $sourceId = $level.cells[$row][$column]
        $source = $world.blocks[$sourceId]
        if ($source.walls.Count -ne 1 -or $source.walls[0].kind -ne 'solid' -or $source.door -or
            !$room.floor -or !$room.ceiling -or $room.walls.Count) {
            throw "Expected a simple wall along an open room in '$layerId' at row $row, column $column."
        }
        $cacheKey = "$sourceId/$face/$roomId"
        if (!$thinWallBlocks.ContainsKey($cacheKey)) {
            $id = Get-DemoFreeWallBlock
            $block = $source | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
            $block.name = "Thin wall $sourceId ($face)"
            $block.floor = $room.floor
            $block.ceiling = $room.ceiling
            $block.walls[0].footprint = Get-DemoWallFootprint $face 0.34 0.66
            $world.blocks[$id] = $block
            $thinWallBlocks[$cacheKey] = $id
        }
        $level.cells[$row][$column] = $thinWallBlocks[$cacheKey]
    }
    if ($placements.models) {
        $level.models = $placements.models
    }
    if ($placements.overheadLights) {
        $level.models = @($level.models | Where-Object { $_ }) + $placements.overheadLights
    }
    if ($placements.actors) {
        $level.spriteInstances = @($level.spriteInstances | Where-Object { $_ }) + $placements.actors
    }
    if ($placements.columns) {
        $level.columns = ($level.columns ?? @()) + $placements.columns
    }
}
foreach ($level in $world.layers) {
    $lastRow = $level.cells.Count - 1
    $lastColumn = $level.cells[0].Count - 1
    for ($row = 0; $row -le $lastRow; ++$row) {
        $columns = if ($row -in 0, $lastRow) { 0..$lastColumn } else { 0, $lastColumn }
        foreach ($column in $columns) {
            $outside = @(
                if ($row -eq 0) { 'north' }
                if ($row -eq $lastRow) { 'south' }
                if ($column -eq 0) { 'west' }
                if ($column -eq $lastColumn) { 'east' }
            )
            $level.cells[$row][$column] = Get-DemoFacadeBlock $level.cells[$row][$column] $outside
        }
    }
}
$world.name = 'demo - Coastal facility'
$roof = $world.layers | Where-Object { $_.id -eq 'level_roof' }
if ($SolarPreview) {
    $roof.solarSkyMask = $textureKeys['city-sky-mask']
    # Our own building meets the deck, which ends 6 cells from the middle. It must neither stand clear nor sink.
    $rim = @($world.modelAssets['City blocks'].vertices | Where-Object {
        [Math]::Max([Math]::Abs($_[0]), [Math]::Abs($_[2])) -lt 8.5 -and $_[1] -eq 0 } | ForEach-Object {
        [Math]::Max([Math]::Abs($_[0]), [Math]::Abs($_[2])) } | Measure-Object -Minimum)
    if (!$rim.Count -or [Math]::Abs($rim.Minimum - 6) -gt 0.01) {
        throw 'The walls of our building do not meet the edge of its roof.'
    }
    # The towers of the nearest streets. The panorama continues the same street grid.
    $roof.models = @($roof.models) + @('City blocks', 'City streets' | ForEach-Object {
        @{ asset = $_; xCell = 8.0; yCell = 8.0; yawDegrees = 0; scaleCells = 1.0; backdrop = $true }
    })
}
if ($LandingIntro) {
    $landing = Get-Content -LiteralPath (Join-Path $fixtures 'dropship-landing.json') -Raw | ConvertFrom-Json -AsHashtable
    $rampName = 'Tevy dropship ramp'
    $ramp = Get-Content -LiteralPath (Join-Path $fixtures 'tevy-dropship-ramp.mesh.json') -Raw | ConvertFrom-Json -AsHashtable
    $hull = $world.modelAssets[$landing.ship.asset]
    $ramp.texture = $hull.texture
    $ramp.material = $hull.material
    $world.modelAssets[$rampName] = $ramp
    # Cell walls have no top, and the ship flies over the lift housing.
    $roofName = 'Lift housing roof'
    $housing = Get-Content -LiteralPath (Join-Path $fixtures 'lift-housing-roof.mesh.json') -Raw | ConvertFrom-Json -AsHashtable
    $housing.texture = $world.textures.Keys | Where-Object {
        $world.textures[$_].file -eq 'textures/texture_lab_concrete_panel_alt.png' } | Select-Object -First 1
    $world.modelAssets[$roofName] = $housing
    $roof.models = @($roof.models) + @{
        asset = $roofName
        xCell = $landing.liftHousingRoof.xCell
        yCell = $landing.liftHousingRoof.yCell
    }
    # The pad lies under the hull, so it reads as the landing target while the ship descends.
    $roof.models = @(@{
        asset = 'Helipad marking'
        xCell = $landing.ship.xCell
        yCell = $landing.ship.yCell
        yawDegrees = $landing.ship.yawDegrees
    }) + @($roof.models) + @($landing.ship, @{
        asset = $rampName
        xCell = $landing.ship.xCell
        yCell = $landing.ship.yCell
        yawDegrees = $landing.ship.yawDegrees
        scaleCells = $landing.ship.scaleCells
    }, @{
        asset = 'Dropship cockpit'
        xCell = $landing.ship.xCell
        yCell = $landing.ship.yCell
        yawDegrees = $landing.ship.yawDegrees
        scaleCells = $landing.ship.scaleCells
    })
    $roof.playerStart = $landing.playerStart
    # The companion has its own movement controller, not an enemy patrol.
    $allSprites = $world.layers | ForEach-Object { $_.spriteInstances }
    $pilot = @{ name = 'dropship_pilot'; spriteSet = 'cyborg_pilot'; visible = $true; chasePlayer = $false; passThroughWalls = $true }
    foreach ($field in $landing.pilot.Keys) { $pilot[$field] = $landing.pilot[$field] }
    $roof.spriteInstances = @($roof.spriteInstances | Where-Object { $_ }) + $pilot
    foreach ($spawn in @(@(12.75, 4.75), @(7.5, 11.25))) {
        # The guards carry the rifle that the player takes from their bodies.
        $enemy = ($allSprites | Where-Object spriteSet -eq 'soldier' | Select-Object -First 1) | ConvertTo-Json -Depth 20 | ConvertFrom-Json -AsHashtable
        $enemy.name = "roof_guard_$($roof.spriteInstances.Count)"
        $enemy.xCell, $enemy.yCell = $spawn
        $enemy.patrolCircuit = $false
        $enemy.detectionRadiusCells = 3.5
        $enemy.spriteSet = 'rifleman'
        $enemy.maxHealth = $enemy.health = 70
        $enemy.rangedAttack = $true
        $enemy.attackRangeCells = 5
        $enemy.attackDamage = 8
        $enemy.attackCooldownSeconds = 0.4
        $enemy.attackBurstShots = 3
        $enemy.attackBurstPauseSeconds = 1.8
        $enemy.pickupWeapon = 'weapons/submachine_gun/submachine_gun.weapon.json'
        $roof.spriteInstances += $enemy
    }
    foreach ($level in $world.layers) {
        $level.spriteInstances = @($level.spriteInstances | Where-Object { $_ -and $_.spriteSet -ne 'guide_robot' })
        $entry = $world.layerTransitions | Where-Object toLayer -eq $level.id | Select-Object -First 1
        # Explosive ammunition crates are solid even when the active weapon is full.
        foreach ($item in $level.spriteInstances) {
            if ($item.spriteSet -eq 'item_ammo_box' -and $item.xCell -eq 2.5 -and $item.yCell -eq 13.5) {
                $item.xCell = 1.5
                $item.yCell = 11.75
            }
        }
        $level.spriteInstances += @{
            name = 'mission_guide'; spriteSet = 'guide_robot'
            xCell = if ($level.id -eq $roof.id) { 10.65 } else { $entry.targetPlayerStart.xCell }
            yCell = if ($level.id -eq $roof.id) { 7.55 } else { $entry.targetPlayerStart.yCell }
            facingDegrees = 180; scaleCells = 0.16; verticalOffsetCells = 0.26
            visible = $true; chasePlayer = $false; collisionRadiusCells = 0.07
        }
    }
    $world.startLayer = $roof.id
    $world.landingIntroModel = $landing.ship.asset
    $world.landingIntroFittings = @('Dropship cockpit')
    $world.landingIntroRamp = @{
        asset = $rampName
        camera = $landing.introCamera
        hinge = $landing.hinge
    }
    $world.landingIntroApproach = $landing.approach
}
. (Join-Path $PSScriptRoot 'Add-DemoFloorPlan.ps1')
Add-DemoFloorPlan -World $world -TextureKeys $textureKeys -PlanPath (Join-Path $fixtures 'floor-plan.json')
# Without a face texture, the narrow ends of a thin wall squeeze the whole picture into their width.
# An explicit one is cropped at its natural scale. Furniture and framed pictures get a plain finish instead.
$endTextures = @{
    '12' = '9e'; '42' = '04'; '43' = '04'; '44' = '04'; '45' = '04'; '46' = '04'
    '84' = '82'; '86' = '82'; '89' = '82'; '8a' = '82'; '99' = '95'
}
foreach ($block in $world.blocks.Values) {
    foreach ($wall in $block.walls) {
        $bounds = $wall.footprint
        if ($wall.kind -ne 'solid' -or !$bounds -or $block.name -like 'Coastal window*') { continue }
        $ends = if ($bounds.minX -eq 0 -and $bounds.maxX -eq 1) { 'west', 'east' }
            elseif ($bounds.minZ -eq 0 -and $bounds.maxZ -eq 1) { 'north', 'south' }
        if (!$wall.faceTextures) { $wall.faceTextures = @{} }
        foreach ($face in $ends) {
            if (!$wall.faceTextures[$face]) { $wall.faceTextures[$face] = $endTextures[$wall.texture] ?? $wall.texture }
        }
    }
}
# Sprites always face the camera, but models have a front. Turn these toward the longest clear view.
$frontedItems = 'item_computer', 'item_medikit', 'item_hazard_barrel', 'item_oxygen_tank', 'item_toolbox', 'item_supply_crate', 'item_office_copier'
foreach ($level in $world.layers) {
    foreach ($item in $level.spriteInstances) {
        if ($item.spriteSet -notin $frontedItems) { continue }
        $longest = -1
        foreach ($direction in @(0, 1, 0), @(90, 0, 1), @(180, -1, 0), @(270, 0, -1)) {
            $degrees, $deltaColumn, $deltaRow = $direction
            $column = [int][Math]::Floor($item.xCell) + $deltaColumn
            $row = [int][Math]::Floor($item.yCell) + $deltaRow
            $length = 0
            while ($row -ge 0 -and $row -lt $level.cells.Count -and $column -ge 0 -and $column -lt $level.cells[$row].Count -and
                !$world.blocks[$level.cells[$row][$column]].walls.Count) {
                ++$length
                $column += $deltaColumn
                $row += $deltaRow
            }
            if ($length -gt $longest) {
                $longest = $length
                $item.facingDegrees = $degrees
            }
        }
    }
}
# The copier is plain furniture, so it becomes a solid model with a collision box of its own.
foreach ($level in $world.layers) {
    $copiers = @($level.spriteInstances | Where-Object { $_.spriteSet -eq 'item_office_copier' })
    if (!$copiers.Count) { continue }
    $level.spriteInstances = @($level.spriteInstances | Where-Object { $_.spriteSet -ne 'item_office_copier' })
    $level.models = @($level.models | Where-Object { $_ }) + @($copiers | ForEach-Object {
        @{
            asset = 'Office copier'
            xCell = $_.xCell
            yCell = $_.yCell
            yawDegrees = $_.facingDegrees - 90
            scaleCells = $_.scaleCells * 0.9
            collision = $true
        }
    })
}
if ($LandingIntro) {
    . (Join-Path $PSScriptRoot 'Add-DemoStory.ps1')
    $buildings = Add-DemoStory -World $world -TextureKeys $textureKeys -Fixtures $fixtures -PropsDirectory $textureDirectory.FullName
    foreach ($file in $buildings.Keys) {
        Set-DemoGlass $buildings[$file]
        $buildings[$file] | ConvertTo-Json -Depth 100 -Compress |
            Set-Content -LiteralPath (Join-Path $OutputDirectory $file) -Encoding utf8NoBOM
    }
    # The story replaces the single facility.
    Remove-Item -LiteralPath $worldPath
    return $buildings.Keys | ForEach-Object { Join-Path $OutputDirectory $_ }
}
Set-DemoGlass $world
$world | ConvertTo-Json -Depth 100 -Compress | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
