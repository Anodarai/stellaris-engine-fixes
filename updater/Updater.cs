using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.IO.Pipes;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;
using Microsoft.Win32.SafeHandles;

internal static class Updater
{
    private const string Repository = "Anodarai/stellaris-engine-fixes";
    private const string DllName = "winmm.dll";
    private const string IniName = "stellaris-engine-fixes.ini";
    private const string CrashReporterName = "sef-crash-reporter.exe";
    private const int MaxPackage = 32 * 1024 * 1024;
    private const int MaxIni = 1024 * 1024;
    private const uint Topmost = 0x50000; // MB_TOPMOST | MB_SETFOREGROUND
    private const uint Error = 0x10;      // MB_ICONERROR
    private const uint Info = 0x40;       // MB_ICONINFORMATION
    private const uint Question = 0x124;  // MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
    private const uint WarningQuestion = 0x134; // MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2
    private const int Ok = 1;             // IDOK
    private const int Yes = 6;            // IDYES
    private const int No = 7;             // IDNO
    private const uint WmCommand = 0x0111;
    private const uint LoadLibrarySearchSystem32 = 0x00000800;
    private const int MaxBetaManifestChecks = 5;
    private static readonly string Folder = AppDomain.CurrentDomain.BaseDirectory;
    private static readonly Regex VersionPattern = new Regex(@"^([0-9]+)\.([0-9]+)\.([0-9]+)(?:-beta\.([1-9][0-9]*))?\z");
    private static readonly Regex DigestPattern = new Regex(@"^sha256:[0-9a-f]{64}\z");
    private static readonly Regex PipePattern = new Regex(@"^sef-updater-[0-9]+-[0-9a-f]{16}\z");

    private struct ReleaseVersion : IComparable<ReleaseVersion>
    {
        public readonly int Major;
        public readonly int Minor;
        public readonly int Patch;
        public readonly int Beta;

        public bool IsBeta { get { return Beta > 0; } }

        public ReleaseVersion(int major, int minor, int patch, int beta = 0)
        {
            Major = major;
            Minor = minor;
            Patch = patch;
            Beta = beta;
        }

        public static bool TryParse(string text, out ReleaseVersion version)
        {
            version = default(ReleaseVersion);
            if (string.IsNullOrEmpty(text))
                return false;
            var match = VersionPattern.Match(text);
            if (!match.Success)
                return false;
            int major, minor, patch, beta = 0;
            if (!int.TryParse(match.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture, out major) ||
                !int.TryParse(match.Groups[2].Value, NumberStyles.None, CultureInfo.InvariantCulture, out minor) ||
                !int.TryParse(match.Groups[3].Value, NumberStyles.None, CultureInfo.InvariantCulture, out patch))
                return false;
            if (match.Groups[4].Success &&
                !int.TryParse(match.Groups[4].Value, NumberStyles.None, CultureInfo.InvariantCulture, out beta))
                return false;
            version = new ReleaseVersion(major, minor, patch, beta);
            return true;
        }

        public static bool TryParseTag(string tag, out ReleaseVersion version)
        {
            version = default(ReleaseVersion);
            if (string.IsNullOrEmpty(tag) || tag[0] != 'v')
                return false;
            return TryParse(tag.Substring(1), out version);
        }

        public int CompareTo(ReleaseVersion other)
        {
            int c = Major.CompareTo(other.Major);
            if (c != 0)
                return c;
            c = Minor.CompareTo(other.Minor);
            if (c != 0)
                return c;
            c = Patch.CompareTo(other.Patch);
            if (c != 0)
                return c;
            if (IsBeta != other.IsBeta)
                return IsBeta ? -1 : 1;
            return Beta.CompareTo(other.Beta);
        }

        public static bool operator >(ReleaseVersion a, ReleaseVersion b) { return a.CompareTo(b) > 0; }
        public static bool operator <(ReleaseVersion a, ReleaseVersion b) { return a.CompareTo(b) < 0; }

        public override string ToString()
        {
            string core = Major.ToString(CultureInfo.InvariantCulture) + "." +
                          Minor.ToString(CultureInfo.InvariantCulture) + "." +
                          Patch.ToString(CultureInfo.InvariantCulture);
            return IsBeta ? core + "-beta." + Beta.ToString(CultureInfo.InvariantCulture) : core;
        }
    }

