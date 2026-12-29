#Requires -Version 7.0

# The Breach: the escape through the school, the hospital and the hangar, then five buildings along the maglev line. The headquarters, the annex and the prison are drawn from rows of
# symbols. The research building and the archives share the floors of the coastal facility.

function Copy-DemoValue($Value) {
    return $Value | ConvertTo-Json -Depth 100 -Compress | ConvertFrom-Json -AsHashtable
}

# Draws levels from rows of symbols. The palette holds one block for every symbol, theme and wall shape.
function Get-StoryBlockFactory($World, $Story, $TextureKeys, $Spares) {
    $corridorDoor = $World.blocks.Values | Where-Object { $_.door.enabled -and $_.door.frames -contains 'b0' -and !$_.door.requiredKey } |
        Select-Object -First 1
    $liftDoor = $World.blocks.Values | Where-Object name -EQ 'level_transition_elevator_door' | Select-Object -First 1
    if (!$corridorDoor -or !$liftDoor) { throw 'The demo world has no door to copy.' }
    return @{
        World = $World; Story = $Story; Keys = $TextureKeys; Spares = $Spares; Ids = @{}
        CorridorDoor = Copy-DemoValue $corridorDoor; LiftDoor = Copy-DemoValue $liftDoor
    }
}

function Get-StoryTexture($Factory, [string] $Name) {
    return $Factory.Keys[$Name] ?? $Name
}

function New-StorySpan($X0, $Z0, $X1, $Z1, $Texture, $Bottom = 0, $Top = 512) {
    return @{
        kind = 'solid'; texture = $Texture; collision = $true; bottom = $Bottom; top = $Top
        footprint = @{ minX = $X0; minZ = $Z0; maxX = $X1; maxZ = $Z1 }
        # Explicit faces are cropped at their natural scale.
        faceTextures = @{ north = $Texture; south = $Texture; east = $Texture; west = $Texture }
    }
}

# A wall with a window along one axis. The pane shows only the faces listed.
function New-StoryWindow($Axis, $Near, $Far, $Inside, $Outside, $InsideFace, $Glass, $Faces) {
    $spans = @(foreach ($range in @(0, 144), @(400, 512)) {
        $span = if ($Axis -eq 'x') { New-StorySpan 0 $Near 1 $Far $Outside $range[0] $range[1] }
            else { New-StorySpan $Near 0 $Far 1 $Outside $range[0] $range[1] }
        $span.faceTextures[$InsideFace] = $Inside
        $span
    })
    foreach ($post in @(0, 0.05), @(0.95, 1)) {
        $span = if ($Axis -eq 'x') { New-StorySpan $post[0] $Near $post[1] $Far $Outside 144 400 }
            else { New-StorySpan $Near $post[0] $Far $post[1] $Outside 144 400 }
        $span.faceTextures[$InsideFace] = $Inside
        $span.collision = $false
        $spans += $span
    }
    $middle = ($Near + $Far) / 2
    $pane = if ($Axis -eq 'x') { New-StorySpan 0 ($middle - 0.003) 1 ($middle + 0.003) $Glass 144 400 }
        else { New-StorySpan ($middle - 0.003) 0 ($middle + 0.003) 1 $Glass 144 400 }
    $pane.kind = 'transparent'
    $pane.Remove('faceTextures')
    $pane.facesEnabled = @{ north = $false; south = $false; east = $false; west = $false }
    foreach ($face in $Faces) { $pane.facesEnabled[$face] = $true }
    return $spans + $pane
}

function New-StoryPartition($Arms, $Texture) {
    $segments = [ordered]@{
        center = @(0.45, 0.45, 0.55, 0.55); n = @(0.45, 0, 0.55, 0.45); e = @(0.55, 0.45, 1, 0.55)
        s = @(0.45, 0.55, 0.55, 1); w = @(0, 0.45, 0.45, 0.55)
    }
    $faces = [ordered]@{ n = 'north'; e = 'east'; s = 'south'; w = 'west' }
    $opposite = @{ n = 's'; s = 'n'; e = 'w'; w = 'e' }
    foreach ($part in $segments.Keys) {
        if ($part -ne 'center' -and !$Arms.Contains($part)) { continue }
        $x0, $z0, $x1, $z1 = $segments[$part]
        $span = New-StorySpan $x0 $z0 $x1 $z1 $Texture
        $span.facesEnabled = @{}
        foreach ($side in $faces.Keys) {
            $span.facesEnabled[$faces[$side]] = if ($part -eq 'center') { !$Arms.Contains($side) }
                else { $side -ne $opposite[$part] }
        }
        $span
    }
}

# Glass from floor to ceiling between metal profiles. All of it lets the view through.
function New-StoryGlassWall($Arms, $Glass, $Frame) {
    $pane = {
        param($x0, $z0, $x1, $z1, $texture, $bottom, $top)
        $span = New-StorySpan $x0 $z0 $x1 $z1 $texture $bottom $top
        $span.kind = 'transparent'
        $span
    }
    & $pane 0.485 0.485 0.515 0.515 $Frame 0 512
    foreach ($arm in $Arms.ToCharArray()) {
        $near, $far = if ($arm -cin 'n', 'w') { 0, 0.485 } else { 0.515, 1 }
        foreach ($part in @(0.49, 0.51, $Frame, 0, 20), @(0.497, 0.503, $Glass, 20, 496), @(0.49, 0.51, $Frame, 496, 512)) {
            $from, $to, $texture, $bottom, $top = $part
            $span = if ($arm -cin 'n', 's') { & $pane $from $near $to $far $texture $bottom $top }
                else { & $pane $near $from $far $to $texture $bottom $top }
            $long = if ($arm -cin 'n', 's') { 'east', 'west' } else { 'north', 'south' }
            $span.facesEnabled = @{ north = $false; south = $false; east = $false; west = $false }
            foreach ($face in $long) { $span.facesEnabled[$face] = $true }
            if ($texture -eq $Glass) { $span.Remove('faceTextures') }
            $span
        }
    }
}

# Bars from floor to ceiling. Shots do not pass between them, but the view does.
function New-StoryBars($Arms, $Bars) {
    foreach ($arm in $Arms.ToCharArray()) {
        $near, $far = if ($arm -cin 'n', 'w') { 0, 0.5 } else { 0.5, 1 }
        $upright = $arm -cin 'n', 's'
        $span = if ($upright) { New-StorySpan 0.485 $near 0.515 $far $Bars } else { New-StorySpan $near 0.485 $far 0.515 $Bars }
        $span.kind = 'transparent'
        $span.facesEnabled = @{ north = !$upright; south = !$upright; east = $upright; west = $upright }
        $span
    }
}

