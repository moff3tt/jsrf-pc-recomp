# JSRF Test Desk: a window over tools/scenario.py (cases = tests/scenarios/<name>/).
# Start it with "JSRF Test Desk.cmd", or: powershell -STA -File tools\test_desk.ps1
# Every action runs `python tools/scenario.py ...` in the background; the window stays live.
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$script_py = Join-Path $root 'tools\scenario.py'
$casesDir = Join-Path $root 'tests\scenarios'
$savesDir = Join-Path $root 'tests\saves'
$outDir = Join-Path $root 'tests\out'

# ---- look (copied from launcher.ps1) ----------------------------------------
$bg    = [Drawing.Color]::FromArgb(18, 18, 24)
$panel = [Drawing.Color]::FromArgb(30, 30, 40)
$fg    = [Drawing.Color]::FromArgb(235, 235, 235)
$lime  = [Drawing.Color]::FromArgb(166, 226, 46)
$pink  = [Drawing.Color]::FromArgb(255, 64, 160)
$yellow = [Drawing.Color]::FromArgb(240, 200, 60)
$font  = New-Object Drawing.Font('Segoe UI', 9.5)
$mono  = New-Object Drawing.Font('Consolas', 9)

# Output pump in C#: a PowerShell scriptblock cannot be an event handler on a thread-pool
# thread (it kills the process), so the handler is compiled code that fills the queue.
Add-Type -TypeDefinition @'
using System.Collections.Concurrent;
using System.Diagnostics;
public class DeskPump {
    ConcurrentQueue<string> q;
    public DataReceivedEventHandler Handler;
    public DeskPump(ConcurrentQueue<string> queue) {
        q = queue;
        Handler = delegate(object s, DataReceivedEventArgs e) { if (e.Data != null) q.Enqueue(e.Data); };
    }
}
'@

# ---- background process: one action at a time ------------------------------
$script:queue = New-Object System.Collections.Concurrent.ConcurrentQueue[string]
$script:proc = $null
$script:onDone = $null

function Start-Action($argList, $label, $done) {
    if ($script:proc -and -not $script:proc.HasExited) { [Windows.Forms.MessageBox]::Show('An action is still running.', 'Test Desk') | Out-Null; return }
    $logBox.AppendText("`r`n> $label`r`n")
    $psi = New-Object Diagnostics.ProcessStartInfo
    $psi.FileName = 'python'
    $psi.Arguments = '-u "' + $script_py + '" ' + $argList
    $psi.WorkingDirectory = $root
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $p = New-Object Diagnostics.Process
    $p.StartInfo = $psi
    $q = $script:queue
    $h = New-Object DeskPump($q)
    $p.add_OutputDataReceived($h.Handler); $p.add_ErrorDataReceived($h.Handler)
    try { $p.Start() | Out-Null } catch { $logBox.AppendText("cannot start python: $_`r`n"); return }
    $p.BeginOutputReadLine(); $p.BeginErrorReadLine()
    $script:proc = $p; $script:onDone = $done
    Set-Busy $true
}

function Set-Busy($b) {
    foreach ($c in $actionButtons) { $c.Enabled = -not $b }
    $status.Text = $(if ($b) { 'working...' } else { 'ready' })
}

function Run-Json($argList) {
    $psi = New-Object Diagnostics.ProcessStartInfo
    $psi.FileName = 'python'; $psi.Arguments = '"' + $script_py + '" ' + $argList
    $psi.WorkingDirectory = $root; $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true; $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $p = [Diagnostics.Process]::Start($psi)
    $txt = $p.StandardOutput.ReadToEnd(); $p.WaitForExit()
    return $txt
}