    private sealed class NativeDialogClient : IDisposable
    {
        private readonly string _pipeName;
        private NamedPipeClientStream _pipe;
        private StreamReader _reader;
        private StreamWriter _writer;
        private bool _failed;

        public NativeDialogClient(string pipeName)
        {
            _pipeName = pipeName;
        }

        public static string Escape(string text)
        {
            var sb = new StringBuilder(text.Length);
            foreach (char c in text)
            {
                if (c == '\r' || c == '\0')
                    continue;
                if (c == '\n')
                    sb.Append(@"\n");
                else if (c == '\t')
                    sb.Append(@"\t");
                else if (c == '\\')
                    sb.Append(@"\\");
                else
                    sb.Append(c);
            }
            return sb.ToString();
        }

        public bool TryPrompt(string verb, string title, string message, out string response)
        {
            response = null;
            if (_failed || string.IsNullOrEmpty(_pipeName))
                return false;
            try
            {
                if (_pipe == null)
                {
                    _pipe = new NamedPipeClientStream(".", _pipeName, PipeDirection.InOut);
                    _pipe.Connect(2000);
                    var utf8 = new UTF8Encoding(false);
                    _reader = new StreamReader(_pipe, utf8, false, 1024, true);
                    _writer = new StreamWriter(_pipe, utf8, 1024, true) { NewLine = "\n", AutoFlush = true };
                }
                _writer.WriteLine(verb + "\t" + Escape(title) + "\t" + Escape(message));
                string reply = _reader.ReadLine();
                if (reply == "YES" || reply == "NO" || reply == "OK")
                {
                    response = reply;
                    return true;
                }
            }
            catch (Exception error)
            {
                Log("Native dialog pipe: " + error.Message);
            }
            _failed = true;
            Dispose();
            return false;
        }

        public void Dispose()
        {
            if (_writer != null) { try { _writer.Dispose(); } catch { } _writer = null; }
            if (_reader != null) { try { _reader.Dispose(); } catch { } _reader = null; }
            if (_pipe != null) { try { _pipe.Dispose(); } catch { } _pipe = null; }
        }
    }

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

    private delegate bool EnumWindowsProc(IntPtr hwnd, IntPtr lParam);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool SetDefaultDllDirectories(uint directoryFlags);

    [DllImport("kernel32.dll")]
    private static extern uint GetCurrentThreadId();

    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int MessageBoxW(IntPtr owner, string text, string caption, uint type);

