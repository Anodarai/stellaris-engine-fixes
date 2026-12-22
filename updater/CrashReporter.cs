using System;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

internal static partial class CrashReporter
{
    private const string Title = "Stellaris Engine Fixes";
    private const string NewIssue = "https://github.com/Anodarai/stellaris-engine-fixes/issues/new";
    private const string Version = @"[0-9]+\.[0-9]+\.[0-9]+(?:-beta\.[0-9]+)?";

    [STAThread]
    private static int Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--self-test")
            return SelfTest();
        if (args.Length != 3 || args[0] != "--report")
            return 2;
        try
        {
            Report(Path.GetFullPath(args[2]), Match(args[1], "^(" + Version + @")\z"));
            return 0;
        }
        catch (Exception error)
        {
            MessageBox.Show(error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    private static void Report(string crashFolder, string sefVersion)
    {
        string version = Match(ReadText(Path.Combine(crashFolder, "meta.yml")),
            @"(?m)^AppVersion:[ \t]*(" + Version + @")[ \t\r]*$");
        var crash = ReadCrash(crashFolder);
        ShowReport(crashFolder, IssueUrl(version, sefVersion, crash.ExceptionCode, crash.Module));
    }

    private sealed class Crash
    {
        public string ExceptionCode = "";
        public string Module = "";
    }

    private static Crash ReadCrash(string folder)
    {
        var crash = new Crash();
        ReadDump(Path.Combine(folder, "minidump.dmp"), crash);
        if (crash.ExceptionCode.Length == 0)
            crash.ExceptionCode = Match(ReadText(Path.Combine(folder, "exception.txt")),
                @"(?im)^Unhandled Exception (?:0x)?([0-9a-f]{8})\b").ToUpperInvariant();
        return crash;
    }

    // Read the exception and faulting module from two fixed-layout minidump streams.
    // The dump and all memory and stack data stay on disk.
    private static void ReadDump(string path, Crash crash)
    {
        try
        {
            using (var reader = new BinaryReader(File.OpenRead(path)))
            {
                var stream = reader.BaseStream;
                if (stream.Length < 32 || reader.ReadUInt32() != 0x504D444D)
                    return;
                reader.ReadUInt32(); // Version
                uint count = reader.ReadUInt32();
                uint directory = reader.ReadUInt32();
                if (count > 4096 || directory + 12L * count > stream.Length)
                    return;
                ulong address = 0;
                uint modules = 0, moduleBytes = 0;
                for (int i = 0; i < count; ++i)
                {
                    stream.Position = directory + 12L * i;
                    uint type = reader.ReadUInt32();
                    uint size = reader.ReadUInt32();
                    uint offset = reader.ReadUInt32();
                    if ((long)offset + size > stream.Length)
                        continue;
                    stream.Position = offset;
                    if (type == 6 && size >= 32)
                    {
                        stream.Position += 8;
                        crash.ExceptionCode = reader.ReadUInt32().ToString("X8");
                        stream.Position += 12;
                        address = reader.ReadUInt64();
                    }
                    if (type == 4 && size >= 4)
                    {
                        modules = offset;
                        moduleBytes = size;
                    }
                }
                if (modules != 0 && address != 0)
                    crash.Module = FaultModule(reader, modules, moduleBytes, address);
            }
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    private static string FaultModule(BinaryReader reader, uint offset, uint size, ulong address)
    {
        const int moduleSize = 108; // MINIDUMP_MODULE
        var stream = reader.BaseStream;
        stream.Position = offset;
        uint count = reader.ReadUInt32();
        if (count > 4096 || 4 + moduleSize * (long)count > size)
            return "";
        for (int i = 0; i < count; ++i)
        {
            stream.Position = offset + 4 + moduleSize * (long)i;
            ulong imageBase = reader.ReadUInt64();
            uint imageSize = reader.ReadUInt32();
            if (address < imageBase || address - imageBase >= imageSize)
                continue;
            stream.Position += 8;
            uint name = reader.ReadUInt32();
            if (name + 4L > stream.Length)
                return "";
            stream.Position = name;
            uint length = reader.ReadUInt32();
            if (length % 2 != 0 || length > 4096 || stream.Position + length > stream.Length)
                return "";
            string path = Encoding.Unicode.GetString(reader.ReadBytes((int)length));
            return Match(path, @"(?i)(?:^|[\\/])([a-z0-9_.-]{1,100}\.(?:exe|dll))\z");
        }
        return "";
    }

    private static string ReadText(string path)
    {
        try
        {
            using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            using (var reader = new StreamReader(stream))
            {
                var buffer = new char[16384];
                return new string(buffer, 0, reader.ReadBlock(buffer, 0, buffer.Length));
            }
        }
        catch (IOException) { return ""; }
        catch (UnauthorizedAccessException) { return ""; }
    }

    private static string Match(string value, string pattern) { return Regex.Match(value, pattern).Groups[1].Value; }

    private static string IssueUrl(string gameVersion, string sefVersion, string code, string module)
    {
        string body = "### What happened?\n\n\n### Steps to reproduce\n\n\n### Active mods and playset\n\n\n" +
            "### Crash details\n\n- Stellaris: " + Known(gameVersion) + "\n- SEF: " + Known(sefVersion) +
            "\n- Exception: " + Known(code) + "\n- Faulting module: " + Known(module) +
            "\n\nReview any logs before attaching them. Keep minidumps and saves local unless a maintainer requests them.";
        return NewIssue + "?title=" + Uri.EscapeDataString("Crash with Stellaris Engine Fixes") +
            "&body=" + Uri.EscapeDataString(body);
    }

    private static string Known(string value) { return value.Length > 0 ? value : "Unknown"; }

    private static void ShowReport(string crashFolder, string url)
    {
        using (var dialog = new Form())
        using (var layout = new FlowLayoutPanel())
        {
            dialog.Text = Title;
            dialog.StartPosition = FormStartPosition.CenterScreen;
            dialog.FormBorderStyle = FormBorderStyle.FixedDialog;
            dialog.MaximizeBox = false;
            dialog.MinimizeBox = false;
            dialog.AutoSize = true;
            dialog.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            layout.AutoSize = true;
            layout.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            layout.Padding = new Padding(12);
            var summary = new Label { AutoSize = true, MaximumSize = new System.Drawing.Size(440, 0),
                Text = "Stellaris crashed while running with SEF. You can review a GitHub issue draft. " +
                    "Crash files stay on your computer unless you share them." };
            layout.Controls.Add(summary);
            layout.SetFlowBreak(summary, true);
            AddButton(layout, "Report on GitHub", delegate { Open(url); });
            if (Directory.Exists(crashFolder))
                AddButton(layout, "Open crash folder", delegate { Open(crashFolder); });
            var close = new Button { AutoSize = true, Text = "Close", DialogResult = DialogResult.Cancel };
            layout.Controls.Add(close);
            dialog.CancelButton = close;
            dialog.Controls.Add(layout);
            dialog.ShowDialog();
        }
    }

    private static void AddButton(FlowLayoutPanel layout, string text, Action action)
    {
        var button = new Button { AutoSize = true, Text = text };
        button.Click += delegate { action(); };
        layout.Controls.Add(button);
    }

    private static void Open(string target)
    {
        try
        {
            using (Process.Start(new ProcessStartInfo(target) { UseShellExecute = true })) { }
        }
        catch (Exception error)
        {
            MessageBox.Show(error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

}
