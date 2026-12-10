# JSRF launcher: edits jsrf.ini (beside this script) and starts the game.
# Comments and unknown keys in jsrf.ini are kept; only the values change.
# Run it with "JSRF Launcher.cmd", or: powershell -STA -File launcher.ps1
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$iniPath = Join-Path $root 'jsrf.ini'

# ---- ini: a list of lines, edited in place --------------------------------
$script:lines = New-Object System.Collections.Generic.List[string]
if (Test-Path $iniPath) { foreach ($l in [IO.File]::ReadAllLines($iniPath)) { $script:lines.Add($l) } }

function Find-Key($sec, $key) {
    $cur = ''
    for ($i = 0; $i -lt $script:lines.Count; $i++) {
        $t = $script:lines[$i].Trim()
        if ($t -match '^\[(.+)\]$') { $cur = $matches[1].ToLower(); continue }
        if ($cur -eq $sec -and $t -match '^([A-Za-z0-9_]+)\s*=') {
            if ($matches[1].ToLower() -eq $key) { return $i }
        }
    }
    return -1
}
function Get-Ini($sec, $key, $def) {
    $i = Find-Key $sec $key
    if ($i -lt 0) { return $def }
    $v = ($script:lines[$i] -split '=', 2)[1].Trim()
    if ($v -eq '') { return $def }
    return $v
}
function Set-Ini($sec, $key, $val) {
    $i = Find-Key $sec $key
    if ($i -ge 0) { $script:lines[$i] = "$key = $val"; return }
    # Append at the end of the section, or a new section at the end.
    $cur = ''; $last = -1
    for ($j = 0; $j -lt $script:lines.Count; $j++) {
        $t = $script:lines[$j].Trim()
        if ($t -match '^\[(.+)\]$') { $cur = $matches[1].ToLower() }
        if ($cur -eq $sec -and $t -ne '') { $last = $j }
    }
    if ($last -ge 0) { $script:lines.Insert($last + 1, "$key = $val") }
    else { $script:lines.Add(''); $script:lines.Add("[$sec]"); $script:lines.Add("$key = $val") }
}

# ---- look -----------------------------------------------------------------
$bg     = [Drawing.Color]::FromArgb(18, 18, 24)
$panel  = [Drawing.Color]::FromArgb(30, 30, 40)
$fg     = [Drawing.Color]::FromArgb(235, 235, 235)
$lime   = [Drawing.Color]::FromArgb(166, 226, 46)
$pink   = [Drawing.Color]::FromArgb(255, 64, 160)
$font   = New-Object Drawing.Font('Segoe UI', 9.5)

# Optional art and fonts the player supplies (not shipped): launcher_assets# *.ttf/*.otf for the title, *.jpg/*.png for the header (one at random).
$assets = Join-Path $root 'launcher_assets'
$fonts = New-Object Drawing.Text.PrivateFontCollection
$art = $null
if (Test-Path $assets) {
    Get-ChildItem $assets -Include *.ttf, *.otf -Recurse | Sort-Object Name -Descending | ForEach-Object { $fonts.AddFontFile($_.FullName) }
    $pics = @(Get-ChildItem $assets -Include *.jpg, *.jpeg, *.png -Recurse)
    if ($pics.Count) { $art = [Drawing.Image]::FromFile(($pics | Get-Random).FullName) }
}
function Title-Font($size, $style) {
    if ($fonts.Families.Count) { return New-Object Drawing.Font($fonts.Families[0], $size, $style) }
    return New-Object Drawing.Font('Segoe UI Black', $size, $style)
}
$HY = $(if ($art) { 200 } else { 110 })   # header height

$form = New-Object Windows.Forms.Form
$form.Text = 'Jet Set Radio Future - Launcher'
# The game's version (its version resource), so a screenshot of the launcher names the build.
foreach ($p in @('jsrf_recomp.exe', 'build\Release\jsrf_recomp.exe')) {
    $full = Join-Path $root $p
    if (Test-Path $full) {
        $v = [Diagnostics.FileVersionInfo]::GetVersionInfo($full).ProductVersion
        if ($v) { $form.Text += " $v" }
        break
    }
}
$form.ClientSize = New-Object Drawing.Size(620, 640)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.BackColor = $bg; $form.ForeColor = $fg; $form.Font = $font

