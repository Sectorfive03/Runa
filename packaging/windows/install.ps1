# SPDX-FileCopyrightText: 2026 Sectorfive
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Per-user Windows installer for Runa. No administrator rights are needed.
# Copies a portable dist/ folder into %LOCALAPPDATA%\Programs\Runa, creates
# Start Menu and Desktop shortcuts, registers Runa under "Open with" and
# "Default apps" and adds an entry to Settings > Apps.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File packaging\windows\install.ps1
#   powershell -ExecutionPolicy Bypass -File packaging\windows\install.ps1 -Dist C:\path\to\dist
#   powershell -ExecutionPolicy Bypass -File packaging\windows\install.ps1 -NoDesktopShortcut

param(
    [string]$Dist = "",
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA "Programs\Runa"),
    [switch]$NoDesktopShortcut
)

$ErrorActionPreference = "Stop"

if (-not $Dist) {
    $Dist = Join-Path $PSScriptRoot "..\..\dist"
}
if (-not (Test-Path (Join-Path $Dist "runa.exe"))) {
    throw "runa.exe not found in '$Dist'. Build and bundle first (see README.md)."
}
$Dist = (Resolve-Path $Dist).Path
$InstallDir = [System.IO.Path]::GetFullPath($InstallDir)

# Version comes from the top-level project() line so the installed entry
# always matches the binary being installed.
$version = "1.0.0"
$cmake = Join-Path $PSScriptRoot "..\..\CMakeLists.txt"
if (Test-Path $cmake) {
    $match = Select-String -Path $cmake -Pattern 'project\(runaplayer VERSION ([0-9.]+)' | Select-Object -First 1
    if ($match) { $version = $match.Matches[0].Groups[1].Value }
}

$extensions = @(
    ".mp4", ".m4v", ".mkv", ".webm", ".avi", ".mov", ".wmv", ".flv",
    ".mpg", ".mpeg", ".ts", ".m2ts", ".mts", ".3gp", ".ogv", ".vob",
    ".mp3", ".flac", ".wav", ".aac", ".m4a", ".ogg", ".oga", ".opus",
    ".wma", ".aiff", ".mka", ".m3u", ".m3u8"
)
$progId = "Runa.Media"
$aumid = "win.sectorfive.runaplayer"
$exe = Join-Path $InstallDir "runa.exe"

Write-Host "Installing Runa $version"
Write-Host "  from: $Dist"
Write-Host "  to:   $InstallDir"

# Stop a Runa running from the install directory so its files can be replaced.
Get-Process -Name runa -ErrorAction SilentlyContinue | ForEach-Object {
    try {
        if ($_.Path -and $_.Path.StartsWith($InstallDir, [System.StringComparison]::OrdinalIgnoreCase)) {
            Stop-Process -Id $_.Id -Force
        }
    } catch { }
}
Start-Sleep -Milliseconds 300

# Copy the portable bundle. robocopy mirrors it so upgrades leave no stale
# DLLs behind; exit codes below 8 mean success.
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
& robocopy $Dist $InstallDir /MIR /NFL /NDL /NJH /NJS /NP /R:2 /W:1 | Out-Null
if ($LASTEXITCODE -ge 8) {
    throw "Copying Runa to '$InstallDir' failed (robocopy exit code $LASTEXITCODE)."
}
if (-not (Test-Path $exe)) {
    throw "Installation failed: '$exe' is missing."
}

