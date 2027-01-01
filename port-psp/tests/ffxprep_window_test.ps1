<# Test of the window of ffxprep.exe: what preptool.json remembers, and "Install latest OpenSpira only". No game data is needed.
usage: powershell -File ffxprep_window_test.ps1 <folder with ffxprep.exe> <empty work folder> [-Picture FILE.png] [-Images "FIRST.iso;SECOND.iso"]
The settings of the person who runs it are not touched: the program gets another APPDATA. #>
param([Parameter(Mandatory)][string]$Program, [Parameter(Mandatory)][string]$Work, [string]$Picture, [string]$Images)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing
Add-Type 'using System; using System.Runtime.InteropServices; public static class Win { [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr w, IntPtr dc, uint how);
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr w, int[] r); }'
$A = [System.Windows.Automation.AutomationElement]; $V = [System.Windows.Automation.ValuePattern]::Pattern; $T = [System.Windows.Automation.TogglePattern]::Pattern
$script:bad = 0
function Test-That([string]$What, [bool]$Ok, $More) { if ($Ok) { "ok    $What" } else { $script:bad++; "WRONG $What`n$More" } }

function New-Bundle([string]$Folder, [long]$Build, [string]$Content) {
    New-Item -ItemType Directory -Force $Folder | Out-Null
    $text = "OPENSPIRA-PSP 1`nversion 0.1.0`nbuild $Build`ncommit 01234567`n"
    foreach ($n in 'EBOOT.PBP', 'OpenSpira.prx') {
        [IO.File]::WriteAllText("$Folder\$n", "$n $Content")
        $text += "file $n $((Get-Item "$Folder\$n").Length) $((Get-FileHash "$Folder\$n" -Algorithm SHA256).Hash.ToLower())`n"
    }
    $crc = [uint32]::MaxValue
    foreach ($b in [Text.Encoding]::ASCII.GetBytes($text)) {
        $crc = $crc -bxor $b
        for ($k = 0; $k -lt 8; $k++) { $crc = if ($crc -band 1) { ($crc -shr 1) -bxor [uint32]3988292384 } else { $crc -shr 1 } }
    }
    [IO.File]::WriteAllText("$Folder\VERSION.TXT", $text + 'end ' + ($crc -bxor [uint32]::MaxValue).ToString('x8') + "`n")
}

function Start-Tool([string]$Folder) {
    $i = New-Object Diagnostics.ProcessStartInfo "$Folder\ffxprep.exe"
    $i.UseShellExecute = $false
    $i.EnvironmentVariables['APPDATA'] = "$Work\appdata"
    $script:p = [Diagnostics.Process]::Start($i)
    for ($n = 0; $n -lt 100 -and $p.MainWindowHandle -eq 0; $n++) { Start-Sleep -Milliseconds 100; $p.Refresh() }
    $script:w = $A::FromHandle($p.MainWindowHandle)
    Start-Sleep -Milliseconds 900 # its timer has saved by then
}
function Get-All { $w.FindAll('Descendants', [System.Windows.Automation.Condition]::TrueCondition) }
function Get-Named([string]$Name) { Get-All | Where-Object { $_.Current.Name -eq $Name } | Select-Object -First 1 }
function Get-Text { (Get-All | Where-Object { $_.Current.ControlType.ProgrammaticName -eq 'ControlType.Text' } | ForEach-Object { $_.Current.Name }) -join "`n" }
function Get-Boxes { @(Get-All | Where-Object { $_.Current.ControlType.ProgrammaticName -eq 'ControlType.Edit' }) } # from the top: ISO, memory stick, category, VBF, report
function Get-Value($Box) { $Box.GetCurrentPattern($V).Current.Value }
function Get-Dialog { $w.FindFirst('Children', (New-Object System.Windows.Automation.PropertyCondition $A::ControlTypeProperty, ([System.Windows.Automation.ControlType]::Window))) }
function Close-Dialog { # its texts; '' when there is none
    for ($n = 0; $n -lt 50 -and -not ($d = Get-Dialog); $n++) { Start-Sleep -Milliseconds 100 }
    if (-not $d) { return '' }
    $all = $d.FindAll('Descendants', [System.Windows.Automation.Condition]::TrueCondition)
    if ($Picture) { Save-Picture ([IntPtr]$d.Current.NativeWindowHandle) ([IO.Path]::ChangeExtension($Picture, "dialog$((++$script:shots)).png")) }
    ($all | ForEach-Object { $_.Current.Name }) -join "`n"
    $d.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
    for ($n = 0; $n -lt 30 -and (Get-Dialog); $n++) { Start-Sleep -Milliseconds 100 }
}
function Save-Picture([IntPtr]$Window, [string]$File) {
    $r = New-Object int[] 4
    [Win]::GetWindowRect($Window, $r) | Out-Null
    $image = New-Object Drawing.Bitmap ($r[2] - $r[0]), ($r[3] - $r[1])
    $g = [Drawing.Graphics]::FromImage($image); $dc = $g.GetHdc(); [Win]::PrintWindow($Window, $dc, 2) | Out-Null; $g.ReleaseHdc($dc)
    $image.Save([IO.Path]::GetFullPath($File))
}
function Set-Tick([string]$Name) { (Get-Named $Name).GetCurrentPattern($T).Toggle(); Start-Sleep -Milliseconds 100 }
function Test-Tick([string]$Name) { (Get-Named $Name).GetCurrentPattern($T).Current.ToggleState -eq 'On' }
function Test-Enabled([string]$Name) { (Get-Named $Name).Current.IsEnabled }
function Stop-Tool { $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(8000)) { $p.Kill(); throw 'it does not close' } }
function Read-Json([string]$File) { [IO.File]::ReadAllText($File) | ConvertFrom-Json }