# Cuts the slanted and round walls of a level at the borders of the cells. Returns the pieces by "row,column".
# The image runs along the whole wall. Its first point is on the left for who looks at it.
function Split-StoryWalls($Factory, $Walls) {
    $pieces = @{}
    foreach ($wall in $Walls) {
        $texture = Get-StoryTexture $Factory $wall.texture
        $bottom, $top, $tile, $rise = ($wall.bottom ?? 0), ($wall.top ?? 512), ($wall.tile ?? 1.0), ($wall.rise ?? 512)
        $along = 0.0
        for ($i = 1; $i -lt $wall.points.Count; ++$i) {
            $x0, $z0 = $wall.points[$i - 1]; $x1, $z1 = $wall.points[$i]
            $length = [Math]::Sqrt(($x1 - $x0) * ($x1 - $x0) + ($z1 - $z0) * ($z1 - $z0))
            $cuts = @(0.0; 1.0)
            foreach ($axis in @($x0, $x1), @($z0, $z1)) {
                $low, $high = $axis | Sort-Object
                for ($border = [Math]::Floor($low) + 1; $border -lt $high; ++$border) { $cuts += ($border - $axis[0]) / ($axis[1] - $axis[0]) }
            }
            $cuts = @($cuts | Sort-Object)
            for ($k = 1; $k -lt $cuts.Count; ++$k) {
                $a, $b = $cuts[$k - 1], $cuts[$k]
                if (($b - $a) * $length -lt 0.002) { continue }
                $middle = ($a + $b) / 2
                $column = [Math]::Floor($x0 + ($x1 - $x0) * $middle); $row = [Math]::Floor($z0 + ($z1 - $z0) * $middle)
                $inCell = { param($t)
                    @([Math]::Round([Math]::Clamp([double]($x0 + ($x1 - $x0) * $t - $column), 0.0, 1.0), 5), [Math]::Round([Math]::Clamp([double]($z0 + ($z1 - $z0) * $t - $row), 0.0, 1.0), 5)) }
                $from = ($along + $a * $length) / $tile; $to = ($along + $b * $length) / $tile
                $whole = [Math]::Floor($from + 1e-6)
                $piece = @{
                    from = & $inCell $a; to = & $inCell $b; bottom = $bottom; top = $top; texture = $texture
                    u = @([Math]::Round($from - $whole, 5), [Math]::Round($to - $whole, 5))
                    v = @((1 - $top / $rise), (1 - $bottom / $rise)); collision = !$wall.passable
                }
                $pieces["$row,$column"] = @($pieces["$row,$column"] | Where-Object { $_ }) + $piece
            }
            $along += $length
        }
    }
    $pieces
}

