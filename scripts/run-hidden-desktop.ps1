<#
.SYNOPSIS
Run Qio on a separate, never-displayed Windows desktop for automated visual tests.
.DESCRIPTION
Creates a named Win32 desktop in the interactive window station and starts game/qio.exe on it, so the
game window never shows up on the desktop you are working on and never takes keyboard focus. Mouse input is
disabled (in_mouse 0, in_nograb 1) so the game can't confine or hide the mouse cursor either.
Hardware OpenGL still works there, so the in-game "screenshot <name>" command captures real frames.

The game is driven with a console command string (-Action), usually ending in "quit". The script waits for the
game to exit (or kills it after -TimeoutSeconds), then converts every screenshot TGA to PNG and prints the paths.
Screenshots and qconsole.log are written under <HomePath>\baseqio, which is created if needed.

Useful client commands for scripted tests: "wait <frames>", "tele <x> <y> <z>", "setViewAngles <pitch> <yaw>",
"screenshot <name>", plus any cvar (eg. "rf_portalOnly 1").
.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts/run-hidden-desktop.ps1 -HomePath C:\temp\qio-test -Map 20kdm2
.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts/run-hidden-desktop.ps1 -HomePath C:\temp\qio-test -Map q3dm0 `
    -DataRoot "W:/GAMES/Q3/Quake III Arena (Complete)" -DataDir baseq3 `
    -Action "wait 250; tele -1148 -1150 24; setViewAngles 0 270; wait 40; screenshot mirror; wait 5; quit"
#>
[CmdletBinding()]
param(
    # Private fs_homepath for this run (config, log and screenshots go to <HomePath>\baseqio).
    [Parameter(Mandatory = $true)][string]$HomePath,
    [string]$Map = '20kdm2',
    # Console commands executed once the map is running.
    [string]$Action = 'wait 250; screenshot shot; wait 5; quit',
    # External game data to mount, like the run_with_*_data.bat launchers do (both or neither).
    [string]$DataRoot = '',
    [string]$DataDir = '',
    # r_mode value: 3 = 640x480, 4 = 800x600, 6 = 1024x768.
    [int]$Mode = 6,
    # Extra command line arguments passed to qio.exe before +devmap, eg. '+set rf_shadows 2'.
    [string]$Extra = '',
    [ValidateRange(5, 3600)][int]$TimeoutSeconds = 150,
    [string]$DesktopName = 'QioTestDesktop',
    [switch]$KeepTga
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$gameDirectory = Join-Path $repoRoot 'game'
$executable = Join-Path $gameDirectory 'qio.exe'
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) { throw "Game executable not found: $executable" }
if ([bool]$DataRoot -ne [bool]$DataDir) { throw 'Set both -DataRoot and -DataDir, or neither.' }
foreach ($value in @($HomePath, $Map, $Action, $DataRoot, $DataDir)) {
    if ($value -match '"') { throw 'Arguments must not contain double quotes.' }
}

