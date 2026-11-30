# Publish a verified IS diagnostic kit to the enrolled OM-3 card.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Kit,
    [Parameter(Mandatory)][string]$Config
)
$ErrorActionPreference = 'Stop'
$settings = Get-Content -Raw -Encoding UTF8 -LiteralPath $Config | ConvertFrom-Json
$kitRoot = (Resolve-Path -LiteralPath $Kit).ProviderPath

function Find-Card {
    $volumes = @(Get-Volume | Where-Object {
        $_.DriveLetter -and $_.DriveType -eq 'Removable' -and $_.UniqueId -eq $settings.volumeId
    })
    if ($volumes.Count -gt 1) { throw 'Ambiguous enrolled card' }
    if ($volumes.Count -eq 1) {
        $logical = Get-CimInstance Win32_LogicalDisk -Filter ("DeviceID='{0}:'" -f $volumes[0].DriveLetter)
        if ($logical.VolumeSerialNumber -eq $settings.serial) { return $volumes[0] }
    }
}

function Get-Digest([string]$Path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $stream = [IO.File]::OpenRead($Path)
        try { [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
        finally { $stream.Dispose() }
    } finally { $sha.Dispose() }
}

function Write-DurableCopy([string]$Source, [string]$Destination) {
    $reader = [IO.File]::OpenRead($Source)
    try {
        $writer = [IO.FileStream]::new($Destination, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write,
            [IO.FileShare]::None, 1048576, [IO.FileOptions]::WriteThrough)
        try {
            $reader.CopyTo($writer, 1048576)
            $writer.Flush($true)
        } finally { $writer.Dispose() }
    } finally { $reader.Dispose() }
}

function Assert-SameCard {
    $now = Find-Card
    if (!$now -or $now.DriveLetter -ne $volume.DriveLetter) { throw 'Enrolled card disconnected or changed' }
}

$volume = Find-Card
if (!$volume) {
    Write-Output 'Enrolled OM-3 card is absent. The verified kit stays on the computer.'
    return
}
$card = '{0}:\' -f $volume.DriveLetter
$backupRoot = [IO.Path]::GetFullPath($settings.backupRoot)
if ([IO.Path]::GetPathRoot($backupRoot) -eq $card) { throw 'Backup must be on the computer' }
foreach ($dir in 'DCIM','DCOLYMP','OM3MOD') {
    $folder = Get-Item -LiteralPath (Join-Path $card $dir)
    if (!$folder.PSIsContainer -or ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unexpected camera directory: $dir"
    }
}
$manifest = Get-Content -Encoding UTF8 -LiteralPath (Join-Path $kitRoot 'CARD-SHA256.txt')
$armEntries = @($manifest | Where-Object { $_ -match '^[0-9a-fA-F]{64}  SD-card/OM3MOD/(DEBUG|A([4-9]|10)TEST|S[12]TEST)\.TXT$' })
if ($armEntries.Count -ne 1) { throw 'Expected exactly one matching test marker in the kit' }
$armFile = ($armEntries[0] -split '  SD-card/', 2)[1]
$knownMarkers = @('OM3MOD/DEBUG.TXT','OM3MOD/A4TEST.TXT','OM3MOD/A5TEST.TXT','OM3MOD/A5RIGHT.TXT',
    'OM3MOD/A6TEST.TXT','OM3MOD/A6RIGHT.TXT','OM3MOD/A7TEST.TXT','OM3MOD/A7RIGHT.TXT',
    'OM3MOD/A8TEST.TXT','OM3MOD/A8RIGHT.TXT','OM3MOD/A9TEST.TXT','OM3MOD/A9RIGHT.TXT',
    'OM3MOD/A10TEST.TXT','OM3MOD/A10RIGHT.TXT','OM3MOD/S1TEST.TXT','OM3MOD/S1RIGHT.TXT',
    'OM3MOD/S2TEST.TXT','OM3MOD/S2RIGHT.TXT')
$inactiveMarkers = @($knownMarkers | Where-Object { $_ -ne $armFile })
$payload = @{}
foreach ($name in 'DCOLYMP/E1479999.BIN',$armFile) {
    $pattern = '^([a-fA-F0-9]{64})  SD-card/' + [regex]::Escape($name) + '$'
    $entries = @($manifest | Where-Object { $_ -match $pattern })
    if ($entries.Count -ne 1) { throw "Missing or duplicate checksum: $name" }
    $expected = $entries[0].Substring(0, 64).ToLowerInvariant()
    $src = Join-Path $kitRoot "SD-card/$name"
    if ((Get-Digest $src) -ne $expected) { throw "Kit checksum mismatch: $name" }
    $payload[$name] = @{ Source = $src; Digest = $expected; Target = Join-Path $card $name }
}
if ((Get-Item -LiteralPath $payload['DCOLYMP/E1479999.BIN'].Source).Length -ne 240517120) {
    throw 'Unexpected OM-3 update size'
}
$fixedPose = Test-Path -LiteralPath (Join-Path $kitRoot 'optional-range/X-RANGE.TXT') -PathType Leaf
$rangeFile = Join-Path $card 'OM3MOD/X-RANGE.TXT'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$backup = Join-Path $backupRoot ("{0}-{1}-{2}" -f $stamp,$volume.DriveLetter,([guid]::NewGuid().ToString('N').Substring(0,8)))
[void][IO.Directory]::CreateDirectory($backup)
# Serialise publications to this card by different local packaging processes.
$lockPath = Join-Path $backupRoot ("card-{0}.lock" -f $settings.serial)
$lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
$pending = @{}
try {
    Assert-SameCard
    $backupNames = @('DCOLYMP/E1479999.BIN','OM3MOD/CADLOG.TXT') + $knownMarkers
    $backupNames += @(0..3 | ForEach-Object { "OM3MOD/A4RUN$_.BIN"; "OM3MOD/A5RUN$_.BIN"; "OM3MOD/A6RUN$_.BIN"; "OM3MOD/A7RUN$_.BIN"; "OM3MOD/A8RUN$_.BIN"; "OM3MOD/A9RUN$_.BIN"; "OM3MOD/A10RUN$_.BIN"; "OM3MOD/S1RUN$_.BIN"; "OM3MOD/S2RUN$_.BIN" })
    if ($fixedPose) { $backupNames += 'OM3MOD/X-RANGE.TXT' }
    foreach ($name in $backupNames) {
        $existing = Join-Path $card $name
        if (!(Test-Path -LiteralPath $existing -PathType Leaf)) { continue }
        $saved = Join-Path $backup $name
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($saved))
        [IO.File]::Copy($existing, $saved, $false)
        if ((Get-Digest $existing) -ne (Get-Digest $saved)) { throw "Backup verification failed: $name" }
    }
    foreach ($name in $payload.Keys) {
        $file = $payload[$name]
        if ((Test-Path -LiteralPath $file.Target -PathType Leaf) -and (Get-Digest $file.Target) -eq $file.Digest) { continue }
        Assert-SameCard
        $tempFile = Join-Path ([IO.Path]::GetDirectoryName($file.Target)) ([guid]::NewGuid().ToString('N') + '.tmp')
        $pending[$name] = $tempFile
        Write-DurableCopy $file.Source $tempFile
        if ((Get-Digest $tempFile) -ne $file.Digest) { throw "Staged checksum mismatch: $name" }
    }
    if (-not ('Om3Card.NativeFile' -as [type])) {
        Add-Type -Namespace Om3Card -Name NativeFile -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet=System.Runtime.InteropServices.CharSet.Unicode,
    SetLastError=true, ExactSpelling=true)]
