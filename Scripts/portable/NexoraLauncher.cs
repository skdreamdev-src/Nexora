// Nexora portable launcher: one .exe that carries the whole game.
//
// The file is this small program followed by a ZIP of the game, its voice service and its webcam
// tracker (each helper with its own Python), and a footer that says where the ZIP starts. On the
// first start it unpacks the ZIP into %LOCALAPPDATA%\Nexora\App\<version> (with a progress
// window); later starts skip that. Then it does what "Play Nexora" does: starts the voice service,
// starts the webcam tracker when Windows reports a camera, runs the game, and stops the helpers
// when the game closes.
//
// Built by Scripts\build_portable.ps1 with the C# compiler that comes with Windows (.NET Framework
// 4.x), so it is written in C# 5.
//
// Options (everything else goes to the game):
//   --nexora-extract-only          unpack and exit
//   --nexora-no-voice              do not start the voice service
//   --nexora-no-tracking           do not start the webcam tracker
//   --nexora-voice-args=<args>     extra arguments for the voice service (tests)
//   --nexora-tracker-args=<args>   extra arguments for the webcam tracker, e.g. "--camera 1"
//   --nexora-camera-check          only show the camera picture with the detected arms (no game)
//   --nexora-tracker-external      keep webcam tracking on but start no tracker (a test runs its own)
//
// Logs of the helpers: %LOCALAPPDATA%\Nexora\Logs. The game's settings and saves:
// %LOCALAPPDATA%\Nexora\Saved.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Net.NetworkInformation;
using System.Text;
using System.Threading;
using System.Windows.Forms;

static class NexoraLauncher
{
    const string Magic = "NEXORA-PORTABLE1";
    const int FooterSize = 16 + 8 + 8 + 32;
    const int VoicePort = 47781;

    static string LogDir;

    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        try
        {
            return Run(args);
        }
        catch (Exception e)
        {
            MessageBox.Show("Nexora could not start:\n\n" + e.Message, "Nexora", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 3;
        }
    }

    static int Run(string[] args)
    {
        string self = Application.ExecutablePath;
        long offset, length;
        string version;
        ReadFooter(self, out offset, out length, out version);

        string baseDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Nexora");
        string appDir = Path.Combine(Path.Combine(baseDir, "App"), version);
        LogDir = Path.Combine(baseDir, "Logs");
        Directory.CreateDirectory(LogDir);

        bool extractOnly = false, noVoice = false, noTracking = false, externalTracker = false, cameraCheck = false;
        string voiceArgs = "", trackerArgs = "";
        StringBuilder gameArgs = new StringBuilder();
        foreach (string a in args)
        {
            if (a == "--nexora-extract-only") extractOnly = true;
            else if (a == "--nexora-no-voice") noVoice = true;
            else if (a == "--nexora-no-tracking") noTracking = true;
            else if (a == "--nexora-tracker-external") externalTracker = true;
            else if (a == "--nexora-camera-check") cameraCheck = true;
            else if (a.StartsWith("--nexora-voice-args=")) voiceArgs = a.Substring("--nexora-voice-args=".Length);
            else if (a.StartsWith("--nexora-tracker-args=")) trackerArgs = a.Substring("--nexora-tracker-args=".Length);
            else gameArgs.Append(' ').Append(Quote(a));
        }

        if (!File.Exists(Path.Combine(appDir, ".complete")))
        {
            if (!Unpack(self, offset, length, appDir))
            {
                return 2;
            }
            RemoveOldVersions(Path.Combine(baseDir, "App"), version);
        }
        if (extractOnly)
        {
            return 0;
        }

        string python = Path.Combine(appDir, @"Python\python.exe");
        List<Process> helpers = new List<Process>();
        try
        {
            // 1. Voice service: Tobi's voice, and speech recognition once the microphone is allowed in the game.
            // A service already listening (another copy of Nexora, or a developer's) is used as it is.
            int voicePort = VoicePort;
            System.Text.RegularExpressions.Match pm = System.Text.RegularExpressions.Regex.Match(voiceArgs, @"--port[ =](\d+)");
            if (pm.Success) voicePort = int.Parse(pm.Groups[1].Value);
            if (!noVoice && !cameraCheck && !IsListening(voicePort))
            {
                string llm = string.IsNullOrEmpty(Environment.GetEnvironmentVariable("ANTHROPIC_API_KEY")) ? "" : " --llm anthropic";
                Process v = StartHelper(python, Path.Combine(appDir, "Voice"), "run_voice.py", "serve --config config\\portable.toml" + llm + " " + voiceArgs, "voice");
                if (v != null) helpers.Add(v);
            }
            // 2. Webcam tracker: always. It looks for a camera itself (also one that is plugged in later,
            //    or a virtual one Windows does not list as a device) and tells the game what it finds.
            bool tracking = externalTracker;
            if (!externalTracker && !noTracking)
            {
                Process t = StartHelper(python, Path.Combine(appDir, "Tracking"), "run_tracker.py", "run " + (cameraCheck ? "--preview " : "") + trackerArgs, "tracker");
                if (t != null)
                {
                    helpers.Add(t);
                    tracking = true;
                    // The game may use every processor core; the camera must not fall behind it.
                    try { t.PriorityClass = ProcessPriorityClass.AboveNormal; } catch { }
                }
            }
            if (cameraCheck)
            {
                foreach (Process h in helpers) h.WaitForExit();
                return 0;
            }
            // 3. The game. Without a tracker, webcam tracking is off for this run.
            ProcessStartInfo g = new ProcessStartInfo(Path.Combine(appDir, @"Game\Nexora.exe"));
            g.Arguments = (tracking ? "" : "-NoNexoraTracking") + gameArgs.ToString();
            g.UseShellExecute = false;
            g.WorkingDirectory = Path.Combine(appDir, "Game");
            Process game = Process.Start(g);
            game.WaitForExit();
            return game.ExitCode;
        }
        finally
        {
            foreach (Process h in helpers)
            {
                StopTree(h);
            }
        }
    }

