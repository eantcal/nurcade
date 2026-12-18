function Get-FreeDemoBlocks($World) {
    $used = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($matrix in @(@{ cells = $World.cells }) + $World.layers) {
        foreach ($row in $matrix.cells) {
            foreach ($id in $row) { [void]$used.Add($id) }
        }
    }
    foreach ($transition in $World.layerTransitions) {
        $id = $transition.triggerBlockId ?? $transition.trigger.blockId
        if ($id) { [void]$used.Add($id) }
    }
    [void]$used.Add('00')
    $ids = @(1..254 | ForEach-Object { '{0:x2}' -f $_ } | Where-Object { !$used.Contains($_) })
    $spares = [Collections.Generic.Queue[string]]::new()
    foreach ($id in $ids | Where-Object { !$World.blocks.ContainsKey($_) }) { $spares.Enqueue($id) }
    # Keep the existing palette entries until the new walls need more slots.
    foreach ($id in $ids | Where-Object { $World.blocks.ContainsKey($_) }) { $spares.Enqueue($id) }
    return ,$spares
}

function Add-DemoFloorPlan {
    param(
        [Parameter(Mandatory)] $TextureKeys,
        [Parameter(Mandatory)] $World,
        [Parameter(Mandatory)] [string] $PlanPath
    )

    $plan = Get-Content -LiteralPath $PlanPath -Raw | ConvertFrom-Json -AsHashtable
    $spares = Get-FreeDemoBlocks $World
    $variants = @{}

    foreach ($layerId in $plan.Keys) {
        $layer = $World.layers | Where-Object id -CEQ $layerId | Select-Object -First 1
        if (!$layer) { throw "Floor plan references an unknown level '$layerId'." }
        $changes = $plan[$layerId]
        $removedDoors = @{}
        foreach ($pair in $changes.singleDoors) {
            $keepRow, $keepColumn = $pair.keep
            $removeRow, $removeColumn = $pair.remove
            $keep = $World.blocks[$layer.cells[$keepRow][$keepColumn]].door
            $remove = $World.blocks[$layer.cells[$removeRow][$removeColumn]].door
            if (!$keep.enabled -or !$remove.enabled -or
                ($keep | ConvertTo-Json -Depth 10 -Compress) -cne ($remove | ConvertTo-Json -Depth 10 -Compress) -or
                ($keepRow -ne $removeRow -and $keepColumn -ne $removeColumn)) {
                throw "Expected two matching doors in a straight passage on '$layerId'."
            }
            $removedDoors["$removeRow,$removeColumn"] = $true
        }

        foreach ($strip in @($changes.open) + @($changes.walls)) {
            if (!$strip) { continue }
            $firstRow, $firstColumn = $strip.from
            $lastRow, $lastColumn = $strip.to
            $sampleRow, $sampleColumn = $strip.floorFrom
            $surfaceId = $layer.cells[$sampleRow][$sampleColumn]
            $surface = $World.blocks[$surfaceId]
            if ($firstRow -ne $lastRow -and $firstColumn -ne $lastColumn) {
                throw "Expected a straight floor-plan strip on '$layerId'."
            }
            if (!$surface.floor -or $surface.walls.Count -gt 0 -or $surface.door -or $surface.ramp) {
                throw "Expected a flat room surface at ($sampleRow,$sampleColumn) on '$layerId'."
            }
            $opening = $strip -in $changes.open
            $axis = $strip.axis ?? $(if ($firstRow -eq $lastRow) { 'x' } else { 'z' })
            $wallTexture = $strip.wallTexture
            $outsideTexture = $strip.outsideTexture
            foreach ($texture in @($wallTexture, $outsideTexture)) {
                if ($texture -and !$World.textures.ContainsKey($texture)) {
                    throw "Floor plan references an unknown wall texture '$texture' on '$layerId'."
                }
            }
            $wallHeight = $layer.grid.defaultWallHeight ?? $World.grid.defaultWallHeight

            foreach ($row in $firstRow..$lastRow) {
                foreach ($column in $firstColumn..$lastColumn) {
                    $sourceId = $layer.cells[$row][$column]
                    $source = $World.blocks[$sourceId]
                    if ($opening) {
                        if ($source.door) {
                            if (!$removedDoors.ContainsKey("$row,$column")) {
                                throw "Floor plan would remove an unpaired door at ($row,$column) on '$layerId'."
                            }
                            $removedDoors.Remove("$row,$column")
                        }
                        if ($source.walls.Count -gt 0) { $layer.cells[$row][$column] = $surfaceId }
                        continue
                    }

                    if (!$source.walls.Count -or $source.name -like 'Coastal window*' -or
                        (!$source.door -and @($source.walls | Where-Object kind -NE 'solid').Count -gt 0)) {
                        throw "Expected a wall or a doorway at ($row,$column) on '$layerId'."
                    }

                    $outside = $row -in 0, ($layer.cells.Count - 1) -or
                        $column -in 0, ($layer.cells[$row].Count - 1)
                    $facadeFace = if ($outsideTexture) {
                        if ($axis -eq 'x' -and $row -eq 0) { 'north' }
                        elseif ($axis -eq 'x' -and $row -eq $layer.cells.Count - 1) { 'south' }
                        elseif ($axis -eq 'z' -and $column -eq 0) { 'west' }
                        elseif ($axis -eq 'z' -and $column -eq $layer.cells[$row].Count - 1) { 'east' }
                        else { throw "Expected a facade at ($row,$column) on '$layerId'." }
                    }
                    $setback = if ($outside) { 0.37 } else { 0.39 }
                    $variantKey = "$sourceId/$surfaceId/$axis/$outside/$wallTexture/$facadeFace/$outsideTexture"
                    if (!$variants.ContainsKey($variantKey)) {
                        if (!$spares.Count) { throw 'The demo block palette is full.' }
                        $block = $source | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
                        $block.name = "Slim $($source.name)"
                        $block.floor = $surface.floor
                        $block.ceiling = $surface.ceiling
                        $footprint = if ($axis -eq 'x') {
                            @{ minX = 0; minZ = $setback; maxX = 1; maxZ = 1 - $setback }
                        } else {
                            @{ minX = $setback; minZ = 0; maxX = 1 - $setback; maxZ = 1 }
                        }
                        foreach ($wall in $block.walls) {
                            $wall.footprint = $footprint
                            if ($wallTexture -and $wall.kind -eq 'solid' -and $wall.bottom -lt $wallHeight) {
                                $wall.texture = $wallTexture
                                $wall.Remove('faceTextures')
                            }
                            if ($facadeFace -and $wall.kind -eq 'solid') {
                                if (!$wall.faceTextures) { $wall.faceTextures = @{} }
                                $wall.faceTextures[$facadeFace] = $outsideTexture
                            }
                        }
                        $id = $spares.Dequeue()
                        $World.blocks[$id] = $block
                        $variants[$variantKey] = $id
                    }
                    $layer.cells[$row][$column] = $variants[$variantKey]
                }
            }
        }
        # A thin wall ends at its cell edge. Carry it across the setback of the facade it meets.
        foreach ($join in $changes.joins) {
            $fromRow, $fromColumn = $join.from
            $intoRow, $intoColumn = $join.into
            $wall = $World.blocks[$layer.cells[$fromRow][$fromColumn]].walls[0]
            $block = $World.blocks[$layer.cells[$intoRow][$intoColumn]] | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
            $facade = $block.walls[0].footprint
            if (!$wall.footprint -or !$facade -or $fromColumn -ne $intoColumn -or [Math]::Abs($fromRow - $intoRow) -ne 1 -or
                $wall.footprint.minZ -ne 0 -or $wall.footprint.maxZ -ne 1 -or $facade.minX -ne 0 -or $facade.maxX -ne 1) {
                throw "Expected a thin wall meeting a facade at ($intoRow,$intoColumn) on '$layerId'."
            }
            if (!$spares.Count) { throw 'The demo block palette is full.' }
            $south = $fromRow -lt $intoRow
            $block.walls += @{
                kind = 'solid'
                texture = $join.texture
                faceTextures = @{ west = $join.texture; east = $join.texture }
                facesEnabled = @{ north = $false; south = $false; west = $true; east = $true }
                bottom = $wall.bottom
                top = $wall.top
                collision = $true
                footprint = @{
                    minX = $wall.footprint.minX
                    maxX = $wall.footprint.maxX
                    minZ = if ($south) { 0 } else { $facade.maxZ }
                    maxZ = if ($south) { $facade.minZ } else { 1 }
                }
            }
            $id = $spares.Dequeue()
            $World.blocks[$id] = $block
            $layer.cells[$intoRow][$intoColumn] = $id
        }
        if ($removedDoors.Count) { throw "Some paired doors on '$layerId' were not removed." }
    }

    # The strips above have retired some original blocks. Recompute live IDs before reuse.
    $active = $World.layers | Where-Object id -CEQ $World.activeLayer | Select-Object -First 1
    if ($active) { $World.cells = $active.cells }
    Add-ArmoryRoute $World $TextureKeys (Get-FreeDemoBlocks $World)
}

