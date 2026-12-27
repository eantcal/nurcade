# Installs the package on this PC, checks it and removes it.
#
# Without -Signed the package is unpacked and registered as a development copy. This needs
# Developer Mode, but no certificate and no administrator. With -Signed the package is
# installed like a real one, from a PowerShell window opened as administrator.
[CmdletBinding()]
param(
    # An unsigned package from New-MsixPackage.ps1. With -Signed, leave it out and pass StageDir.
    [string] $Package = '',

    [string] $StageDir = '',

    [switch] $Signed,

    # Opens the player and the editor for a few seconds.
    [switch] $Launch,

    # Runs the Windows App Certification Kit. Needs -Signed.
    [switch] $RunWack,

    # Leaves the package installed. The next run needs -Reinstall.
    [switch] $Keep,

    # Removes the nuRCADE package that is already installed, with its saved game.
    [switch] $Reinstall
)

Import-Module (Join-Path $PSScriptRoot 'MsixTools.psm1') -Force
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-True {
    param([bool] $Condition, [string] $What)
    if (-not $Condition) {
        throw "Failed: $What"
    }
    Write-Host "ok   $What"
}

function Test-Launch {
    param([string] $AppId, [string] $ProcessName, [object] $Installed)

    # Never touches a copy that the user has open.
    $before = @(Get-Process -Name $ProcessName -ErrorAction SilentlyContinue | ForEach-Object Id)
    Start-Process "shell:AppsFolder\$($Installed.PackageFamilyName)!$AppId"
    $process = $null
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt 30) {
        Start-Sleep -Milliseconds 500
        $process = Get-Process -Name $ProcessName -ErrorAction SilentlyContinue |
            Where-Object { $_.Id -notin $before } | Select-Object -First 1
        if ($process -and $process.MainWindowHandle -ne 0) {
            break
        }
    }
    Assert-True ($null -ne $process) "$AppId starts"
    try {
        Assert-True ($process.MainWindowHandle -ne 0) "$AppId opens its window"
        Start-Sleep -Seconds 8
        $process.Refresh()
        Assert-True (-not $process.HasExited) "$AppId keeps running"
        Assert-True ($process.Path.StartsWith($Installed.InstallLocation, 'OrdinalIgnoreCase')) "$AppId runs from the package"
        $ownRuntime = @($process.Modules | Where-Object ModuleName -eq 'msvcp140.dll')
        if ($AppId -eq 'Player') {
            Assert-True ($ownRuntime.Count -eq 1 -and $ownRuntime[0].FileName.StartsWith($Installed.InstallLocation, 'OrdinalIgnoreCase')) `
                'the player uses the Visual C++ runtime of the package'
        }
    }
    finally {
        if (-not $process.HasExited) {
            $process.Kill()
            $process.WaitForExit()
        }
    }
}

$identity = Get-PackageIdentity
if ($RunWack -and -not $Signed) {
    throw 'The certification kit needs an installed package: use -Signed.'
}
if ($Signed) {
    $user = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if (-not $user.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Run -Signed from a PowerShell window opened as administrator.'
    }
    if (-not $StageDir) {
        throw 'Pass -StageDir with -Signed.'
    }
} elseif (-not $Package) {
    throw 'Pass -Package.'
}

$existing = Get-AppxPackage -Name $identity.Name
if ($existing) {
    if (-not $Reinstall) {
        throw "$($existing.PackageFullName) is already installed. Use -Reinstall to replace it."
    }
    $existing | Remove-AppxPackage
}

$work = Join-Path ([IO.Path]::GetTempPath()) "nurcade-msix-test-$([Guid]::NewGuid().ToString('N').Substring(0, 8))"
[void](New-Item -ItemType Directory -Path $work)
$trusted = ''
$passed = $false
try {
    if ($Signed) {
        $built = & (Join-Path $PSScriptRoot 'New-MsixPackage.ps1') -StageDir $StageDir -OutputDir $work -SignForTesting
        $trusted = (Import-Certificate -FilePath $built.TestCertificate -CertStoreLocation 'Cert:\LocalMachine\TrustedPeople').Thumbprint
        Add-AppxPackage -Path $built.Package
    } else {
        Invoke-Tool (Get-WindowsSdkTool 'makeappx.exe') @('unpack', '/p', (Resolve-Path -LiteralPath $Package).ProviderPath, '/d', "$work\app", '/o')
        Add-AppxPackage -Register "$work\app\AppxManifest.xml"
    }

    $installed = Get-AppxPackage -Name $identity.Name
    Assert-True ($null -ne $installed -and "$($installed.Status)" -eq 'Ok') 'the package is installed'
    Assert-True ($installed.Publisher -eq $identity.Publisher) 'the publisher is right'
    Assert-True (Test-Path -LiteralPath "$env:LOCALAPPDATA\Microsoft\WindowsApps\nurcade.exe") 'the command nurcade.exe exists'
    $entries = @(Get-StartApps | Where-Object AppID -like "$($installed.PackageFamilyName)!*")
    Assert-True ($entries.Count -eq 2) "the Start menu shows $($entries.Name -join ' and ')"

    if ($Launch) {
        Test-Launch 'Player' 'nuRCADEPlayer' $installed
        Test-Launch 'Editor' 'NuRcade.Editor' $installed
    }
    if ($RunWack) {
        $kit = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits\10\App Certification Kit\appcert.exe'
        $report = Join-Path $repoRoot 'out\msix\certification.xml'
        [void](New-Item -ItemType Directory -Path (Split-Path $report) -Force)
        Remove-Item -LiteralPath $report -ErrorAction SilentlyContinue
        & $kit reset | Out-Null
        & $kit test -packagefullname $installed.PackageFullName -reportoutputpath $report | Out-Host
        [xml]$result = Get-Content -LiteralPath $report -Raw
        Assert-True ($result.REPORT.OVERALL_RESULT -in 'PASS', 'WARNING') "the certification kit says $($result.REPORT.OVERALL_RESULT), see $report"
    }
    $passed = $true
    "Test passed for $($installed.PackageFullName)"
}
finally {
    $keepIt = $Keep -and $passed
    if (-not $keepIt) {
        Get-AppxPackage -Name $identity.Name | Remove-AppxPackage
        if ($trusted) {
            Remove-Item -LiteralPath "Cert:\LocalMachine\TrustedPeople\$trusted" -Force
        }
        Remove-Item -LiteralPath $work -Recurse -Force
    } elseif ($trusted) {
        Write-Warning "Still installed, with the test certificate $trusted in Trusted People of this PC. Remove both when done."
    } else {
        Write-Warning "Still installed from $work. Remove the package before that folder."
    }
}