$Work = [IO.Path]::GetFullPath($Work)
$one = "$Work\OpenSpira-PSP-0.1.0-1"; $two = "$Work\OpenSpira-PSP-0.1.0-2\OpenSpira-PSP-0.1.0-2"; $three = "$Work\OpenSpira-PSP-0.1.0-3"; $stick = "$Work\stick"
foreach ($d in $one, $three) { New-Item -ItemType Directory -Force $d | Out-Null; Copy-Item "$Program\*" $d -Recurse -Exclude preptool*.json, OPENSPIRA }
New-Bundle "$one\OPENSPIRA" 202612250900 'old'
New-Bundle "$two\OPENSPIRA" 202612251000 'new'
New-Item -ItemType Directory -Force "$stick\PSP\GAME\Homebrew\Tool" | Out-Null
$category = 'Put it into a category of the plugin Game Categories Lite (optional)'
$movies = 'Convert HD Remaster movies'
$originals = 'Include the original PS2 movies (IPU, 2.5 GB) even where there are HD movies'
$mode = 'PSP-1000 mode: makes the settings that a PSP-1000 needs (optimized assets, original movies)'
$assets = 'Optimize assets for PSP (required for PSP-1000)'
$vbf = 'C:\Spiele\FFX_Data.vbf'
$iso = 'C:\Spiele\FFX ' + [char]0xE4 + ' & 1.iso'