function New-StoryBlock($Factory, $Symbol, $Arms, $Theme, $Row, $Column) {
    $texture = { param($name) Get-StoryTexture $Factory $name }
    $room = @{
        floor = @{ texture = & $texture $Theme.floor; height = 0 }
        ceiling = @{ texture = & $texture $Theme.ceiling; height = $Theme.ceilingHeight ?? 512 }
        walls = @()
    }
    $track = @{
        floor = @{ texture = & $texture 'maglev-track'; height = 0 }
        ceiling = @{ texture = & $texture '9e'; height = 512 }
        walls = @()
    }
    # The edge of the platform, or more track while the train is in the tunnel.
    $edge = Copy-DemoValue $track
    if ($Symbol -cin 'W', 'X', 'g', 'q', 'y' -and !$Theme.moving) {
        $edge.floor.texture = & $texture 'maglev-platform'
    }
    $inside = & $texture 'maglev-wall'
    $hull = & $texture 'maglev-hull'
    $glass = & $texture 'facility-window'
    $barrier = {
        param($from, $to)
        $pane = New-StorySpan 0.797 $from 0.803 $to (& $texture 'roof-glass') 0 318
        $pane.kind = 'transparent'
        $pane.Remove('faceTextures')
        $pane.facesEnabled = @{ north = $false; south = $false; east = $false; west = $true }
        $pane
    }

    $outdoors = {
        $yard = Copy-DemoValue $room
        $yard.Remove('ceiling')
        if ($Theme.yard) { $yard.floor.texture = & $texture $Theme.yard }
        $yard
    }

    switch -CaseSensitive ($Symbol) {
        '.' { return $room }
        'o' { $yard = & $outdoors; return $yard }
        'f' {
            # A low wall with a railing.
            $yard = & $outdoors
            $yard.walls = @(New-StoryPartition $Arms (& $texture $Theme.facade)) + @(New-StoryBars $Arms (& $texture 'prison-bars'))
            foreach ($wall in $yard.walls) {
                if ($wall.kind -eq 'transparent') { $wall.bottom = 100; $wall.top = 420 } else { $wall.top = 100 }
            }
            return $yard
        }
        { $_ -cin 'k', 'l' } {
            $yard = & $outdoors
            $yard.walls = @(New-StorySpan 0 0 1 1 (& $texture $Theme.facade) 0 ($Symbol -ceq 'k' ? 512 : 96))
            return $yard
        }
        'F' {
            $room.walls = @(New-StoryPartition $Arms (& $texture $Theme.wall))
            foreach ($wall in $room.walls) { $wall.faceTextures[$Theme.facadeSide ?? 'south'] = & $texture $Theme.facade }
            return $room
        }
        'v' {
            $room.walls = @(New-StoryWindow 'x' 0.45 0.55 (& $texture $Theme.wall) (& $texture $Theme.facade) `
                ($Theme.facadeSide -eq 'north' ? 'south' : 'north') $glass @('north', 'south'))
            return $room
        }
        '_' { return @{ walls = @(@{ kind = 'solid'; texture = '9e'; bottom = 0; top = 512; collision = $true }) } }
        'O' {
            $room.Remove('ceiling')
            $room.walls = @(New-StoryPartition $Arms (& $texture $Theme.wall))
            return $room
        }
        'B' { $room.walls = @(New-StoryBars $Arms (& $texture 'prison-bars')); return $room }
        'h' {
            # Wire mesh between posts, higher than a storey. The posts are models.
            $room.Remove('ceiling')
            $room.walls = @(New-StoryBars $Arms (& $texture $Theme.fence))
            foreach ($wall in $room.walls) { $wall.top = 742 }
            return $room
        }
        { $_ -cin ',', '~' } {
            $room.floor.texture = & $texture $Theme.carpet
            if ($Theme.water) {
                # The water of the canals runs east, and south where the sign is a wave.
                $east, $south = $Symbol -ceq ',' ? @($Theme.water.cellsPerSecond, 0) : @(0, $Theme.water.cellsPerSecond)
                $room.floor.liquid = @{ flowEast = $east; flowSouth = $south; damagePerSecond = $Theme.water.damagePerSecond }
            }
            return $room
        }
        'P' { $room.walls = @(New-StoryPartition $Arms (& $texture $Theme.panel)); return $room }
        'G' {
            $room.walls = @(New-StoryGlassWall $Arms (& $texture 'office-glass') (& $texture 'facility-window-trim'))
            return $room
        }
        '#' { $room.walls = @(New-StoryPartition $Arms (& $texture $Theme.wall)); return $room }
        'S' {
            $room.walls = @(New-StoryPartition $Arms (& $texture $Theme.wall))
            foreach ($wall in $room.walls) { $wall.faceTextures.east = & $texture 'maglev-sign' }
            return $room
        }
        'w' {
            $side = if ($Row -eq 0) { 'x', 'south' } elseif ($Row -eq $Factory.World.grid.rows - 1) { 'x', 'north' }
                elseif ($Column -eq 0) { 'z', 'east' } else { 'z', 'west' }
            $room.walls = @(New-StoryWindow $side[0] 0.45 0.55 (& $texture $Theme.wall) '9e' $side[1] `
                ($Theme.window ? (& $texture $Theme.window) : $glass) @($side[1]))
            return $room
        }
        { $_ -cin 'd', 'p', 'a', 'x', 'D', 'b', 'J', 'K', 'Q' } {
            $block = Copy-DemoValue $Factory.CorridorDoor
            if ($Theme.doorway) {
                # Only the doorway is an image. The leaves are models that turn on their hinges.
                $opening = New-StorySpan 0 0.48 1 0.52 (& $texture ($Theme.doorway[($Symbol -ceq 'p' ? 'narrow' : ($Symbol -ceq 'a' ? 'arch' : 'wide'))]))
                $opening.kind = 'transparent'
                $block.walls = @($opening)
                $block.door.frames = @($opening.texture)
                $block.door.openSound = $Theme.doorway.sound
                $block.door.openTimeSeconds = 0.8
            } elseif ($Symbol -cnotin 'd', 'x') {
                $images = $Theme.door ?? ($Symbol -ceq 'D' ? 'office-door' : 'prison-gate')
                $block.door.frames = @(0..7 | ForEach-Object { & $texture "$images-$_" })
                foreach ($wall in $block.walls) {
                    $wall.texture = if ($wall.kind -eq 'transparent') { $block.door.frames[0] } else { & $texture $Theme.wall }
                    if ($wall.faceTextures) {
                        foreach ($face in @($wall.faceTextures.Keys)) { $wall.faceTextures[$face] = $wall.texture }
                    }
                }
            }
            $key = switch -CaseSensitive ($Symbol) { 'J' { 'green' } 'K' { 'red' } 'Q' { 'blue' } }
            if ($key) {
                $block.door.requiredKey = $key
                $block.door.lockedOverlays = @{ green = 'f0'; blue = 'f1'; red = 'f2' }
            }
            $block.floor = $room.floor
            $block.ceiling = $room.ceiling
            # Without a ceiling, a wall above the door would stand out.
            $block.walls = @($block.walls | Where-Object bottom -LT 512)
            $along = $Arms.Contains('e') -and $Arms.Contains('w')
            foreach ($wall in $block.walls) {
                $half = $Theme.doorway ? 0.02 : 0.05
                $wall.footprint = if ($along) { @{ minX = 0; maxX = 1; minZ = 0.5 - $half; maxZ = 0.5 + $half } }
                    else { @{ minX = 0.5 - $half; maxX = 0.5 + $half; minZ = 0; maxZ = 1 } }
            }
            if ($Symbol -ceq 'x') {
                # The far end of a passage never opens on this side.
                foreach ($wall in $block.walls) { if ($wall.kind -eq 'transparent') { $wall.kind = 'solid'; $wall.texture = $block.door.frames[0] } }
                if ($Theme.doorway) {
                    # Behind the leaves there is a wall, thinner than they are.
                    $sealed = New-StorySpan 0 0.495 1 0.505 (& $texture $Theme.wall)
                    if (!$along) { $sealed.footprint = @{ minX = 0.495; maxX = 0.505; minZ = 0; maxZ = 1 } }
                    $block.walls = @($sealed)
                }
                $block.Remove('door')
            }
            return $block
        }
        'E' { return Copy-DemoValue $Factory.LiftDoor }
        'M' { return @{ walls = @(@{ kind = 'solid'; texture = 'ea'; bottom = 0; top = 512; collision = $true }) } }
        'u' { return @{ walls = @(@{ kind = 'solid'; texture = & $texture 'maglev-tunnel-0'; bottom = 0; top = 512; collision = $true }) } }
        't' { return $track }
        'g' { $edge.walls = @(& $barrier 0 1); return $edge }
        'c' {
            $room.floor.texture = & $texture 'maglev-floor'
            $room.ceiling.texture = & $texture 'maglev-ceiling'
            return $room
        }
        'W' { $edge.walls = @(New-StoryWindow 'z' 0.8 0.92 $inside $hull 'east' $glass @('east', 'west')); return $edge }
        'e' { $edge.walls = @(New-StoryWindow 'z' 0.08 0.2 $inside $hull 'west' $glass @('east', 'west')); return $edge }
        'n' {
            $edge.walls = @(New-StorySpan 0 0.8 1 0.92 $hull)
            $edge.walls[0].faceTextures.south = $inside
            return $edge
        }
        'N' { $edge.walls = @(New-StoryWindow 'x' 0.8 0.92 $inside $hull 'south' $glass @('north', 'south')); return $edge }
        's' {
            $edge.walls = @(New-StorySpan 0 0.08 1 0.2 $hull)
            $edge.walls[0].faceTextures.north = $inside
            return $edge
        }
        'q' { $edge.walls = @((New-StorySpan 0.8 0.8 1 1 $hull), (& $barrier 0 0.8)); return $edge }
        'y' { $edge.walls = @((New-StorySpan 0.8 0 1 0.2 $hull), (& $barrier 0.2 1)); return $edge }
        'r' { $edge.walls = @(New-StorySpan 0 0.8 0.2 1 $hull); return $edge }
        'z' { $edge.walls = @(New-StorySpan 0 0 0.2 0.2 $hull); return $edge }
        'X' {
            $block = Copy-DemoValue $Factory.CorridorDoor
            $block.floor = $edge.floor
            $block.ceiling = $edge.ceiling
            foreach ($wall in $block.walls) { $wall.footprint = @{ minX = 0.8; maxX = 0.92; minZ = 0; maxZ = 1 } }
            return $block
        }
        'Y' {
            # The same door stays closed during the ride.
            $edge.walls = @(New-StorySpan 0.8 0 0.92 1 'b0')
            $edge.walls[0].Remove('faceTextures')
            return $edge
        }
        { $_ -cin 'L', 'R', '1', '2', '3' } {
            # The sides of the tunnel run past the windows. Three cells show the tunnel in front of the driver.
            $ahead = $Symbol -cin '1', '2', '3'
            $frames = @(if ($ahead) { 0..3 | ForEach-Object { & $texture "maglev-ahead-$Symbol$_" } }
                else { 0..7 | ForEach-Object { & $texture "maglev-tunnel-$_" } })
            if ($Symbol -ceq 'L') { [array]::Reverse($frames) }
            if (!$Theme.moving) {
                return @{ walls = @(@{ kind = 'solid'; texture = $frames[0]; bottom = 0; top = 512; collision = $true }) }
            }
            return @{
                walls = @(@{ kind = 'solid'; texture = $frames[0]; bottom = 0; top = 512; collision = $true })
                animations = @(@{ name = 'tunnel'; target = 'wall'; wallIndex = 0; face = 'all'; loop = $true; frameDurationMs = $ahead ? 40 : 24; frames = $frames })
            }
        }
    }
    throw "Unknown symbol '$Symbol' in the story levels."
}

