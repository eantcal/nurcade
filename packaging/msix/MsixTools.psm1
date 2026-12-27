# Shared by New-MsixPackage.ps1 and Test-MsixInstallation.ps1.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))

function Get-WindowsSdkTool {
    param([Parameter(Mandatory)][string] $Name)

    $command = Get-Command $Name -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }
    $sdkBin = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\bin'
    $tool = Get-ChildItem -Path "$sdkBin\10.*\x64\$Name" -ErrorAction SilentlyContinue |
        Sort-Object { [version]$_.Directory.Parent.Name } -Descending |
        Select-Object -First 1
    if (-not $tool) {
        throw "$Name was not found. Install the Windows SDK."
    }
    return $tool.FullName
}

function Invoke-Tool {
    param(
        [Parameter(Mandatory)][string] $FilePath,
        [Parameter(Mandatory)][string[]] $Arguments
    )

    # The full output only matters when something goes wrong.
    $output = & $FilePath @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        $output | Select-Object -Last 40 | Out-Host
        throw "$([IO.Path]::GetFileName($FilePath)) failed with exit code $LASTEXITCODE."
    }
}

function Get-PackageIdentity {
    [xml]$manifest = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'AppxManifest.xml.in'))
    return $manifest.Package.Identity
}

# The version of the project, with the fourth number that the Store keeps for itself.
function Get-ProjectVersion {
    $cmake = [IO.File]::ReadAllText((Join-Path $repoRoot 'CMakeLists.txt'))
    $match = [regex]::Match($cmake, '(?s)project\(.*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)')
    if (-not $match.Success) {
        throw 'Could not read the version from CMakeLists.txt.'
    }
    return $match.Groups[1].Value + '.0'
}

Export-ModuleMember -Function * -Variable repoRoot
