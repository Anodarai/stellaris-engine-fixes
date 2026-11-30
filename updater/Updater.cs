using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;

internal static class Updater
{
    private const string Repository = "Anodarai/stellaris-engine-fixes";
    private const string DllName = "winmm.dll";
    private const string IniName = "stellaris-engine-fixes.ini";
    private const int MaxPackage = 32 * 1024 * 1024;
    private const int MaxIni = 1024 * 1024;
    private const uint Topmost = 0x50000; // MB_TOPMOST | MB_SETFOREGROUND
    private const uint Error = 0x10;      // MB_ICONERROR
    private const uint Info = 0x40;       // MB_ICONINFORMATION
    private const uint Question = 0x124;  // MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
    private const int Yes = 6;            // IDYES
    private static readonly string Folder = AppDomain.CurrentDomain.BaseDirectory;
    private static readonly Regex TagPattern = new Regex(@"^v[0-9]+\.[0-9]+\.[0-9]+\z");
    private static readonly Regex DigestPattern = new Regex(@"^sha256:[0-9a-f]{64}\z");

    public sealed class Asset
    {
        public string name { get; set; }
        public string digest { get; set; }
        public string browser_download_url { get; set; }
    }

    public sealed class Release
    {
        public string tag_name { get; set; }
        public bool draft { get; set; }
        public bool prerelease { get; set; }
        public Asset[] assets { get; set; }
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int MessageBoxW(IntPtr owner, string text, string caption, uint type);

    private static int Prompt(string message, uint style, IntPtr owner = default(IntPtr))
    {
        return MessageBoxW(owner, message, "Stellaris Engine Fixes", Topmost | style);
    }

    private static void Log(string message)
    {
        try
        {
            File.AppendAllText(Path.Combine(Folder, "sef-updater.log"),
                DateTime.UtcNow.ToString("u", CultureInfo.InvariantCulture) + " " + message + Environment.NewLine);
        }
        catch (Exception)
        {
            // Diagnostics must not prevent the game or a manual update.
        }
    }

    private static string Hash(Stream input)
    {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
    }

    private static string Hash(byte[] bytes)
    {
        using (var stream = new MemoryStream(bytes))
            return Hash(stream);
    }

    private static byte[] ReadBounded(Stream input, int limit)
    {
        using (var output = new MemoryStream())
        {
            var bytes = new byte[32768];
            int count;
            while ((count = input.Read(bytes, 0, bytes.Length)) != 0)
            {
                if (output.Length + count > limit)
                    throw new InvalidDataException("A file exceeded the updater's size limit.");
                output.Write(bytes, 0, count);
            }
            return output.ToArray();
        }
    }

    private static byte[] ReadFile(string path, int limit)
    {
        using (var input = File.OpenRead(path))
            return ReadBounded(input, limit);
    }

    private static bool GitHubUrl(Uri uri)
    {
        return uri.Scheme == Uri.UriSchemeHttps && uri.IsDefaultPort && uri.UserInfo.Length == 0 &&
               (uri.Host == "api.github.com" || uri.Host == "github.com" ||
                uri.Host == "release-assets.githubusercontent.com" ||
                uri.Host == "objects.githubusercontent.com");
    }

    private static byte[] Download(HttpClient client, Uri uri, int limit, string accept)
    {
        for (int redirect = 0; redirect < 4; ++redirect)
        {
            if (!GitHubUrl(uri))
                throw new InvalidDataException("The download URL is outside GitHub.");
            using (var request = new HttpRequestMessage(HttpMethod.Get, uri))
            {
                request.Headers.Accept.ParseAdd(accept);
                using (var response = client.SendAsync(request).GetAwaiter().GetResult())
                {
                    int status = (int)response.StatusCode;
                    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
                    {
                        if (response.Headers.Location == null)
                            throw new InvalidDataException("GitHub sent a redirect without an address.");
                        uri = new Uri(uri, response.Headers.Location);
                        continue;
                    }
                    response.EnsureSuccessStatusCode();
                    using (var input = response.Content.ReadAsStreamAsync().GetAwaiter().GetResult())
                        return ReadBounded(input, limit);
                }
            }
        }
        throw new InvalidDataException("Too many GitHub redirects.");
    }

