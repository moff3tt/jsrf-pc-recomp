// JSRF Launcher.exe: opens launcher.ps1 (beside this exe) with no console.
// Build: C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo
//        /target:winexe /win32icon:launcher.ico /out:"JSRF Launcher.exe" launcher_stub.cs
// Or just run tools/make_icon.ps1, which also regenerates launcher.ico.
using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

static class Program {
    [STAThread]
    static void Main() {
        string dir = AppDomain.CurrentDomain.BaseDirectory;
        string ps1 = Path.Combine(dir, "launcher.ps1");
        if (!File.Exists(ps1)) {
            MessageBox.Show("launcher.ps1 was not found beside JSRF Launcher.exe.", "JSRF Launcher");
            return;
        }
        ProcessStartInfo si = new ProcessStartInfo("powershell.exe",
            "-NoProfile -STA -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + ps1 + "\"");
        si.WorkingDirectory = dir;
        si.UseShellExecute = false;
        si.CreateNoWindow = true;
        Process.Start(si);
    }
}