# Splash header: drawn, no game art.
$head = New-Object Windows.Forms.Panel
$head.Dock = 'Top'; $head.Height = $HY; $head.BackColor = $bg
$head.Add_Paint({
    param($s, $e)
    $g = $e.Graphics; $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAlias'
    $w = $s.Width; $hh = $s.Height
    if ($art) {
        # Cover-crop the picture into the header, then darken the left for the title.
        $k = [Math]::Max($w / $art.Width, $hh / $art.Height)
        $dw = $art.Width * $k; $dh = $art.Height * $k
        $g.DrawImage($art, [single](($w - $dw) / 2), [single](($hh - $dh) / 3), [single]$dw, [single]$dh)
        $gr = New-Object Drawing.Drawing2D.LinearGradientBrush((New-Object Drawing.Point(0, 0)), (New-Object Drawing.Point($w, 0)), [Drawing.Color]::FromArgb(220, 18, 18, 24), [Drawing.Color]::FromArgb(0, 18, 18, 24))
        $g.FillRectangle($gr, 0, 0, $w, $hh)
    }
    $o = $hh - 110
    $b1 = New-Object Drawing.SolidBrush($pink)
    $b2 = New-Object Drawing.SolidBrush($lime)
    $g.FillPolygon($b1, [Drawing.Point[]]@((New-Object Drawing.Point(0, (84 + $o))), (New-Object Drawing.Point($w, (64 + $o))), (New-Object Drawing.Point($w, (74 + $o))), (New-Object Drawing.Point(0, (94 + $o)))))
    $g.FillPolygon($b2, [Drawing.Point[]]@((New-Object Drawing.Point(0, (96 + $o))), (New-Object Drawing.Point($w, (76 + $o))), (New-Object Drawing.Point($w, (80 + $o))), (New-Object Drawing.Point(0, (100 + $o)))))
    $f1 = Title-Font 26 ([Drawing.FontStyle]::Italic)
    $f2 = Title-Font 11 ([Drawing.FontStyle]::Regular)
    $g.DrawString('JET SET RADIO FUTURE', $f1, (New-Object Drawing.SolidBrush($fg)), 14, 6)
    $g.DrawString('PC RECOMPILATION', $f2, $b2, 20, 52)
})
$form.Controls.Add($head)

$tabs = New-Object Windows.Forms.TabControl
$tabs.Location = New-Object Drawing.Point(10, ($HY + 8)); $tabs.Size = New-Object Drawing.Size(600, 452)
$form.Controls.Add($tabs)

$tip = New-Object Windows.Forms.ToolTip
$tip.AutoPopDelay = 20000
$fields = @()   # each: section, key, control

function New-Page($name) {
    $p = New-Object Windows.Forms.TabPage($name)
    $p.BackColor = $panel; $p.ForeColor = $fg; $p.AutoScroll = $true
    $tabs.TabPages.Add($p); $p | Add-Member -NotePropertyName NextY -NotePropertyValue 12
    return $p
}
function Add-Label($page, $text) {
    $l = New-Object Windows.Forms.Label
    $l.Text = $text; $l.AutoSize = $false; $l.Size = New-Object Drawing.Size(220, 22)
    $l.Location = New-Object Drawing.Point(14, ($page.NextY + 3)); $page.Controls.Add($l)
}
function Add-Choice($page, $label, $sec, $key, $def, $items, $help, [switch]$editable) {
    Add-Label $page $label
    $c = New-Object Windows.Forms.ComboBox
    $c.DropDownStyle = $(if ($editable) { 'DropDown' } else { 'DropDownList' })
    $c.Location = New-Object Drawing.Point(240, $page.NextY); $c.Width = 320
    foreach ($it in $items) { [void]$c.Items.Add($it) }
    $v = Get-Ini $sec $key $def
    if (-not $c.Items.Contains($v)) { [void]$c.Items.Add($v) }
    $c.SelectedItem = $v; if ($editable) { $c.Text = $v }
    if ($help) { $tip.SetToolTip($c, $help) }
    $page.Controls.Add($c); $page.NextY += 32
    $script:fields += ,@($sec, $key, $c)
    return $c
}
function Add-Heading($page, $text) {
    $l = New-Object Windows.Forms.Label
    $l.Text = $text; $l.ForeColor = $lime; $l.AutoSize = $true
    $l.Font = New-Object Drawing.Font('Segoe UI', 10, [Drawing.FontStyle]::Bold)
    $l.Location = New-Object Drawing.Point(10, ($page.NextY + 4)); $page.Controls.Add($l); $page.NextY += 30
}
$onoff = @('on', 'off')

# ---- Setup: the player points at their game, the launcher puts it in game\ ----
. (Join-Path $root 'extract_iso.ps1')   # Expand-XboxIso, Test-JsrfXbe
$gameDir = Join-Path $root 'game'
$ps = New-Page 'Setup'
Add-Heading $ps 'Your game'
$sNote = New-Object Windows.Forms.Label
$sNote.Text = "This port needs your own Jet Set Radio Future (USA, Xbox). Choose your disc image (.iso), " +
    "or a folder of files already extracted from one. The launcher copies the game into the 'game' folder " +
    "here (about 2.5 GB) and checks it. You only do this once."