if (-not ('QioHiddenDesktop' -as [type])) {
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
public static class QioHiddenDesktop {
    [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr CreateDesktop(string lpszDesktop, IntPtr lpszDevice, IntPtr pDevmode, int dwFlags, uint dwDesiredAccess, IntPtr lpsa);
    [DllImport("user32.dll", SetLastError = true)]
    static extern bool CloseDesktop(IntPtr hDesktop);
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO {
        public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool CreateProcess(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr h, out uint code);
    [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr h, uint code);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);

    // Starts commandLine on the given desktop (created if it doesn't exist yet) and waits for it.
    // Returns the process exit code, or -1 if it had to be killed after timeoutMs.
    public static int Run(string desktopName, string commandLine, string workingDir, int timeoutMs) {
        const uint GENERIC_ALL = 0x10000000;
        IntPtr desk = CreateDesktop(desktopName, IntPtr.Zero, IntPtr.Zero, 0, GENERIC_ALL, IntPtr.Zero);
        if (desk == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "CreateDesktop failed");
        try {
            STARTUPINFO si = new STARTUPINFO();
            si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
            si.lpDesktop = "WinSta0\\" + desktopName;
            PROCESS_INFORMATION pi;
            if (!CreateProcess(null, new StringBuilder(commandLine), IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, workingDir, ref si, out pi))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "CreateProcess failed");
            try {
                if (WaitForSingleObject(pi.hProcess, (uint)timeoutMs) != 0) {
                    TerminateProcess(pi.hProcess, 1);
                    WaitForSingleObject(pi.hProcess, 5000);
                    return -1;
                }
                uint code;
                GetExitCodeProcess(pi.hProcess, out code);
                return (int)code;
            } finally {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        } finally {
            CloseDesktop(desk);
        }
    }

    // Converts an uncompressed 24/32-bit TGA (what the "screenshot" command writes) to PNG.
    public static void TgaToPng(string tgaPath, string pngPath) {
        byte[] d = System.IO.File.ReadAllBytes(tgaPath);
        if (d.Length < 18) throw new System.IO.InvalidDataException("Not a TGA file: " + tgaPath);
        int idLength = d[0], type = d[2];
        int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8), bpp = d[16], descriptor = d[17];
        if (type != 2 || (bpp != 24 && bpp != 32)) throw new NotSupportedException("Only uncompressed 24/32-bit TGA is supported: " + tgaPath);
        int bytesPerPixel = bpp / 8, dataStart = 18 + idLength;
        if (d.Length < dataStart + w * h * bytesPerPixel) throw new System.IO.InvalidDataException("Truncated TGA file: " + tgaPath);
        bool topDown = (descriptor & 0x20) != 0;
        using (Bitmap bmp = new Bitmap(w, h, PixelFormat.Format24bppRgb)) {
            BitmapData bd = bmp.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
            try {
                byte[] row = new byte[bd.Stride];
                for (int y = 0; y < h; y++) {
                    int src = dataStart + (topDown ? y : h - 1 - y) * w * bytesPerPixel;
                    if (bytesPerPixel == 3) {
                        Buffer.BlockCopy(d, src, row, 0, w * 3);
                    } else {
                        for (int x = 0; x < w; x++) {
                            row[x * 3] = d[src + x * 4]; row[x * 3 + 1] = d[src + x * 4 + 1]; row[x * 3 + 2] = d[src + x * 4 + 2];
                        }
                    }
                    Marshal.Copy(row, 0, new IntPtr(bd.Scan0.ToInt64() + (long)y * bd.Stride), bd.Stride);
                }
            } finally {
                bmp.UnlockBits(bd);
            }
            bmp.Save(pngPath, ImageFormat.Png);
        }
    }
}
'@
}

$HomePath = [IO.Path]::GetFullPath($HomePath)
New-Item -ItemType Directory -Force -Path (Join-Path $HomePath 'baseqio') | Out-Null
$arguments = @()
if ($DataRoot) {
    $arguments += '+set fs_externalPath "{0}" +set fs_externalDir "{1}" +set fs_onlyExternalData 0' -f $DataRoot, $DataDir
}
$arguments += '+set r_fullscreen 0 +set r_mode {0} +set logfile 1 +set fs_homepath "{1}"' -f $Mode, $HomePath.Replace('\', '/')
# The mouse cursor and its clip rectangle are shared by all desktops of the window station, so a grab from the
# hidden desktop would still confine the cursor on the visible one. Never let the game touch the mouse.
$arguments += '+set in_mouse 0 +set in_nograb 1'
if ($Extra) { $arguments += $Extra }
$arguments += '+set activeAction "{0}" +devmap {1}' -f $Action, $Map
$commandLine = '"{0}" {1}' -f $executable, ($arguments -join ' ')

# Sound would still play through the user's speakers; SDL's "disk" audio driver writes the mixed
# output (16 bit stereo PCM) to <HomePath>\sdlaudio.raw instead. The game inherits these variables.
$previousAudioDriver = $env:SDL_AUDIODRIVER
$previousAudioFile = $env:SDL_DISKAUDIOFILE
$env:SDL_AUDIODRIVER = 'disk'
$env:SDL_DISKAUDIOFILE = Join-Path $HomePath 'sdlaudio.raw'
try {
    $exitCode = [QioHiddenDesktop]::Run($DesktopName, $commandLine, $gameDirectory, $TimeoutSeconds * 1000)
} finally {
    $env:SDL_AUDIODRIVER = $previousAudioDriver
    $env:SDL_DISKAUDIOFILE = $previousAudioFile
}
if ($exitCode -eq -1) {
    Write-Output "timeout: game killed after $TimeoutSeconds seconds"
} else {
    Write-Output "exit=$exitCode"
}
Write-Output ("log: " + (Join-Path $HomePath 'baseqio\qconsole.log'))

$screenshotDirectory = Join-Path $HomePath 'baseqio\screenshots'
if (Test-Path -LiteralPath $screenshotDirectory -PathType Container) {
    foreach ($tga in Get-ChildItem -LiteralPath $screenshotDirectory -Filter *.tga) {
        $png = [IO.Path]::ChangeExtension($tga.FullName, '.png')
        [QioHiddenDesktop]::TgaToPng($tga.FullName, $png)
        if (-not $KeepTga) { Remove-Item -LiteralPath $tga.FullName -Force }
        Write-Output $png
    }
}
if ($exitCode -ne 0) { exit 1 }