    [DllImport("user32.dll")]
    private static extern bool EnumThreadWindows(uint threadId, EnumWindowsProc callback, IntPtr lParam);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam);

    private sealed class ProcessWaitHandle : WaitHandle
    {
        public ProcessWaitHandle(IntPtr processHandle)
        {
            SafeWaitHandle = new SafeWaitHandle(processHandle, false);
        }
    }

    private static int Prompt(string message, uint style, string caption = "Stellaris Engine Fixes")
    {
        return MessageBoxW(IntPtr.Zero, message, caption, Topmost | style);
    }

    // Never pass game.MainWindowHandle as the MessageBox owner: if Stellaris exits while a
    // cross-process-owned MessageBox is open, Windows destroys the dialog HWND without ending
    // SoftModalMessageBox, leaving sef-updater.exe hung forever in NtUserWaitMessage.
    // Instead, show an unowned topmost MessageBox and dismiss it cleanly if Stellaris exits.
    private static int PromptWhileRunning(Process game, string message, uint style, int dismissCommand,
        string caption = "Stellaris Engine Fixes")
    {
        uint uiThreadId = GetCurrentThreadId();
        using (var done = new ManualResetEvent(false))
        using (var exited = new ProcessWaitHandle(game.Handle))
        {
            var watcher = new Thread(() =>
            {
                if (WaitHandle.WaitAny(new WaitHandle[] { done, exited }) != 1)
                    return;
                for (int i = 0; i < 100 && !done.WaitOne(50); ++i)
                {
                    EnumThreadWindows(uiThreadId, (hwnd, _) =>
                    {
                        PostMessageW(hwnd, WmCommand, (IntPtr)dismissCommand, IntPtr.Zero);
                        return true;
                    }, IntPtr.Zero);
                }
            });
            watcher.IsBackground = true;
            watcher.Start();
            try
            {
                return Prompt(message, style, caption);
            }
            finally
            {
                done.Set();
                watcher.Join(1000);
            }
        }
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

    private static bool NewerStable(Release release, ReleaseVersion installed)
    {
        ReleaseVersion candidate;
        return release != null && !release.draft && !release.prerelease &&
               ReleaseVersion.TryParseTag(release.tag_name, out candidate) &&
               !candidate.IsBeta && candidate > installed;
    }

    private static bool NewerBeta(Release release, ReleaseVersion installed)
    {
        ReleaseVersion candidate;
        return release != null && !release.draft && release.prerelease &&
               ReleaseVersion.TryParseTag(release.tag_name, out candidate) &&
               candidate.IsBeta && candidate > installed;
    }

    private static Release[] SelectBetaCandidates(Release[] releases, ReleaseVersion installed)
    {
        if (releases == null || releases.Length == 0)
            return new Release[0];
        return releases
            .Where(release => NewerBeta(release, installed))
            .OrderByDescending(release =>
            {
                ReleaseVersion version;
                ReleaseVersion.TryParseTag(release.tag_name, out version);
                return version;
            })
            .ToArray();
    }

    private static bool TryMatchRelease(HttpClient client, Release release, string gameExe, ref string exeHash,
        out string manifest, out Asset zipAsset)
    {
        manifest = null;
        zipAsset = null;
        string name = "stellaris-engine-fixes-" + release.tag_name;
        var manifestAsset = FindAsset(release, name + "-game-sha256.txt");
        var packageAsset = FindAsset(release, name + ".zip");
        if (manifestAsset == null || packageAsset == null)
        {
            Log("Release " + release.tag_name + " has no verified automatic update package.");
            return false;
        }
        string downloadedManifest = Encoding.ASCII.GetString(DownloadAsset(client, manifestAsset, 8192));
        if (exeHash == null)
        {
            using (var exe = File.OpenRead(gameExe))
                exeHash = Hash(exe);
        }
        if (!Compatible(downloadedManifest, exeHash))
            return false;
        manifest = downloadedManifest;
        zipAsset = packageAsset;
        return true;
    }

    private static byte[] PackageFile(ZipArchive zip, string name, int limit, bool optional = false)
    {
        // Extract only the named root entries. Additional files in the archive are optional mods.
        var entry = zip.Entries.SingleOrDefault(item => item.FullName == name);
        if (entry == null && optional)
            return null;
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
        // Use an actual open so a permissions failure cannot be mistaken for a missing file.
        try { return ReadFile(path, limit); }
        catch (FileNotFoundException) { return null; }
    }

    private static void WriteWithBackup(string path, byte[] before, byte[] after, int limit = MaxIni)
    {
        if (before != null && before.SequenceEqual(after))
            return;
        ReplaceFromSnapshot(path, before, after, limit, path + ".previous");
    }

    private static void Rollback(string path, byte[] before, byte[] after, int limit)
    {
        if (before == null || before.SequenceEqual(after))
            return;
        // Roll back only if the installed file still matches what we wrote.
        try { ReplaceFromSnapshot(path, after, before, limit, null); }
        catch (Exception error) { Log(Path.GetFileName(path) + " rollback: " + error.Message); }
    }

    private static void Install(string folder, byte[] dll, byte[] defaults, byte[] crashReporter)
    {
        string iniPath = Path.Combine(folder, IniName);
        string dllPath = Path.Combine(folder, DllName);
        string reporterPath = Path.Combine(folder, CrashReporterName);
        byte[] oldDll = ReadFile(dllPath, MaxPackage);
        byte[] oldIni = ReadOptionalFile(iniPath);
        byte[] oldReporter = crashReporter == null ? null : ReadOptionalFile(reporterPath, MaxPackage);
        byte[] newIni = IniMerge.AddMissing(oldIni, defaults);
        WriteWithBackup(iniPath, oldIni, newIni);
        bool dllInstalled = false;
        try
        {
            WriteWithBackup(dllPath, oldDll, dll, MaxPackage);
            dllInstalled = true;
            if (crashReporter != null)
                WriteWithBackup(reporterPath, oldReporter, crashReporter, MaxPackage);
        }
        catch
        {
            if (dllInstalled)
                Rollback(dllPath, oldDll, dll, MaxPackage);
            Rollback(iniPath, oldIni, newIni, MaxIni);
            throw;
        }
    }

    private static bool TryParseCheckArgs(string[] args, out int pid, out long started,
        out ReleaseVersion installed, out string pipeName, out bool unsupportedBuild)
    {
        pid = 0;
        started = 0;
        installed = default(ReleaseVersion);
        pipeName = null;
        unsupportedBuild = false;
        if (args == null || args.Length < 4 || args[0] != "--check")
            return false;
        if (!int.TryParse(args[1], out pid) || !long.TryParse(args[2], out started) ||
            !ReleaseVersion.TryParse(args[3], out installed))
            return false;
        for (int i = 4; i < args.Length; ++i)
        {
            if (args[i] == "--unsupported")
            {
                if (unsupportedBuild)
                    return false;
                unsupportedBuild = true;
            }
            else if (args[i] == "--pipe")
            {
                if (pipeName != null || i + 1 >= args.Length || !PipePattern.IsMatch(args[i + 1] ?? ""))
                    return false;
                pipeName = args[++i];
            }
            else
            {
                return false;
            }
        }
        return true;
    }

    private static void Check(Process game, ReleaseVersion installed, string gameExe, string pipeName,
        bool unsupportedBuild)
    {
        bool accepted = false;
        using (var nativeUi = string.IsNullOrEmpty(pipeName) ? null : new NativeDialogClient(pipeName))
        {
            try
            {
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
                using (var client = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false }))
                {
                    client.Timeout = TimeSpan.FromSeconds(15);
                    client.MaxResponseContentBufferSize = MaxPackage;
                    client.DefaultRequestHeaders.UserAgent.ParseAdd("Stellaris-Engine-Fixes/" + installed);
                    client.DefaultRequestHeaders.Add("X-GitHub-Api-Version", "2022-11-28");
                    var serializer = new JavaScriptSerializer();

                    Release release = null;
                    string manifest = null;
                    Asset zipAsset = null;
                    string exeHash = null;
                    bool isBeta = false;

                    var latestApi = new Uri("https://api.github.com/repos/" + Repository + "/releases/latest");
                    string latestJson = Encoding.UTF8.GetString(Download(client, latestApi, MaxIni, "application/vnd.github+json"));
                    var latest = serializer.Deserialize<Release>(latestJson);
                    if (game.HasExited)
                        return;
                    if (NewerStable(latest, installed) &&
                        TryMatchRelease(client, latest, gameExe, ref exeHash, out manifest, out zipAsset))
                    {
                        release = latest;
                    }

                    // Only offer a beta when the installed build does not support this stellaris.exe
                    // and no newer stable release supports it.
                    if (release == null && unsupportedBuild && !game.HasExited)
                    {
                        var listApi = new Uri("https://api.github.com/repos/" + Repository + "/releases?per_page=20");
                        string listJson = Encoding.UTF8.GetString(Download(client, listApi, MaxIni, "application/vnd.github+json"));
                        var releases = serializer.Deserialize<Release[]>(listJson);
                        int checkedCount = 0;
                        foreach (var beta in SelectBetaCandidates(releases, installed))
                        {
                            if (game.HasExited || ++checkedCount > MaxBetaManifestChecks)
                                break;
                            if (TryMatchRelease(client, beta, gameExe, ref exeHash, out manifest, out zipAsset))
                            {
                                release = beta;
                                isBeta = true;
                                break;
                            }
                        }
                    }

                    if (release == null || game.HasExited)
                        return;

                    string promptTitle = isBeta ? "Stellaris Engine Fixes (Untested Beta)" : "Stellaris Engine Fixes";
                    string askMessage = isBeta
                        ? "Beta version " + release.tag_name + " supports this copy of Stellaris, " +
                          "but it has not been tested and may break or cause crashes.\n\n" +
                          "Download and install this untested beta when you restart? Existing INI settings will be kept."
                        : "Version " + release.tag_name + " supports this copy of Stellaris.\n\n" +
                          "Download and install it when you restart? Existing INI settings will be kept.";
                    uint promptStyle = isBeta ? WarningQuestion : Question;

                    bool confirmed;
                    string reply;
                    if (nativeUi != null && nativeUi.TryPrompt("YESNO", promptTitle, askMessage, out reply))
                    {
                        confirmed = reply == "YES";
                    }
                    else
                    {
                        if (game.HasExited)
                            return;
                        confirmed = PromptWhileRunning(game, askMessage, promptStyle, No, promptTitle) == Yes;
                    }
                    if (game.HasExited || !confirmed)
                        return;

                    accepted = true;
                    byte[] dll, defaults, crashReporter;
                    using (var bytes = new MemoryStream(DownloadAsset(client, zipAsset, MaxPackage)))
                    using (var zip = new ZipArchive(bytes))
                    {
                        dll = PackageFile(zip, DllName, MaxPackage);
                        defaults = PackageFile(zip, IniName, MaxIni);
                        crashReporter = PackageFile(zip, CrashReporterName, MaxPackage, optional: true);
                    }
                    IniMerge.AddMissing(null, defaults); // Validate the packaged INI before prompting for restart.
                    if (!game.HasExited)
                    {
                        string readyMessage = "The update is ready. Exit Stellaris normally, then wait for the " +
                            "installation confirmation before starting it again.";
                        if (nativeUi == null || !nativeUi.TryPrompt("OK", "Stellaris Engine Fixes", readyMessage, out reply))
                        {
                            if (!game.HasExited)
                                PromptWhileRunning(game, readyMessage, Info, Ok);
                        }
                    }
                    if (nativeUi != null)
                        nativeUi.Dispose();
                    game.WaitForExit();

                    // Keep the exe open without write/delete sharing until installation is complete.
                    using (var exe = File.OpenRead(gameExe))
                    {
                        if (!Compatible(manifest, Hash(exe)))
                            throw new InvalidOperationException("Stellaris changed during restart. Check for updates again.");
                        Install(Folder, dll, defaults, crashReporter);
                    }
                    Log("Installed " + release.tag_name + ".");
                    Prompt("Installed " + release.tag_name + ". You can start Stellaris again.", Info);
                }
            }
            catch (Exception error)
            {
                Log(error.ToString());
                if (accepted)
                {
                    string errorMessage = "The update could not be installed.\n\n" + error.Message;
                    string ignored;
                    if (game.HasExited || nativeUi == null ||
                        !nativeUi.TryPrompt("OK", "Stellaris Engine Fixes", errorMessage, out ignored))
                    {
                        Prompt(errorMessage, Error);
                    }
                }
            }
        }
    }

    private static int Main(string[] args)
    {
        try
        {
            // Keep subsequent dynamic DLL loads (e.g. MessageBox sound -> winmm.dll) in System32
            // rather than loading the game folder's proxy winmm.dll.
            try { SetDefaultDllDirectories(LoadLibrarySearchSystem32); } catch { }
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
                    ReleaseVersion installed;
                    string pipeName;
                    bool unsupportedBuild;
                    if (!TryParseCheckArgs(args, out pid, out started, out installed, out pipeName, out unsupportedBuild))
                        return 2;
                    using (var game = Process.GetProcessById(pid))
                    {
                        string expectedExe = Path.Combine(Folder, "stellaris.exe");
                        if (game.Handle == IntPtr.Zero || game.StartTime.ToFileTimeUtc() != started ||
                            !String.Equals(game.MainModule.FileName, expectedExe, StringComparison.OrdinalIgnoreCase))
                            return 2;
                        Check(game, installed, expectedExe, pipeName, unsupportedBuild);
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
        ReleaseVersion v039, v0310, v0310b1, v0310b2, v0310b10, bad;
        Require(ReleaseVersion.TryParse("0.3.9", out v039) && !v039.IsBeta && v039.ToString() == "0.3.9");
        Require(ReleaseVersion.TryParse("0.3.10", out v0310) && !v0310.IsBeta && v0310.ToString() == "0.3.10");
        Require(ReleaseVersion.TryParse("0.3.10-beta.1", out v0310b1) && v0310b1.IsBeta && v0310b1.ToString() == "0.3.10-beta.1");
        Require(ReleaseVersion.TryParse("0.3.10-beta.2", out v0310b2) && v0310b2.IsBeta);
        Require(ReleaseVersion.TryParse("0.3.10-beta.10", out v0310b10) && v0310b10.IsBeta);
        Require(!ReleaseVersion.TryParse("0.3", out bad));
        Require(!ReleaseVersion.TryParse("0.3.10-beta", out bad));
        Require(!ReleaseVersion.TryParse("0.3.10-beta.0", out bad));
        Require(!ReleaseVersion.TryParse("0.3.10-beta.01", out bad));
        Require(!ReleaseVersion.TryParse("0.3.10-alpha.1", out bad));
        Require(!ReleaseVersion.TryParse("v0.3.10", out bad));
        Require(v039 < v0310b1 && v0310b1 < v0310b2 && v0310b2 < v0310b10 && v0310b10 < v0310);

        var stableRelease = new Release { tag_name = "v0.3.10" };
        Require(NewerStable(stableRelease, v039) && NewerStable(stableRelease, v0310b1) && !NewerStable(stableRelease, v0310));
        Require(!NewerBeta(stableRelease, v039));
        var mistaggedPrerelease = new Release { tag_name = "v0.3.10", prerelease = true };
        Require(!NewerStable(mistaggedPrerelease, v039) && !NewerBeta(mistaggedPrerelease, v039));
        var mistaggedStable = new Release { tag_name = "v0.3.10-beta.1", prerelease = false };
        Require(!NewerStable(mistaggedStable, v039) && !NewerBeta(mistaggedStable, v039));
        var beta1 = new Release { tag_name = "v0.3.10-beta.1", prerelease = true };
        var beta2 = new Release { tag_name = "v0.3.10-beta.2", prerelease = true };
        var betaDraft = new Release { tag_name = "v0.3.10-beta.3", prerelease = true, draft = true };
        Require(!NewerStable(beta1, v039) && NewerBeta(beta1, v039) && !NewerBeta(beta1, v0310b1) && !NewerBeta(beta1, v0310));
        Require(NewerBeta(beta2, v0310b1) && !NewerBeta(betaDraft, v039));
        var orderedBetas = SelectBetaCandidates(new[] { beta1, stableRelease, betaDraft, beta2, mistaggedPrerelease }, v039);
        Require(orderedBetas.Length == 2 && orderedBetas[0].tag_name == "v0.3.10-beta.2" && orderedBetas[1].tag_name == "v0.3.10-beta.1");

        string hash = new string('0', 64);
        Require(Compatible(hash + "\n", hash) && !Compatible(hash + "a", hash));
        Require(NativeDialogClient.Escape("a\r\nb\tc\\d") == @"a\nb\tc\\d");
        string testPipe = "sef-updater-0-" + Guid.NewGuid().ToString("N").Substring(0, 16);
        Require(PipePattern.IsMatch(testPipe));
        int parsedPid;
        long parsedStarted;
        ReleaseVersion parsedVer;
        string parsedPipe;
        bool parsedUnsupported;
        Require(TryParseCheckArgs(new[] { "--check", "123", "456", "0.4.3" },
            out parsedPid, out parsedStarted, out parsedVer, out parsedPipe, out parsedUnsupported) &&
            parsedPid == 123 && parsedStarted == 456 && !parsedVer.IsBeta && parsedPipe == null && !parsedUnsupported);
        Require(TryParseCheckArgs(new[] { "--check", "123", "456", "0.4.4-beta.1", "--unsupported", "--pipe", testPipe },
            out parsedPid, out parsedStarted, out parsedVer, out parsedPipe, out parsedUnsupported) &&
            parsedVer.IsBeta && parsedVer.Beta == 1 && parsedPipe == testPipe && parsedUnsupported);
        Require(!TryParseCheckArgs(new[] { "--check", "123", "456", "0.4.3", "--unsupported", "--unsupported" },
            out parsedPid, out parsedStarted, out parsedVer, out parsedPipe, out parsedUnsupported));
        Require(!TryParseCheckArgs(new[] { "--check", "123", "456", "0.4.3", "--unknown" },
            out parsedPid, out parsedStarted, out parsedVer, out parsedPipe, out parsedUnsupported));
        string capturedLine1 = null, capturedLine2 = null;
        var serverThread = new Thread(() =>
        {
            using (var server = new NamedPipeServerStream(testPipe, PipeDirection.InOut, 1))
            {
                server.WaitForConnection();
                var utf8 = new UTF8Encoding(false);
                using (var reader = new StreamReader(server, utf8, false, 1024, true))
                using (var writer = new StreamWriter(server, utf8, 1024, true) { NewLine = "\n", AutoFlush = true })
                {
                    capturedLine1 = reader.ReadLine();
                    writer.WriteLine("YES");
                    capturedLine2 = reader.ReadLine();
                    writer.WriteLine("OK");
                    reader.ReadLine();
                    writer.WriteLine("FALLBACK");
                }
            }
        });
        serverThread.IsBackground = true;
        serverThread.Start();
        using (var client = new NativeDialogClient(testPipe))
        {
            string reply;
            Require(client.TryPrompt("YESNO", "Title", "Line 1\nLine 2", out reply) && reply == "YES");
            Require(client.TryPrompt("OK", "Title", "Ready", out reply) && reply == "OK");
            Require(!client.TryPrompt("OK", "Title", "Fallback", out reply));
        }
        serverThread.Join(2000);
        Require(capturedLine1 == @"YESNO	Title	Line 1\nLine 2");
        Require(capturedLine2 == "OK\tTitle\tReady");

        var reporter = Encoding.ASCII.GetBytes("crash reporter");
        using (var package = new MemoryStream())
        {
            using (var zip = new ZipArchive(package, ZipArchiveMode.Create, leaveOpen: true))
            using (var entry = zip.CreateEntry(CrashReporterName).Open())
                entry.Write(reporter, 0, reporter.Length);
            package.Position = 0;
            using (var zip = new ZipArchive(package))
            {
                Require(PackageFile(zip, CrashReporterName, MaxPackage, optional: true).SequenceEqual(reporter));
                Require(PackageFile(zip, "missing.exe", MaxPackage, optional: true) == null);
            }
        }

        const string fixtureDll = "previous DLL";
        string scratch = Path.Combine(Path.GetTempPath(), "sef-updater-test-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(scratch);
        try
        {
            string targetDll = Path.Combine(scratch, DllName);
            string targetIni = Path.Combine(scratch, IniName);
            string targetReporter = Path.Combine(scratch, CrashReporterName);
            File.WriteAllText(targetDll, fixtureDll);
            File.WriteAllBytes(targetIni, before);
            var nextDll = Encoding.ASCII.GetBytes("new DLL");
            // An open DLL without delete sharing prevents installation after the INI merge.
            using (File.OpenRead(targetDll))
            {
                bool refused = false;
                try { Install(scratch, nextDll, defaults, reporter); }
                catch (IOException) { refused = true; }
                Require(refused && File.ReadAllBytes(targetIni).SequenceEqual(before) && !File.Exists(targetReporter));
            }
            Install(scratch, nextDll, defaults, reporter);
            Require(File.ReadAllText(targetDll + ".previous") == fixtureDll);
            Require(File.ReadAllBytes(targetDll).SequenceEqual(nextDll));
            Require(File.ReadAllBytes(targetIni + ".previous").SequenceEqual(before));
            Require(File.ReadAllBytes(targetIni).SequenceEqual(merged));
            Require(File.ReadAllBytes(targetReporter).SequenceEqual(reporter));

            var laterDll = Encoding.ASCII.GetBytes("later DLL");
            var laterReporter = Encoding.ASCII.GetBytes("later crash reporter");
            var laterDefaults = Encoding.UTF8.GetBytes("[crash_reporting]\ngithub_reporter=1\n");
            using (File.OpenRead(targetReporter))
            {
                bool refused = false;
                try { Install(scratch, laterDll, laterDefaults, laterReporter); }
                catch (IOException) { refused = true; }
                Require(refused && File.ReadAllBytes(targetReporter).SequenceEqual(reporter));
                Require(File.ReadAllBytes(targetDll).SequenceEqual(nextDll));
                Require(File.ReadAllBytes(targetIni).SequenceEqual(merged));
            }
            Install(scratch, laterDll, laterDefaults, null);
            Require(File.ReadAllBytes(targetReporter).SequenceEqual(reporter));
            Install(scratch, laterDll, laterDefaults, laterReporter);
            Require(File.ReadAllBytes(targetReporter).SequenceEqual(laterReporter));
            Require(File.ReadAllBytes(targetReporter + ".previous").SequenceEqual(reporter));
        }
        finally
        {
            foreach (string file in Directory.GetFiles(scratch))
                File.Delete(file);
            Directory.Delete(scratch);
        }
    }
}
