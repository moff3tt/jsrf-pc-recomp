# Unpacks an Xbox disc image (.iso) into the "game" folder beside this script.
# The launcher calls it when game\default.xbe is missing; it also runs alone:
#   powershell -ExecutionPolicy Bypass -File extract_iso.ps1 "C:\path\JSRF.iso"
#
# Reads XDVDFS (the Xbox DVD file system): a port of the toolkit's
# tools/xiso/xdvdfs.py, so players need no Python and no extra tools.
# Only reads the image; never writes to it.
param([string]$Iso, [string]$Dest)

$XISO_SECTOR = 2048
$XISO_MAGIC = 'MICROSOFT*XBOX*MEDIA'
# Where the game partition can start: bare image, rebuilt images, video
# partition first, full disc layout, and redump full-disc dumps.
$XISO_BASES = @(0x00000000, 0x0000FD90, 0x00030600, 0x0FD90000, 0x18300000)
# SHA-1 of default.xbe in Jet Set Radio Future (USA), the only supported build.
$JSRF_XBE_SHA1 = '86ffb4081ffb1a8a5da2e03d3838382ce31d7ae8'

function Read-XisoBytes($fs, [long]$pos, [int]$n) {
    $buf = New-Object byte[] $n
    $fs.Position = $pos
    $got = 0
    while ($got -lt $n) {
        $r = $fs.Read($buf, $got, $n - $got)
        if ($r -le 0) { break }
        $got += $r
    }
    if ($got -lt $n) { throw 'The disc image is truncated.' }
    return , $buf
}

# Every entry of one directory. Entries form a binary tree but also sit
# contiguously in each 2048-byte sector, so a linear walk with a resync per
# sector reads them all (as xdvdfs.py does) without trusting the tree links.
function Read-XisoDir($fs, [long]$base, [long]$sector, [long]$size) {
    $data = Read-XisoBytes $fs ($base + $sector * $XISO_SECTOR) ([int]$size)
    $out = @()
    for ($s = 0; $s -lt $data.Length; $s += $XISO_SECTOR) {
        $end = [Math]::Min($s + $XISO_SECTOR, $data.Length)
        $off = $s
        while ($off + 14 -le $end) {
            $l = [BitConverter]::ToUInt16($data, $off); $r = [BitConverter]::ToUInt16($data, $off + 2)
            $nlen = $data[$off + 13]
            if (($l -eq 0xFFFF -and $r -eq 0xFFFF) -or $nlen -eq 0 -or $off + 14 + $nlen -gt $end) { break }
            $out += [pscustomobject]@{
                Name   = [Text.Encoding]::ASCII.GetString($data, $off + 14, $nlen)
                Sector = [long][BitConverter]::ToUInt32($data, $off + 4)
                Size   = [long][BitConverter]::ToUInt32($data, $off + 8)
                IsDir  = [bool]($data[$off + 12] -band 0x10)
            }
            $off += (14 + $nlen + 3) -band -bnot 3
        }
    }
    return $out
}