function ConvertTo-StoryLevel($Factory, $Plan, [switch] $Moving) {
    $theme = Copy-DemoValue $Factory.Story.themes[$Plan.theme]
    $theme.moving = [bool]$Moving
    # Partitions run up to these, the solid sides of the tunnel included. A partition that stops short shows the sky.
    $walls = '#PSwdpaDGMOBbJKQuLR123xFvfh'
    $size = $Factory.World.grid.rows
    $last = $size - 1
    $pieces = Split-StoryWalls $Factory $Plan.walls
    $cells = @(foreach ($row in 0..$last) {
        if ($Plan.rows[$row].Length -ne $size) { throw "Row $row of '$($Plan.id)' does not have $size cells." }
        ,@(foreach ($column in 0..$last) {
            $symbol = $Plan.rows[$row][$column].ToString()
            $arms = ''
            if ($symbol -cin '#', 'P', 'S', 'd', 'D', 'G', 'O', 'B', 'b', 'J', 'K', 'Q', 'x', 'p', 'a', 'F', 'f', 'h') {
                foreach ($side in @('n', -1, 0), @('e', 0, 1), @('s', 1, 0), @('w', 0, -1)) {
                    $r = $row + $side[1]; $c = $column + $side[2]
                    if ($r -in 0..$last -and $c -in 0..$last -and $walls.Contains($Plan.rows[$r][$c])) { $arms += $side[0] }
                }
            }
            # A part of the level may look different.
            $style = $Plan.theme
            foreach ($zone in $Plan.zones) {
                if ($row -ge $zone.row -and $row -lt $zone.row + $zone.rows -and $column -ge $zone.column -and
                    $column -lt $zone.column + $zone.columns) { $style = $zone.theme }
            }
            $cut = $pieces["$row,$column"]
            $key = "$symbol/$arms/$style/$Moving"
            if ($cut) { $key += "/$($Plan.id)/$row/$column" }
            if ($symbol -ceq 'w') { $key += "/$($row -eq 0)/$($row -eq $last)/$($column -eq 0)" }
            if ($symbol -cin 'u', 'M', 'E') { $key = $symbol }
            # Hashtable keys ignore case, the symbols do not.
            $key = [Convert]::ToHexString([Text.Encoding]::UTF8.GetBytes($key))
            if (!$Factory.Ids.ContainsKey($key)) {
                if (!$Factory.Spares.Count) { throw 'No block IDs left for the story levels.' }
                $look = $style -eq $Plan.theme ? $theme : (Copy-DemoValue $Factory.Story.themes[$style])
                $block = New-StoryBlock $Factory $symbol $arms $look $row $column
                $block.name = "Story $symbol $arms $style"
                if ($cut) { $block.wallSegments = $cut }
                $id = $Factory.Spares.Dequeue()
                $Factory.World.blocks[$id] = $block
                $Factory.Ids[$key] = $id
            }
            $Factory.Ids[$key]
        })
    })
    $level = @{
        id = $Plan.id; name = $Plan.name; brightness = $Plan.brightness; depthShading = $Plan.depthShading
        grid = $Factory.World.grid; playerStart = $Plan.playerStart; cells = $cells
        defaultHorizonImage = 'props/city-panorama.jpg'; panorama360 = $true
        spriteInstances = @(); models = @()
    }
    if ($Factory.SkyMask) { $level.solarSkyMask = $Factory.SkyMask }
    if ($Plan.backgroundMusic) { $level.backgroundMusic = $Plan.backgroundMusic }
    if ($Plan.darkAreas) { $level.darkAreas = $Plan.darkAreas }
    if ($Plan.columns) {
        $level.columns = @(foreach ($post in $Plan.columns) {
            @{ xCell = $post[0]; yCell = $post[1]; radius = 88; height = 512; texture = '9e'; collision = $true }
        })
    }
    $fixture = $theme.light ?? 'Ceiling strip light'
    $thickness = $theme.light ? $Factory.ModelScales[$fixture] : 0.05
    $level.models = @(foreach ($light in $Plan.lights) {
        @{
            asset = $fixture; xCell = $light[0]; yCell = $light[1]; yawDegrees = 90
            scaleCells = $thickness; elevationCells = 1 - $thickness; collision = $false
            light = @{ color = $theme.lightColor ?? '#ECF4FF'; rangeCells = 3.0; intensity = $light[2] ?? 1.7; heightFraction = 0.0 }
        }
    }) + @(foreach ($place in $Plan.lamps) {
        $lamp = Copy-DemoValue $Factory.Lamp
        $lamp.xCell, $lamp.yCell = $place
        $lamp
    }) + @(foreach ($item in $Plan.models) {
        $asset = $item[0].Replace('{stop}', $Factory.Stop)
        $scale = $Factory.ModelScales[$asset]
        if (!$scale) { throw "The demo has no '$asset' to take the size from." }
        $model = @{ asset = $asset; xCell = $item[1]; yCell = $item[2]; yawDegrees = $item[3]; scaleCells = $scale; collision = $asset -notin $Factory.Decorations }
        # Pictures and screens hang on a wall, out of the way.
        if ($item[4]) { $model.elevationCells = $item[4]; $model.collision = $false }
        if ($item[5]) { $model.swingDegrees = $item[5] }
        if ($item[6]) { $model.light = $item[6] }
        $model
    }) + @(foreach ($scenery in $Plan.backdrop) {
        @{ asset = $scenery[0]; xCell = $scenery[1]; yCell = $scenery[2]; yawDegrees = $scenery[3] ?? 0; scaleCells = $scenery[5] ?? 1.0; collision = $false; backdrop = $true }
    })
    return $level
}

function Add-StoryActors($Factory, $Level, $Actors) {
    foreach ($actor in $Actors) {
        $template = $Factory.Sprites[$actor[0]]
        if (!$template) { throw "The demo has no '$($actor[0])' to copy." }
        $instance = Copy-DemoValue $template
        $instance.name = "$($actor[0])_story_$(@($Level.spriteInstances).Count)"
        $instance.xCell, $instance.yCell, $instance.facingDegrees = $actor[1..3]
        if ($actor[4]) { foreach ($field in $actor[4].Keys) { $instance[$field] = $actor[4][$field] } }
        $Level.spriteInstances = @($Level.spriteInstances) + $instance
    }
}

function Add-StoryNodes($Factory, $Level, $Places) {
    foreach ($place in $Places) {
        $cell = $Factory.World.blocks[$Level.cells[[int][Math]::Floor($place[1])][[int][Math]::Floor($place[0])]]
        $crowded = @($Level.spriteInstances) + @($Level.models) | Where-Object {
            $_ -and !($_.elevationCells -gt 0.6) -and !$_.light -and !$_.chasePlayer -and $_.spriteSet -ne 'guide_robot' -and
            [Math]::Abs($_.xCell - $place[0]) -lt 0.5 -and [Math]::Abs($_.yCell - $place[1]) -lt 0.5
        }
        if (!$cell.floor -or $cell.walls.Count -or $crowded) {
            throw "The alien node of '$($Level.id)' needs a free place at $($place[0]), $($place[1])."
        }
        $scale = $place[2] ?? $Factory.Story.node.scaleCells
        $Level.spriteInstances = @($Level.spriteInstances) + @{
            name = "alien_node_$(@($Level.spriteInstances).Count)"; spriteSet = 'alien_node'
            xCell = $place[0]; yCell = $place[1]; facingDegrees = 0; visible = $true
            scaleCells = $scale; collisionRadiusCells = $scale * 0.4; verticalOffsetCells = 0; passThroughWalls = $true
            explosive = $true; explosiveHitPoints = $place[3] ?? $Factory.Story.node.hitPoints
            explosionRadiusCells = 1.1; explosionDamage = 20; explosionScaleCells = 1.1
            explosionSpriteSet = 'explosion_512'; destroyedSpriteSet = 'ash_pile'; destroyedScaleCells = $scale
        }
    }
}

