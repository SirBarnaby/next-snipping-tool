using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class Screens {
    [StructLayout(LayoutKind.Sequential)] public struct Luid { public uint low; public int high; }
    [StructLayout(LayoutKind.Sequential)] public struct R { public int l, t, r, b; }
    [StructLayout(LayoutKind.Sequential)] struct Header { public int type; public int size; public Luid adapter; public uint id; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Name { public Header header; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string text; }
    [StructLayout(LayoutKind.Sequential)] struct Scale { public Header header; public int least, now, most; }
    [StructLayout(LayoutKind.Sequential)] struct NewScale { public Header header; public int to; }
    // Only what is needed of a path: 72 bytes, its source comes first.
    [StructLayout(LayoutKind.Sequential, Size = 72)] struct PathOf { public Luid adapter; public uint id; }
    [StructLayout(LayoutKind.Sequential, Size = 64)] struct Mode { public uint kind; }
    delegate bool Each(IntPtr m, IntPtr d, ref R r, IntPtr p);
    [DllImport("user32")] static extern bool EnumDisplayMonitors(IntPtr d, IntPtr c, Each e, IntPtr p);
    [DllImport("shcore")] static extern int GetDpiForMonitor(IntPtr m, int k, out uint x, out uint y);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32")] static extern int GetDisplayConfigBufferSizes(uint flags, out uint paths, out uint modes);
    [DllImport("user32")] static extern int QueryDisplayConfig(uint flags, ref uint paths, [In, Out] PathOf[] path, ref uint modes, [In, Out] Mode[] mode, IntPtr nothing);
    [DllImport("user32")] static extern int DisplayConfigGetDeviceInfo(ref Name name);
    [DllImport("user32")] static extern int DisplayConfigGetDeviceInfo(ref Scale scale);
    [DllImport("user32")] static extern int DisplayConfigSetDeviceInfo(ref NewScale scale);
    [DllImport("user32")] static extern int SetDisplayConfig(uint paths, IntPtr path, uint modes, IntPtr mode, uint flags);

    public static void Aware() { SetProcessDpiAwarenessContext((IntPtr)(-4)); }
    public static void Extend() { Console.WriteLine("extend: " + SetDisplayConfig(0, IntPtr.Zero, 0, IntPtr.Zero, 0x80 | 0x4)); }
    public static R All;
    public static void Tell() {
        All = new R();
        EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (IntPtr m, IntPtr d, ref R r, IntPtr p) => {
            uint x, y;
            GetDpiForMonitor(m, 0, out x, out y);
            Console.WriteLine("screen " + r.l + " " + r.t + " " + r.r + " " + r.b + ", " + x + " dpi");
            All.l = Math.Min(All.l, r.l); All.t = Math.Min(All.t, r.t); All.r = Math.Max(All.r, r.r); All.b = Math.Max(All.b, r.b);
            return true;
        }, IntPtr.Zero);
    }
    // Every screen but the first one, so many steps from what Windows recommends.
    public static void ScaleOthers(int steps) {
        uint paths, modes;
        GetDisplayConfigBufferSizes(2, out paths, out modes);
        var path = new PathOf[paths];
        var mode = new Mode[modes];
        Console.WriteLine("paths " + paths + ", result " + QueryDisplayConfig(2, ref paths, path, ref modes, mode, IntPtr.Zero));
        for (int i = 0; i < paths; ++i) {
            var name = new Name();
            name.header = new Header { type = 1, size = Marshal.SizeOf(typeof(Name)), adapter = path[i].adapter, id = path[i].id };
            DisplayConfigGetDeviceInfo(ref name);
            var scale = new Scale();
            scale.header = new Header { type = -3, size = Marshal.SizeOf(typeof(Scale)), adapter = path[i].adapter, id = path[i].id };
            int got = DisplayConfigGetDeviceInfo(ref scale);
            Console.WriteLine(name.text + ": scaling from " + scale.least + " to " + scale.most + ", now " + scale.now + ", result " + got);
            if (name.text != @"\\.\DISPLAY1") {
                var to = new NewScale();
                to.header = new Header { type = -4, size = Marshal.SizeOf(typeof(NewScale)), adapter = path[i].adapter, id = path[i].id };
                to.to = Math.Max(scale.least, Math.Min(scale.most, steps));
                Console.WriteLine("  to " + to.to + ", result " + DisplayConfigSetDeviceInfo(ref to));
            }
        }
    }
    public static void Picture(string file) {
        using (var picture = new Bitmap(All.r - All.l, All.b - All.t))
        using (var g = Graphics.FromImage(picture)) {
            g.CopyFromScreen(All.l, All.t, 0, 0, picture.Size);
            picture.Save(file, ImageFormat.Png);
        }
    }
}
