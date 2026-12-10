#Requires -Version 7.0
param(
    [Parameter(Mandatory)]
    [string] $OutputDirectory,

    [string] $DemoWorld = (Join-Path $PSScriptRoot '..\res\worlds\demo_embedded\demo.world.json')
)

$ErrorActionPreference = 'Stop'
$source = Get-Item -LiteralPath $DemoWorld
$world = Get-Content -LiteralPath $source.FullName -Raw | ConvertFrom-Json -AsHashtable
$route = $world.layerTransitions | Where-Object {
    $_.fromLayer -eq 'level_1' -and $_.toLayer -eq 'level_0'
} | Select-Object -First 1
$floor = $world.layers | Where-Object { $_.id -eq $route.fromLayer } | Select-Object -First 1
if (!$route -or !$floor -or $floor.cells[$route.trigger.row][$route.trigger.column] -ne $route.trigger.blockId) {
    throw 'The demo elevator from Armory & Infirmary to Laboratory was not found.'
}

$start = @{
    xCell = $route.trigger.column + 0.5
    yCell = $route.trigger.row + 0.5
    facingDegrees = $route.targetPlayerStart.facingDegrees
}
$world.startLayer = $floor.id
$world.activeLayer = $floor.id
$world.playerStart = $start
$floor.playerStart = $start

if (Test-Path -LiteralPath $OutputDirectory) {
    throw 'Choose a new directory for the elevator checkpoint.'
}
$checkpoint = New-Item -ItemType Directory -Path $OutputDirectory
# Keep the asset paths relative to the generated world, as in the shipped demo.
foreach ($directory in Get-ChildItem -LiteralPath $source.DirectoryName -Directory) {
    New-Item -ItemType Junction -Path (Join-Path $checkpoint.FullName $directory.Name) -Target $directory.FullName | Out-Null
}
$worldPath = Join-Path $checkpoint.FullName $source.Name
$world | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $worldPath -Encoding utf8NoBOM
$worldPath
