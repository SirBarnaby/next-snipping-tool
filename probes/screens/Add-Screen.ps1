# Gives this machine a second screen that nobody can see, for ScreensJourney. It is a sample of
# Microsoft's, https://github.com/microsoft/Windows-driver-samples, in video/IndirectDisplay, 2560 x 1440.
# It changes which drivers the machine trusts, so it runs only on a machine of GitHub's that is thrown
# away afterwards.
#
#   .\Add-Screen.ps1 [-Side left|right] [-Percent 100|125|150|175] [-Turn 0|90|180|270]
param([ValidateSet('left', 'right')][string]$Side = 'right', [ValidateSet(100, 125, 150, 175)][int]$Percent = 100,
      [ValidateSet(0, 90, 180, 270)][int]$Turn = 0)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$isThrownAway = $env:GITHUB_ACTIONS -eq 'true' -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted'
if (-not $isThrownAway) { throw 'This adds a driver, so it runs only on a machine that is thrown away afterwards.' }

$commit = 'bc620750290b6bd463a8168ade5e54255ab9cac7'
$samples = Join-Path $env:RUNNER_TEMP 'driver-samples'
git init --quiet $samples
git -C $samples remote add origin https://github.com/microsoft/Windows-driver-samples
git -C $samples sparse-checkout set video/IndirectDisplay
git -C $samples fetch --quiet --depth 1 --filter=blob:none origin $commit
git -C $samples checkout --quiet $commit
$sample = Join-Path $samples 'video\IndirectDisplay'

# One screen instead of three
$source = Join-Path $sample 'IddSampleDriver\Driver.cpp'
(Get-Content $source -Raw) -replace 'IDD_SAMPLE_MONITOR_COUNT\s*=\s*\d+', 'IDD_SAMPLE_MONITOR_COUNT = 1' | Set-Content $source -NoNewline
# It says that it needs Windows 11, but Windows 10 has all that it uses.
$inf = Join-Path $sample 'IddSampleDriver\IddSampleDriver.inf'
(Get-Content $inf -Raw) -replace '10\.0\.\.\.\d+', '10.0...17763' | Set-Content $inf -NoNewline

$programs = ${env:ProgramFiles(x86)}
$build = & "$programs\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
& $build (Join-Path $sample 'IddSampleDriver.sln') /m /nologo /v:quiet /p:Configuration=Release /p:Platform=x64