    private static Asset FindAsset(Release release, string name)
    {
        var asset = (release.assets ?? new Asset[0]).SingleOrDefault(item => item.name == name);
        string expected = "https://github.com/" + Repository + "/releases/download/" + release.tag_name + "/" + name;
        return asset != null && asset.browser_download_url == expected && DigestPattern.IsMatch(asset.digest ?? "")
            ? asset : null;
    }

    private static byte[] DownloadAsset(HttpClient client, Asset asset, int limit)
    {
        byte[] bytes = Download(client, new Uri(asset.browser_download_url), limit, "application/octet-stream");
        if ("sha256:" + Hash(bytes) != asset.digest)
            throw new InvalidDataException("The GitHub SHA-256 did not match " + asset.name + ".");
        return bytes;
    }

    private static bool Compatible(string manifest, string executableHash)
    {
        var hashes = manifest.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
        return hashes.All(hash => DigestPattern.IsMatch("sha256:" + hash)) &&
               hashes.Contains(executableHash, StringComparer.Ordinal);
    }

    private static bool Newer(Release release, Version installed)
    {
        Version candidate;
        return release != null && !release.draft && !release.prerelease &&
               TagPattern.IsMatch(release.tag_name ?? "") &&
               Version.TryParse(release.tag_name.Substring(1), out candidate) && candidate > installed;
    }

    private static byte[] PackageFile(ZipArchive zip, string name, int limit)
    {
        // Extract only the named root entries. Additional files in the archive are optional mods.
        var entry = zip.Entries.SingleOrDefault(item => item.FullName == name);
        if (entry == null || entry.Length == 0 || entry.Length > limit)
            throw new InvalidDataException("Missing or invalid ZIP entry " + name + ".");
        using (var input = entry.Open())
            return ReadBounded(input, limit);
    }

    private static void ReplaceFromSnapshot(string path, byte[] before, byte[] after, int limit, string backup)
    {
        string staged = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        string displacedPath = backup ?? staged + ".previous";
        try
        {
            using (var output = new FileStream(staged, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                output.Write(after, 0, after.Length);
                output.Flush(true);
            }
            if (before == null)
            {
                File.Move(staged, path); // Refuse to overwrite a file created since the snapshot.
                return;
            }

            // Freeze in-place writers after staging, then check the latest bytes before replacing.
            using (var current = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete))
            {
                if (!before.SequenceEqual(ReadBounded(current, limit)))
                    throw new IOException(Path.GetFileName(path) + " changed during the update. Try again.");
                try { File.Replace(staged, path, displacedPath); }
                catch (IOException error)
                {
                    // ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 can leave the old file under the backup name.
                    if ((error.HResult & 0xffff) == 1177 && !File.Exists(path))
                        File.Copy(displacedPath, path);
                    throw;
                }
            }
            if (backup != null)
            {
                // An editor can save via rename despite our read handle. Keep the actual displaced
                // file, and undo our write if it displaced a different snapshot.
                byte[] displaced = ReadFile(displacedPath, limit);
                if (!before.SequenceEqual(displaced))
                {
                    ReplaceFromSnapshot(path, after, displaced, limit, null);
                    throw new IOException(Path.GetFileName(path) + " changed during the update. Try again.");
                }
            }
            else
            {
                File.Delete(displacedPath);
            }
        }
        finally
        {
            File.Delete(staged);
        }
    }

    private static byte[] ReadOptionalFile(string path, int limit = MaxIni)
    {
        // Use an actual open so a permissions failure cannot be mistaken for a missing INI.
        try { return ReadFile(path, limit); }
        catch (FileNotFoundException) { return null; }
    }

    private static void WriteWithBackup(string path, byte[] before, byte[] after, int limit = MaxIni)
    {
        if (before != null && before.SequenceEqual(after))
            return;
        ReplaceFromSnapshot(path, before, after, limit, path + ".previous");
    }

    private static void Install(string folder, byte[] dll, byte[] defaults)
    {
        string iniPath = Path.Combine(folder, IniName);
        string dllPath = Path.Combine(folder, DllName);
        byte[] oldDll = ReadFile(dllPath, MaxPackage);
        byte[] oldIni = ReadOptionalFile(iniPath);
        byte[] newIni = IniMerge.AddMissing(oldIni, defaults);
        WriteWithBackup(iniPath, oldIni, newIni);
        try
        {
            WriteWithBackup(dllPath, oldDll, dll, MaxPackage);
        }
        catch
        {
            // Never roll back configuration the player edited after our merge.
            if (oldIni != null && !oldIni.SequenceEqual(newIni))
            {
                try { ReplaceFromSnapshot(iniPath, newIni, oldIni, MaxIni, null); }
                catch (Exception error) { Log("INI rollback: " + error.Message); }
            }
            throw;
        }
    }