# ---- cases ------------------------------------------------------------------
$script:cases = @()
function Load-Cases {
    $sel = $(if ($list.SelectedItems.Count) { $list.SelectedItems[0].Text } else { $null })
    $list.Items.Clear()
    try { $script:cases = @(ConvertFrom-Json (Run-Json 'list --json') | ForEach-Object { $_ }) } catch { $script:cases = @() }
    foreach ($c in $script:cases) {
        $lr = [string]$c.last_result; $res = $(if ($lr) { $lr.ToUpper() } else { "never run" })
        $it = New-Object Windows.Forms.ListViewItem($c.name)
        $it.SubItems.Add([string]$c.type) | Out-Null
        $it.SubItems.Add([string]$c.status) | Out-Null
        $it.SubItems.Add($res) | Out-Null
        $it.ForeColor = switch ($res) { 'PASS' { $lime } 'FAIL' { $pink } 'FLAKY' { $yellow } default { $fg } }
        $list.Items.Add($it) | Out-Null
        if ($c.name -eq $sel) { $it.Selected = $true }
    }
}
function Selected-Case { if ($list.SelectedItems.Count) { return $list.SelectedItems[0].Text } return $null }

function Fill-Form($name) {
    $c = $script:cases | Where-Object { $_.name -eq $name } | Select-Object -First 1
    if (-not $c) { return }
    $f['name'].Text = $c.name; $f['name'].ReadOnly = $true
    $cb = $c.case
    $f['type'].Text = [string]$cb.type
    foreach ($k in 'title', 'area', 'chapter', 'severity', 'expected', 'actual') { $f[$k].Text = [string]$cb.$k }
    $f['settings'].Text = $(if ($c.settings) { $c.settings } else { 'pinned' })
    $f['save'].Text = [string]$c.save
    $np = Join-Path $casesDir "$name\notes.md"
    $f['notes'].Text = $(if (Test-Path $np) { ([IO.File]::ReadAllText($np) -replace "`r?`n", "`r`n") } else { '' })
}
function Clear-Form {
    foreach ($k in $f.Keys) { if ($f[$k] -is [Windows.Forms.TextBox]) { $f[$k].Text = ''; $f[$k].ReadOnly = $false } }
    $f['type'].Text = 'bug'; $f['settings'].Text = 'own'
    $f['save'].Text = '(my current saves)'
    $list.SelectedItems.Clear()
}

# ---- window -----------------------------------------------------------------
$form = New-Object Windows.Forms.Form
$form.Text = 'Jet Set Radio Future - Test Desk'
$form.ClientSize = New-Object Drawing.Size(1020, 700)
$form.StartPosition = 'CenterScreen'
$form.BackColor = $bg; $form.ForeColor = $fg; $form.Font = $font
$form.MinimumSize = New-Object Drawing.Size(900, 620)

$title = New-Object Windows.Forms.Label
$title.Text = 'TEST DESK'; $title.Font = New-Object Drawing.Font('Segoe UI Black', 16, [Drawing.FontStyle]::Bold)
$title.ForeColor = $lime; $title.Location = '12,8'; $title.AutoSize = $true
$form.Controls.Add($title)
$status = New-Object Windows.Forms.Label
$status.Text = 'ready'; $status.ForeColor = $pink; $status.Location = '900,16'; $status.AutoSize = $true
$status.Anchor = 'Top,Right'
$form.Controls.Add($status)

$list = New-Object Windows.Forms.ListView
$list.View = 'Details'; $list.FullRowSelect = $true; $list.HideSelection = $false; $list.MultiSelect = $false
$list.BackColor = $panel; $list.ForeColor = $fg; $list.BorderStyle = 'None'
$list.Location = '12,48'; $list.Size = '380,400'; $list.Anchor = 'Top,Bottom,Left'
foreach ($h in @(@('Case', 150), @('Type', 70), @('Status', 60), @('Last', 70))) { $list.Columns.Add($h[0], $h[1]) | Out-Null }
$form.Controls.Add($list)

