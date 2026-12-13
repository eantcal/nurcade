#Requires -Version 7.0

function Add-DemoUpperFloors {
    param(
        [Parameter(Mandatory)] [System.Collections.IDictionary] $World,
        [Parameter(Mandatory)] [string] $LayoutPath,
        [Parameter(Mandatory)] [string] $GlassTexture
    )

    $layout = Get-Content -LiteralPath $LayoutPath -Raw | ConvertFrom-Json -AsHashtable
    $blockIds = @(0..254 | ForEach-Object { '{0:x2}' -f $_ } |
        Where-Object { !$World.blocks.ContainsKey($_) } | Select-Object -First $layout.blocks.Count)
    if ($blockIds.Count -ne $layout.blocks.Count) {
        throw 'The demo block palette does not have enough free slots for the upper floors.'
    }
    $symbols = @{} + $layout.existingBlocks
    $nextId = 0
    foreach ($symbol in $layout.blocks.Keys) {
        $id = $blockIds[$nextId]
        ++$nextId
        # The source texture name is a placeholder for the allocated palette entry.
        $block = $layout.blocks[$symbol]
        foreach ($wall in $block.walls) {
            if ($wall.texture -eq 'roof-glass') { $wall.texture = $GlassTexture }
        }
        $World.blocks[$id] = $block
        $symbols[$symbol] = $id
    }

    $existingIds = @($World.layers.id)
    # The stock demo's root actors belong to the original floors. Keep shared pickups at world scope.
    $worldActors = @($World.spriteInstances | Where-Object { $_.chasePlayer -or $_.patrolCircuit -or $_.maxHealth -gt 0 })
    $World.spriteInstances = @($World.spriteInstances | Where-Object { $_ -notin $worldActors })
    foreach ($floor in $World.layers) {
        $floor.spriteInstances = $worldActors + @($floor.spriteInstances ?? @())
    }

    $liftStops = @{}
    $arrivals = @{}
    foreach ($link in $World.layerTransitions) {
        $liftStops[$link.fromLayer] = $link.trigger
        $arrivals[$link.toLayer] = $link.targetPlayerStart
    }
    foreach ($floor in $layout.floors) {
        $elevator = $symbols[$floor.elevatorSymbol]
        $rows = $floor.rows
        $triggerRow = [int][Math]::Floor($floor.playerStart.yCell)
        $triggerColumn = [int][Math]::Floor($floor.playerStart.xCell)
        if ($rows.Count -ne $World.grid.rows -or ($rows | Where-Object Length -ne $World.grid.columns) -or
            $triggerRow -lt 0 -or $triggerRow -ge $rows.Count -or $triggerColumn -lt 0 -or $triggerColumn -ge $World.grid.columns -or
            $rows[$triggerRow][$triggerColumn].ToString() -ne $floor.elevatorSymbol) {
            throw "Unexpected grid or lift position for '$($floor.id)'."
        }
        $floor.cells = @(foreach ($row in $rows) {
            ,@(
                foreach ($cell in $row.ToCharArray()) {
                    $blockId = $symbols[$cell.ToString()]
                    if (!$blockId) { throw "Unknown floor cell '$cell'." }
                    $blockId
                }
            )
        })
        [void]$floor.Remove('rows')
        [void]$floor.Remove('elevatorSymbol')
        $floor.grid = $World.grid
        $liftStops[$floor.id] = @{ blockId = $elevator; row = $triggerRow; column = $triggerColumn }
        $arrivals[$floor.id] = $floor.playerStart
        $World.layers += $floor
    }

    # Keep the existing routes and their locks. Connect every cabin to the new stops.
    foreach ($from in $World.layers.id) {
        foreach ($to in $World.layers.id) {
            if ($from -eq $to -or ($from -in $existingIds -and $to -in $existingIds)) { continue }
            $link = @{
                fromLayer = $from
                toLayer = $to
                trigger = $liftStops[$from]
                waitSeconds = 1.5
                targetPlayerStart = $arrivals[$to]
            }
            if ($to -eq 'level_final') { $link.requiredKey = 'blue' }
            $World.layerTransitions += $link
        }
    }
}