# Shortcuts (Start Menu always, Desktop unless disabled). The AppUserModelID
# matches the one the application sets, so pinning and taskbar grouping work.
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class RunaShortcut {
    [StructLayout(LayoutKind.Sequential)]
    public struct PROPERTYKEY { public Guid fmtid; public uint pid; }
    [StructLayout(LayoutKind.Explicit)]
    public struct PROPVARIANT {
        [FieldOffset(0)] public ushort vt;
        [FieldOffset(8)] public IntPtr pszVal;
    }
    [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IPropertyStore {
        void GetCount(out uint c);
        void GetAt(uint i, out PROPERTYKEY k);
        void GetValue(ref PROPERTYKEY k, out PROPVARIANT v);
        void SetValue(ref PROPERTYKEY k, ref PROPVARIANT v);
        void Commit();
    }
    [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
    static extern void SHGetPropertyStoreFromParsingName(string path, IntPtr pbc, uint flags, ref Guid riid, out IPropertyStore store);
    [DllImport("propsys.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
    static extern void PSGetPropertyKeyFromName(string name, out PROPERTYKEY key);
    [DllImport("ole32.dll", PreserveSig = false)]
    static extern void PropVariantClear(ref PROPVARIANT pv);
    public static void SetString(string lnkPath, string keyName, string value) {
        Guid iid = new Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99");
        IPropertyStore store;
        SHGetPropertyStoreFromParsingName(lnkPath, IntPtr.Zero, 2, ref iid, out store);
        try {
            PROPERTYKEY key;
            PSGetPropertyKeyFromName(keyName, out key);
            PROPVARIANT pv = new PROPVARIANT();
            pv.vt = 31;
            pv.pszVal = Marshal.StringToCoTaskMemUni(value);
            try { store.SetValue(ref key, ref pv); store.Commit(); }
            finally { PropVariantClear(ref pv); }
        } finally {
            Marshal.ReleaseComObject(store);
        }
    }
}
"@

function New-RunaShortcut([string]$Path) {
    $shell = New-Object -ComObject WScript.Shell
    $lnk = $shell.CreateShortcut($Path)
    $lnk.TargetPath = $exe
    $lnk.WorkingDirectory = $InstallDir
    $lnk.IconLocation = "$exe,0"
    $lnk.Description = "Runa media player"
    $lnk.Save()
    try { [RunaShortcut]::SetString($Path, "System.AppUserModel.ID", $aumid) } catch { }
}

$startMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\Runa.lnk"
New-RunaShortcut $startMenu
Write-Host "  Start Menu shortcut: $startMenu"
if (-not $NoDesktopShortcut) {
    $desktop = Join-Path ([Environment]::GetFolderPath("Desktop")) "Runa.lnk"
    New-RunaShortcut $desktop
    Write-Host "  Desktop shortcut:    $desktop"
}

# File type registration: Runa shows up in "Open with" and in
# Settings > Apps > Default apps. Existing defaults are left untouched.
New-Item -Force -Path "HKCU:\Software\Classes\$progId" | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\$progId" -Name "(Default)" -Value "Runa Media File"
New-Item -Force -Path "HKCU:\Software\Classes\$progId\DefaultIcon" | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\$progId\DefaultIcon" -Name "(Default)" -Value "$exe,0"
New-Item -Force -Path "HKCU:\Software\Classes\$progId\shell\open\command" | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\$progId\shell\open\command" -Name "(Default)" -Value "`"$exe`" `"%1`""
foreach ($ext in $extensions) {
    $key = "HKCU:\Software\Classes\$ext\OpenWithProgids"
    New-Item -Force -Path $key | Out-Null
    New-ItemProperty -Force -Path $key -Name $progId -Value "" -PropertyType String | Out-Null
}

New-Item -Force -Path "HKCU:\Software\Runa\Capabilities" | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Runa\Capabilities" -Name "ApplicationName" -Value "Runa"
Set-ItemProperty -Path "HKCU:\Software\Runa\Capabilities" -Name "ApplicationDescription" -Value "Runa media player"
Set-ItemProperty -Path "HKCU:\Software\Runa\Capabilities" -Name "ApplicationIcon" -Value "$exe,0"
New-Item -Force -Path "HKCU:\Software\Runa\Capabilities\FileAssociations" | Out-Null
foreach ($ext in $extensions) {
    Set-ItemProperty -Path "HKCU:\Software\Runa\Capabilities\FileAssociations" -Name $ext -Value $progId
}
New-Item -Force -Path "HKCU:\Software\RegisteredApplications" | Out-Null
Set-ItemProperty -Path "HKCU:\Software\RegisteredApplications" -Name "Runa" -Value "Software\Runa\Capabilities"

# Win+R / address bar / "Run" dialog support.
$appPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\App Paths\runa.exe"
New-Item -Force -Path $appPath | Out-Null
Set-ItemProperty -Path $appPath -Name "(Default)" -Value $exe
Set-ItemProperty -Path $appPath -Name "Path" -Value $InstallDir

# Uninstaller stored with the installation. It removes the app, shortcuts and
# registry entries but keeps personal settings in %LOCALAPPDATA%\runaplayer.
$uninstaller = @'
# SPDX-FileCopyrightText: 2026 Sectorfive
# SPDX-License-Identifier: GPL-3.0-or-later
# Removes Runa. Settings in %LOCALAPPDATA%\runaplayer are kept.
$ErrorActionPreference = "SilentlyContinue"
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$extensions = @(
    ".mp4", ".m4v", ".mkv", ".webm", ".avi", ".mov", ".wmv", ".flv",
    ".mpg", ".mpeg", ".ts", ".m2ts", ".mts", ".3gp", ".ogv", ".vob",
    ".mp3", ".flac", ".wav", ".aac", ".m4a", ".ogg", ".oga", ".opus",
    ".wma", ".aiff", ".mka", ".m3u", ".m3u8"
)
Get-Process -Name runa | ForEach-Object {
    try {
        if ($_.Path -and $_.Path.StartsWith($dir, [System.StringComparison]::OrdinalIgnoreCase)) {
            Stop-Process -Id $_.Id -Force
        }
    } catch { }
}
Start-Sleep -Milliseconds 300
Remove-Item (Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\Runa.lnk") -Force
Remove-Item (Join-Path ([Environment]::GetFolderPath("Desktop")) "Runa.lnk") -Force
Remove-Item "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Runa" -Recurse -Force
Remove-Item "HKCU:\Software\Runa" -Recurse -Force
Remove-ItemProperty "HKCU:\Software\RegisteredApplications" -Name "Runa"
Remove-Item "HKCU:\Software\Classes\Runa.Media" -Recurse -Force
Remove-Item "HKCU:\Software\Microsoft\Windows\CurrentVersion\App Paths\runa.exe" -Recurse -Force
foreach ($ext in $extensions) {
    Remove-ItemProperty "HKCU:\Software\Classes\$ext\OpenWithProgids" -Name "Runa.Media"
}
Set-Location $env:TEMP
Remove-Item $dir -Recurse -Force
if (Test-Path $dir) {
    Start-Process "cmd.exe" -ArgumentList "/c timeout /t 2 /nobreak >nul & rmdir /s /q `"$dir`"" -WindowStyle Hidden
}
'@
Set-Content -Path (Join-Path $InstallDir "uninstall.ps1") -Value $uninstaller -Encoding ASCII

$sizeKb = [int]((Get-ChildItem -Path $InstallDir -Recurse -File | Measure-Object -Property Length -Sum).Sum / 1KB)
$uninstallKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Runa"
New-Item -Force -Path $uninstallKey | Out-Null
Set-ItemProperty -Path $uninstallKey -Name "DisplayName" -Value "Runa"
Set-ItemProperty -Path $uninstallKey -Name "DisplayVersion" -Value $version
Set-ItemProperty -Path $uninstallKey -Name "Publisher" -Value "Sectorfive"
Set-ItemProperty -Path $uninstallKey -Name "InstallLocation" -Value $InstallDir
Set-ItemProperty -Path $uninstallKey -Name "DisplayIcon" -Value "$exe,0"
Set-ItemProperty -Path $uninstallKey -Name "UninstallString" -Value "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$(Join-Path $InstallDir 'uninstall.ps1')`""
Set-ItemProperty -Path $uninstallKey -Name "NoModify" -Value 1 -Type DWord
Set-ItemProperty -Path $uninstallKey -Name "NoRepair" -Value 1 -Type DWord
Set-ItemProperty -Path $uninstallKey -Name "EstimatedSize" -Value $sizeKb -Type DWord

Write-Host "Runa $version installed."
Write-Host "Launch it from the Start Menu, the Desktop shortcut, or by opening a media file with Runa."
