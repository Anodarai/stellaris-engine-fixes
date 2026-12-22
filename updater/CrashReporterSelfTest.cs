using System;
using System.IO;
using System.Text;

internal static partial class CrashReporter
{
    private static int SelfTest()
    {
        string scratch = Path.Combine(Path.GetTempPath(), "sef-crash-test-" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(scratch);
            string reportFolder = Directory.CreateDirectory(Path.Combine(scratch, "stellaris_20261218_180000")).FullName;
            WriteTestDump(reportFolder);
            var crash = ReadCrash(reportFolder);
            Check(crash.ExceptionCode == "C0000005" && crash.Module == "winmm.dll",
                "read the exception and module from a minidump");
            var url = IssueUrl("4.6.2", "0.4.4-beta.2", crash.ExceptionCode, crash.Module);
            var body = Uri.UnescapeDataString(url);
            Check(url.StartsWith(NewIssue + "?title=", StringComparison.Ordinal) &&
                body.Contains("- SEF: 0.4.4-beta.2") && body.Contains("- Faulting module: winmm.dll") &&
                !body.Contains("private install"), "only send selected fields in the issue draft");

            var dump = Path.Combine(reportFolder, "minidump.dmp");
            File.WriteAllText(dump, "truncated dump");
            File.WriteAllText(Path.Combine(reportFolder, "exception.txt"), "Unhandled Exception 0xc0000005");
            crash = ReadCrash(reportFolder);
            Check(crash.ExceptionCode == "C0000005" && crash.Module == "", "read a text-only report");
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error);
            return 1;
        }
        finally
        {
            if (Directory.Exists(scratch))
                Directory.Delete(scratch, true);
        }
    }

    private static void Check(bool success, string description)
    {
        if (!success)
            throw new InvalidOperationException("Crash reporter self-test failed: " + description);
    }

    private static void WriteTestDump(string folder)
    {
        const uint directory = 32, exception = 56, modules = 224, moduleName = 336;
        using (var file = File.Create(Path.Combine(folder, "minidump.dmp")))
        using (var writer = new BinaryWriter(file))
        {
            writer.Write(0x504D444Du);
            writer.Write(0xA793u);
            writer.Write(2u);
            writer.Write(directory);
            file.Position = directory;
            foreach (uint value in new[] { 6u, 168u, exception, 4u, 112u, modules })
                writer.Write(value);
            file.Position = exception + 8;
            writer.Write(0xC0000005u);
            file.Position = exception + 24;
            writer.Write(0x1010UL);
            file.Position = modules;
            writer.Write(1u);
            writer.Write(0x1000UL);
            writer.Write(0x100u);
            file.Position = modules + 24;
            writer.Write(moduleName);
            file.Position = moduleName;
            byte[] name = Encoding.Unicode.GetBytes(@"C:\private install\winmm.dll");
            writer.Write((uint)name.Length);
            writer.Write(name);
        }
    }
}