Start-Tool $one
Test-That 'the first start writes preptool.json, and its copy' ((Test-Path "$one\preptool.json") -and (Test-Path "$Work\appdata\OpenSpira PSP\preptool.json"))
Test-That 'the latest version is the one that was unpacked beside it' ((Get-Text) -match 'Latest version: 0.1.0 of 2026-12-25 10:00') (Get-Text)
(Get-Named 'Install latest OpenSpira only').GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
Start-Sleep -Milliseconds 300
Test-That 'without a folder it asks for one' ((Get-Text) -match 'Choose the memory stick or a folder first' -and -not (Get-Dialog)) (Get-Text)
$b = Get-Boxes
$b[0].GetCurrentPattern($V).SetValue($iso)
$b[1].GetCurrentPattern($V).SetValue($stick)
Set-Tick $category
(Get-Boxes)[2].GetCurrentPattern($V).SetValue('Homebrew')
Set-Tick 'Compare every byte of game data that is already there (slow)'
Start-Sleep -Milliseconds 700
Test-That 'not installed yet' ((Get-Text) -match 'Not installed yet') (Get-Text)
(Get-Named 'Install latest OpenSpira only').GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
for ($n = 0; $n -lt 50 -and (Get-Text) -notmatch 'Done\.'; $n++) { Start-Sleep -Milliseconds 100 }
$to = "$stick\PSP\GAME\Homebrew\OPENSPIRA"
$said = Close-Dialog
Test-That 'a dialog tells that OpenSpira is installed, and where' ($said -match 'OpenSpira is installed\.' -and $said -match '2026-12-25 10:00' -and $said.Contains($to) -and -not (Get-Dialog)) $said
Test-That 'only OpenSpira is installed, the latest one' ((Get-Content "$to\OpenSpira.prx" -Raw) -eq 'OpenSpira.prx new' -and -not (Get-ChildItem "$to\Gamedata")) (Get-Value (Get-Boxes)[4])
Test-That 'and it says so' ((Get-Text) -match '10:00, installed') (Get-Text)
if ($Picture) {
    Save-Picture $p.MainWindowHandle $Picture
}
(Get-Named 'Start').GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() # its disc image does not exist
$said = Close-Dialog
Test-That 'a dialog tells that Start did not work, and why' ($said -match 'It did not work\.' -and $said -match 'FFX . & 1\.iso') $said
Set-Tick 'Prepare PS2 game data'
(Get-Boxes)[0].GetCurrentPattern($V).SetValue('')
(Get-Named 'Start').GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
$said = Close-Dialog
Test-That 'a dialog tells that Start is through' ($said -match 'Everything is copied\.' -and $said.Contains($to)) $said
Set-Tick 'Prepare PS2 game data'
(Get-Boxes)[0].GetCurrentPattern($V).SetValue($iso)
Set-Tick $movies
(Get-Boxes)[3].GetCurrentPattern($V).SetValue($vbf)
Start-Sleep -Milliseconds 700
Stop-Tool
$j = Read-Json "$one\preptool.json"
Test-That 'the file has the paths and ticks' ($j.iso -eq $iso -and $j.target -eq $stick -and $j.category -eq 'Homebrew' -and $j.gameData -and $j.hdMovies -and $j.vbf -eq $vbf -and $j.originalMovies -and $null -eq $j.PSObject.Properties['ps2Movies'] -and $j.everyByte -and $null -eq $j.videoKbit) ($j | Out-String)

Start-Tool $one
$b = Get-Boxes
Test-That 'the next start has them again' ((Get-Value $b[0]) -eq $iso -and (Get-Value $b[1]) -eq $stick -and (Get-Value $b[2]) -eq 'Homebrew' -and (Test-Tick $category) -and (Test-Tick $movies) -and (Get-Value $b[3]) -eq $vbf -and (Test-Tick 'Compare every byte of game data that is already there (slow)')) (Get-Text)
Stop-Tool

# the PSP-1000 mode has settings of its own, but not for the HD movies
Start-Tool $one
Set-Tick $originals
Set-Tick $mode
Test-That 'the PSP-1000 mode sets the original movies and the optimized assets' ((Test-Tick $originals) -and -not (Test-Enabled $originals) -and (Test-Tick $assets) -and -not (Test-Enabled $assets))
Test-That 'the HD movies stay free and as they were' ((Test-Tick $movies) -and (Test-Enabled $movies) -and (Get-Boxes)[3].Current.IsEnabled)
if ($Picture) { Save-Picture $p.MainWindowHandle ([IO.Path]::ChangeExtension($Picture, 'mode.png')) }
Set-Tick $movies
Start-Sleep -Milliseconds 700
Stop-Tool
$j = Read-Json "$one\preptool.json"
Test-That 'the file keeps the settings without the mode' ($j.psp1000 -and -not $j.originalMovies -and -not $j.optimize -and -not $j.hdMovies) ($j | Out-String)
Start-Tool $one
Test-That 'the mode is there again, the HD movies as chosen in it' ((Test-Tick $mode) -and (Test-Tick $originals) -and -not (Test-Tick $movies) -and (Test-Enabled $movies))
Set-Tick $movies
Set-Tick $mode
Test-That 'without the mode the own settings are back, the HD movies stay' (-not (Test-Tick $originals) -and (Test-Enabled $originals) -and -not (Test-Tick $assets) -and (Test-Tick $movies))
Set-Tick $originals
Start-Sleep -Milliseconds 700
Stop-Tool