# Form fields
$f = [ordered]@{}
$fx = 410; $fy = 48
function Add-Field($key, $label, $y, $h) {
    $l = New-Object Windows.Forms.Label; $l.Text = $label; $l.Location = New-Object Drawing.Point($fx, ($y + 3)); $l.AutoSize = $true
    $form.Controls.Add($l)
    $t = New-Object Windows.Forms.TextBox
    $t.Location = New-Object Drawing.Point(($fx + 80), $y); $t.Size = New-Object Drawing.Size(520, $h)
    $t.BackColor = $panel; $t.ForeColor = $fg; $t.BorderStyle = 'FixedSingle'
    if ($h -gt 24) { $t.Multiline = $true; $t.ScrollBars = 'Vertical' }
    $t.Anchor = 'Top,Left,Right'
    $form.Controls.Add($t); $f[$key] = $t
}
function Add-Combo($key, $label, $x, $y, $w, $items) {
    $l = New-Object Windows.Forms.Label; $l.Text = $label; $l.Location = New-Object Drawing.Point($x, ($y + 3)); $l.AutoSize = $true
    $form.Controls.Add($l)
    $c = New-Object Windows.Forms.ComboBox
    $c.Location = New-Object Drawing.Point(($x + 60), $y); $c.Size = New-Object Drawing.Size($w, 24)
    $c.BackColor = $panel; $c.ForeColor = $fg; $c.FlatStyle = 'Flat'
    foreach ($i in $items) { $c.Items.Add($i) | Out-Null }
    $form.Controls.Add($c); $f[$key] = $c
}
Add-Field 'name' 'Name' $fy 24
Add-Combo 'type' 'Type' $fx 78 110 @('bug', 'regression', 'area', 'system')
$f['type'].DropDownStyle = 'DropDownList'
Add-Combo 'settings' 'Settings' 600 78 100 @('own', 'pinned')
$f['settings'].DropDownStyle = 'DropDownList'
Add-Field 'title' 'Title' 112 24
Add-Field 'area' 'Area' 144 24
Add-Field 'chapter' 'Chapter' 176 24
Add-Field 'severity' 'Severity' 208 24
Add-Field 'expected' 'Expected' 240 40
Add-Field 'actual' 'Actual' 288 40
Add-Field 'notes' 'Steps/notes' 336 90
$saves = @('(my current saves)')
if (Test-Path $savesDir) { $saves += @(Get-ChildItem $savesDir -Directory | ForEach-Object { $_.Name }) }
Add-Combo 'save' 'Save' $fx 434 300 $saves
$f['save'].Width = 300

# Hint + log
$hint = New-Object Windows.Forms.Label
$hint.Text = 'Recording: F8 checkpoint, F7 mark, F12 bug moment (screenshot). Close the game to finish.'
$hint.ForeColor = $lime; $hint.Location = New-Object Drawing.Point(12, 456); $hint.AutoSize = $true
$hint.Anchor = 'Bottom,Left'
$form.Controls.Add($hint)
$logBox = New-Object Windows.Forms.TextBox
$logBox.Multiline = $true; $logBox.ReadOnly = $true; $logBox.ScrollBars = 'Both'; $logBox.WordWrap = $false
$logBox.BackColor = $panel; $logBox.ForeColor = $fg; $logBox.Font = $mono; $logBox.BorderStyle = 'None'
$logBox.Location = '12,480'; $logBox.Size = '996,150'; $logBox.Anchor = 'Bottom,Left,Right'
$form.Controls.Add($logBox)

# Buttons
$actionButtons = @()
$bx = 12
function Add-Btn($text, $w, $click, $busyLocked) {
    $b = New-Object Windows.Forms.Button
    $b.Text = $text; $b.Size = New-Object Drawing.Size($w, 30); $b.Location = New-Object Drawing.Point($script:bx, 650)
    $b.FlatStyle = 'Flat'; $b.BackColor = $panel; $b.ForeColor = $fg; $b.FlatAppearance.BorderColor = $lime
    $b.Anchor = 'Bottom,Left'
    $b.Add_Click({
        try { & $click } catch {
            $logBox.AppendText("ERROR in button: $($_.Exception.Message)`r`n$($_.InvocationInfo.PositionMessage)`r`n")
            Set-Busy $false
        }
    }.GetNewClosure())
    $form.Controls.Add($b); $script:bx += $w + 6
    if ($busyLocked) { $script:actionButtons += $b }
    return $b
}

function Quote($s) { return '"' + ($s -replace '"', '\"') + '"' }

