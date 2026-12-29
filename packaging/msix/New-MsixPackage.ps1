# Builds the Microsoft Store package from an installed copy of nuRCADE.
[CmdletBinding()]
param(
    # Made by "cmake --install <build> --config Release --prefix <StageDir>".
    [Parameter(Mandatory)][string] $StageDir,

    [Parameter(Mandatory)][string] $OutputDir,

    # Defaults to the version in CMakeLists.txt.
    [ValidatePattern('^([1-9][0-9]{0,4}\.[0-9]{1,5}\.[0-9]{1,5}\.0)?$')]
    [string] $Version = '',

    # Leaves the neural voice out. The game then speaks with the voice of Windows.
    [switch] $WithoutNeuralVoice,

    # Signs with a new certificate that only suits tests on a machine that trusts it.
    [switch] $SignForTesting
)

Import-Module (Join-Path $PSScriptRoot 'MsixTools.psm1') -Force
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if (-not $Version) {
    $Version = Get-ProjectVersion
}
foreach ($part in $Version.Split('.')) {
    if ([int]$part -gt 65535) {
        throw "Each number of the version must be at most 65535: $Version"
    }
}
$identity = Get-PackageIdentity
$stage = (Resolve-Path -LiteralPath $StageDir).ProviderPath
$output = (New-Item -ItemType Directory -Path $OutputDir -Force).FullName

$required = @(
    'nuRCADEPlayer.exe'
    'editor\NuRcade.Editor.exe'
    'msvcp140.dll'
    'vcruntime140.dll'
    'vcruntime140_1.dll'
    'LICENSE.txt'
    'THIRD-PARTY-NOTICES.md'
) + ('school', 'hospital', 'hangar', 'office', 'annex', 'research', 'archives', 'prison', 'demo' |
    ForEach-Object { "res\worlds\demo_embedded\$_.world.json" })
foreach ($file in $required) {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $file) -PathType Leaf)) {
        throw "The installed copy has no $file"
    }
}

$work = Join-Path ([IO.Path]::GetTempPath()) "nurcade-msix-$([Guid]::NewGuid().ToString('N'))"
$certificate = $null
$certificateFile = $null
try {
    # MakePri looks at the images only. The game files go straight from the installed copy to the package.
    $extra = (New-Item -ItemType Directory -Path (Join-Path $work 'extra')).FullName
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Assets') -Destination $extra -Recurse
    $manifest = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'AppxManifest.xml.in')).Replace('@MSIX_VERSION@', $Version)
    [IO.File]::WriteAllText((Join-Path $extra 'AppxManifest.xml'), $manifest)

    $makePri = Get-WindowsSdkTool 'makepri.exe'
    $priConfig = Join-Path $work 'priconfig.xml'
    Invoke-Tool $makePri @('createconfig', '/cf', $priConfig, '/dq', 'en-US', '/o')
    # Without this every scale would go to a separate file, for packages that are split.
    [xml]$config = [IO.File]::ReadAllText($priConfig)
    $config.SelectNodes('//packaging') | ForEach-Object { [void]$_.ParentNode.RemoveChild($_) }
    $config.Save($priConfig)
    Invoke-Tool $makePri @('new', '/pr', $extra, '/cf', $priConfig, '/mn', (Join-Path $extra 'AppxManifest.xml'),
        '/of', (Join-Path $extra 'resources.pri'), '/o')

    $mapping = [Collections.Generic.List[string]]::new()
    $mapping.Add('[Files]')
    foreach ($root in $stage, $extra) {
        foreach ($file in [IO.Directory]::EnumerateFiles($root, '*', 'AllDirectories')) {
            $relative = [IO.Path]::GetRelativePath($root, $file)
            if ($WithoutNeuralVoice -and $relative -like 'tts-model\*') {
                continue
            }
            $mapping.Add("`"$file`" `"$relative`"")
        }
    }
    $mappingFile = Join-Path $work 'files.txt'
    [IO.File]::WriteAllLines($mappingFile, $mapping)

    $package = Join-Path $output "nuRCADE_${Version}_x64.msix"
    Invoke-Tool (Get-WindowsSdkTool 'makeappx.exe') @('pack', '/f', $mappingFile, '/p', $package, '/o')

    if ($SignForTesting) {
        $certificate = New-SelfSignedCertificate -Type Custom -Subject $identity.Publisher `
            -KeyUsage DigitalSignature -KeyAlgorithm RSA -KeyLength 2048 -HashAlgorithm SHA256 `
            -CertStoreLocation 'Cert:\CurrentUser\My' -NotAfter (Get-Date).AddDays(7) `
            -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
        $certificateFile = Join-Path $output "nuRCADE_${Version}_test.cer"
        [void](Export-Certificate -Cert $certificate -FilePath $certificateFile -Type CERT -Force)
        Invoke-Tool (Get-WindowsSdkTool 'signtool.exe') @('sign', '/fd', 'SHA256', '/sha1', $certificate.Thumbprint, '/s', 'My', $package)
    }

    $hash = (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$package.sha256", "$hash *$([IO.Path]::GetFileName($package))`n")

    [PSCustomObject]@{
        Identity = $identity.Name
        Version = $Version
        Package = $package
        Megabytes = [math]::Round((Get-Item -LiteralPath $package).Length / 1MB)
        Sha256 = $hash
        TestCertificate = $certificateFile
    }
}
finally {
    if ($certificate) {
        # With its private key. The package is already signed.
        Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($certificate.Thumbprint)" -DeleteKey -Force
    }
    if (Test-Path -LiteralPath $work) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
