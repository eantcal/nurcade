#Requires -Version 7.0
param(
    [Parameter(Mandatory)]
    [string] $OutputDirectory,

    [string] $DemoWorld = (Join-Path $PSScriptRoot '..\res\worlds\demo_embedded\demo.world.json'),

    [switch] $IncludeAvocado,

    [switch] $SolidObjects,

    [switch] $SkipPropsJunction
)

$ErrorActionPreference = 'Stop'
$source = Get-Item -LiteralPath $DemoWorld
$world = Get-Content -LiteralPath $source.FullName -Raw | ConvertFrom-Json -AsHashtable
$level = $world.layers | Where-Object { $_.id -eq $world.startLayer } | Select-Object -First 1
if (!$level -or $level.id -ne 'level_1') {
    throw 'The demo must start in Armory & Infirmary.'
}

# Approach from the gallery through the opening at column 7. The two slopes
# meet on a level landing and return to the original floor toward column 2.
$row = 4
foreach ($column in 2..6) {
    $block = $world.blocks[$level.cells[$row][$column]]
    if (!$block.floor -or $block.floor.height -ne 0 -or $block.ceiling.texture -ne 'ff' -or $block.walls.Count -ne 0) {
        throw "The open courtyard floor at row $row, column $column was not found."
    }
}

$rise = [int]($level.grid.cellWidth / 4)
$rampCells = @(
    @{ Column = 5; Name = 'Courtyard ramp west'; Texture = '97'; Uphill = 'west'; BaseHeight = 0 },
    @{ Column = 4; Name = 'Courtyard ramp landing'; Texture = '96'; Uphill = $null; BaseHeight = $rise },
    @{ Column = 3; Name = 'Courtyard ramp east'; Texture = '97'; Uphill = 'east'; BaseHeight = 0 }
)
$availableIds = @(0..254 | ForEach-Object { '{0:x2}' -f $_ } | Where-Object { !$world.blocks.ContainsKey($_) } | Select-Object -First $rampCells.Count)
if ($availableIds.Count -ne $rampCells.Count) {
    throw 'The demo block palette does not have enough free IDs for the ramp.'
}

for ($i = 0; $i -lt $rampCells.Count; $i++) {
    $cell = $rampCells[$i]
    $template = $world.blocks[$level.cells[$row][$cell.Column]]
    $block = $template | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable
    $block.name = $cell.Name
    $block.floor = @{ texture = $cell.Texture; height = $cell.BaseHeight }
    if ($cell.Uphill) {
        $block.ramp = @{ uphill = $cell.Uphill; rise = $rise }
    }
    $blockId = $availableIds[$i]
    $world.blocks[$blockId] = $block
    $level.cells[$row][$cell.Column] = $blockId
}

# The flat plaza north of the ramp has room to walk around the column.
$columnFloor = $world.blocks[$level.cells[1][4]]
$columnTexture = '81'
if (!$columnFloor.floor -or $columnFloor.ceiling.texture -ne 'ff' -or
    $columnFloor.walls.Count -ne 0 -or !$world.textures.ContainsKey($columnTexture)) {
    throw 'The open-air column location or its stone texture was not found.'
}
$level.columns = @(
    @{ xCell = 4.25; yCell = 1.6; radius = 112; height = 416; texture = $columnTexture }
)

$world.version = 3
$world.name = 'demo - Courtyard ramp and column'
if ($IncludeAvocado) {
    $fixture = Join-Path $PSScriptRoot 'fixtures/avocado'
    $mesh = Get-Content -LiteralPath (Join-Path $fixture 'avocado.mesh.json') -Raw | ConvertFrom-Json -AsHashtable
    $image = Get-Item -LiteralPath (Join-Path $fixture 'avocado.png')
    $textureId = 1..254 | ForEach-Object { '{0:x2}' -f $_ } |
        Where-Object { !$world.textures.ContainsKey($_) } | Select-Object -First 1
    if (!$textureId) {
        throw 'The demo texture palette does not have a free slot for the avocado.'
    }

    $world.textures[$textureId] = @{ name = 'Avocado base color'; file = 'avocado.png' }
    $mesh.texture = $textureId
    $world.modelAssets = @{ Avocado = $mesh }
    $level.models = @(
        @{ asset = 'Avocado'; xCell = 3.6; yCell = 2.15; yawDegrees = 35; scaleCells = 0.76 }
    )
    $world.name = 'demo - Courtyard ramp, column and avocado'
}
if ($SolidObjects) {
    $level.columns[0].collision = $true
    if ($IncludeAvocado) {
        $level.models[0].collision = $true
    }
}
if (Test-Path -LiteralPath $OutputDirectory) {
    throw 'Choose a new directory for the courtyard ramp demo.'
}
$package = New-Item -ItemType Directory -Path $OutputDirectory
foreach ($directory in Get-ChildItem -LiteralPath $source.DirectoryName -Directory) {
    if ($SkipPropsJunction -and $directory.Name -eq 'props') { continue }
    New-Item -ItemType Junction -Path (Join-Path $package.FullName $directory.Name) -Target $directory.FullName | Out-Null
}
if ($IncludeAvocado) {
    Copy-Item -LiteralPath $image.FullName -Destination (Join-Path $package.FullName 'avocado.png')
}
$worldPath = Join-Path $package.FullName 'demo-courtyard-ramp.world.json'
$world | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