function Save-Case {
    # Create (new) or update (existing) a case from the form. Returns the name or $null.
    $name = $f['name'].Text.Trim()
    if ($name -notmatch '^[A-Za-z0-9_\-]+$') { [Windows.Forms.MessageBox]::Show('Name: letters, digits, _ and - only.', 'Test Desk') | Out-Null; return $null }
    $dir = Join-Path $casesDir $name
    if (-not (Test-Path (Join-Path $dir 'scenario.json'))) {
        $a = "new $name --type $($f['type'].Text) --settings $($f['settings'].Text)"
        foreach ($k in 'title', 'area', 'chapter', 'severity', 'expected', 'actual', 'notes') {
            if ($f[$k].Text.Trim()) { $a += " --$k " + (Quote $f[$k].Text.Trim()) }
        }
        if ($f['save'].Text -eq '(my current saves)' -or -not $f['save'].Text) { $a += ' --current' } else { $a += ' --save ' + (Quote $f['save'].Text) }
        $out = Run-Json $a
        $logBox.AppendText("> new $name`r`n$out`r`n")
        if (-not (Test-Path (Join-Path $dir 'scenario.json'))) { return $null }
    } else {
        $jp = Join-Path $dir 'scenario.json'
        $j = [IO.File]::ReadAllText($jp) | ConvertFrom-Json
        if (-not $j.case) { $j | Add-Member -NotePropertyName case -NotePropertyValue ([pscustomobject]@{}) }
        foreach ($k in 'type', 'title', 'area', 'chapter', 'severity', 'expected', 'actual') {
            $v = $f[$k].Text.Trim()
            if ($j.case.PSObject.Properties[$k]) { $j.case.$k = $v } else { $j.case | Add-Member -NotePropertyName $k -NotePropertyValue $v }
        }
        $j.settings = $f['settings'].Text
        if (-not $j.PSObject.Properties['settings']) { $j | Add-Member -NotePropertyName settings -NotePropertyValue $f['settings'].Text }
        [IO.File]::WriteAllText($jp, (($j | ConvertTo-Json -Depth 20) + "`n"), (New-Object Text.UTF8Encoding($false)))
        [IO.File]::WriteAllText((Join-Path $dir 'notes.md'), ($f['notes'].Text -replace "`r`n", "`n"), (New-Object Text.UTF8Encoding($false)))
    }
    return $name
}