    // ------------------------------------------------------------------ payload

    static void ReadFooter(string path, out long offset, out long length, out string version)
    {
        using (FileStream f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            if (f.Length < FooterSize) throw new InvalidDataException("This copy of Nexora is incomplete.");
            byte[] b = new byte[FooterSize];
            f.Seek(-FooterSize, SeekOrigin.End);
            ReadAll(f, b);
            string magic = Encoding.ASCII.GetString(b, 0, 16);
            if (magic != Magic) throw new InvalidDataException("This copy of Nexora is incomplete or damaged (no game data found).");
            offset = BitConverter.ToInt64(b, 16);
            length = BitConverter.ToInt64(b, 24);
            version = Encoding.ASCII.GetString(b, 32, 32).Trim('\0', ' ');
            if (offset <= 0 || length <= 0 || offset + length > f.Length - FooterSize) throw new InvalidDataException("This copy of Nexora is damaged.");
        }
    }

    static void ReadAll(Stream s, byte[] b)
    {
        int got = 0;
        while (got < b.Length)
        {
            int n = s.Read(b, got, b.Length - got);
            if (n <= 0) throw new EndOfStreamException();
            got += n;
        }
    }

    /// <summary>A read-only window onto part of a file (the ZIP inside this .exe).</summary>
    sealed class SubStream : Stream
    {
        readonly Stream inner;
        readonly long start, len;
        long pos;
        public SubStream(Stream inner, long start, long len) { this.inner = inner; this.start = start; this.len = len; }
        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return false; } }
        public override long Length { get { return len; } }
        public override long Position { get { return pos; } set { pos = value; } }
        public override void Flush() { }
        public override int Read(byte[] buffer, int off, int count)
        {
            long left = len - pos;
            if (left <= 0) return 0;
            if (count > left) count = (int)left;
            inner.Seek(start + pos, SeekOrigin.Begin);
            int n = inner.Read(buffer, off, count);
            pos += n;
            return n;
        }
        public override long Seek(long o, SeekOrigin origin)
        {
            pos = origin == SeekOrigin.Begin ? o : origin == SeekOrigin.Current ? pos + o : len + o;
            return pos;
        }
        public override void SetLength(long value) { throw new NotSupportedException(); }
        public override void Write(byte[] buffer, int off, int count) { throw new NotSupportedException(); }
    }

    static bool Unpack(string self, long offset, long length, string appDir)
    {
        Form form = new Form();
        form.Text = "Nexora";
        form.FormBorderStyle = FormBorderStyle.FixedDialog;
        form.MaximizeBox = false;
        form.MinimizeBox = false;
        form.StartPosition = FormStartPosition.CenterScreen;
        form.ClientSize = new Size(460, 110);
        form.BackColor = Color.FromArgb(14, 17, 23);
        try { form.Icon = Icon.ExtractAssociatedIcon(self); } catch { }
        Label label = new Label();
        label.ForeColor = Color.FromArgb(235, 240, 245);
        label.Font = new Font("Segoe UI", 10f);
        label.SetBounds(16, 14, 430, 44);
        label.Text = "Setting up Nexora (first start only)...";
        ProgressBar bar = new ProgressBar();
        bar.SetBounds(16, 66, 428, 22);
        bar.Maximum = 1000;
        form.Controls.Add(label);
        form.Controls.Add(bar);

        Exception failure = null;
        Thread worker = new Thread(delegate ()
        {
            try
            {
                Extract(self, offset, length, appDir, delegate (double p, string what)
                {
                    form.BeginInvoke((MethodInvoker)delegate
                    {
                        bar.Value = Math.Max(0, Math.Min(1000, (int)(p * 1000)));
                        label.Text = what;
                    });
                });
            }
            catch (Exception e)
            {
                failure = e;
            }
            form.BeginInvoke((MethodInvoker)delegate { form.Close(); });
        });
        worker.IsBackground = true;
        form.Shown += delegate { worker.Start(); };
        Application.Run(form);
        worker.Join();
        if (failure != null)
        {
            MessageBox.Show("Nexora could not be set up:\n\n" + failure.Message, "Nexora", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return false;
        }
        return true;
    }

    delegate void Progress(double fraction, string what);

    static void Extract(string self, long offset, long length, string appDir, Progress progress)
    {
        string partial = appDir + ".partial";
        if (Directory.Exists(partial)) Directory.Delete(partial, true);
        Directory.CreateDirectory(partial);
        string root = Path.GetFullPath(partial) + Path.DirectorySeparatorChar;
        using (FileStream f = new FileStream(self, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
        using (ZipArchive zip = new ZipArchive(new SubStream(f, offset, length), ZipArchiveMode.Read))
        {
            long total = 0, done = 0;
            foreach (ZipArchiveEntry e in zip.Entries) total += e.Length;
            DriveInfo drive = new DriveInfo(Path.GetPathRoot(root));
            if (drive.AvailableFreeSpace < total + (256L << 20))
            {
                throw new IOException(string.Format("Not enough free space on {0}: Nexora needs {1:N1} GB.", drive.Name, (total + (256L << 20)) / 1e9));
            }
            byte[] buffer = new byte[1 << 20];
            foreach (ZipArchiveEntry e in zip.Entries)
            {
                string target = Path.GetFullPath(Path.Combine(partial, e.FullName.Replace('/', Path.DirectorySeparatorChar)));
                if (!target.StartsWith(root, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Unsafe path in the game data: " + e.FullName);
                if (e.FullName.EndsWith("/"))
                {
                    Directory.CreateDirectory(target);
                    continue;
                }
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                using (Stream src = e.Open())
                using (FileStream dst = new FileStream(target, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
                {
                    int n;
                    while ((n = src.Read(buffer, 0, buffer.Length)) > 0)
                    {
                        dst.Write(buffer, 0, n);
                        done += n;
                    }
                }
                progress(total > 0 ? (double)done / total : 1.0, string.Format("Setting up Nexora (first start only): {0:N0} of {1:N0} MB", done >> 20, total >> 20));
            }
        }
        File.WriteAllText(Path.Combine(partial, ".complete"), DateTime.UtcNow.ToString("o"));
        if (Directory.Exists(appDir)) Directory.Delete(appDir, true);
        Directory.Move(partial, appDir);
    }

    static void RemoveOldVersions(string appRoot, string keep)
    {
        try
        {
            foreach (string d in Directory.GetDirectories(appRoot))
            {
                if (!string.Equals(Path.GetFileName(d), keep, StringComparison.OrdinalIgnoreCase))
                {
                    try { Directory.Delete(d, true); } catch { }
                }
            }
        }
        catch { }
    }

    // ------------------------------------------------------------------ helpers

    static bool IsListening(int port)
    {
        try
        {
            foreach (System.Net.IPEndPoint ep in IPGlobalProperties.GetIPGlobalProperties().GetActiveTcpListeners())
            {
                if (ep.Port == port) return true;
            }
        }
        catch { }
        return false;
    }

    static Process StartHelper(string python, string dir, string script, string args, string name)
    {
        if (!File.Exists(python) || !File.Exists(Path.Combine(dir, script)))
        {
            return null;
        }
        ProcessStartInfo p = new ProcessStartInfo(python, "-I \"" + Path.Combine(dir, script) + "\" " + args);
        p.WorkingDirectory = dir;
        p.UseShellExecute = false;
        p.CreateNoWindow = true;
        p.RedirectStandardOutput = true;
        p.RedirectStandardError = true;
        p.EnvironmentVariables["PYTHONUNBUFFERED"] = "1";
        p.EnvironmentVariables["HF_HUB_OFFLINE"] = "1";
        Process proc = Process.Start(p);
        Job.Add(proc);
        StreamWriter log = new StreamWriter(Path.Combine(LogDir, name + ".log"), false, new UTF8Encoding(false));
        log.AutoFlush = true;
        object gate = new object();
        DataReceivedEventHandler write = delegate (object sender, DataReceivedEventArgs e)
        {
            if (e.Data != null) lock (gate) { try { log.WriteLine(e.Data); } catch { } }
        };
        proc.OutputDataReceived += write;
        proc.ErrorDataReceived += write;
        proc.BeginOutputReadLine();
        proc.BeginErrorReadLine();
        return proc;
    }

    static void StopTree(Process p)
    {
        try
        {
            if (p.HasExited) return;
            ProcessStartInfo k = new ProcessStartInfo("taskkill", "/PID " + p.Id + " /T /F");
            k.CreateNoWindow = true;
            k.UseShellExecute = false;
            Process.Start(k).WaitForExit(5000);
        }
        catch { }
    }

    /// <summary>Helpers belong to a job that ends with this process, so none is left behind even
    /// when the launcher itself is closed or crashes.</summary>
    static class Job
    {
        [StructLayout(LayoutKind.Sequential)]
        struct Basic
        {
            public long PerProcessUserTimeLimit, PerJobUserTimeLimit;
            public uint LimitFlags;
            public UIntPtr MinimumWorkingSetSize, MaximumWorkingSetSize;
            public uint ActiveProcessLimit;
            public UIntPtr Affinity;
            public uint PriorityClass, SchedulingClass;
        }

        [StructLayout(LayoutKind.Sequential)]
        struct Extended
        {
            public Basic BasicLimit;
            public ulong ReadOps, WriteOps, OtherOps, ReadBytes, WriteBytes, OtherBytes;
            public UIntPtr ProcessMemoryLimit, JobMemoryLimit, PeakProcessMemoryUsed, PeakJobMemoryUsed;
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr security, string name);
        [DllImport("kernel32.dll")] static extern bool SetInformationJobObject(IntPtr job, int kind, ref Extended info, int size);
        [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);

        static IntPtr handle = IntPtr.Zero;

        public static void Add(Process p)
        {
            try
            {
                if (handle == IntPtr.Zero)
                {
                    handle = CreateJobObject(IntPtr.Zero, null);
                    Extended e = new Extended();
                    e.BasicLimit.LimitFlags = 0x2000; // kill on close
                    SetInformationJobObject(handle, 9, ref e, Marshal.SizeOf(typeof(Extended)));
                }
                AssignProcessToJobObject(handle, p.Handle);
            }
            catch { }
        }
    }

    static string Quote(string a)
    {
        return a.Length > 0 && a.IndexOfAny(new[] { ' ', '\t', '"' }) < 0 ? a : "\"" + a.Replace("\"", "\\\"") + "\"";
    }
}