# of a version that also converted the disc's movies
$text = [IO.File]::ReadAllText("$one\preptool.json") -replace '"hdMovies"', "`"ps2Movies`": true,`n  `"hdMovies`""
[IO.File]::WriteAllText("$one\preptool.json", $text)
Start-Tool $one
Test-That 'a file with the setting for PS2 movies is read' ((Get-Value (Get-Boxes)[0]) -eq $iso -and (Test-Tick $movies) -and -not (Test-Path "$one\preptool.unreadable.json") -and $text -match 'ps2Movies')
Set-Tick $movies
Start-Sleep -Milliseconds 700
Stop-Tool
Test-That 'and written without it' ([IO.File]::ReadAllText("$one\preptool.json") -notmatch 'ps2Movies')

Start-Tool $one
$several = if ($Images) { $Images -split ';' } else { $iso, 'C:\Spiele\second one.iso' }
(Get-Boxes)[0].GetCurrentPattern($V).SetValue(($several | ForEach-Object { "`"$_`"" }) -join ' ')
Start-Sleep -Milliseconds 1500
Test-That 'several disc images are listed' ((Get-Text) -match "$($several.Count) discs, one after the other: ") (Get-Text)
if ($Picture) { Save-Picture $p.MainWindowHandle ([IO.Path]::ChangeExtension($Picture, 'discs.png')) }
Stop-Tool
$j = Read-Json "$one\preptool.json"
Test-That 'and remembered' ($j.iso -eq $several[0] -and @($j.moreIsos).Count -eq $several.Count - 1 -and $j.moreIsos[0] -eq $several[1]) ($j | Out-String)
Start-Tool $one
Test-That 'the next start has all of them' ((Get-Value (Get-Boxes)[0]) -eq (($several | ForEach-Object { "`"$_`"" }) -join ' ')) (Get-Value (Get-Boxes)[0])
(Get-Boxes)[0].GetCurrentPattern($V).SetValue($iso)
Start-Sleep -Milliseconds 700
Stop-Tool

Rename-Item "$stick" 'away' # the PSP is not connected
Start-Tool $one
Stop-Tool
Test-That 'without the memory stick the category stays remembered' ((Read-Json "$one\preptool.json").category -eq 'Homebrew')
Rename-Item "$Work\away" 'stick'
Remove-Item -Recurse $to # a new stick with this category, without OpenSpira
Start-Tool $one
Test-That 'and is chosen when it is there again' ((Test-Tick $category) -and (Get-Value (Get-Boxes)[2]) -eq 'Homebrew') (Get-Text)
Stop-Tool

$text = [IO.File]::ReadAllText("$one\preptool.json") -replace '"videoKbit": null', '"videoKbit": 2000' -replace '"audioKbit": null', '"audioKbit": 9999' -replace '"target": "[^"]*"', '"target": "Q:\\"'
[IO.File]::WriteAllText("$one\preptool.json", $text)
Start-Tool $one
Test-That 'rates from the file, never more than possible' ((Get-Text) -match '2000 kbit/s video, 320 kbit/s audio') (Get-Text)
Test-That 'a drive that is not there' ((Get-Text) -match 'Q:\\ is not there. Connect the PSP') (Get-Text)
Stop-Tool
Start-Tool $three
Test-That 'a new version in a folder of its own knows them, too' ((Get-Value (Get-Boxes)[0]) -eq $iso -and (Get-Text) -match '2000 kbit/s') (Get-Text)
Stop-Tool

[IO.File]::WriteAllText("$one\preptool.json", '{ "iso": "C:\Spiele\x.iso" }')
Start-Tool $one
Test-That 'a file that cannot be read is kept, the copy is taken' ((Test-Path "$one\preptool.unreadable.json") -and (Get-Value (Get-Boxes)[0]) -eq $iso -and (Get-Value (Get-Boxes)[4]) -match 'cannot be read \(line 1\)') (Get-Value (Get-Boxes)[4])
Stop-Tool
foreach ($d in $one, "$Work\OpenSpira-PSP-0.1.0-2", $three, $stick, "$Work\appdata") { Remove-Item -Recurse -Force $d }
if ($bad) { "$bad WRONG"; exit 1 } else { 'all right' }