# Unpacks $IsoPath into $DestDir. $OnProgress gets (bytesDone, bytesTotal,
# fileName) after every chunk. Returns the number of files written.
function Expand-XboxIso([string]$IsoPath, [string]$DestDir, [scriptblock]$OnProgress) {
    $fs = [IO.File]::Open($IsoPath, 'Open', 'Read', 'Read')
    try {
        $base = $null
        foreach ($b in $XISO_BASES) {
            if ($b + 33 * $XISO_SECTOR -gt $fs.Length) { continue }
            $m = Read-XisoBytes $fs ($b + 32 * $XISO_SECTOR) $XISO_MAGIC.Length
            if ([Text.Encoding]::ASCII.GetString($m) -eq $XISO_MAGIC) { $base = [long]$b; break }
        }
        if ($null -eq $base) { throw "$(Split-Path -Leaf $IsoPath) is not an Xbox disc image." }
        $desc = Read-XisoBytes $fs ($base + 32 * $XISO_SECTOR) 0x1C
        $rootSector = [BitConverter]::ToUInt32($desc, 0x14); $rootSize = [BitConverter]::ToUInt32($desc, 0x18)

        # List everything first, for an honest progress total.
        $files = New-Object Collections.Generic.List[object]
        $todo = New-Object Collections.Generic.Stack[object]
        $todo.Push(@('', $rootSector, $rootSize))
        while ($todo.Count -gt 0) {
            $d = $todo.Pop()
            foreach ($e in (Read-XisoDir $fs $base $d[1] $d[2])) {
                if ($e.Name -match '[\\/:*?"<>|]' -or $e.Name -eq '.' -or $e.Name -eq '..') { throw "Bad file name in the image: $($e.Name)" }
                $rel = if ($d[0]) { "$($d[0])\$($e.Name)" } else { $e.Name }
                if ($e.IsDir) { if ($e.Size -gt 0) { $todo.Push(@($rel, $e.Sector, $e.Size)) } }
                else { $files.Add(@($rel, $e)) }
            }
        }
        $total = [long]0; foreach ($f in $files) { $total += $f[1].Size }

        $done = [long]0
        $buf = New-Object byte[] (1MB)
        foreach ($f in $files) {
            $path = Join-Path $DestDir $f[0]
            [void][IO.Directory]::CreateDirectory((Split-Path -Parent $path))
            $out = [IO.File]::Create($path)
            try {
                $fs.Position = $base + $f[1].Sector * $XISO_SECTOR
                $left = $f[1].Size
                while ($left -gt 0) {
                    $r = $fs.Read($buf, 0, [int][Math]::Min($buf.Length, $left))
                    if ($r -le 0) { throw "The disc image is truncated (reading $($f[0]))." }
                    $out.Write($buf, 0, $r); $left -= $r; $done += $r
                    if ($OnProgress) { & $OnProgress $done $total $f[0] }
                }
            } finally { $out.Close() }
        }
        return $files.Count
    } finally { $fs.Close() }
}

# 'ok', 'other' (a different region or revision) or 'missing'.
function Test-JsrfXbe([string]$DestDir) {
    $xbe = Join-Path $DestDir 'default.xbe'
    if (-not (Test-Path $xbe)) { return 'missing' }
    $sha = New-Object Security.Cryptography.SHA1Managed
    $s = [IO.File]::OpenRead($xbe)
    try { $h = -join ($sha.ComputeHash($s) | ForEach-Object { $_.ToString('x2') }) } finally { $s.Close() }
    if ($h -eq $JSRF_XBE_SHA1) { return 'ok' } else { return 'other' }
}

# Run alone (not dot-sourced by the launcher): extract, report, check.
if ($MyInvocation.InvocationName -ne '.') {
    $ErrorActionPreference = 'Stop'
    if (-not $Iso) { Write-Host 'usage: extract_iso.ps1 <disc image .iso> [destination folder]'; exit 2 }
    if (-not $Dest) { $Dest = Join-Path $PSScriptRoot 'game' }
    $script:lastPct = -1
    $n = Expand-XboxIso $Iso $Dest {
        param($d, $t, $name)
        $p = [int](100 * $d / [Math]::Max($t, 1))
        if ($p -ne $script:lastPct) { $script:lastPct = $p; Write-Progress -Activity 'Extracting the disc image' -Status $name -PercentComplete $p }
    }
    Write-Progress -Activity 'Extracting the disc image' -Completed
    Write-Host "Extracted $n files into $Dest"
    switch (Test-JsrfXbe $Dest) {
        'ok' { Write-Host 'default.xbe matches Jet Set Radio Future (USA).' }
        'other' { Write-Host 'WARNING: default.xbe is not the USA release of Jet Set Radio Future; it may not run.'; exit 1 }
        'missing' { Write-Host 'ERROR: the image has no default.xbe.'; exit 1 }
    }
}