# One passage for each node, in the same order. The aliens wait behind it until the node opens it.
# A floor of the facility sends its own aliens through the passage, unless the plan names others.
function Add-StoryPortals($Factory, $Level, $Portals) {
    $nodes = @($Level.spriteInstances | Where-Object spriteSet -EQ 'alien_node')
    $residents = @($Level.spriteInstances | Where-Object spriteSet -IN 'sheet_brute', 'missile_brute')
    for ($index = 0; $index -lt $Portals.Count; ++$index) {
        $portal = $Portals[$index]
        $x, $y, $facing = $portal.place
        $arrivals = if ($portal.arrivals) {
            $known = @($Level.spriteInstances).Count
            Add-StoryActors $Factory $Level @($portal.arrivals | ForEach-Object { , @($_, $x, $y, $facing) })
            @($Level.spriteInstances | Select-Object -Skip $known)
        } else { $residents }
        foreach ($alien in $arrivals) {
            $alien.xCell, $alien.yCell, $alien.facingDegrees = $x, $y, $facing
            $alien.portal = $nodes[$index].name
        }
        $Level.spriteInstances = @($Level.spriteInstances) + @{
            name = "time_rift_$index"; spriteSet = 'time_rift'; portal = $nodes[$index].name
            xCell = $x; yCell = $y; facingDegrees = $facing; visible = $true
            scaleCells = 0.94; collisionRadiusCells = 0; verticalOffsetCells = 0; passThroughWalls = $true
        }
    }
}

function Add-StoryGuide($Level) {
    $Level.spriteInstances = @($Level.spriteInstances) + @{
        name = 'mission_guide'; spriteSet = 'guide_robot'
        xCell = $Level.playerStart.xCell; yCell = $Level.playerStart.yCell
        facingDegrees = 180; scaleCells = 0.16; verticalOffsetCells = 0.26
        visible = $true; chasePlayer = $false; collisionRadiusCells = 0.07
    }
}