$sNote.Location = New-Object Drawing.Point(14, $ps.NextY); $sNote.Size = New-Object Drawing.Size(548, 64)
$ps.Controls.Add($sNote); $ps.NextY += 72
$sStatus = New-Object Windows.Forms.Label
$sStatus.Location = New-Object Drawing.Point(14, $ps.NextY); $sStatus.Size = New-Object Drawing.Size(548, 44)
$sStatus.Font = New-Object Drawing.Font('Segoe UI', 10, [Drawing.FontStyle]::Bold)
$ps.Controls.Add($sStatus); $ps.NextY += 50
function New-SetupBtn($text, $x) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $text; $b.Location = New-Object Drawing.Point($x, $ps.NextY); $b.Size = New-Object Drawing.Size(268, 36)
    $b.FlatStyle = 'Flat'; $b.FlatAppearance.BorderColor = $lime; $ps.Controls.Add($b); return $b
}
$bIso = New-SetupBtn 'Choose disc image (.iso)...' 14
$bDir = New-SetupBtn 'Choose extracted folder...' 294
$ps.NextY += 48
$sBar = New-Object Windows.Forms.ProgressBar
$sBar.Location = New-Object Drawing.Point(14, $ps.NextY); $sBar.Size = New-Object Drawing.Size(548, 18); $sBar.Visible = $false
$ps.Controls.Add($sBar); $ps.NextY += 24
$sFile = New-Object Windows.Forms.Label
$sFile.Location = New-Object Drawing.Point(14, $ps.NextY); $sFile.Size = New-Object Drawing.Size(548, 22); $sFile.ForeColor = [Drawing.Color]::Gray
$ps.Controls.Add($sFile); $ps.NextY += 30

