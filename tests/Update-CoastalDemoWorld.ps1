#Requires -Version 7.0
param(
    [string] $OutputDirectory = (Join-Path $PSScriptRoot '..\out\coastal-demo')
)

$ErrorActionPreference = 'Stop'
$demo = Get-Item -LiteralPath (Join-Path $PSScriptRoot '..\res\worlds\demo_embedded\demo.world.json')
$output = [IO.Directory]::CreateDirectory($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory))
$stage = Join-Path $output.FullName ('.coastal-' + [guid]::NewGuid())
try {
    $world = & (Join-Path $PSScriptRoot 'New-DemoEnvironmentProps.ps1') -OutputDirectory $stage -LandingIntro -SolarPreview
    foreach ($directory in Get-ChildItem -LiteralPath $stage -Directory | Where-Object LinkType) {
        $target = Join-Path $output.FullName $directory.Name
        if (!(Test-Path -LiteralPath $target -PathType Container)) {
            New-Item -ItemType Junction -Path $target -Target (Join-Path $demo.DirectoryName $directory.Name) | Out-Null
        }
    }

    $props = [IO.Directory]::CreateDirectory((Join-Path $output.FullName 'props'))
    foreach ($file in Get-ChildItem -LiteralPath (Join-Path $stage 'props') -File) {
        [IO.File]::Move($file.FullName, (Join-Path $props.FullName $file.Name), $true)
    }
    $classic = Join-Path $stage $demo.Name
    Copy-Item -LiteralPath $demo.FullName -Destination $classic
    [IO.File]::Move($classic, (Join-Path $output.FullName $demo.Name), $true)

    foreach ($building in 'office.world.json', 'annex.world.json') {
        [IO.File]::Move((Join-Path $stage $building), (Join-Path $output.FullName $building), $true)
    }
    $coastal = Join-Path $output.FullName 'coastal.world.json'
    [IO.File]::Move($world, $coastal, $true)
    $coastal
}
finally {
    if (Test-Path -LiteralPath $stage) {
        Get-ChildItem -LiteralPath $stage -Directory | Where-Object LinkType | ForEach-Object {
            [IO.Directory]::Delete($_.FullName)
        }
        $stagedProps = Join-Path $stage 'props'
        if (Test-Path -LiteralPath $stagedProps) {
            Get-ChildItem -LiteralPath $stagedProps -File | Remove-Item
            [IO.Directory]::Delete($stagedProps)
        }
        Get-ChildItem -LiteralPath $stage -File | Remove-Item
        [IO.Directory]::Delete($stage)
    }
}