$bNew = Add-Btn 'New' 60 { Clear-Form } $false
$bSave = Add-Btn 'Save case' 85 {
    $n = Save-Case
    if ($n) { Load-Cases; $logBox.AppendText("saved $n`r`n") }
} $true
$bRec = Add-Btn 'Record' 75 {
    $n = Save-Case; if (-not $n) { return }
    Load-Cases
    Start-Action "record $n" "record $n (play now: F8 checkpoint, F7 mark, F12 bug moment; close the game to finish)" { Load-Cases }
} $true
$bRun = Add-Btn 'Run' 60 {
    $n = Selected-Case; if (-not $n) { return }
    Start-Action "run $n" "run $n" { Load-Cases }
} $true
$bAll = Add-Btn 'Run all' 75 { Start-Action 'run' 'run all' { Load-Cases } } $true
$bCal = Add-Btn 'Calibrate' 80 {
    $n = Selected-Case; if (-not $n) { return }
    $r = [Windows.Forms.MessageBox]::Show("Calibrate '$n'? It replays the case 3 times and sets each mark's limits from the noise between the runs (animated effects such as boost flames). Do not touch the game while it runs.", 'Test Desk', 'YesNo')
    if ($r -eq 'Yes') { Start-Action "calibrate $n --runs 3" "calibrate $n (3 replays)" { Load-Cases } }
} $true
$bBless = Add-Btn 'Bless' 65 {
    $n = Selected-Case; if (-not $n) { return }
    $r = [Windows.Forms.MessageBox]::Show("Bless '$n'? This replaces its reference screens with the latest run and marks an open bug fixed.", 'Test Desk', 'YesNo', 'Warning')
    if ($r -eq 'Yes') { Start-Action "bless $n" "bless $n" { Load-Cases } }
} $true
$bRep = Add-Btn 'Open report' 100 {
    $n = Selected-Case
    $c = $script:cases | Where-Object { $_.name -eq $n } | Select-Object -First 1
    $p = $null
    if ($c -and $c.last_run) { $p = Join-Path $outDir "$($c.last_run)\report.html" }
    if ($p -and (Test-Path $p)) { Start-Process $p }
    else {
        $latest = $(if (Test-Path $outDir) { Get-ChildItem $outDir -Directory | Sort-Object Name | Select-Object -Last 1 })
        if ($latest -and (Test-Path (Join-Path $latest.FullName 'report.html'))) { Start-Process (Join-Path $latest.FullName 'report.html') }
        else { $logBox.AppendText("no report yet`r`n") }
    }
} $false
$bHist = Add-Btn 'History' 70 {
    $py = (Get-Command python -ErrorAction SilentlyContinue).Source
    if ($py) { & $py (Join-Path $root 'tools\history.py') | Out-Null }
    $p = Join-Path $outDir 'history.html'
    if (Test-Path $p) { Start-Process $p } else { $logBox.AppendText("no history yet`r`n") }
} $false
$bFold = Add-Btn 'Open folder' 95 {
    $n = Selected-Case; if ($n) { Start-Process explorer.exe (Join-Path $casesDir $n) }
} $false
$bDel = Add-Btn 'Delete' 65 {
    $n = Selected-Case; if (-not $n) { return }
    $c = $script:cases | Where-Object { $_.name -eq $n } | Select-Object -First 1
    # The save snapshot goes too when it was made for this case ("my current saves").
    $save = $(if ($c -and $c.save -eq $n) { Join-Path $savesDir $n } else { $null })
    $msg = "Delete case '$n'? This removes tests\scenarios\$n"
    if ($save -and (Test-Path $save)) { $msg += " and its save snapshot tests\saves\$n" }
    $msg += '. Run reports in tests\out are kept.'
    $r = [Windows.Forms.MessageBox]::Show($msg, 'Test Desk', 'YesNo', 'Warning')
    if ($r -ne 'Yes') { return }
    Remove-Item -Recurse -Force (Join-Path $casesDir $n)
    if ($save -and (Test-Path $save)) { Remove-Item -Recurse -Force $save }
    $logBox.AppendText("deleted $n`r`n")
    Clear-Form; Load-Cases
} $true
$bExp = Add-Btn 'Export bug report' 130 {
    $n = Selected-Case; if (-not $n) { return }
    Start-Action "export $n" "export $n" {
        $p = Join-Path $casesDir "$n\recorded\report.md"
        if (Test-Path $p) {
            [Windows.Forms.Clipboard]::SetText([IO.File]::ReadAllText($p))
            $logBox.AppendText("report.md copied to the clipboard`r`n")
            Start-Process $p
        }
    }.GetNewClosure()
} $true

$list.Add_SelectedIndexChanged({ $n = Selected-Case; if ($n) { Fill-Form $n } })

# Drain process output; fire the completion handler once.
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 150
$timer.Add_Tick({
    $line = $null; $n = 0
    while ($n -lt 200 -and $script:queue.TryDequeue([ref]$line)) { $logBox.AppendText($line + "`r`n"); $n++ }
    if ($script:proc -and $script:proc.HasExited -and $script:queue.IsEmpty) {
        $code = $script:proc.ExitCode
        $script:proc = $null
        $logBox.AppendText("-- finished (exit $code)`r`n")
        Set-Busy $false
        $d = $script:onDone; $script:onDone = $null
        if ($d) { & $d }
    }
})
$timer.Start()

$form.Add_FormClosing({
    if ($script:proc -and -not $script:proc.HasExited) {
        $r = [Windows.Forms.MessageBox]::Show('An action is still running. Close the desk anyway?', 'Test Desk', 'YesNo')
        if ($r -ne 'Yes') { $_.Cancel = $true }
    }
})

Clear-Form
Load-Cases
if ($env:DESK_TEST) {   # self-test: click each button in turn, then close
    $t2 = New-Object Windows.Forms.Timer; $t2.Interval = 1500
    $script:ti = 0
    $t2.Add_Tick({
        $bs = @($form.Controls | Where-Object { ($_ -is [Windows.Forms.Button]) -and $_.Text -in @("New","Save case") })
        if ($script:ti -lt $bs.Count) { $bs[$script:ti].PerformClick(); $script:ti++ } else { $form.Close() }
    })
    $t2.Start()
}
[Windows.Forms.Application]::Run($form)