public static extern bool MoveFileExW(string source, string destination, uint flags);
'@
    }
    Assert-SameCard
    # Disable the old version's actuator marker only after making a byte-verified backup.
    foreach ($otherArm in $inactiveMarkers) {
        $oldMarker = Join-Path $card $otherArm
        if (!(Test-Path -LiteralPath $oldMarker -PathType Leaf)) { continue }
        if ((Get-Digest $oldMarker) -ne (Get-Digest (Join-Path $backup $otherArm))) {
            throw 'Previous diagnostic marker changed after backup'
        }
        Remove-Item -LiteralPath $oldMarker
    }
    if ($fixedPose -and (Test-Path -LiteralPath $rangeFile -PathType Leaf)) {
        Remove-Item -LiteralPath $rangeFile
    }
    foreach ($name in $armFile,'DCOLYMP/E1479999.BIN') {
        if (!$pending.ContainsKey($name)) { continue }
        Assert-SameCard
        if (![Om3Card.NativeFile]::MoveFileExW($pending[$name], $payload[$name].Target, 9)) {
            throw [ComponentModel.Win32Exception]::new([Runtime.InteropServices.Marshal]::GetLastWin32Error())
        }
        $pending.Remove($name)
    }
    Assert-SameCard
    try {
        Write-VolumeCache -DriveLetter $volume.DriveLetter -ErrorAction Stop
        Write-Output "Volume cache flushed on $card"
    } catch {
        Write-Warning "Volume-wide flush unavailable. Changed files were flushed with write-through: $_"
    }
    Assert-SameCard
    foreach ($otherArm in $inactiveMarkers) {
        if (Test-Path -LiteralPath (Join-Path $card $otherArm)) { throw 'Unexpected active marker from another diagnostic' }
    }
    foreach ($name in 'DCOLYMP/E1479999.BIN',$armFile) {
        $actual = Get-Digest $payload[$name].Target
        if ($actual -ne $payload[$name].Digest) { throw "Final card checksum mismatch: $name" }
        Write-Output "$actual  $card$name"
    }
    if ($fixedPose) {
        if (Test-Path -LiteralPath $rangeFile) { throw 'Unexpected range marker after publication' }
        Write-Output 'Selected fixed-pose series: center, X+5, center.'
    }
    Write-Output "Verified card backup: $backup"
} finally {
    try {
        if ($pending.Count -and (Find-Card).DriveLetter -eq $volume.DriveLetter) {
            foreach ($path in $pending.Values) {
                if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
            }
        }
    } finally { $lock.Dispose() }
}
