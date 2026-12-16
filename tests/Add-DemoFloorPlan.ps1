function Add-DemoFloorPlan {
    param(
        [Parameter(Mandatory)] $World,
        [Parameter(Mandatory)] [string] $PlanPath
    )

    $plan = Get-Content -LiteralPath $PlanPath -Raw | ConvertFrom-Json -AsHashtable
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

    $active = $World.layers | Where-Object id -CEQ $World.activeLayer | Select-Object -First 1
    if ($active) { $World.cells = $active.cells }
}