    private static void Check(Process game, Version installed, string gameExe)
    {
        bool accepted = false;
        try
        {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            using (var client = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false }))
            {
                client.Timeout = TimeSpan.FromSeconds(15);
                client.MaxResponseContentBufferSize = MaxPackage;
                client.DefaultRequestHeaders.UserAgent.ParseAdd("Stellaris-Engine-Fixes/" + installed);
                client.DefaultRequestHeaders.Add("X-GitHub-Api-Version", "2022-11-28");
                var api = new Uri("https://api.github.com/repos/" + Repository + "/releases/latest");
                string json = Encoding.UTF8.GetString(Download(client, api, MaxIni, "application/vnd.github+json"));
                var release = new JavaScriptSerializer().Deserialize<Release>(json);
                if (!Newer(release, installed) || game.HasExited)
                    return;

                string name = "stellaris-engine-fixes-" + release.tag_name;
                var manifestAsset = FindAsset(release, name + "-game-sha256.txt");
                var zipAsset = FindAsset(release, name + ".zip");
                if (manifestAsset == null || zipAsset == null)
                {
                    Log("Latest release " + release.tag_name + " has no verified automatic update package.");
                    return;
                }
                string manifest = Encoding.ASCII.GetString(DownloadAsset(client, manifestAsset, 8192));
                using (var exe = File.OpenRead(gameExe))
                    if (!Compatible(manifest, Hash(exe)))
                        return;
                if (game.HasExited || Prompt("Version " + release.tag_name + " supports this copy of Stellaris.\n\n" +
                    "Download and install it when you restart? Existing INI settings will be kept.",
                    Question, game.MainWindowHandle) != Yes)
                    return;

                accepted = true;
                byte[] dll, defaults;
                using (var bytes = new MemoryStream(DownloadAsset(client, zipAsset, MaxPackage)))
                using (var zip = new ZipArchive(bytes))
                {
                    dll = PackageFile(zip, DllName, MaxPackage);
                    defaults = PackageFile(zip, IniName, MaxIni);
                }
                IniMerge.AddMissing(null, defaults); // Validate the packaged INI before prompting for restart.
                if (!game.HasExited)
                    Prompt("The update is ready. Exit Stellaris normally, then wait for the installation confirmation " +
                           "before starting it again.", Info, game.MainWindowHandle);
                game.WaitForExit();

                // Keep the exe open without write/delete sharing until both replacements are complete.
                using (var exe = File.OpenRead(gameExe))
                {
                    if (!Compatible(manifest, Hash(exe)))
                        throw new InvalidOperationException("Stellaris changed during restart. Check for updates again.");
                    Install(Folder, dll, defaults);
                }
                Log("Installed " + release.tag_name + ".");
                Prompt("Installed " + release.tag_name + ". You can start Stellaris again.", Info);
            }
        }
        catch (Exception error)
        {
            Log(error.ToString());
            if (accepted)
                Prompt("The update could not be installed.\n\n" + error.Message, Error);
        }
    }

    private static int Main(string[] args)
    {
        try
        {
            if (args.Length == 1 && args[0] == "--self-test")
            {
                SelfTest();
                return 0;
            }
            using (var mutex = new Mutex(false, @"Local\StellarisEngineFixes-" + Hash(
                Encoding.Unicode.GetBytes(Path.GetFullPath(Folder).ToUpperInvariant()))))
            {
                try
                {
                    if (!mutex.WaitOne(0))
                        return 0;
                }
                catch (AbandonedMutexException)
                {
                    // The previous updater exited. The installed files can be read again.
                }
                try
                {
                    if (args.Length == 2 && args[0] == "--merge-ini")
                    {
                        string ini = Path.Combine(Folder, IniName);
                        byte[] before = ReadOptionalFile(ini);
                        WriteWithBackup(ini, before, IniMerge.AddMissing(before, ReadFile(args[1], MaxIni)));
                        return 0;
                    }
                    int pid;
                    long started;
                    Version installed;
                    if (args.Length != 4 || args[0] != "--check" ||
                        !int.TryParse(args[1], out pid) || !long.TryParse(args[2], out started) ||
                        !Version.TryParse(args[3], out installed))
                        return 2;
                    using (var game = Process.GetProcessById(pid))
                    {
                        string expectedExe = Path.Combine(Folder, "stellaris.exe");
                        if (game.Handle == IntPtr.Zero || game.StartTime.ToFileTimeUtc() != started ||
                            !String.Equals(game.MainModule.FileName, expectedExe, StringComparison.OrdinalIgnoreCase))
                            return 2;
                        Check(game, installed, expectedExe);
                    }
                    return 0;
                }
                finally
                {
                    mutex.ReleaseMutex();
                }
            }
        }
        catch (Exception error)
        {
            Log(error.ToString());
            if (args.Length > 0 && args[0] == "--merge-ini")
                Prompt("Could not merge the INI.\n\n" + error.Message, Error);
            return 1;
        }
    }

    private static void Require(bool condition)
    {
        if (!condition)
            throw new InvalidOperationException("Updater self-test failed.");
    }

    private static void SelfTest()
    {
        var before = Encoding.UTF8.GetBytes("; Æ comment\r\n[Speed]\r\nMagic = 0\r\n[custom]\r\nother=42");
        var defaults = Encoding.UTF8.GetBytes("[updates]\ncheck_on_startup=1\n[speed]\nmagic=1\nadded=2\n[custom]\nnext=3\n");
        byte[] merged = IniMerge.AddMissing(before, defaults);
        Require(Encoding.UTF8.GetString(merged) ==
            "; Æ comment\r\n[Speed]\r\nMagic = 0\r\nadded=2\r\n[custom]\r\nother=42\r\nnext=3\r\n\r\n[updates]\r\ncheck_on_startup=1\r\n");
        Require(merged.SequenceEqual(IniMerge.AddMissing(merged, defaults)));
        foreach (Encoding encoding in new[] { new UTF8Encoding(true), Encoding.Unicode, Encoding.BigEndianUnicode })
        {
            const string source = "[speed]\nmagic=0\n[speed]\nMagic=9\n";
            byte[] encoded = encoding.GetPreamble().Concat(encoding.GetBytes(source)).ToArray();
            byte[] output = IniMerge.AddMissing(encoded, Encoding.UTF8.GetBytes("[Speed]\nmagic=1\nadded=2\n"));
            Require(output.SequenceEqual(encoding.GetPreamble().Concat(encoding.GetBytes(
                "[speed]\nmagic=0\nadded=2\n[speed]\nMagic=9\n"))));
        }
        var release = new Release { tag_name = "v0.3.10" };
        Require(Newer(release, new Version("0.3.9")) && !Newer(release, new Version("0.3.10")));
        release.prerelease = true;
        Require(!Newer(release, new Version("0.3.9")));
        string hash = new string('0', 64);
        Require(Compatible(hash + "\n", hash) && !Compatible(hash + "a", hash));
        const string fixtureDll = "previous DLL";
        string scratch = Path.Combine(Path.GetTempPath(), "sef-updater-test-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(scratch);
        try
        {
            string targetDll = Path.Combine(scratch, DllName);
            string targetIni = Path.Combine(scratch, IniName);
            File.WriteAllText(targetDll, fixtureDll);
            File.WriteAllBytes(targetIni, before);
            var nextDll = Encoding.ASCII.GetBytes("new DLL");
            // An open DLL without delete sharing exercises rollback on the last replacement.
            using (File.OpenRead(targetDll))
            {
                bool refused = false;
                try { Install(scratch, nextDll, defaults); }
                catch (IOException) { refused = true; }
                Require(refused && File.ReadAllBytes(targetIni).SequenceEqual(before));
            }
            Install(scratch, nextDll, defaults);
            Require(File.ReadAllText(targetDll + ".previous") == fixtureDll);
            Require(File.ReadAllBytes(targetDll).SequenceEqual(nextDll));
            Require(File.ReadAllBytes(targetIni + ".previous").SequenceEqual(before));
            Require(File.ReadAllBytes(targetIni).SequenceEqual(merged));
        }
        finally
        {
            foreach (string file in Directory.GetFiles(scratch))
                File.Delete(file);
            Directory.Delete(scratch);
        }
    }
}