# Armory route. Reuse the floor-plan allocator so no live block on another floor changes.
function Add-ArmoryRoute {
    param($World, $TextureKeys, $Spares)

    $level = $World.layers | Where-Object id -CEQ 'level_1'
    $panel = $TextureKeys['concrete_wall_001_diff_1k']
    $lockers = $TextureKeys['armory-lockers']
    $brick = $TextureKeys['factory_brick_diff_1k']
    $rusted = $TextureKeys['rusty_metal_grid_diff_1k']
    $frame = $TextureKeys['rusty_metal_04_diff_1k']
    $blue = $TextureKeys['armory-blue']
    $ochre = $TextureKeys['armory-ochre']
    $medical = $TextureKeys['armory-medical']
    $floor = $TextureKeys['worn_tile_floor_diff_1k']
    $ceiling = $TextureKeys['corrugated_iron_02_diff_1k']
    $variants = @{}

    function Set-ArmoryCell($Row, $Column, $Variant, $Block) {
        if (!$variants.ContainsKey($Variant)) {
            if (!$Spares.Count) { throw 'No block IDs left for Armory.' }
            $id = $Spares.Dequeue()
            $World.blocks[$id] = $Block
            $variants[$Variant] = $id
        }
        $level.cells[$Row][$Column] = $variants[$Variant]
    }

    # Center square and non-overlapping arms. Crop UVs in cell space on every face.
    function New-Partition($Arms, $Material) {
        $segments = [ordered]@{
            center = @(0.45,0.45,0.55,0.55)
            north  = @(0.45,0,0.55,0.45)
            east   = @(0.55,0.45,1,0.55)
            south  = @(0.45,0.55,0.55,1)
            west   = @(0,0.45,0.45,0.55)
        }
        $opposite = @{ north='south'; south='north'; east='west'; west='east' }
        foreach ($part in $segments.Keys) {
            if ($part -ne 'center' -and !$Arms.Contains($part[0])) { continue }
            $x0,$z0,$x1,$z1 = $segments[$part]
            $faces = @{}
            foreach ($face in $opposite.Keys) {
                $faces[$face] = if ($part -eq 'center') { !$Arms.Contains($face[0]) }
                    else { $face -ne $opposite[$part] }
            }
            @{
                kind='solid'; texture=$Material; collision=$true; bottom=0; top=512
                footprint=@{ minX=$x0; minZ=$z0; maxX=$x1; maxZ=$z1 }
                faceTextures=@{ north=$Material; south=$Material; east=$Material; west=$Material }
                facesEnabled=$faces
            }
        }
    }

    # Grid coordinates are row,column. The short west arm of the T marks the turn to triage.
    $partitions = @{
        '2,11'='esw'; '2,12'='ew'; '2,13'='ew'; '2,14'='ew'
        '3,9'='sw'; '4,9'='ns'; '5,9'='ns'; '6,9'='ne'
        '6,10'='ew'; '6,11'='ew'; '6,12'='ew'; '6,13'='nw'
        '5,13'='ns'; '4,13'='s'; '3,11'='ns'; '4,11'='n'
    }
    foreach ($row in 0..15) {
        foreach ($column in 0..15) {
            $id = $level.cells[$row][$column]
            $source = $World.blocks[$id]
            $arms = $partitions["$row,$column"]
            if ($arms) {
                if ($source.door -or $source.walls.Count -ne 1 -or $source.walls[0].kind -ne 'solid') {
                    throw "Expected an Armory partition at $row,$column."
                }
                $shape = if ($arms.Length -eq 3) { 'T' } elseif ($arms -in 'ns','ew') { 'I' }
                    elseif ($arms.Length -eq 2) { 'L' } else { 'end' }
                # Worn blue panels mark the service spine, rusted plates its side passage.
                $paint = if ($row -eq 6 -or ($column -eq 13 -and $row -gt 3)) { $blue }
                    elseif ($column -in 9,11 -and $row -in 3..5) { $rusted }
                    elseif ($row -eq 2 -and $column -eq 11) { $ochre }
                    else { $panel }
                Set-ArmoryCell $row $column "$arms-$paint" @{
                    name="Armory $shape $arms $paint"; walls=@(New-Partition $arms $paint)
                    floor=@{height=0;texture=$floor;footstepMaterial='tile'}; ceiling=@{height=512;texture=$ceiling}
                }
                continue
            }
            $north = $row -le 7 -and $column -ge 8
            $hall = $row -ge 9 -and $column -le 6
            $threshold = $row -eq 8 -and $column -in 0..6
            $divider = $column -eq 7 -and $row -in 9..14
            $court = $column -eq 7 -and $row -in 3,5,6,7
            if (!$court -and !$north -and !$hall -and !$threshold -and !$divider -and !($row -eq 8 -and $column -ge 7)) { continue }
            if ($source.name -like '*cabin*' -or $source.door.enabled -and !$threshold -and !$divider) { continue }
            $block = $source | ConvertTo-Json -Depth 40 | ConvertFrom-Json -AsHashtable
            if ($block.floor) {
                $block.floor.texture = $floor
                $block.floor.footstepMaterial = 'tile'
            }
            if ($block.ceiling) { $block.ceiling.texture = $ceiling }
            # The shell is old brick. Later partitions are concrete, steel or painted.
            $finish = $brick
            if (($threshold -and $column -in 1,2,5,6) -or ($row -eq 8 -and $column -in 9,10,13,14)) {
                $finish = $lockers
            }
            # A single medical marker identifies the key bay from down the corridor.
            if ($row -eq 1 -and $column -eq 15) { $finish = $medical }
            elseif ($row -eq 8 -and $column -in 4,8,12) { $finish = $ochre }
            elseif (($hall -and $column -eq 0) -or ($north -and $column -eq 15 -and $row -in 3..6)) { $finish = $blue }
            foreach ($wall in $block.walls) {
                if ($wall.kind -ne 'solid' -or $wall.bottom -ge 512) { continue }
                if ($source.name -like 'Coastal window*') {
                    $inside = if ($north) { 'south' } else { 'east' }
                    $wall.faceTextures[$inside] = $finish
                    $wall.texture = $frame
                    foreach ($face in @($wall.faceTextures.Keys)) {
                        if ($wall.faceTextures[$face] -eq $TextureKeys['facility-window-trim']) { $wall.faceTextures[$face] = $frame }
                    }
                    continue
                }
                if ($divider) {
                    # Retain the monitors and the east-facing equipment in the adjacent room.
                    if ($row -in 9,13) {
                        $wall.faceTextures ??= @{}
                        $wall.faceTextures.west = $lockers
                    }
                    continue
                }
                $wall.texture = $finish
                $wall.faceTextures = @{north=$finish; south=$finish; west=$finish; east=$finish}
                if ($court) {
                    $wall.faceTextures.west = '9e'
                } elseif ($threshold) {
                    $wall.faceTextures.north = '9e'
                    # Default UVs map the entire locker onto just the lower storey.
                    $wall.faceTextures.Remove('south')
                } elseif ($row -eq 8) {
                    $wall.faceTextures.north = $finish
                    $wall.faceTextures.south = '9e'
                }
                if ($column -eq 15) { $wall.faceTextures.east = '9e' }
                if ($column -eq 0) { $wall.faceTextures.west = '9e' }
                if ($row -eq 0) { $wall.faceTextures.north = '9e' }
                if ($row -eq 15) { $wall.faceTextures.south = '9e' }
            }
            $variant = if (!$block.walls.Count) { 'tile floor' } else { "$id-$finish" }
            if ($court) { $variant += '-court' }
            if ($column -eq 15) { $variant += '-east' }
            if ($row -eq 15) { $variant += '-south' }
            if ($column -eq 0) { $variant += '-west' }
            $block.name = "Armory $variant"
            Set-ArmoryCell $row $column $variant $block
        }
    }

    foreach ($post in $level.columns) {
        if ($post.yCell -gt 9) { $post.texture = '9e' }
    }
    # Keep fixtures above head height, away from the guide and the pickup radius.
    foreach ($spot in @(@(3.5,10.5), @(10.4,1.55), @(14.4,1.55))) {
        $level.models += @{
            asset='Ceiling strip light'; xCell=$spot[0]; yCell=$spot[1]
            yawDegrees=0; scaleCells=0.05; elevationCells=0.95; collision=$false
            light=@{ color='#FFDDA6'; rangeCells=2.4; intensity=0.95; heightFraction=0.0 }
        }
    }
}