# The build signs it with a certificate that it makes on the spot.
$built = Join-Path $sample 'x64\Release'
foreach ($store in 'Root', 'TrustedPublisher') {
    Import-Certificate -FilePath "$built\IddSampleDriver.cer" -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
}
$devcon = (Get-ChildItem "$programs\Windows Kits\10\Tools\*\x64\devcon.exe" | Select-Object -Last 1).FullName
& $devcon install "$built\IddSampleDriver\IddSampleDriver.inf" 'Root\IddSampleDriver'

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class Screens {
    [StructLayout(LayoutKind.Sequential)] struct Adapter { public uint Low; public int High; }
    [StructLayout(LayoutKind.Sequential)] struct Header { public int Type, Size; public Adapter Adapter; public uint Id; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Name {
        public Header Header;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Text;
    }
    // Windows' own settings use these two, which aren't documented. They count in steps from what
    // Windows recommends for the screen.
    [StructLayout(LayoutKind.Sequential)] struct Scaling { public Header Header; public int Least, Now, Most; }
    [StructLayout(LayoutKind.Sequential)] struct NewScaling { public Header Header; public int To; }
    // The first part of each is all that is needed, but they have to have their full size.
    [StructLayout(LayoutKind.Sequential, Size = 72)] struct Path { public Adapter Adapter; public uint Id; }
    [StructLayout(LayoutKind.Sequential, Size = 64)] struct Mode { public uint Kind; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Device {
        public int Size;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Text;
        public int State;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Id;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Key;
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Settings {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Name;
        public short Version, DriverVersion, Size, Extra;
        public int Fields, X, Y, Turn, Fixed;
        public short Color, Duplex, YResolution, TrueType, Collate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Form;
        public short LogPixels;
        public int Bits, Width, Height, Flags, Frequency, IcmMethod, IcmIntent, Media, Dither, Reserved1, Reserved2, PanningWidth, PanningHeight;
    }
    [DllImport("user32")] static extern int SetDisplayConfig(uint paths, IntPtr path, uint modes, IntPtr mode, uint flags);
    [DllImport("user32")] static extern int GetDisplayConfigBufferSizes(uint flags, out uint paths, out uint modes);
    [DllImport("user32")] static extern int QueryDisplayConfig(uint flags, ref uint paths, [In, Out] Path[] path, ref uint modes, [In, Out] Mode[] mode, IntPtr none);
    [DllImport("user32")] static extern int DisplayConfigGetDeviceInfo(ref Name name);
    [DllImport("user32")] static extern int DisplayConfigGetDeviceInfo(ref Scaling scaling);
    [DllImport("user32")] static extern int DisplayConfigSetDeviceInfo(ref NewScaling scaling);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern bool EnumDisplayDevicesW(string none, int number, ref Device device, int flags);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern bool EnumDisplaySettingsW(string name, int number, ref Settings settings);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int ChangeDisplaySettingsExW(string name, ref Settings settings, IntPtr none, int flags, IntPtr data);

    static void Require(int result, string what) {
        if (result != 0) { throw new InvalidOperationException(what + ": " + result); }
    }
    static Settings Now(string name) {
        var now = new Settings { Size = (short)Marshal.SizeOf(typeof(Settings)) };
        if (!EnumDisplaySettingsW(name, -1, ref now)) { throw new InvalidOperationException(name + " has no settings"); }
        return now;
    }

    public static void Extend() { Require(SetDisplayConfig(0, IntPtr.Zero, 0, IntPtr.Zero, 0x80 | 0x4), "extending"); }

    // The first one gets the size that the journeys want, and all others go to one side of it, turned by so
    // many quarters.
    public static void Place(bool isLeft, int quarters) {
        const int Attached = 1, Primary = 4, HasPlace = 0x20, HasTurn = 0x80, HasSize = 0x180000;
        for (int round = 0; round < 2; ++round) {
            var device = new Device { Size = Marshal.SizeOf(typeof(Device)) };
            for (int i = 0; EnumDisplayDevicesW(null, i, ref device, 0); ++i) {
                bool isFirst = (device.State & Primary) != 0;
                if ((device.State & Attached) == 0 || isFirst != (round == 0)) { continue; }
                Settings to = Now(device.Name);
                if (isFirst) { to.Width = 1920; to.Height = 1080; }
                if (!isFirst && quarters % 2 == 1) { int width = to.Width; to.Width = to.Height; to.Height = width; }
                to.X = isFirst ? 0 : isLeft ? -to.Width : 1920;
                to.Y = 0;
                to.Turn = isFirst ? 0 : quarters;
                to.Fields = HasPlace | HasTurn | HasSize;
                Require(ChangeDisplaySettingsExW(device.Name, ref to, IntPtr.Zero, 0, IntPtr.Zero), "placing " + device.Name);
                Console.WriteLine(device.Name + ": " + to.Width + " x " + to.Height + " at " + to.X + ", " + to.Y + ", turned by " + 90 * Now(device.Name).Turn + " degrees");
            }
        }
    }

    public static void ScaleOthers(int steps) {
        const uint OnlyActive = 2;
        uint paths, modes;
        Require(GetDisplayConfigBufferSizes(OnlyActive, out paths, out modes), "counting the screens");
        var path = new Path[paths];
        var mode = new Mode[modes];
        Require(QueryDisplayConfig(OnlyActive, ref paths, path, ref modes, mode, IntPtr.Zero), "finding the screens");
        for (int i = 0; i < paths; ++i) {
            var name = new Name { Header = HeaderFor(1, typeof(Name), path[i]) };
            Require(DisplayConfigGetDeviceInfo(ref name), "the name of a screen");
            if (Now(name.Text).X == 0) { continue; }
            var known = new Scaling { Header = HeaderFor(-3, typeof(Scaling), path[i]) };
            Require(DisplayConfigGetDeviceInfo(ref known), "the scaling of " + name.Text);
            var to = new NewScaling { Header = HeaderFor(-4, typeof(NewScaling), path[i]), To = steps };
            if (steps < known.Least || steps > known.Most) { throw new InvalidOperationException(name.Text + " can't be scaled like that"); }
            Require(DisplayConfigSetDeviceInfo(ref to), "scaling " + name.Text);
        }
    }
    static Header HeaderFor(int type, Type kind, Path path) {
        return new Header { Type = type, Size = Marshal.SizeOf(kind), Adapter = path.Adapter, Id = path.Id };
    }
}
'@

# Windows needs a moment after each of these.
Start-Sleep 10
[Screens]::Extend()
Start-Sleep 5
[Screens]::Place($Side -eq 'left', $Turn / 90)
Start-Sleep 5
[Screens]::ScaleOthers(($Percent - 100) / 25)  # it recommends 100 % for this one
Start-Sleep 5