# Somebody with a body and movements of their own.
function Add-StoryPerson($World, $TextureKeys, $Person, $Fixtures) {
    $mesh = Get-Content -LiteralPath (Join-Path $Fixtures "$($Person.id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
    $mesh.texture = $TextureKeys[$Person.id]
    $mesh.material = @{
        metallic = 1.0; roughness = 1.0
        normalTexture = $TextureKeys["$($Person.id)-normal"]; metallicRoughnessTexture = $TextureKeys["$($Person.id)-material"]
    }
    $World.modelAssets[$Person.asset] = $mesh
    $World.spriteModels[$Person.spriteSet] = @{
        asset = $Person.asset; scale = $Person.scale; yawDegrees = -90
        rig = Get-Content -LiteralPath (Join-Path $Fixtures "$($Person.rig ?? $Person.id).rig.json") -Raw | ConvertFrom-Json -AsHashtable
    }
    $World.spriteSets += "sprites/$($Person.spriteSet)/$($Person.spriteSet).sprite.json"
}

# The captive waits in the cell of the plan. The other levels show the same person once they are free.
function Add-StoryCompanion($Level, $Captive, $Cell) {
    $body = @{
        name = 'mission_companion'; spriteSet = $Captive.spriteSet
        xCell = $Level.playerStart.xCell; yCell = $Level.playerStart.yCell; facingDegrees = 0
        visible = $true; chasePlayer = $false
    }
    foreach ($field in $Captive.body.Keys) { $body[$field] = $Captive.body[$field] }
    if ($Cell) {
        $body.name = 'mission_captive'
        $body.xCell, $body.yCell, $body.facingDegrees = $Cell
    }
    $Level.spriteInstances = @($Level.spriteInstances) + $body
}

function Connect-StoryLifts($World, $Stops, $NewLayers) {
    foreach ($from in $Stops.Keys) {
        foreach ($to in $Stops.Keys) {
            if ($from -eq $to -or ($from -notin $NewLayers -and $to -notin $NewLayers)) { continue }
            $link = @{
                fromLayer = $from; toLayer = $to; waitSeconds = 1.5
                trigger = $Stops[$from].trigger; targetPlayerStart = $Stops[$to].arrival
            }
            if ($Stops[$to].requiredKey) { $link.requiredKey = $Stops[$to].requiredKey }
            $World.layerTransitions = @($World.layerTransitions) + $link
        }
    }
}

function Get-StoryStop($Level, $RequiredKey) {
    $row = [int][Math]::Floor($Level.playerStart.yCell)
    $column = [int][Math]::Floor($Level.playerStart.xCell)
    return @{
        trigger = @{ row = $row; column = $column; blockId = $Level.cells[$row][$column] }
        arrival = $Level.playerStart; requiredKey = $RequiredKey
    }
}

function Add-StoryTextures($World, $TextureKeys, $Textures, $Fixtures, $PropsDirectory) {
    $free = [Collections.Generic.Queue[string]]::new([string[]]@(1..254 | ForEach-Object { '{0:x2}' -f $_ } |
        Where-Object { !$World.textures.ContainsKey($_) }))
    foreach ($id in $Textures.Keys | Sort-Object) {
        if (!$free.Count) { throw 'No texture IDs left for the story.' }
        $key = $free.Dequeue()
        $TextureKeys[$id] = $key
        $file = if (Test-Path -LiteralPath (Join-Path $Fixtures "$id.jpg")) { "$id.jpg" } else { "$id.png" }
        Copy-Item -LiteralPath (Join-Path $Fixtures $file) -Destination $PropsDirectory
        $World.textures[$key] = @{ name = $Textures[$id]; file = "props/$file" }
    }
}

# Two buildings may use the same name for different objects, so the sizes belong to the plan at work.
function Set-StoryFurniture($Factory, $Plan) {
    if (!$Plan.furniture) { return }
    foreach ($name in $Plan.furniture.Keys) { $Factory.ModelScales[$name] = $Plan.furniture[$name].scaleCells }
    $Factory.Decorations = @($Factory.Decorations | Where-Object { !$Plan.furniture.Contains($_) }) +
        @($Plan.furniture.Keys | Where-Object { $Plan.furniture[$_].passable })
}

# Adds the images and the furniture that only one building uses.
function Add-StoryOutfit($World, $Factory, $Plan, $Fixtures, $PropsDirectory) {
    $keys = $Factory.Keys
    Add-StoryTextures $World $keys $Plan.textures $Fixtures $PropsDirectory
    foreach ($id in $Plan.surfaces.Keys) {
        $surface = $Plan.surfaces[$id]
        $World.textures[$keys[$id]].surfaceMaterial = @{
            normalTexture = $keys[$surface.normal ?? "$($surface.maps)-normal"]
            armTexture = $keys[$surface.arm ?? "$($surface.maps)-arm"]
            repeat = $surface.repeat
        }
    }
    foreach ($name in $Plan.furniture.Keys) {
        $mesh = Get-Content -LiteralPath (Join-Path $Fixtures "$($Plan.furniture[$name].id).mesh.json") -Raw | ConvertFrom-Json -AsHashtable
        if ($Plan.furniture[$name].like) {
            $model = $World.modelAssets[$Plan.furniture[$name].like]
            $mesh.texture = $Plan.furniture[$name].skin ? $keys[$Plan.furniture[$name].skin] : $model.texture
            $mesh.material = $model.material
            $mesh.Remove('walkway')
            $World.modelAssets[$name] = $mesh
            continue
        }
        $images = $Plan.furniture[$name].images ?? 'office-furniture'
        # Two skins may share a relief.
        $relief = $Plan.furniture[$name].relief ?? $images
        $mesh.texture = $keys[$images]
        $mesh.material = @{
            metallic = 1.0; roughness = 1.0
            normalTexture = $keys["$relief-normal"]; metallicRoughnessTexture = $keys["$relief-material"]
        }
        if ($Plan.furniture[$name].reflection) { $mesh.material.panoramaReflection = $Plan.furniture[$name].reflection }
        if ($keys["$images-glow"]) { $mesh.material.emissiveTexture = $keys["$images-glow"] }
        $World.modelAssets[$name] = $mesh
    }
}

# Returns the worlds of the buildings by file name, in the order of the story.
function Add-DemoStory {
    param(
        [Parameter(Mandatory)] [System.Collections.IDictionary] $World,
        [Parameter(Mandatory)] [System.Collections.IDictionary] $TextureKeys,
        [Parameter(Mandatory)] [string] $Fixtures,
        [Parameter(Mandatory)] [string] $PropsDirectory
    )

    $read = { param($name) Get-Content -LiteralPath (Join-Path $Fixtures $name) -Raw | ConvertFrom-Json -AsHashtable }
    $story = & $read 'story.json'
    $office = & $read 'story-office.json'
    $prison = & $read 'story-prison.json'
    $escapes = @('school', 'hospital', 'hangar' | ForEach-Object { & $read "story-$_.json" })

    # Makes room for the textures of the story.
    Remove-UnusedStoryTextures $World @($TextureKeys.Values; '9e'; 'ea'; $story.themes.Values.Values)
    Add-StoryTextures $World $TextureKeys $story.textures $Fixtures $PropsDirectory

    $node = & $read 'alien-node.mesh.json'
    $remains = & $read 'alien-node-models.json'
    $remains.assets['Alien node'] = $node
    foreach ($name in $remains.assets.Keys) {
        $mesh = $remains.assets[$name]
        $mesh.texture = $TextureKeys['alien-node']
        $mesh.material = @{ metallic = 0.0; roughness = 0.38; emissiveTexture = $TextureKeys['alien-node-glow'] }
        $World.modelAssets[$name] = $mesh
    }
    foreach ($name in $remains.spriteModels.Keys) { $World.spriteModels[$name] = $remains.spriteModels[$name] }
    $World.spriteModels.alien_node.rig = & $read 'alien-node.rig.json'
    $World.spriteSets += 'sprites/items/alien_node/alien_node.sprite.json'

    $rift = & $read 'time-rift.mesh.json'
    $rift.texture = $TextureKeys['time-rift']
    $rift.material = @{ metallic = 0.0; roughness = 0.6; emissiveTexture = $TextureKeys['time-rift'] }
    $World.modelAssets['Time rift'] = $rift
    $World.spriteModels.time_rift = @{
        asset = 'Time rift'; scale = 1.0; yawDegrees = -90; rig = & $read 'time-rift.rig.json'
        sounds = @{ open = @(, @{ file = 'sprites/items/time_rift/sounds/open.wav'; volume = 100 }) }
    }
    $World.spriteSets += 'sprites/items/time_rift/time_rift.sprite.json'

    # The train: built in cells around the middle of the carriage. The displays name the stop.
    $fittings = & $read 'maglev-fittings.json'
    foreach ($name in $fittings.Keys) {
        $World.modelAssets[$name] = @{
            texture = $TextureKeys['maglev-fittings']; vertices = $fittings[$name].vertices; indices = $fittings[$name].indices
            material = @{ metallic = 0.1; roughness = 0.55; emissiveTexture = $TextureKeys['maglev-fittings-glow'] }
        }
    }

    # All the displays share one image, so one model carries the instruments.
    $panel = & $read 'maglev-fittings-instruments.json'
    $panel.texture = $TextureKeys['maglev-fittings-parts']
    $World.modelAssets['Maglev interior'].material.instruments = $panel

    $factory = Get-StoryBlockFactory $World $story $TextureKeys (Get-FreeDemoBlocks $World)
    $factory.SkyMask = ($World.layers | Where-Object id -EQ 'level_roof').solarSkyMask
    $factory.Lamp = $World.layers.models | Where-Object asset -EQ 'Street lamp' | Select-Object -First 1
    $factory.Sprites = @{}
    $factory.ModelScales = @{}
    foreach ($level in $World.layers) {
        foreach ($sprite in $level.spriteInstances) { $factory.Sprites[$sprite.spriteSet] ??= $sprite }
        foreach ($model in $level.models) { if ($model.scaleCells) { $factory.ModelScales[$model.asset] ??= $model.scaleCells } }
    }
    foreach ($name in $fittings.Keys) { $factory.ModelScales[$name] = 1.0 }
    $factory.ModelScales['Helipad marking'] = 1.0
    $factory.Decorations = @('Helipad marking', 'Tevy dropship ramp') + @($fittings.Keys | Where-Object { !$fittings[$_].solid })
    # Add a new combat template without changing any of the soldier spawns.
    if (!$factory.Sprites['soldier']) { throw 'Argine 07 requires the soldier template.' }
    $argine = Copy-DemoValue $factory.Sprites['soldier']
    $argine.spriteSet = 'argine07'
    $argine.patrolCircuit = $false
    $argine.passThroughWalls = $false
    $argine.rangedAttack = $true
    $argine.attackBurstShots = 1
    $argine.attackCooldownSeconds = 1.6
    $argine.attackBurstPauseSeconds = 1.6
    $argine.health = $argine.maxHealth = 90
    $factory.Sprites['argine07'] = $argine
    $flashlight = Copy-DemoValue $factory.Sprites['item_medikit']
    $flashlight.spriteSet = 'item_flashlight'
    $flashlight.pickupHealth = 0
    $flashlight.explosive = $flashlight.savePoint = $false
    $flashlight.scaleCells = $office.furniture['Flashlight'].scaleCells
    $factory.Sprites['item_flashlight'] = $flashlight

    $rifle = Copy-DemoValue $factory.Sprites['item_weapon_submachine_gun']
    $rifle.spriteSet = 'item_weapon_sniper_rifle'
    $rifle.pickupWeapon = 'weapons/sniper_rifle/sniper_rifle.weapon.json'
    $rifle.scaleCells = 0.5
    $factory.Sprites['item_weapon_sniper_rifle'] = $rifle

    Add-StoryWeapons $World

    # Every building starts from the facility as it was before the story.
    $headquarters = Copy-DemoValue $World

    $penitentiary = Copy-DemoValue $World

    foreach ($plan in @($office, $prison) + $escapes) {
        foreach ($id in $plan.themes.Keys) { $story.themes[$id] = $plan.themes[$id] }
    }
    foreach ($person in $escapes.people | Where-Object { $_ }) {
        $factory.Sprites[$person.spriteSet] = @{ spriteSet = $person.spriteSet; visible = $true; chasePlayer = $false } + $person.body
    }

    # The aliens are in the buildings between these two, so their images make room for others.
    $human = $TextureKeys.Keys | Where-Object { $_ -notmatch '^(brute|gunner)(-|$)' }
    # Nobody arrives at the headquarters by train, so the tunnel does not move.
    $still = $human | Where-Object { $_ -notmatch '^maglev-(tunnel-|ahead-\d)[1-7]$' }
    $aliens = $TextureKeys['brute'], $TextureKeys['gunner']
    foreach ($building in @{ world = $headquarters; images = $still }, @{ world = $penitentiary; images = $human }) {
        foreach ($name in 'sheet_brute', 'missile_brute') { $building.world.spriteModels.Remove($name) }
        foreach ($name in @($building.world.modelAssets.Keys)) {
            if ($building.world.modelAssets[$name].texture -in $aliens) { $building.world.modelAssets.Remove($name) }
        }
        # Of the facility only the roof remains in these buildings.
        $roof = $building.world.layers | Where-Object id -EQ 'level_roof'
        $shown = @($roof.cells | ForEach-Object { $_ }) + '00'
        foreach ($id in @($building.world.blocks.Keys)) { if ($id -notin $shown) { $building.world.blocks.Remove($id) } }
        Remove-UnusedStoryTextures $building.world @(
            $building.images | ForEach-Object { $TextureKeys[$_] }; $story.themes.Values.Values
            $factory.CorridorDoor; $factory.LiftDoor; '9e'; 'ea'
            ($World.layers | Where-Object id -EQ 'level_roof').solarSkyMask
        )
    }
    $campus = Copy-DemoValue $penitentiary

    Add-StoryOutfit $headquarters $factory $office $Fixtures $PropsDirectory
    foreach ($frame in 0..7) {
        $headquarters.textures[$TextureKeys["office-door-$frame"]].surfaceMaterial = @{
            normalTexture = $TextureKeys['office-door-normal']; armTexture = $TextureKeys['office-door-arm']; repeat = 1
        }
    }
    Add-StoryFlashlight $headquarters

    Add-StoryOutfit $penitentiary $factory $prison $Fixtures $PropsDirectory
    Add-StoryPerson $penitentiary $TextureKeys $prison.captive $Fixtures

    $worlds = [ordered]@{
        'office.world.json' = New-StoryBuilding $headquarters $story $factory $office
        'annex.world.json' = New-StoryBuilding (Copy-DemoValue $World) $story $factory $story.annex
        'research.world.json' = New-StoryBuilding (Copy-DemoValue $World) $story $factory $story.research
        'archives.world.json' = New-StoryBuilding (Copy-DemoValue $World) $story $factory $story.archives
        'prison.world.json' = New-StoryBuilding $penitentiary $story $factory $prison
    }
    # The places on the way to the headquarters have many images of their own, so each world keeps only what it shows.
    $campus.blocks = @{ '00' = $campus.blocks['00'] }
    foreach ($plan in $escapes) {
        $place = Copy-DemoValue $campus
        $factory.Keys = $TextureKeys.Clone()
        $place.layers = @(@{
            models = @(@('Ceiling strip light', 'Street lamp') + @($plan.furniture.Values.like) + @($plan.stages.models | ForEach-Object { $_[0] }) |
                Where-Object { $_ } | Sort-Object -Unique | ForEach-Object { @{ asset = $_ } })
            spriteInstances = @($plan.stages.actors | ForEach-Object { $_[0] } | Sort-Object -Unique | ForEach-Object { $factory.Sprites[$_] }) +
                @{ spriteSet = 'guide_robot' }
        })
        Remove-UnusedStoryAssets $place @(
            @($plan.themes.Values.Values; $plan.surfaces.Values.Values; 'facility-window') | Where-Object { $_ -is [string] } |
                ForEach-Object { $TextureKeys[$_] ?? $_ }
            $factory.CorridorDoor; $factory.LiftDoor; $factory.Lamp; $factory.SkyMask; '9e'; 'ea'
        )
        Add-StoryOutfit $place $factory $plan $Fixtures $PropsDirectory
        if ($plan.furniture.Contains('Flashlight')) { Add-StoryFlashlight $place }
        foreach ($person in $plan.people) { Add-StoryPerson $place $factory.Keys $person $Fixtures }
        $worlds[$plan.file] = New-StoryEscape $place $factory $plan
    }
    return $worlds
}

function Add-StoryFlashlight($World) {
    $World.spriteModels.item_flashlight = @{ asset = 'Flashlight'; scale = 1.0 }
    $World.spriteSets += 'sprites/items/item_flashlight/item_flashlight.sprite.json'
}

# The aliens with a launcher shoot plasma, and now and then a missile that follows the player.
# Their gun is the strongest weapon that the player can take. The sniper rifle reaches the farthest.
function Add-StoryWeapons($World) {
    $file = 'weapons/plasma_gun/plasma_gun.weapon.json'
    $World.playerWeapons = @($World.playerWeapons) + @{ file = $file; visible = $true; unlocked = $false; screenHeightFraction = 0.4 }
    foreach ($alien in $World.layers.spriteInstances | Where-Object spriteSet -EQ 'missile_brute') {
        $alien.pickupWeapon = $file
        $alien.projectileSpeedCells = 5.5
        $alien.attackDamage = 16
        $alien.attackBurstShots = 2
        $alien.attackCooldownSeconds = 0.9
        $alien.attackBurstPauseSeconds = 2.2
        $alien.missileDamage = 30
        $alien.missileSpeedCells = 6.0
        $alien.missileBlastCells = 1.6
        $alien.missileIntervalSeconds = 6.0
    }
    $World.playerWeapons += @{ file = 'weapons/sniper_rifle/sniper_rifle.weapon.json'; visible = $true; unlocked = $false; screenHeightFraction = 0.42 }
    $World.spriteSets += 'sprites/items/item_weapon_sniper_rifle/item_weapon_sniper_rifle.sprite.json'
}

# Prepares a world for the levels of a plan. Only the blocks that stay keep their IDs.
function Initialize-StoryWorld($World, $Factory, $Plan, $KeptBlocks) {
    $blocks = @{}
    foreach ($id in @($KeptBlocks) + '00') {
        if ($World.blocks.ContainsKey($id)) { $blocks[$id] = $World.blocks[$id] }
    }
    $World.blocks = $blocks
    $Factory.World = $World
    $Factory.Ids = @{}
    $Factory.Spares = [Collections.Generic.Queue[string]]::new([string[]]@(1..254 | ForEach-Object { '{0:x2}' -f $_ } |
        Where-Object { !$blocks.ContainsKey($_) }))

    Set-StoryFurniture $Factory $Plan
    $World.name = $Plan.name
    # Each building has its own music. Only the levels with a piece of their own do not play it.
    foreach ($floor in $World.layers) {
        if ($floor.backgroundMusic.file -eq $World.backgroundMusic.file) { $floor.Remove('backgroundMusic') }
    }
    $World.backgroundMusic = $Plan.backgroundMusic
    if (!$Plan.roof.landing) {
        foreach ($field in 'landingIntroModel', 'landingIntroRamp', 'landingIntroFittings', 'landingIntroApproach') { $World.Remove($field) }
    }
    $World.layers = @()
    $World.layerTransitions = @()
    $World.spriteInstances = @()
    $World.gameGoal = $Plan.goal
    $World.mission = $Plan.mission
}

# Levels one after the other, without a way back. A corridor leads from each one to the next.
# When every level has the place of a lift, they are the floors of one building.
function New-StoryEscape($World, $Factory, $Plan) {
    Initialize-StoryWorld $World $Factory $Plan @()
    foreach ($field in $Plan.intro.Keys) { $World[$field] = $Plan.intro[$field] }
    $size = $Plan.stages[0].rows.Count
    $World.grid.columns = $World.grid.rows = $size
    foreach ($weapon in $World.playerWeapons) {
        if ($null -ne $Plan.initialAmmo[$weapon.file]) { $weapon.initialAmmo = $Plan.initialAmmo[$weapon.file] }
    }
    $stops = [ordered]@{}
    foreach ($stage in $Plan.stages) {
        $level = ConvertTo-StoryLevel $Factory $stage
        Add-StoryActors $Factory $level $stage.actors
        Add-StoryGuide $level
        if ($stage.lift) {
            $stops[$level.id] = Get-StoryStop @{ playerStart = $stage.lift; cells = $level.cells } $stage.requiredKey
        } elseif ($World.layers) {
            $World.layerTransitions += @{ fromLayer = $World.layers[-1].id; toLayer = $level.id; passage = $passage }
        }
        $passage = $stage.passage
        $World.layers += $level
    }
    Connect-StoryLifts $World $stops @($stops.Keys)
    $first = $World.layers[0]
    $World.startLayer = $World.activeLayer = $first.id
    $World.playerStart = $first.playerStart
    $World.cells = $first.cells
    Remove-UnusedStoryAssets $World
    return $World
}

# A stop of the train. It keeps the floors and the rooftop of the facility that its plan names.
function New-StoryBuilding($World, $Story, $Factory, $Plan) {
    $roof = $World.layers | Where-Object id -EQ 'level_roof'
    $roofStop = $World.layerTransitions | Where-Object fromLayer -EQ 'level_roof' | Select-Object -First 1
    $roofArrival = ($World.layerTransitions | Where-Object toLayer -EQ 'level_roof' | Select-Object -First 1).targetPlayerStart

    $floors = [ordered]@{}
    foreach ($floor in $Plan.keep) { $floors[$floor.id] = $World.layers | Where-Object id -EQ $floor.id }
    $facilityLinks = $World.layerTransitions
    Initialize-StoryWorld $World $Factory $Plan @(
        @($floors.Values; if ($Plan.roof) { $roof }) | ForEach-Object { $_.cells } | ForEach-Object { $_ }
    )
    $Factory.Stop = [string]$Plan.stop
    $landing = [bool]$Plan.roof.landing

    if (!$landing) {
        $transit = ConvertTo-StoryLevel $Factory $Story.transit -Moving
        Add-StoryGuide $transit
        $World.layers += $transit
    }
    $station = ConvertTo-StoryLevel $Factory $Story.station
    Add-StoryActors $Factory $station $Plan.stationActors
    Add-StoryNodes $Factory $station $Plan.stationNodes
    Add-StoryPortals $Factory $station @($Plan.stationPortals | Where-Object { $_ })
    Add-StoryGuide $station
    if ($Plan.captive) { Add-StoryCompanion $station $Plan.captive }
    $stops = [ordered]@{ $station.id = Get-StoryStop $station }
    $World.layers += $station
    foreach ($floor in @($Plan.keep) + @($Plan.floors) | Where-Object { $_ }) {
        $level = $floors[$floor.id] ?? (ConvertTo-StoryLevel $Factory $floor)
        Add-StoryActors $Factory $level $floor.actors
        Add-StoryNodes $Factory $level $floor.nodes
        Add-StoryPortals $Factory $level @($floor.portals | Where-Object { $_ })
        if ($Plan.captive) { Add-StoryCompanion $level $Plan.captive $floor.captive }
        if (!$floors.Contains($floor.id)) { Add-StoryGuide $level }
        if ($floor.nodeLight) {
            # The origin lights up its hall.
            $level.models += @{
                asset = 'Ceiling strip light'; xCell = $floor.nodes[0][0]; yCell = $floor.nodes[0][1]; yawDegrees = 0
                scaleCells = 0.05; elevationCells = 0.95; collision = $false
                light = @{ color = '#7CFF5A'; rangeCells = 4.2; intensity = 2.2; heightFraction = 0.0 }
            }
        }
        $stops[$level.id] = if ($floors.Contains($floor.id)) {
            @{
                trigger = ($facilityLinks | Where-Object fromLayer -EQ $floor.id | Select-Object -First 1).trigger
                arrival = ($facilityLinks | Where-Object toLayer -EQ $floor.id | Select-Object -First 1).targetPlayerStart
                requiredKey = $floor.requiredKey
            }
        } else { Get-StoryStop $level $floor.requiredKey }
        $World.layers += $level
    }

    if ($Plan.roof) {
        $roof.name = $Plan.roof.name
        if (!$landing) {
            # The dropship waits here with its pilot.
            $roof.spriteInstances = @($roof.spriteInstances | Where-Object spriteSet -EQ 'cyborg_pilot')
            $roof.playerStart = $roofArrival
        }
        Add-StoryActors $Factory $roof $Plan.roof.actors
        if (!$landing) {
            Add-StoryGuide $roof
            if ($Plan.captive) { Add-StoryCompanion $roof $Plan.captive }
        }
        $stops[$roof.id] = @{ trigger = $roofStop.trigger; arrival = $roofArrival }
        $World.layers += $roof
    }
    Connect-StoryLifts $World $stops @($stops.Keys)
    if (!$landing) {
        $World.layerTransitions += @{ fromLayer = $transit.id; toLayer = $station.id; automaticSeconds = $Story.rideSeconds }
    }

    $World.startLayer = $landing ? $roof.id : $transit.id
    # The root repeats a level without music of its own, because its music plays on all such levels.
    $World.activeLayer = $station.id
    $World.playerStart = $station.playerStart
    $World.cells = $station.cells
    Remove-UnusedStoryAssets $World
    return $World
}

function Remove-UnusedStoryAssets($World, $Extra) {
    $models = [Collections.Generic.HashSet[string]]::new()
    foreach ($level in $World.layers) {
        foreach ($model in $level.models) { [void]$models.Add($model.asset) }
    }
    $sprites = $World.layers | ForEach-Object { $_.spriteInstances } | ForEach-Object {
        $_.spriteSet; $_.explosionSpriteSet; $_.destroyedSpriteSet
        $_.damageResponse.effectSpriteSet; $_.damageResponse.destroyedSpriteSet
    } | Where-Object { $_ } | Sort-Object -Unique
    $sprites = @($sprites) + @($sprites | ForEach-Object { $World.spriteModels[$_].debris } | Where-Object { $_ })
    foreach ($name in @($World.spriteModels.Keys)) {
        if ($name -notin $sprites) { $World.spriteModels.Remove($name); continue }
        $model = $World.spriteModels[$name]
        if ($model.asset) { [void]$models.Add($model.asset) }
        foreach ($fragment in $model.fragments) { [void]$models.Add($fragment.asset) }
        foreach ($frames in $model.animations.Values) {
            foreach ($pose in $frames) { [void]$models.Add($pose) }
        }
    }
    foreach ($name in @($World.modelAssets.Keys)) {
        if (!$models.Contains($name)) { $World.modelAssets.Remove($name) }
    }

    Remove-UnusedStoryTextures $World $Extra
}

# Keeps the textures of the blocks, the models and the levels, and any ID found in the extra values.
function Remove-UnusedStoryTextures($World, $Extra) {
    $used = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $note = {
        param($value)
        if ($value -is [string]) { if ($value.Length -eq 2) { [void]$used.Add($value) } }
        elseif ($value -is [System.Collections.IDictionary]) { foreach ($item in $value.Values) { & $note $item } }
        elseif ($value -is [System.Collections.IEnumerable]) { foreach ($item in $value) { & $note $item } }
    }
    & $note $Extra
    foreach ($block in $World.blocks.Values) { & $note $block }
    foreach ($mesh in $World.modelAssets.Values) { & $note $mesh.texture; & $note $mesh.material }
    foreach ($level in $World.layers) { & $note $level.solarSkyMask; & $note $level.columns }
    foreach ($id in @($used)) {
        if ($World.textures[$id].surfaceMaterial) { & $note $World.textures[$id].surfaceMaterial }
    }
    [void]$used.Add('ff')
    [void]$used.Add('00')
    foreach ($id in @($World.textures.Keys)) {
        if (!$used.Contains($id)) { $World.textures.Remove($id) }
    }
}