function Update-GameStatus {
    switch (Test-JsrfXbe $gameDir) {
        'ok' { $sStatus.Text = 'Game: ready (Jet Set Radio Future, USA). Press PLAY.'; $sStatus.ForeColor = $lime }
        'other' { $sStatus.Text = 'Game: found, but not the USA release. It may not run; choose a USA image to replace it.'; $sStatus.ForeColor = $pink }
        default { $sStatus.Text = 'Game: not set up yet. Choose your disc image or folder below.'; $sStatus.ForeColor = $pink }
    }
}
# Renaming a folder of files just written fails with "access denied" while
# antivirus or a folder watcher still has one open; they let go within
# seconds, so retry for up to ~30 s before giving up.
function Rename-GameDir([string]$path, [string]$leaf) {
    for ($i = 0; ; $i++) {
        try { Rename-Item -LiteralPath $path $leaf -ErrorAction Stop; return }
        catch {
            if ($i -ge 60) { throw "Could not rename '$path' to '$leaf': $($_.Exception.Message) Close any program using it (or pause antivirus) and try again." }
            $sFile.Text = 'Finishing (waiting for the files to be released)...'
            [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 500
        }
    }
}
# Fills game.new from $fill, checks it, then swaps it in for game\. A failed
# or cancelled setup leaves the old game\ as it was.
function Install-Game([long]$need, [scriptblock]$fill) {
    $free = (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($root))).AvailableFreeSpace
    if ($free -lt $need + 100MB) {
        [void][Windows.Forms.MessageBox]::Show(("Not enough free space: the game needs {0:N1} GB on this drive." -f (($need + 100MB) / 1GB)), 'Setup'); return
    }
    $new = Join-Path $root 'game.new'
    if (Test-Path $new) { Remove-Item -Recurse -Force $new }
    $form.UseWaitCursor = $true; $tabs.Enabled = $false; $sBar.Value = 0; $sBar.Visible = $true
    $script:lastPct = -1
    $progress = {
        param($d, $t, $name)
        $p = [int](1000 * $d / [Math]::Max($t, 1))
        if ($p -ne $script:lastPct) { $script:lastPct = $p; $sBar.Value = [Math]::Min($p, 1000); $sFile.Text = $name; [Windows.Forms.Application]::DoEvents() }
    }
    $sBar.Maximum = 1000
    try {
        & $fill $new $progress
        $check = Test-JsrfXbe $new
        if ($check -eq 'missing') { throw 'There is no default.xbe in what you chose, so it is not the game.' }
        if ($check -eq 'other') {
            $a = [Windows.Forms.MessageBox]::Show("This is not the USA release of Jet Set Radio Future, the only one this port supports. It may not run.`n`nUse it anyway?", 'Setup', 'YesNo')
            if ($a -ne 'Yes') { throw 'Setup cancelled.' }
        }
        # Never delete what the player put in game\ (it may even hold the .iso
        # just used): anything beyond the release's hint file is moved aside.
        $kept = ''
        if (Test-Path $gameDir) {
            $own = @(Get-ChildItem $gameDir -Force | Where-Object { $_.Name -ne 'PUT GAME FILES HERE.txt' })
            if ($own.Count) {
                $old = Join-Path $root 'game.old'; $i = 2
                while (Test-Path $old) { $old = Join-Path $root "game.old$i"; $i++ }
                Rename-GameDir $gameDir (Split-Path -Leaf $old)
                $kept = " The previous 'game' folder was kept as '$(Split-Path -Leaf $old)'; delete it if you do not need it."
            } else { Remove-Item -Recurse -Force $gameDir }
        }
        Rename-GameDir $new 'game'
        $sFile.Text = 'Done.' + $kept
    } catch {
        if (Test-Path $new) { Remove-Item -Recurse -Force $new -ErrorAction SilentlyContinue }
        $sFile.Text = ''
        [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Setup')
    } finally {
        $form.UseWaitCursor = $false; $tabs.Enabled = $true; $sBar.Visible = $false
        Update-GameStatus
    }
}
$bIso.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog
    $d.Title = 'Your Jet Set Radio Future (USA) disc image'
    $d.Filter = 'Xbox disc images (*.iso;*.xiso)|*.iso;*.xiso|All files (*.*)|*.*'
    if ($d.ShowDialog() -ne 'OK') { return }
    Install-GameIso $d.FileName
})
$bDir.Add_Click({
    $d = New-Object Windows.Forms.FolderBrowserDialog
    $d.Description = 'The folder that holds default.xbe (extracted from your disc)'
    if ($d.ShowDialog() -ne 'OK') { return }
    Install-GameFolder $d.SelectedPath
})
function Install-GameIso([string]$iso) {
    Install-Game (Get-Item $iso).Length { param($dest, $prog) [void](Expand-XboxIso $iso $dest $prog) }
}
function Install-GameFolder([string]$src) {
    # Accept the folder itself or one level up (e.g. the folder that holds "JSRF\default.xbe").
    if (-not (Test-Path (Join-Path $src 'default.xbe'))) {
        $sub = Get-ChildItem $src -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'default.xbe') } | Select-Object -First 1
        if ($sub) { $src = $sub.FullName }
    }
    if ((Resolve-Path $src).Path.TrimEnd('\') -eq $gameDir.TrimEnd('\')) { Update-GameStatus; return }
    $files = @(Get-ChildItem $src -Recurse -File)
    $size = [long]0; foreach ($f in $files) { $size += $f.Length }
    Install-Game $size {
        param($dest, $prog)
        $done = [long]0
        foreach ($f in $files) {
            $rel = $f.FullName.Substring($src.TrimEnd('\').Length + 1)
            $to = Join-Path $dest $rel
            [void][IO.Directory]::CreateDirectory((Split-Path -Parent $to))
            Copy-Item -LiteralPath $f.FullName -Destination $to
            $done += $f.Length; & $prog $done $size $rel
        }
    }
}
Update-GameStatus

# ---- Graphics -------------------------------------------------------------
$pg = New-Page 'Graphics'
Add-Label $pg 'Preset'
$preset = New-Object Windows.Forms.ComboBox
$preset.DropDownStyle = 'DropDownList'; $preset.Location = New-Object Drawing.Point(240, $pg.NextY); $preset.Width = 320
'Custom', 'Low (integrated graphics)', 'Medium', 'High', 'Ultra' | ForEach-Object { [void]$preset.Items.Add($_) }
$preset.SelectedIndex = 0
$tip.SetToolTip($preset, 'Sets resolution scale, anti-aliasing and filtering together. Every preset aims for a steady 60 fps.')
$pg.Controls.Add($preset); $pg.NextY += 36
$cScale = Add-Choice $pg 'Resolution scale (x 640x480)' 'graphics' 'resolution_scale' '2' @('auto', '1', '2', '3', '4', '5', '6', '8') 'The main cost on the graphics card. 2 suits integrated graphics, 3-4 a mid-range card.'
$cAA    = Add-Choice $pg 'Anti-aliasing' 'graphics' 'anti_aliasing' 'msaa4+smaa' @('off', 'smaa', 'msaa2', 'msaa4', 'msaa8', 'msaa4+smaa', 'msaa8+smaa') 'msaa: cleanest 3D edges, costs GPU time. smaa: cheap. Both also smooths fences and cut-outs.'
$cAniso = Add-Choice $pg 'Anisotropic filtering' 'graphics' 'anisotropic_filtering' '16' @('0', '2', '4', '8', '16') 'Sharpens surfaces seen at an angle. Cheap.'
Add-Choice $pg 'Sharpening (0-100)' 'graphics' 'sharpening' '0' @('0', '25', '50', '70', '100') '50-70 suits scale 2-4 with anti-aliasing. Not used with the CRT filter.' -editable | Out-Null
Add-Choice $pg 'CRT filter' 'graphics' 'crt_filter' 'off' @('off', 'flat', 'curved') 'Scanlines and phosphor mask, like the TVs the game was drawn for.' | Out-Null
Add-Choice $pg 'V-sync' 'graphics' 'vsync' 'off' $onoff 'The game is paced to 60 fps either way; on can remove tearing.' | Out-Null
Add-Choice $pg 'Graphics card' 'graphics' 'gpu' 'high' @('high', 'low', 'default') 'high: the fastest (a laptop''s own GPU). low: the power-saving one.' | Out-Null
$packs = @('')
$tpDir = Join-Path $root 'texture_packs'
if (Test-Path $tpDir) { Get-ChildItem $tpDir -Directory | ForEach-Object { $packs += "texture_packs\$($_.Name)" } }
$cPack = Add-Choice $pg 'Texture pack' 'graphics' 'texture_pack' '' $packs 'A folder of replacement (HD) textures. Empty for the originals.'
Add-Choice $pg 'Renderer' 'graphics' 'renderer' 'gpu' @('gpu', 'cpu') 'cpu is a slow software renderer, for debugging only.' | Out-Null
$presetVals = @{
    1 = @('1', 'smaa', '4'); 2 = @('2', 'msaa4+smaa', '16'); 3 = @('3', 'msaa4+smaa', '16'); 4 = @('4', 'msaa8+smaa', '16')
}
$script:applying = $false
$preset.Add_SelectedIndexChanged({
    $v = $presetVals[$preset.SelectedIndex]
    if ($v) { $script:applying = $true; $cScale.SelectedItem = $v[0]; $cAA.SelectedItem = $v[1]; $cAniso.SelectedItem = $v[2]; $script:applying = $false }
})
foreach ($c in @($cScale, $cAA, $cAniso)) { $c.Add_SelectedIndexChanged({ if (-not $script:applying) { $preset.SelectedIndex = 0 } }) }

# ---- Display --------------------------------------------------------------
$pd = New-Page 'Display'
Add-Choice $pd 'Mode' 'display' 'mode' 'windowed' @('windowed', 'borderless', 'exclusive') 'borderless: fullscreen at the desktop resolution. F11 / Alt+Enter toggles while playing.' | Out-Null
$res = @('desktop', '1280x720', '1280x960', '1600x900', '1920x1080', '2560x1440', '3840x2160')
Add-Choice $pd 'Resolution' 'display' 'resolution' 'desktop' $res 'Window size, or the display mode for exclusive. Type any WxH.' -editable | Out-Null
Add-Choice $pd 'Refresh rate (exclusive)' 'display' 'refresh_rate' '0' @('0', '60', '120', '144', '165', '240') '0: the desktop''s. The game runs at 60 fps whatever the rate.' -editable | Out-Null
$mons = @(); for ($i = 0; $i -lt [Windows.Forms.Screen]::AllScreens.Count; $i++) { $mons += "$i" }
Add-Choice $pd 'Monitor' 'display' 'monitor' '0' $mons '0 is the main display.' | Out-Null
Add-Choice $pd 'Window scale' 'display' 'window_scale' '2' @('1', '2', '3', '4') 'Window size as a multiple of 640x480, when resolution is desktop.' | Out-Null
Add-Choice $pd 'Widescreen 16:9' 'display' 'widescreen' 'on' $onoff 'off: the original 4:3 with bars at the sides.' | Out-Null
Add-Choice $pd 'Wider view (Hor+)' 'display' 'hor_plus' 'on' $onoff 'on: see more world at the sides; off: stretch the 4:3 picture.' | Out-Null
Add-Choice $pd 'HDR' 'display' 'hdr' 'off' $onoff 'Needs Windows HDR switched on for this display.' | Out-Null
Add-Choice $pd 'HDR paper white (nits)' 'display' 'hdr_paper_white' '200' @('100', '150', '200', '250', '300') '' -editable | Out-Null
Add-Choice $pd 'HDR peak (nits, 0 = display)' 'display' 'hdr_peak' '0' @('0', '400', '600', '1000') '' -editable | Out-Null

# ---- Audio ----------------------------------------------------------------
$pa = New-Page 'Audio'
$mpacks = @('')
$mpDir = Join-Path $root 'music_packs'
if (Test-Path $mpDir) { Get-ChildItem $mpDir -Directory | ForEach-Object { $mpacks += "music_packs\$($_.Name)" } }
$cMusic = Add-Choice $pa 'Music pack' 'audio' 'music_pack' '' $mpacks 'A folder of FLACs made from your own albums by tools/music_build.py (sweet.flac for sweet.adx). Empty for the original music.' -editable
$cMusic.Width = 244
$bMusic = New-Object Windows.Forms.Button
$bMusic.Text = 'Browse...'; $bMusic.Location = New-Object Drawing.Point(490, ($pa.NextY - 33)); $bMusic.Width = 70
$bMusic.Add_Click({
    $d = New-Object Windows.Forms.FolderBrowserDialog
    $d.Description = 'Folder of the music pack'
    if ($d.ShowDialog() -eq 'OK') { $cMusic.Text = $d.SelectedPath }
})
$pa.Controls.Add($bMusic)
Add-Choice $pa 'Sound quality' 'audio' 'quality' 'improved' @('improved', 'faithful') 'improved: high-quality resampling, clean full highs. faithful: the emulator''s plain interpolation (duller highs, faint metallic aliasing).' | Out-Null
Add-Choice $pa 'Reverb' 'audio' 'reverb' 'on' @('on', 'off') 'on: the original''s reverb, heard in the sewer stages (the game turns it off everywhere else). off: no reverb.' | Out-Null

# ---- Controls -------------------------------------------------------------
$pc = New-Page 'Controls'
Add-Choice $pc 'Keyboard as controller' 'input' 'keyboard' 'on' $onoff 'Works alongside a pad.' | Out-Null
$cLayout = Add-Choice $pc 'Layout' 'input' 'layout' 'keyboard_mouse' @('keyboard_mouse', 'keyboard', 'classic') 'keyboard_mouse: WASD, Space jump, Shift boost, E trick, Q turn, mouse spray/lock-on.'
Add-Choice $pc 'Mouse look' 'input' 'keyboard_mouse' 'on' $onoff 'The right stick: JSRF''s first-person look.' | Out-Null
Add-Choice $pc 'Hold to look' 'mouse' 'look_hold' 'mouse3' @('mouse3', 'mouse2', 'mouse4', 'mouse5', 'lctrl', '') 'mouse3 = middle button. Empty: always look.' -editable | Out-Null
Add-Choice $pc 'Mouse sensitivity' 'mouse' 'sensitivity' '1' @('0.5', '0.75', '1', '1.5', '2', '3') '' -editable | Out-Null
Add-Choice $pc 'Invert Y' 'mouse' 'invert_y' 'off' $onoff '' | Out-Null
Add-Choice $pc 'Mouse smoothing (ms)' 'mouse' 'smoothing' '50' @('0', '25', '50', '100') '' -editable | Out-Null
Add-Heading $pc 'Bindings. Double-click a row, then press a key or mouse button.'
$grid = New-Object Windows.Forms.DataGridView
$grid.Location = New-Object Drawing.Point(14, $pc.NextY); $grid.Size = New-Object Drawing.Size(548, 300)
$grid.AllowUserToAddRows = $false; $grid.RowHeadersVisible = $false; $grid.ColumnCount = 3
$grid.Columns[0].Name = 'Button'; $grid.Columns[0].ReadOnly = $true; $grid.Columns[0].Width = 130
$grid.Columns[1].Name = 'In JSRF'; $grid.Columns[1].ReadOnly = $true; $grid.Columns[1].Width = 150
$grid.Columns[2].Name = 'Keys'; $grid.Columns[2].AutoSizeMode = 'Fill'
$grid.BackgroundColor = $panel; $grid.DefaultCellStyle.BackColor = $bg; $grid.DefaultCellStyle.ForeColor = $fg
$grid.DefaultCellStyle.SelectionBackColor = $pink; $grid.EnableHeadersVisualStyles = $false
$grid.ColumnHeadersDefaultCellStyle.BackColor = $panel; $grid.ColumnHeadersDefaultCellStyle.ForeColor = $lime
$binds = [ordered]@{
    a = 'Jump'; b = 'Boost dash'; x = 'Trick'; y = 'Turn around'; right_trigger = 'Spray / talk'; left_trigger = 'Lock-on / camera'
    left_thumb = 'Shuffle'; start = 'Map / save'; back = 'Back'; walk = 'Walk (hold)'
    left_stick_up = 'Move forward'; left_stick_down = 'Move back'; left_stick_left = 'Move left'; left_stick_right = 'Move right'
    right_stick_up = 'Look up'; right_stick_down = 'Look down'; right_stick_left = 'Look left'; right_stick_right = 'Look right'
    black = 'Black'; white = 'White'; right_thumb = 'R3'
    dpad_up = 'D-pad up'; dpad_down = 'D-pad down'; dpad_left = 'D-pad left'; dpad_right = 'D-pad right'
}
# The layouts' keys, as src/main.c k_layout_*; classic is the toolkit's own map.
$layoutKeys = @{
    keyboard_mouse = @{ left_stick_up = 'w'; left_stick_down = 's'; left_stick_left = 'a'; left_stick_right = 'd'; walk = 'lalt'
        a = 'space'; b = 'shift'; x = 'e'; y = 'q'; left_thumb = 'c'; right_thumb = 'v'; right_trigger = 'mouse1'; left_trigger = 'mouse2'
        black = '1'; white = '2'; start = 'enter, escape'; back = 'tab'; dpad_up = 'up'; dpad_down = 'down'; dpad_left = 'left'; dpad_right = 'right'
        right_stick_up = 'i'; right_stick_down = 'k'; right_stick_left = 'j'; right_stick_right = 'l' }
    keyboard = @{ left_stick_up = 'w'; left_stick_down = 's'; left_stick_left = 'a'; left_stick_right = 'd'; walk = 'lalt'
        a = 'space'; b = 'k'; x = 'j'; y = 'i'; left_thumb = 'c'; right_thumb = 'v'; left_trigger = 'q'; right_trigger = 'e'
        black = '1'; white = '2'; start = 'enter, escape'; back = 'backspace'; dpad_up = 't'; dpad_down = 'g'; dpad_left = 'f'; dpad_right = 'h'
        right_stick_up = 'up'; right_stick_down = 'down'; right_stick_left = 'left'; right_stick_right = 'right' }
}
function Layout-Key($layout, $k) {
    $t = $layoutKeys[$layout]; if ($t -and $t.ContainsKey($k)) { return $t[$k] }; return ''
}
$script:curLayout = $cLayout.Text
foreach ($k in $binds.Keys) {
    $v = Get-Ini 'controls' $k ''
    if ($v -eq '') { $v = Layout-Key $script:curLayout $k }
    [void]$grid.Rows.Add($k, $binds[$k], $v)
}
# A new layout replaces the keys still at the old layout's default.
$cLayout.Add_SelectedIndexChanged({
    foreach ($r in $grid.Rows) {
        $k = $r.Cells[0].Value
        if ([string]$r.Cells[2].Value -eq (Layout-Key $script:curLayout $k)) { $r.Cells[2].Value = Layout-Key $cLayout.Text $k }
    }
    $script:curLayout = $cLayout.Text
})
$pc.Controls.Add($grid)

function Get-KeyName([Windows.Forms.Keys]$k) {
    $n = $k.ToString()
    if ($n -match '^[A-Z]$') { return $n.ToLower() }
    if ($n -match '^D(\d)$') { return $matches[1] }
    if ($n -match '^F\d+$') { return $n.ToLower() }
    if ($n -match '^NumPad(\d)$') { return "numpad$($matches[1])" }
    $map = @{ Space = 'space'; Return = 'enter'; Escape = 'escape'; Tab = 'tab'; Back = 'backspace'
        ShiftKey = 'shift'; LShiftKey = 'lshift'; RShiftKey = 'rshift'; ControlKey = 'ctrl'; LControlKey = 'lctrl'; RControlKey = 'rctrl'
        Menu = 'alt'; LMenu = 'lalt'; RMenu = 'ralt'; Up = 'up'; Down = 'down'; Left = 'left'; Right = 'right'
        Oemcomma = 'comma'; OemPeriod = 'period'; OemQuestion = 'slash'; OemSemicolon = 'semicolon' }
    if ($map.ContainsKey($n)) { return $map[$n] }
    return $null
}
$grid.Add_CellDoubleClick({
    param($s, $e)
    if ($e.RowIndex -lt 0) { return }
    $row = $grid.Rows[$e.RowIndex]
    $cap = New-Object Windows.Forms.Form
    $cap.Text = 'Bind ' + $row.Cells[1].Value; $cap.Size = New-Object Drawing.Size(340, 150)
    $cap.StartPosition = 'CenterParent'; $cap.BackColor = $bg; $cap.ForeColor = $fg; $cap.KeyPreview = $true
    $cap.FormBorderStyle = 'FixedToolWindow'
    $l = New-Object Windows.Forms.Label; $l.Dock = 'Fill'; $l.TextAlign = 'MiddleCenter'
    $l.Text = "Press a key or click a mouse button`n(Delete clears, close to cancel)"
    $cap.Controls.Add($l)
    $script:capResult = $null
    $cap.Add_KeyDown({ param($o, $ev)
        $ev.SuppressKeyPress = $true
        if ($ev.KeyCode -eq 'Delete') { $script:capResult = ''; $cap.Close(); return }
        $n = Get-KeyName $ev.KeyCode
        if ($n) { $script:capResult = $n; $cap.Close() } })
    $mouse = { param($o, $ev)
        $m = @{ Left = 'mouse1'; Right = 'mouse2'; Middle = 'mouse3'; XButton1 = 'mouse4'; XButton2 = 'mouse5' }[$ev.Button.ToString()]
        if ($m) { $script:capResult = $m; $cap.Close() } }
    $l.Add_MouseDown($mouse); $cap.Add_MouseDown($mouse)
    [void]$cap.ShowDialog($form)
    if ($null -ne $script:capResult) { $row.Cells[2].Value = $script:capResult }
})
$pc.NextY += 306
$reset = New-Object Windows.Forms.Button
$reset.Text = 'Reset bindings to layout'; $reset.Location = New-Object Drawing.Point(14, $pc.NextY); $reset.Width = 200
$reset.FlatStyle = 'Flat'; $reset.Add_Click({ foreach ($r in $grid.Rows) { $r.Cells[2].Value = Layout-Key $cLayout.Text $r.Cells[0].Value } })
$pc.Controls.Add($reset)

# ---- buttons --------------------------------------------------------------
function Save-Settings {
    foreach ($f in $script:fields) {
        $v = $f[2].Text.Trim()
        Set-Ini $f[0] $f[1] $v
    }
    # Only changes from the layout go in the file: empty = the layout's key.
    foreach ($r in $grid.Rows) {
        $k = $r.Cells[0].Value; $v = ([string]$r.Cells[2].Value).Trim()
        if ($v -eq (Layout-Key $cLayout.Text $k)) { $v = '' } elseif ($v -eq '') { $v = 'none' }
        Set-Ini 'controls' $k $v
    }
    [IO.File]::WriteAllLines($iniPath, $script:lines.ToArray(), (New-Object Text.ASCIIEncoding))
}
function Find-Exe {
    foreach ($p in @('jsrf_recomp.exe', 'build\Release\jsrf_recomp.exe')) {
        $full = Join-Path $root $p; if (Test-Path $full) { return $full }
    }
    return $null
}
function New-Btn($text, $x, $w, $color) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $text; $b.Location = New-Object Drawing.Point($x, ($HY + 470)); $b.Size = New-Object Drawing.Size($w, 44)
    $b.FlatStyle = 'Flat'; $b.FlatAppearance.BorderColor = $color; $b.ForeColor = $color
    $b.Font = Title-Font 12 ([Drawing.FontStyle]::Regular)
    $form.Controls.Add($b); return $b
}
$play = New-Btn 'PLAY' 400 210 $lime
$play.BackColor = $lime; $play.ForeColor = $bg
$save = New-Btn 'Save' 260 130 $fg
$quit = New-Btn 'Quit' 10 110 $fg
$hint = New-Object Windows.Forms.Label
$hint.Text = "In game: F11 window/fullscreen  |  hold Esc to quit  |  F12 screenshot"
$hint.Location = New-Object Drawing.Point(10, ($HY + 516)); $hint.AutoSize = $true; $hint.ForeColor = [Drawing.Color]::Gray
$hint.Font = New-Object Drawing.Font('Segoe UI', 8)
$form.ClientSize = New-Object Drawing.Size(620, ($HY + 536))
$form.Controls.Add($hint)

$save.Add_Click({ Save-Settings; $save.Text = 'Saved' })
$quit.Add_Click({ $form.Close() })
$play.Add_Click({
    $exe = Find-Exe
    if (-not $exe) { [void][Windows.Forms.MessageBox]::Show('jsrf_recomp.exe was not found beside the launcher.', 'Launcher'); return }
    if ((Test-JsrfXbe $gameDir) -eq 'missing') {
        $tabs.SelectedTab = $ps
        [void][Windows.Forms.MessageBox]::Show('Set up your game first: choose your disc image on the Setup tab.', 'Launcher'); return
    }
    Save-Settings
    Start-Process -FilePath $exe -WorkingDirectory $root
    $form.Close()
})
$form.AcceptButton = $play
# Open on Setup until the game is there, then on Graphics.
if ((Test-JsrfXbe $gameDir) -ne 'missing') { $tabs.SelectedTab = $pg }
[void]$form.ShowDialog()
