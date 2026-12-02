# Erethea: checks the integrated title bar of the editor on a real Windows desktop.
#
# Runs the project manager and the editor, and checks that:
# - the system title bar is gone, but the window keeps its resize borders and
#   the styles that Aero Snap needs;
# - the top edge resizes the window and the rest of the title bar is client area;
# - dragging the title bar to the left edge of the screen snaps the window to
#   the left half (compared with a native window, which shows if the desktop
#   snaps at all);
# - a maximized window covers the work area exactly;
# - the editor's minimize, maximize and close buttons work, and Windows knows
#   where the maximize button is, to show the snap layouts;
# - the editor and the project manager keep the executable's icon, with its
#   16 px drawing, while games get their icon from the engine;
# - the executable's icon is erethea/branding/erethea.ico, with a transparent
#   background, also as Explorer shows it;
# - a game with `display/window/erethea/modern_title_bar` on gets the same
#   window (no system title bar, resize borders, maximize), and closes from
#   its own button; with the setting off, it keeps the system title bar, as in
#   Godot.
#
# Screenshots of every step are saved in -OutDir.

param(
	[Parameter(Mandatory = $true)][string]$Editor,
	[Parameter(Mandatory = $true)][string]$Project,
	[Parameter(Mandatory = $true)][string]$OutDir,
	[string]$GameProject = "",
	# Sysinternals ProcDump. When given, it watches the editor and writes a full
	# dump (MiniPlus) to $OutDir/dumps if it dies of an exception, including the fast fails
	# (0xC0000409) that the engine's crash handler never sees.
	[string]$ProcDump = ""
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class Win {
	[StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
	[StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
	[StructLayout(LayoutKind.Sequential)] public struct MONITORINFO { public int cbSize; public RECT rcMonitor; public RECT rcWork; public uint dwFlags; }

	[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
	[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
	[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT rect);
	[DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT point);
	[DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
	[DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
	[DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr hWnd);
	[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
	[DllImport("user32.dll")] public static extern bool IsWindow(IntPtr hWnd);
	[DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr hWnd, int index);
	[DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
	[DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int w, int h, uint flags);
	[DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
	[DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
	[DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
	[DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr hWnd, uint flags);
	[DllImport("user32.dll")] public static extern bool GetMonitorInfo(IntPtr monitor, ref MONITORINFO info);
	[DllImport("user32.dll")] public static extern bool SystemParametersInfo(uint action, uint param, ref int value, uint winIni);
	[DllImport("user32.dll")] public static extern bool SystemParametersInfo(uint action, uint param, IntPtr value, uint winIni);
	[DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr hWnd, int attribute, out RECT rect, int size);
	[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
	[DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr hWnd, uint cmd);
	[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint processId);
	[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr hWnd, System.Text.StringBuilder text, int count);
	public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
	[DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr lParam);
	[DllImport("user32.dll", EntryPoint = "GetClassLongPtrW")] public static extern IntPtr GetClassLongPtr(IntPtr hWnd, int index);
	[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr LoadImage(IntPtr instance, string name, uint type, int cx, int cy, uint flags);
	[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
	[DllImport("kernel32.dll")] public static extern bool FreeLibrary(IntPtr module);

	// The top-level windows of a process, front to back.
	public static IntPtr[] ProcessWindows(uint processId) {
		var windows = new System.Collections.Generic.List<IntPtr>();
		EnumWindows((hWnd, lParam) => {
			uint owner;
			GetWindowThreadProcessId(hWnd, out owner);
			if (owner == processId) {
				windows.Add(hWnd);
			}
			return true;
		}, IntPtr.Zero);
		return windows.ToArray();
	}

	public static string WindowTitle(IntPtr hWnd) {
		var text = new System.Text.StringBuilder(512);
		GetWindowText(hWnd, text, text.Capacity);
		return text.ToString();
	}

	public static IntPtr MakePoint(int x, int y) {
		return (IntPtr)((y << 16) | (x & 0xFFFF));
	}
}
"@

[void][Win]::SetProcessDPIAware()
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$WM_GETICON = 0x007F
$ICON_SMALL = 0
$ICON_BIG = 1
$GCLP_HICONSM = -34
$WS_CAPTION = 0x00C00000
$WS_THICKFRAME = 0x00040000
$WM_NCHITTEST = 0x0084
$HTCLIENT = 1
$HTMAXBUTTON = 9
$HTTOP = 12
$HTTOPLEFT = 13
$HTTOPRIGHT = 14
$SW_MAXIMIZE = 3
$SW_RESTORE = 9
$DWMWA_EXTENDED_FRAME_BOUNDS = 9
$MOUSEEVENTF_LEFTDOWN = 0x0002
$MOUSEEVENTF_LEFTUP = 0x0004

$script:failures = 0
$script:step = 0

# The artifact isn't always reachable, so the end of each log goes to the
# job's output too.
function Write-LogTails {
	foreach ($log in Get-ChildItem -Path $OutDir -Filter "*.log") {
		Write-Output "----- $($log.Name) (last 40 lines) -----"
		Get-Content $log.FullName -Tail 40
	}
}

# Windows records the module and the offset of a crash that the engine's own
# crash handler doesn't see (such as a fast fail, code 0xC0000409).
# Windows Error Reporting writes these events a few seconds after the crash, so
# wait for them a while: looking right away found none (23/11).
function Write-CrashEvents {
	$since = (Get-Date).AddMinutes(-30)
	$deadline = (Get-Date).AddSeconds(30)
	do {
		$events = @(Get-WinEvent -FilterHashtable @{ LogName = "Application"; Id = 1000, 1001, 1026; StartTime = $since } -ErrorAction SilentlyContinue |
				Where-Object { $_.Message -match "erethea" })
		if ($events.Count -gt 0) {
			break
		}
		Start-Sleep -Seconds 2
	} while ((Get-Date) -lt $deadline)
	if ($events.Count -eq 0) {
		Write-Output "----- No Windows crash events for the engine -----"
	}
	foreach ($entry in $events) {
		Write-Output "----- Windows event $($entry.Id) at $($entry.TimeCreated) -----"
		Write-Output $entry.Message
	}
	# Minidumps, when the workflow asks Windows for them (LocalDumps).
	$dumps = Join-Path $OutDir "dumps"
	if (Test-Path $dumps) {
		foreach ($dump in Get-ChildItem -Path $dumps -Filter "*.dmp") {
			Write-Output "----- Crash dump: $($dump.Name), $($dump.Length) bytes, in the artifact -----"
		}
	}
}

# A step that can't go on (such as an engine that exits early) stops the
# test; the logs still go to the output.
trap {
	Write-Output "ERROR $_"
	Write-Output $_.InvocationInfo.PositionMessage
	Write-LogTails
	Write-CrashEvents
	Write-Output "Screenshots and logs: $OutDir"
	exit 1
}

function Check([string]$name, [bool]$ok, [string]$details = "") {
	if ($ok) {
		Write-Output "PASS  $name $details"
	} else {
		Write-Output "FAIL  $name $details"
		$script:failures++
	}
}

function Save-Screenshot([string]$name) {
	$script:step++
	$bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
	$bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
	$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
	$graphics.CopyFromScreen($bounds.Location, [System.Drawing.Point]::Empty, $bounds.Size)
	$file = Join-Path $OutDir ("{0:D2}-{1}.png" -f $script:step, $name)
	$bitmap.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
	$graphics.Dispose()
	$bitmap.Dispose()
}

function Get-Rect([IntPtr]$hwnd) {
	$r = New-Object Win+RECT
	[void][Win]::GetWindowRect($hwnd, [ref]$r)
	return $r
}

function Get-FrameRect([IntPtr]$hwnd) {
	$r = New-Object Win+RECT
	[void][Win]::DwmGetWindowAttribute($hwnd, $DWMWA_EXTENDED_FRAME_BOUNDS, [ref]$r, 16)
	return $r
}

function Get-ClientScreenRect([IntPtr]$hwnd) {
	$c = New-Object Win+RECT
	[void][Win]::GetClientRect($hwnd, [ref]$c)
	$p = New-Object Win+POINT
	[void][Win]::ClientToScreen($hwnd, [ref]$p)
	$r = New-Object Win+RECT
	$r.Left = $p.X; $r.Top = $p.Y; $r.Right = $p.X + $c.Right; $r.Bottom = $p.Y + $c.Bottom
	return $r
}

function Get-WorkArea([IntPtr]$hwnd) {
	$info = New-Object Win+MONITORINFO
	$info.cbSize = [System.Runtime.InteropServices.Marshal]::SizeOf($info)
	$monitor = [Win]::MonitorFromWindow($hwnd, 2)
	[void][Win]::GetMonitorInfo($monitor, [ref]$info)
	return $info.rcWork
}

function Format-Rect($r) {
	return "($($r.Left), $($r.Top), $($r.Right), $($r.Bottom))"
}

function Hit-Test([IntPtr]$hwnd, [int]$x, [int]$y) {
	return [int]([Win]::SendMessage($hwnd, $WM_NCHITTEST, [IntPtr]::Zero, [Win]::MakePoint($x, $y)).ToInt64())
}

function Press-Escape {
	# Dismisses Snap Assist, if Windows shows it after a snap.
	[Win]::keybd_event(0x1B, 0, 0, [UIntPtr]::Zero)
	[Win]::keybd_event(0x1B, 0, 2, [UIntPtr]::Zero)
	Start-Sleep -Milliseconds 500
}

function Move-Mouse([int]$x, [int]$y) {
	# Absolute move through the input queue, like a real mouse.
	$bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
	$ax = [int]($x * 65535 / ($bounds.Width - 1))
	$ay = [int]($y * 65535 / ($bounds.Height - 1))
	[Win]::mouse_event(0x8001, $ax, $ay, 0, [UIntPtr]::Zero) # MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE
}

function Click([int]$x, [int]$y) {
	Move-Mouse $x $y
	Start-Sleep -Milliseconds 300
	[Win]::mouse_event($MOUSEEVENTF_LEFTDOWN, 0, 0, 0, [UIntPtr]::Zero)
	Start-Sleep -Milliseconds 100
	[Win]::mouse_event($MOUSEEVENTF_LEFTUP, 0, 0, 0, [UIntPtr]::Zero)
	Start-Sleep -Milliseconds 300
}

function Drag([int]$x1, [int]$y1, [int]$x2, [int]$y2) {
	Move-Mouse $x1 $y1
	Start-Sleep -Milliseconds 300
	[Win]::mouse_event($MOUSEEVENTF_LEFTDOWN, 0, 0, 0, [UIntPtr]::Zero)
	# Give the engine time to receive the click and start the move loop.
	Start-Sleep -Milliseconds 800
	$steps = 30
	for ($i = 1; $i -le $steps; $i++) {
		$x = [int]($x1 + ($x2 - $x1) * $i / $steps)
		$y = [int]($y1 + ($y2 - $y1) * $i / $steps)
		Move-Mouse $x $y
		Start-Sleep -Milliseconds 30
	}
	Start-Sleep -Milliseconds 800
	[Win]::mouse_event($MOUSEEVENTF_LEFTUP, 0, 0, 0, [UIntPtr]::Zero)
	Start-Sleep -Milliseconds 1500
}

function Wait-MainWindow($process, [int]$timeoutSeconds) {
	$deadline = (Get-Date).AddSeconds($timeoutSeconds)
	while ((Get-Date) -lt $deadline) {
		if ($process.HasExited) {
			throw "The process exited with code $($process.ExitCode) before showing a window."
		}
		$process.Refresh()
		if ($process.MainWindowHandle -ne [IntPtr]::Zero) {
			return $process.MainWindowHandle
		}
		Start-Sleep -Milliseconds 500
	}
	throw "No window after $timeoutSeconds seconds."
}

# Lists the top-level windows of a process, to tell them apart in the log.
function Write-ProcessWindows($process) {
	foreach ($hwnd in [Win]::ProcessWindows([uint32]$process.Id)) {
		Write-Host ("      window {0}: `"{1}`", visible: {2}, owner: {3}" -f $hwnd, [Win]::WindowTitle($hwnd), [Win]::IsWindowVisible($hwnd), [Win]::GetWindow($hwnd, 4)) # GW_OWNER
	}
}

# The editor's main window: the visible one with the project's name in its
# title. While the editor starts, it shows other windows too (such as the
# progress of the first import), and the first one isn't always the one that
# stays.
function Wait-EditorWindow($process, [string]$projectName, [int]$timeoutSeconds) {
	$deadline = (Get-Date).AddSeconds($timeoutSeconds)
	while ((Get-Date) -lt $deadline) {
		if ($process.HasExited) {
			throw "The editor exited with code $($process.ExitCode) before showing its window."
		}
		foreach ($hwnd in [Win]::ProcessWindows([uint32]$process.Id)) {
			if ([Win]::IsWindowVisible($hwnd) -and [Win]::WindowTitle($hwnd).Contains($projectName)) {
				return $hwnd
			}
		}
		Start-Sleep -Milliseconds 500
	}
	Write-ProcessWindows $process
	throw "No editor window with `"$projectName`" in its title after $timeoutSeconds seconds."
}

# Whether the window has no caption. A maximized window has its borders
# outside of the screen (the editor starts maximized), so its client area is
# compared with the work area instead.
function Test-Extended([IntPtr]$hwnd) {
	$c = Get-ClientScreenRect $hwnd
	if ([Win]::IsZoomed($hwnd)) {
		return $c.Top -eq (Get-WorkArea $hwnd).Top
	}
	return $c.Top -eq (Get-Rect $hwnd).Top
}

# Waits until the window has no caption (the editor sets the flag after loading).
function Wait-Extended([IntPtr]$hwnd, [int]$timeoutSeconds) {
	$deadline = (Get-Date).AddSeconds($timeoutSeconds)
	while ((Get-Date) -lt $deadline) {
		if (Test-Extended $hwnd) {
			return $true
		}
		Start-Sleep -Milliseconds 500
	}
	Write-Host "      window $(Format-Rect (Get-Rect $hwnd)), client $(Format-Rect (Get-ClientScreenRect $hwnd)), work area $(Format-Rect (Get-WorkArea $hwnd)), maximized $([Win]::IsZoomed($hwnd))"
	return $false
}

function Near([int]$a, [int]$b, [int]$tolerance = 2) {
	return [Math]::Abs($a - $b) -le $tolerance
}

function Test-SnapLeft([IntPtr]$hwnd, [int]$grabX, [int]$grabY, [string]$name) {
	$work = Get-WorkArea $hwnd
	Drag $grabX $grabY ($work.Left + 1) $grabY
	Save-Screenshot "$name-snap-left"
	$f = Get-FrameRect $hwnd
	$halfRight = $work.Left + [int](($work.Right - $work.Left) / 2)
	$snapped = (Near $f.Left $work.Left) -and (Near $f.Top $work.Top) -and (Near $f.Bottom $work.Bottom) -and (Near $f.Right $halfRight 16)
	return @{ Snapped = $snapped; Details = "frame $(Format-Rect $f), work area $(Format-Rect $work)" }
}

function Start-Engine([string[]]$arguments, [string]$name) {
	$log = Join-Path $OutDir "$name.log"
	$process = Start-Process -FilePath $Editor -ArgumentList $arguments -PassThru `
		-RedirectStandardOutput $log -RedirectStandardError (Join-Path $OutDir "$name.err.log")
	if ($ProcDump -ne "" -and $name -eq "editor") {
		$dumps = Join-Path $OutDir "dumps"
		New-Item -ItemType Directory -Force -Path $dumps | Out-Null
		# -e: on an unhandled (second chance) exception, which is how a fast fail
		# reaches a debugger. ProcDump ends with the process.
		[void](Start-Process -FilePath $ProcDump -ArgumentList "-accepteula", "-mp", "-e", $process.Id, $dumps -PassThru -WindowStyle Hidden `
				-RedirectStandardOutput (Join-Path $OutDir "procdump-$name.log") -RedirectStandardError (Join-Path $OutDir "procdump-$name.err.log"))
	}
	return $process
}

# Restores the window and gives it a known size, with the client area starting
# at the given offset from the top left corner of the work area. The editor has
# a minimum size, so it may stay larger than asked.
function Place-Window([IntPtr]$hwnd, [int]$offset = 60) {
	[void][Win]::ShowWindow($hwnd, $SW_RESTORE)
	Start-Sleep -Milliseconds 500
	$work = Get-WorkArea $hwnd
	$w = Get-Rect $hwnd
	$c = Get-ClientScreenRect $hwnd
	$borderLeft = $c.Left - $w.Left
	$borderTop = $c.Top - $w.Top
	$width = [int](($work.Right - $work.Left) * 0.7)
	$height = [int](($work.Bottom - $work.Top) * 0.7)
	[void][Win]::SetWindowPos($hwnd, [IntPtr]::Zero, $work.Left + $offset - $borderLeft, $work.Top + $offset - $borderTop, $width, $height, 0x0004)
	[void][Win]::SetForegroundWindow($hwnd)
	Start-Sleep -Milliseconds 1500
	Write-Output "      $(Format-Rect (Get-ClientScreenRect $hwnd)) client area after placing the window"
}

function Test-TitleBar([IntPtr]$hwnd, [string]$name) {
	$style = [Win]::GetWindowLong($hwnd, -16)
	Check "$name keeps WS_CAPTION and WS_THICKFRAME (needed by Aero Snap)" ((($style -band $WS_CAPTION) -eq $WS_CAPTION) -and (($style -band $WS_THICKFRAME) -eq $WS_THICKFRAME)) ("style=0x{0:X8}" -f $style)

	$w = Get-Rect $hwnd
	$c = Get-ClientScreenRect $hwnd
	$f = Get-FrameRect $hwnd
	Check "$name has no system title bar" ($c.Top -eq $w.Top) "window $(Format-Rect $w), client $(Format-Rect $c)"
	Check "$name keeps the side resize borders" (($c.Left - $w.Left) -gt 0) "left border $($c.Left - $w.Left) px"
	Check "$name visible frame starts at the client area" (Near $f.Top $c.Top 1) "frame $(Format-Rect $f)"

	$midX = [int](($c.Left + $c.Right) / 2)
	$hitTop = Hit-Test $hwnd $midX ($c.Top + 2)
	$hitTopLeft = Hit-Test $hwnd ($c.Left + 2) ($c.Top + 2)
	$hitTopRight = Hit-Test $hwnd ($c.Right - 3) ($c.Top + 2)
	$hitTitle = Hit-Test $hwnd $midX ($c.Top + 20)
	Check "$name top edge resizes" ($hitTop -eq $HTTOP) "hit=$hitTop"
	Check "$name top left corner resizes" ($hitTopLeft -eq $HTTOPLEFT) "hit=$hitTopLeft"
	Check "$name top right corner resizes" ($hitTopRight -eq $HTTOPRIGHT) "hit=$hitTopRight"
	Check "$name title bar is client area" ($hitTitle -eq $HTCLIENT) "hit=$hitTitle"
}

function Test-Maximize([IntPtr]$hwnd, [string]$name) {
	[void][Win]::ShowWindow($hwnd, $SW_MAXIMIZE)
	Start-Sleep -Milliseconds 2000
	Save-Screenshot "$name-maximized"
	$c = Get-ClientScreenRect $hwnd
	$work = Get-WorkArea $hwnd
	$exact = ($c.Left -eq $work.Left) -and ($c.Top -eq $work.Top) -and ($c.Right -eq $work.Right) -and ($c.Bottom -eq $work.Bottom)
	Check "$name maximized covers the work area exactly" ([Win]::IsZoomed($hwnd) -and $exact) "client $(Format-Rect $c), work area $(Format-Rect $work)"
	$hit = Hit-Test $hwnd ([int](($c.Left + $c.Right) / 2)) ($c.Top + 1)
	Check "$name maximized top edge is client area" ($hit -eq $HTCLIENT) "hit=$hit"

	[void][Win]::ShowWindow($hwnd, $SW_RESTORE)
	Start-Sleep -Milliseconds 1500
	$w = Get-Rect $hwnd
	$c = Get-ClientScreenRect $hwnd
	Check "$name restored has no system title bar" ((-not [Win]::IsZoomed($hwnd)) -and ($c.Top -eq $w.Top)) "window $(Format-Rect $w), client $(Format-Rect $c)"
}

# Positions of the caption buttons drawn by the editor (46 px wide at 100%,
# at the end of the title bar, which has a 4 px margin).
function Get-ButtonPoint([IntPtr]$hwnd, [int]$index) {
	$c = Get-ClientScreenRect $hwnd
	$x = $c.Right - 4 - 23 - 46 * $index
	return @{ X = $x; Y = $c.Top + 20 }
}

# The editor's title bar is wider than the window placed here, so this also
# checks that the buttons stay inside a window too small for its title bar.
function Test-Buttons([IntPtr]$hwnd, $process, [string]$name) {
	Place-Window $hwnd 0
	$p = Get-ButtonPoint $hwnd 1
	$hit = Hit-Test $hwnd $p.X $p.Y
	Check "$name maximize button is reported to Windows for the snap layouts" ($hit -eq $HTMAXBUTTON) "hit=$hit"
	$hitMinimize = Hit-Test $hwnd (Get-ButtonPoint $hwnd 2).X $p.Y
	Check "$name minimize button is client area" ($hitMinimize -eq $HTCLIENT) "hit=$hitMinimize"

	# Hover: the button must still highlight, and Windows 11 may show its snap layouts.
	Move-Mouse $p.X $p.Y
	Start-Sleep -Milliseconds 2500
	Save-Screenshot "$name-maximize-hover"
	Move-Mouse ($p.X - 200) ($p.Y + 200)
	Start-Sleep -Milliseconds 800

	Click $p.X $p.Y
	Start-Sleep -Milliseconds 1500
	Save-Screenshot "$name-maximize-button"
	Check "$name maximize button maximizes" ([Win]::IsZoomed($hwnd))

	$p = Get-ButtonPoint $hwnd 1
	Click $p.X $p.Y
	Start-Sleep -Milliseconds 1500
	Check "$name maximize button restores" (-not [Win]::IsZoomed($hwnd))

	$p = Get-ButtonPoint $hwnd 2
	Click $p.X $p.Y
	Start-Sleep -Milliseconds 1500
	Check "$name minimize button minimizes" ([Win]::IsIconic($hwnd))
	[void][Win]::ShowWindow($hwnd, $SW_RESTORE)
	Start-Sleep -Milliseconds 1500

	# Throw the mouse into the top right corner of the maximized window.
	[void][Win]::ShowWindow($hwnd, $SW_MAXIMIZE)
	Start-Sleep -Milliseconds 1500
	[void][Win]::SetForegroundWindow($hwnd)
	$c = Get-ClientScreenRect $hwnd
	Click ($c.Right - 1) $c.Top
	$exited = $process.WaitForExit(30000)
	Check "$name close button in the screen corner closes the window" $exited
}

# The window's icon. The editor and the project manager keep the icon of the
# executable, so Windows picks the drawing made for each size (16 px in the
# title bar and the Alt+Tab list) instead of shrinking the engine's 128 px app
# icon. Games still get their icon from the engine (their project's icon).
function Get-IconPixels([IntPtr]$icon, [string]$saveAs) {
	$bitmap = [System.Drawing.Icon]::FromHandle($icon).ToBitmap()
	$big = New-Object System.Drawing.Bitmap ($bitmap.Width * 8), ($bitmap.Height * 8)
	$g = [System.Drawing.Graphics]::FromImage($big)
	$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
	$g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
	$g.DrawImage($bitmap, 0, 0, $big.Width, $big.Height)
	$g.Dispose()
	$big.Save((Join-Path $OutDir "$saveAs.png"), [System.Drawing.Imaging.ImageFormat]::Png)
	$big.Dispose()
	$pixels = New-Object System.Collections.Generic.List[int]
	for ($y = 0; $y -lt $bitmap.Height; $y++) {
		for ($x = 0; $x -lt $bitmap.Width; $x++) {
			$pixels.Add($bitmap.GetPixel($x, $y).ToArgb())
		}
	}
	return @{ Width = $bitmap.Width; Height = $bitmap.Height; Pixels = $pixels }
}

function Test-WindowIcon([IntPtr]$hwnd, [string]$name, [bool]$executableIcon) {
	$set = [Win]::SendMessage($hwnd, $WM_GETICON, [IntPtr]$ICON_BIG, [IntPtr]::Zero)
	if (-not $executableIcon) {
		Check "$name gets its icon from the engine" ($set -ne [IntPtr]::Zero)
		return
	}
	Check "$name keeps the executable's icon" ($set -eq [IntPtr]::Zero) "WM_GETICON returned $set"
	$small = [Win]::GetClassLongPtr($hwnd, $GCLP_HICONSM)
	Check "$name has a small icon" ($small -ne [IntPtr]::Zero)
	if ($small -eq [IntPtr]::Zero) {
		return
	}
	# The 16 px drawing in the executable (GODOT_ICON in platform/windows/godot_res.rc).
	$module = [Win]::LoadLibraryEx($Editor, [IntPtr]::Zero, 0x22) # LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE
	$window = Get-IconPixels $small "$($name.ToLower() -replace ' ', '-')-icon-small"
	$expected = [Win]::LoadImage($module, "GODOT_ICON", 1, $window.Width, $window.Height, 0) # IMAGE_ICON
	Check "$name finds its icon in the executable" ($expected -ne [IntPtr]::Zero)
	if ($expected -ne [IntPtr]::Zero) {
		$drawing = Get-IconPixels $expected "executable-icon-$($window.Width)px"
		$same = ($window.Width -eq $drawing.Width) -and (-not (Compare-Object $window.Pixels $drawing.Pixels -SyncWindow 0))
		Check "$name's small icon is the executable's $($window.Width) px drawing" $same "window icon $($window.Width)x$($window.Height)"
	}
	[void][Win]::FreeLibrary($module)
}

# The executable's own icon, which Windows shows for the file, on shortcuts, in
# the taskbar and in the installer: the drawings of erethea/branding/erethea.ico,
# the mascot alone on a transparent background (no tile behind it), like Godot's.
function Test-ExecutableIcon {
	$ico = (Resolve-Path (Join-Path $PSScriptRoot "..\..\branding\erethea.ico")).Path
	$module = [Win]::LoadLibraryEx($Editor, [IntPtr]::Zero, 0x22) # LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE
	foreach ($size in 16, 24, 32, 48, 256) {
		$fromExe = [Win]::LoadImage($module, "GODOT_ICON", 1, $size, $size, 0) # IMAGE_ICON
		$fromFile = [Win]::LoadImage([IntPtr]::Zero, $ico, 1, $size, $size, 0x10) # LR_LOADFROMFILE
		Check "The executable has a $size px icon" ($fromExe -ne [IntPtr]::Zero)
		if (($fromExe -eq [IntPtr]::Zero) -or ($fromFile -eq [IntPtr]::Zero)) {
			continue
		}
		$exe = Get-IconPixels $fromExe "executable-icon-$size-px"
		$branding = Get-IconPixels $fromFile "branding-icon-$size-px"
		$same = ($exe.Width -eq $branding.Width) -and (-not (Compare-Object $exe.Pixels $branding.Pixels -SyncWindow 0))
		Check "The executable's $size px icon is the one in erethea/branding/erethea.ico" $same "$($exe.Width)x$($exe.Height)"
		$cornerAlpha = ($exe.Pixels[0] -shr 24) -band 0xFF
		Check "The executable's $size px icon has a transparent background" ($cornerAlpha -eq 0) "corner alpha $cornerAlpha"
	}
	[void][Win]::FreeLibrary($module)
	# The icon Explorer shows for the file.
	$shell = [System.Drawing.Icon]::ExtractAssociatedIcon($Editor)
	$shown = Get-IconPixels $shell.Handle "explorer-icon"
	$fromFile = [Win]::LoadImage([IntPtr]::Zero, $ico, 1, $shown.Width, $shown.Height, 0x10) # LR_LOADFROMFILE
	$expected = Get-IconPixels $fromFile "branding-icon-explorer-size"
	$same = ($shown.Width -eq $expected.Width) -and (-not (Compare-Object $shown.Pixels $expected.Pixels -SyncWindow 0))
	Check "Explorer shows the executable with the $($shown.Width) px drawing of erethea.ico" $same
}

# Snapping on this desktop, with a native window as a reference.
$arranging = 0
[void][Win]::SystemParametersInfo(0x0082, 0, [ref]$arranging, 0) # SPI_GETWINARRANGING
if ($arranging -eq 0) {
	Write-Output "Window arranging is off on this desktop, turning it on."
	[void][Win]::SystemParametersInfo(0x0083, 1, [IntPtr]::Zero, 0) # SPI_SETWINARRANGING
}
$formScript = "Add-Type -AssemblyName System.Windows.Forms; `$f = New-Object System.Windows.Forms.Form; `$f.Text = 'Snap reference'; [System.Windows.Forms.Application]::Run(`$f)"
$reference = Start-Process powershell.exe -ArgumentList "-NoProfile", "-Command", $formScript -PassThru
$referenceHwnd = Wait-MainWindow $reference 60
Place-Window $referenceHwnd
$rf = Get-FrameRect $referenceHwnd
$referenceSnap = Test-SnapLeft $referenceHwnd ([int](($rf.Left + $rf.Right) / 2)) ($rf.Top + 12) "reference"
Write-Output "      A native window snapped to the left half: $($referenceSnap.Snapped), $($referenceSnap.Details)"
Stop-Process -Id $reference.Id -Force -ErrorAction SilentlyContinue
Press-Escape

$renderer = @("--rendering-method", "gl_compatibility", "--rendering-driver", "opengl3_angle")

Test-ExecutableIcon

# Project manager.
$pm = Start-Engine (@("--project-manager") + $renderer) "project-manager"
$pmHwnd = Wait-MainWindow $pm 120
Check "Project manager extends to the title" (Wait-Extended $pmHwnd 60)
Test-WindowIcon $pmHwnd "Project manager" $true
Place-Window $pmHwnd
Save-Screenshot "project-manager"
Test-TitleBar $pmHwnd "Project manager"
Test-Maximize $pmHwnd "Project manager"

Place-Window $pmHwnd
$c = Get-ClientScreenRect $pmHwnd
# An empty spot of the title bar, between the logo and the centered tabs.
$snap = Test-SnapLeft $pmHwnd ($c.Left + [int](($c.Right - $c.Left) * 0.25)) ($c.Top + 20) "project-manager"
if ($referenceSnap.Snapped) {
	Check "Project manager snaps to the left half when dragged to the edge" $snap.Snapped $snap.Details
} else {
	Write-Output "SKIP  Project manager snapping: native windows don't snap on this desktop either. $($snap.Details)"
}
Press-Escape
Test-Buttons $pmHwnd $pm "Project manager"
if (-not $pm.HasExited) { Stop-Process -Id $pm.Id -Force }

# Editor, with a plain Godot project.
# Verbose, so that a crash leaves in the log what the editor was doing.
$editorProcess = Start-Engine (@("--editor", "--verbose", "--path", $Project) + $renderer) "editor"
$projectName = (Select-String -Path (Join-Path $Project "project.godot") -Pattern '^config/name="(.*)"').Matches[0].Groups[1].Value
$editorHwnd = Wait-EditorWindow $editorProcess $projectName 180
Check "Editor extends to the title" (Wait-Extended $editorHwnd 120)
# Let the first import finish, then make sure that the window is still the
# editor's.
Start-Sleep -Seconds 10
$editorHwndNow = Wait-EditorWindow $editorProcess $projectName 60
if ($editorHwndNow -ne $editorHwnd) {
	Write-Output "      The editor's window changed from $editorHwnd to $editorHwndNow."
	$editorHwnd = $editorHwndNow
}
Write-ProcessWindows $editorProcess
Test-WindowIcon $editorHwnd "Editor" $true
Place-Window $editorHwnd
Save-Screenshot "editor"
Test-TitleBar $editorHwnd "Editor"
Test-Maximize $editorHwnd "Editor"
Test-Buttons $editorHwnd $editorProcess "Editor"
if (-not $editorProcess.HasExited) { Stop-Process -Id $editorProcess.Id -Force }

# Game, with the project setting `display/window/erethea/modern_title_bar`.
# The same small project runs with the setting on and off; the game draws its
# own title bar, with a close button at the top right.
function Test-GameWindow([string]$name, [bool]$modern) {
	$dir = Join-Path $OutDir "game-$name"
	if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
	Copy-Item -Recurse -Path $GameProject -Destination $dir
	$projectFile = Join-Path $dir "project.godot"
	$text = Get-Content -Raw $projectFile
	$value = if ($modern) { "true" } else { "false" }
	$edited = $text -replace 'window/erethea/modern_title_bar=\w+', "window/erethea/modern_title_bar=$value"
	if ($edited -eq $text -and -not $modern) { throw "The game project has no modern_title_bar setting to turn off." }
	Set-Content -Path $projectFile -Value $edited -NoNewline

	$import = Start-Process -FilePath $Editor -ArgumentList (@("--headless", "--import", "--path", $dir)) -PassThru -Wait -NoNewWindow `
		-RedirectStandardOutput (Join-Path $OutDir "game-$name-import.log") -RedirectStandardError (Join-Path $OutDir "game-$name-import.err.log")
	Write-Output "      Imported the game project, exit code $($import.ExitCode)"

	$process = Start-Engine (@("--path", $dir) + $renderer) "game-$name"
	$hwnd = Wait-MainWindow $process 120
	Start-Sleep -Seconds 5
	$hwnd = Wait-MainWindow $process 60
	$title = "Game (modern_title_bar $value)"
	Test-WindowIcon $hwnd $title $false
	if ($modern) {
		Check "$title extends to the title" (Wait-Extended $hwnd 60)
	} else {
		Check "$title keeps the system title bar" (-not (Test-Extended $hwnd))
	}
	Place-Window $hwnd
	Save-Screenshot "game-$name"
	if ($modern) {
		Test-TitleBar $hwnd $title
		Test-Maximize $hwnd $title
	} else {
		$style = [Win]::GetWindowLong($hwnd, -16)
		Check "$title has WS_CAPTION" (($style -band $WS_CAPTION) -eq $WS_CAPTION) ("style=0x{0:X8}" -f $style)
		$w = Get-Rect $hwnd
		$c = Get-ClientScreenRect $hwnd
		Check "$title client area starts below the caption" ($c.Top -gt $w.Top) "window $(Format-Rect $w), client $(Format-Rect $c)"
	}

	# The game's own close button, at the top right of its title bar.
	Place-Window $hwnd
	[void][Win]::SetForegroundWindow($hwnd)
	$c = Get-ClientScreenRect $hwnd
	Click ($c.Right - 23) ($c.Top + 16)
	$exited = $process.WaitForExit(30000)
	Check "$title closes from its own close button" $exited
	if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force }
}

if ($GameProject) {
	Test-GameWindow "on" $true
	Test-GameWindow "off" $false
}

$errors = Select-String -Path (Join-Path $OutDir "*.log") -Pattern "SCRIPT ERROR|Parse Error|CrashHandlerException|Program crashed"
if ($errors) {
	$errors
	Check "No crash or script error in the logs" $false
}

Write-Output ""
if ($script:failures -gt 0) {
	Write-LogTails
	Write-CrashEvents
	Write-Output "$($script:failures) check(s) failed. Screenshots and logs: $OutDir"
	exit 1
}
Write-Output "All title bar checks passed."
