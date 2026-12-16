using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;
#if !UNINSTALLER_ONLY
using System.IO.Compression;
#endif

namespace SpireInstaller
{
    internal static class Program
    {
        private const string AppDisplayName = "杀戮尖塔 C++ (Slay the Spire C++)";
        private const string AppVersion = "1.0.0";
        private const string AppPublisher = "SlayTheSpireCpp";
        private const string ManifestFileName = "install_manifest.txt";

        [STAThread]
        private static int Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);

            bool uninstallMode = false;
            bool silent = false;
            string customDir = null;
            string regKeyName = "SlayTheSpireCpp";
#if !UNINSTALLER_ONLY
            bool noShortcuts = false;
            bool noDevTools = false;
            bool noReg = false;
#endif

#if UNINSTALLER_ONLY
            uninstallMode = true;
#endif

            foreach (string raw in args)
            {
                if (string.IsNullOrEmpty(raw)) continue;
                string arg = raw.Trim();
                if (arg.Equals("--uninstall", StringComparison.OrdinalIgnoreCase) ||
                    arg.Equals("/U", StringComparison.OrdinalIgnoreCase))
                {
                    uninstallMode = true;
                }
                else if (arg.Equals("/S", StringComparison.OrdinalIgnoreCase) ||
                         arg.Equals("--silent", StringComparison.OrdinalIgnoreCase))
                {
                    silent = true;
                }
#if !UNINSTALLER_ONLY
                else if (arg.Equals("/NO_SHORTCUTS", StringComparison.OrdinalIgnoreCase))
                {
                    noShortcuts = true;
                }
                else if (arg.Equals("/NO_DEVTOOLS", StringComparison.OrdinalIgnoreCase))
                {
                    noDevTools = true;
                }
                else if (arg.Equals("/NO_REG", StringComparison.OrdinalIgnoreCase))
                {
                    noReg = true;
                }
#endif
                else if (arg.StartsWith("/D=", StringComparison.OrdinalIgnoreCase))
                {
                    customDir = arg.Substring(3).Trim().Trim('"');
                }
                else if (arg.StartsWith("/REG_KEY=", StringComparison.OrdinalIgnoreCase))
                {
                    string rk = arg.Substring(9).Trim().Trim('"');
                    if (!string.IsNullOrEmpty(rk)) regKeyName = rk;
                }
            }

            if (uninstallMode)
            {
                return RunUninstall(silent, customDir, regKeyName);
            }

#if !UNINSTALLER_ONLY
            string defaultDir = !string.IsNullOrEmpty(customDir)
                ? customDir
                : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "SlayTheSpireCpp");

            if (silent)
            {
                string silentErr;
                return InstallCore(
                    defaultDir,
                    createDesktopShortcut: !noShortcuts,
                    createStartMenuShortcut: !noShortcuts,
                    includeDevTools: !noDevTools,
                    writeRegistry: !noReg,
                    regKeyName: regKeyName,
                    progressCallback: null,
                    errorMessage: out silentErr
                ) ? 0 : 1;
            }

            using (var form = new SetupForm(defaultDir, noShortcuts, noDevTools, noReg, regKeyName))
            {
                Application.Run(form);
                return form.InstallSucceeded ? 0 : (form.Cancelled ? 0 : 1);
            }
#else
            return 0;
#endif
        }

        private static int RunUninstall(bool silent, string overrideDir, string fallbackRegKey)
        {
            string exePath = Assembly.GetExecutingAssembly().Location;
            string installDir = !string.IsNullOrEmpty(overrideDir)
                ? Path.GetFullPath(overrideDir)
                : Path.GetDirectoryName(exePath);

            if (string.IsNullOrEmpty(installDir) || !Directory.Exists(installDir))
            {
                if (!silent)
                {
                    MessageBox.Show("未找到安装目录，无需卸载。", AppDisplayName, MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
                return 0;
            }

            if (!silent)
            {
                DialogResult dr = MessageBox.Show(
                    "确定要卸载 " + AppDisplayName + " 吗？\n\n您的个人存档与配置保留在系统用户目录，不会被删除。",
                    "卸载确认 - " + AppDisplayName,
                    MessageBoxButtons.YesNo,
                    MessageBoxIcon.Question);
                if (dr != DialogResult.Yes) return 0;
            }

            try
            {
                string manifestPath = Path.Combine(installDir, ManifestFileName);
                string regKey = fallbackRegKey;
                var shortcuts = new List<string>();
                var shortcutDirs = new List<string>();
                var files = new List<string>();

                if (File.Exists(manifestPath))
                {
                    foreach (string lineRaw in File.ReadAllLines(manifestPath, Encoding.UTF8))
                    {
                        string line = lineRaw.Trim();
                        if (string.IsNullOrEmpty(line)) continue;
                        if (line.StartsWith("#REGKEY:", StringComparison.Ordinal))
                        {
                            string rk = line.Substring(8).Trim();
                            if (!string.IsNullOrEmpty(rk)) regKey = rk;
                        }
                        else if (line.StartsWith("#SHORTCUT:", StringComparison.Ordinal))
                        {
                            shortcuts.Add(line.Substring(10).Trim());
                        }
                        else if (line.StartsWith("#SHORTCUTDIR:", StringComparison.Ordinal))
                        {
                            shortcutDirs.Add(line.Substring(13).Trim());
                        }
                        else if (!line.StartsWith("#", StringComparison.Ordinal))
                        {
                            files.Add(line);
                        }
                    }
                }

                string normRoot = Path.GetFullPath(installDir).TrimEnd('\\') + "\\";
                string exeFull = Path.GetFullPath(exePath);

                foreach (string rel in files)
                {
                    string full = Path.GetFullPath(Path.Combine(installDir, rel));
                    if (!full.StartsWith(normRoot, StringComparison.OrdinalIgnoreCase)) continue;
                    if (full.Equals(exeFull, StringComparison.OrdinalIgnoreCase)) continue;
                    if (File.Exists(full))
                    {
                        try { File.Delete(full); } catch { }
                    }
                }

                if (File.Exists(manifestPath))
                {
                    try { File.Delete(manifestPath); } catch { }
                }

                foreach (string lnk in shortcuts)
                {
                    if (File.Exists(lnk))
                    {
                        try { File.Delete(lnk); } catch { }
                    }
                }
                foreach (string sdir in shortcutDirs)
                {
                    if (Directory.Exists(sdir))
                    {
                        try
                        {
                            if (Directory.GetFileSystemEntries(sdir).Length == 0)
                                Directory.Delete(sdir, false);
                        }
                        catch { }
                    }
                }

                if (!string.IsNullOrEmpty(regKey))
                {
                    try
                    {
                        Registry.CurrentUser.DeleteSubKeyTree(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\" + regKey, false);
                    }
                    catch { }
                }

                // Prune empty subdirectories bottom-up
                try
                {
                    string[] dirs = Directory.GetDirectories(installDir, "*", SearchOption.AllDirectories);
                    Array.Sort(dirs, (a, b) => b.Length.CompareTo(a.Length));
                    foreach (string d in dirs)
                    {
                        try
                        {
                            if (Directory.Exists(d) && Directory.GetFileSystemEntries(d).Length == 0)
                                Directory.Delete(d, false);
                        }
                        catch { }
                    }
                }
                catch { }

                // Schedule self-deletion of Uninstall.exe and empty installDir
                string cmdArgs = "/c ping 127.0.0.1 -n 2 >nul & del /f /q \"" + exeFull + "\" & rmdir \"" + installDir + "\" 2>nul";
                var psi = new ProcessStartInfo("cmd.exe", cmdArgs)
                {
                    CreateNoWindow = true,
                    UseShellExecute = false,
                    WindowStyle = ProcessWindowStyle.Hidden
                };
                Process.Start(psi);

                if (!silent)
                {
                    MessageBox.Show(AppDisplayName + " 已卸载完成。", AppDisplayName, MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
                return 0;
            }
            catch (Exception ex)
            {
                if (!silent)
                {
                    MessageBox.Show("卸载过程出现错误：\n" + ex.Message, AppDisplayName, MessageBoxButtons.OK, MessageBoxIcon.Error);
                }
                return 1;
            }
        }

#if !UNINSTALLER_ONLY
        internal static bool InstallCore(
            string targetDir,
            bool createDesktopShortcut,
            bool createStartMenuShortcut,
            bool includeDevTools,
            bool writeRegistry,
            string regKeyName,
            Action<int, string> progressCallback,
            out string errorMessage)
        {
            errorMessage = null;
            try
            {
                if (string.IsNullOrWhiteSpace(targetDir))
                {
                    errorMessage = "安装目录不能为空。";
                    return false;
                }

                string installDir = Path.GetFullPath(targetDir.Trim().Trim('"'));
                Directory.CreateDirectory(installDir);
                string normRoot = installDir.TrimEnd('\\') + "\\";

                // Verify target directory is writable
                string probeFile = Path.Combine(installDir, ".write_probe_" + Guid.NewGuid().ToString("N") + ".tmp");
                File.WriteAllText(probeFile, "ok");
                File.Delete(probeFile);

                // Ensure existing game executable is not currently locked
                string gameExePath = Path.Combine(installDir, "SlayTheSpireCpp.exe");
                if (File.Exists(gameExePath))
                {
                    try
                    {
                        using (File.Open(gameExePath, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
                    }
                    catch
                    {
                        errorMessage = "检测到目标目录中的 SlayTheSpireCpp.exe 正在运行，请先关闭游戏后重试。";
                        return false;
                    }
                }

                var manifestLines = new List<string>();
                manifestLines.Add("#REGKEY:" + (writeRegistry ? regKeyName : ""));

                long totalBytes = 0;
                Assembly asm = Assembly.GetExecutingAssembly();
                using (Stream payloadStream = asm.GetManifestResourceStream("SpirePayload.zip"))
                {
                    if (payloadStream == null)
                    {
                        errorMessage = "安装包内置资源 SpirePayload.zip 缺失。";
                        return false;
                    }

                    using (var archive = new ZipArchive(payloadStream, ZipArchiveMode.Read))
                    {
                        var entriesToExtract = new List<ZipArchiveEntry>();
                        foreach (ZipArchiveEntry e in archive.Entries)
                        {
                            if (string.IsNullOrEmpty(e.Name)) continue; // directory entry
                            string normEntry = e.FullName.Replace('/', '\\').TrimStart('\\');
                            if (!includeDevTools &&
                                (normEntry.StartsWith("tools\\", StringComparison.OrdinalIgnoreCase) ||
                                 normEntry.StartsWith("docs\\", StringComparison.OrdinalIgnoreCase)))
                            {
                                continue;
                            }
                            entriesToExtract.Add(e);
                        }

                        int total = Math.Max(1, entriesToExtract.Count);
                        for (int i = 0; i < entriesToExtract.Count; i++)
                        {
                            ZipArchiveEntry entry = entriesToExtract[i];
                            string relPath = entry.FullName.Replace('/', '\\').TrimStart('\\');
                            string destPath = Path.GetFullPath(Path.Combine(installDir, relPath));
                            if (!destPath.StartsWith(normRoot, StringComparison.OrdinalIgnoreCase))
                            {
                                throw new InvalidOperationException("非法压缩包路径: " + entry.FullName);
                            }

                            string parent = Path.GetDirectoryName(destPath);
                            if (!string.IsNullOrEmpty(parent)) Directory.CreateDirectory(parent);

                            using (Stream src = entry.Open())
                            using (FileStream dst = File.Create(destPath))
                            {
                                src.CopyTo(dst);
                            }

                            totalBytes += entry.Length;
                            manifestLines.Add(relPath);

                            if (progressCallback != null && (i % 8 == 0 || i == total - 1))
                            {
                                int pct = Math.Min(92, 5 + (i * 87) / total);
                                progressCallback(pct, "正在解压: " + relPath);
                            }
                        }
                    }
                }

                if (progressCallback != null) progressCallback(94, "正在创建快捷方式与卸载注册信息...");

                string uninstallExe = Path.Combine(installDir, "Uninstall.exe");
                if (createDesktopShortcut)
                {
                    string desktopLnk = Path.Combine(
                        Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
                        "杀戮尖塔 C++.lnk");
                    CreateShortcut(desktopLnk, gameExePath, "", installDir, gameExePath + ",0", AppDisplayName);
                    manifestLines.Add("#SHORTCUT:" + desktopLnk);
                }

                if (createStartMenuShortcut)
                {
                    string smFolder = Path.Combine(
                        Environment.GetFolderPath(Environment.SpecialFolder.Programs),
                        "Slay the Spire C++");
                    Directory.CreateDirectory(smFolder);
                    manifestLines.Add("#SHORTCUTDIR:" + smFolder);

                    string gameLnk = Path.Combine(smFolder, "杀戮尖塔 C++.lnk");
                    CreateShortcut(gameLnk, gameExePath, "", installDir, gameExePath + ",0", AppDisplayName);
                    manifestLines.Add("#SHORTCUT:" + gameLnk);

                    string studioBat = Path.Combine(installDir, "tools", "launch_dev_studio.bat");
                    if (includeDevTools && File.Exists(studioBat))
                    {
                        string devLnk = Path.Combine(smFolder, "开发者工坊 (WebUI).lnk");
                        CreateShortcut(devLnk, studioBat, "", installDir, gameExePath + ",0", "图形化卡牌/怪物/遗物开发者工坊");
                        manifestLines.Add("#SHORTCUT:" + devLnk);
                    }

                    if (File.Exists(uninstallExe))
                    {
                        string unLnk = Path.Combine(smFolder, "卸载 杀戮尖塔 C++.lnk");
                        CreateShortcut(unLnk, uninstallExe, "--uninstall", installDir, gameExePath + ",0", "卸载 " + AppDisplayName);
                        manifestLines.Add("#SHORTCUT:" + unLnk);
                    }
                }

                if (writeRegistry && !string.IsNullOrEmpty(regKeyName))
                {
                    string regPath = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\" + regKeyName;
                    using (RegistryKey rk = Registry.CurrentUser.CreateSubKey(regPath))
                    {
                        if (rk != null)
                        {
                            rk.SetValue("DisplayName", AppDisplayName, RegistryValueKind.String);
                            rk.SetValue("DisplayVersion", AppVersion, RegistryValueKind.String);
                            rk.SetValue("Publisher", AppPublisher, RegistryValueKind.String);
                            rk.SetValue("InstallLocation", installDir, RegistryValueKind.String);
                            rk.SetValue("DisplayIcon", gameExePath + ",0", RegistryValueKind.String);
                            rk.SetValue("UninstallString", "\"" + uninstallExe + "\" --uninstall", RegistryValueKind.String);
                            rk.SetValue("QuietUninstallString", "\"" + uninstallExe + "\" --uninstall /S", RegistryValueKind.String);
                            rk.SetValue("EstimatedSize", (int)Math.Max(1, totalBytes / 1024), RegistryValueKind.DWord);
                            rk.SetValue("NoModify", 1, RegistryValueKind.DWord);
                            rk.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                        }
                    }
                }

                File.WriteAllLines(Path.Combine(installDir, ManifestFileName), manifestLines.ToArray(), new UTF8Encoding(false));
                if (progressCallback != null) progressCallback(100, "安装完成！已准备就绪。");
                return true;
            }
            catch (Exception ex)
            {
                errorMessage = ex.Message;
                return false;
            }
        }

        private static void CreateShortcut(string shortcutPath, string targetPath, string arguments, string workingDir, string iconLocation, string description)
        {
            Type shellType = Type.GetTypeFromProgID("WScript.Shell");
            if (shellType == null) return;
            object shell = Activator.CreateInstance(shellType);
            try
            {
                object lnk = shellType.InvokeMember(
                    "CreateShortcut",
                    BindingFlags.InvokeMethod,
                    null,
                    shell,
                    new object[] { shortcutPath });
                if (lnk == null) return;
                try
                {
                    Type lnkType = lnk.GetType();
                    lnkType.InvokeMember("TargetPath", BindingFlags.SetProperty, null, lnk, new object[] { targetPath });
                    if (!string.IsNullOrEmpty(arguments))
                        lnkType.InvokeMember("Arguments", BindingFlags.SetProperty, null, lnk, new object[] { arguments });
                    lnkType.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, lnk, new object[] { workingDir });
                    if (!string.IsNullOrEmpty(iconLocation))
                        lnkType.InvokeMember("IconLocation", BindingFlags.SetProperty, null, lnk, new object[] { iconLocation });
                    if (!string.IsNullOrEmpty(description))
                        lnkType.InvokeMember("Description", BindingFlags.SetProperty, null, lnk, new object[] { description });
                    lnkType.InvokeMember("Save", BindingFlags.InvokeMethod, null, lnk, null);
                }
                finally
                {
                    Marshal.FinalReleaseComObject(lnk);
                }
            }
            finally
            {
                Marshal.FinalReleaseComObject(shell);
            }
        }

        private sealed class SetupForm : Form
        {
            private readonly TextBox _dirBox;
            private readonly Button _browseBtn;
            private readonly CheckBox _chkDesktop;
            private readonly CheckBox _chkStartMenu;
            private readonly CheckBox _chkDevTools;
            private readonly CheckBox _chkLaunch;
            private readonly ProgressBar _progress;
            private readonly Label _statusLabel;
            private readonly Button _installBtn;
            private readonly Button _cancelBtn;
            private readonly bool _noReg;
            private readonly string _regKeyName;

            public bool InstallSucceeded { get; private set; }
            public bool Cancelled { get; private set; }
            private bool _installing;

            public SetupForm(string defaultDir, bool noShortcuts, bool noDevTools, bool noReg, string regKeyName)
            {
                _noReg = noReg;
                _regKeyName = regKeyName;

                Text = AppDisplayName + " · Release 安装向导";
                FormBorderStyle = FormBorderStyle.FixedDialog;
                MaximizeBox = false;
                StartPosition = FormStartPosition.CenterScreen;
                ClientSize = new Size(560, 445);
                BackColor = Color.FromArgb(18, 22, 32);
                ForeColor = Color.FromArgb(226, 232, 240);
                Font = new Font("Microsoft YaHei UI", 9.5f, FontStyle.Regular);

                try
                {
                    Icon exeIcon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
                    if (exeIcon != null) Icon = exeIcon;
                }
                catch { }

                var headerPanel = new Panel
                {
                    Location = new Point(0, 0),
                    Size = new Size(560, 96),
                    BackColor = Color.FromArgb(24, 30, 45)
                };
                var titleLbl = new Label
                {
                    Text = "⚔️  杀戮尖塔 C++  (Win32 Release v" + AppVersion + ")",
                    Location = new Point(22, 16),
                    Size = new Size(516, 28),
                    Font = new Font("Microsoft YaHei UI", 13f, FontStyle.Bold),
                    ForeColor = Color.FromArgb(250, 204, 21)
                };
                var subLbl = new Label
                {
                    Text = "包含：4 名角色 · 3 幕 48 层完整塔层 · 193 张卡牌 · 70 种怪物 · 41 件遗物\n内置独立 VC++ 运行库、21 个随机事件及图形化 WebUI 开发者工坊",
                    Location = new Point(24, 48),
                    Size = new Size(516, 38),
                    Font = new Font("Microsoft YaHei UI", 8.75f, FontStyle.Regular),
                    ForeColor = Color.FromArgb(165, 180, 205)
                };
                headerPanel.Controls.Add(titleLbl);
                headerPanel.Controls.Add(subLbl);
                Controls.Add(headerPanel);

                var dirTitle = new Label
                {
                    Text = "目标安装文件夹：",
                    Location = new Point(24, 114),
                    Size = new Size(200, 20),
                    ForeColor = Color.FromArgb(226, 232, 240)
                };
                Controls.Add(dirTitle);

                _dirBox = new TextBox
                {
                    Text = defaultDir,
                    Location = new Point(24, 138),
                    Size = new Size(416, 25),
                    BackColor = Color.FromArgb(12, 16, 24),
                    ForeColor = Color.White,
                    BorderStyle = BorderStyle.FixedSingle
                };
                Controls.Add(_dirBox);

                _browseBtn = new Button
                {
                    Text = "浏览...",
                    Location = new Point(448, 137),
                    Size = new Size(88, 27),
                    FlatStyle = FlatStyle.Flat,
                    BackColor = Color.FromArgb(35, 44, 62),
                    ForeColor = Color.White
                };
                _browseBtn.Click += (s, e) =>
                {
                    using (var fbd = new FolderBrowserDialog())
                    {
                        fbd.SelectedPath = _dirBox.Text;
                        fbd.Description = "选择 " + AppDisplayName + " 安装位置";
                        if (fbd.ShowDialog(this) == DialogResult.OK)
                        {
                            string p = fbd.SelectedPath;
                            if (!p.EndsWith("SlayTheSpireCpp", StringComparison.OrdinalIgnoreCase))
                                p = Path.Combine(p, "SlayTheSpireCpp");
                            _dirBox.Text = p;
                        }
                    }
                };
                Controls.Add(_browseBtn);

                var optBox = new GroupBox
                {
                    Text = "安装选项",
                    Location = new Point(24, 178),
                    Size = new Size(512, 128),
                    ForeColor = Color.FromArgb(250, 204, 21)
                };
                _chkDesktop = new CheckBox
                {
                    Text = "创建桌面快捷方式 (杀戮尖塔 C++)",
                    Checked = !noShortcuts,
                    Location = new Point(16, 26),
                    Size = new Size(470, 22),
                    ForeColor = Color.FromArgb(226, 232, 240)
                };
                _chkStartMenu = new CheckBox
                {
                    Text = "创建开始菜单程序组与卸载入口",
                    Checked = !noShortcuts,
                    Location = new Point(16, 51),
                    Size = new Size(470, 22),
                    ForeColor = Color.FromArgb(226, 232, 240)
                };
                _chkDevTools = new CheckBox
                {
                    Text = "包含图形化开发者工坊与技术/扩展文档 (tools + docs)",
                    Checked = !noDevTools,
                    Location = new Point(16, 76),
                    Size = new Size(470, 22),
                    ForeColor = Color.FromArgb(226, 232, 240)
                };
                _chkLaunch = new CheckBox
                {
                    Text = "安装完成后立即启动游戏",
                    Checked = true,
                    Location = new Point(16, 101),
                    Size = new Size(470, 22),
                    ForeColor = Color.FromArgb(134, 239, 172)
                };
                optBox.Controls.Add(_chkDesktop);
                optBox.Controls.Add(_chkStartMenu);
                optBox.Controls.Add(_chkDevTools);
                optBox.Controls.Add(_chkLaunch);
                Controls.Add(optBox);

                _statusLabel = new Label
                {
                    Text = "准备就绪。点击「开始安装」以部署 Release 版本。",
                    Location = new Point(24, 320),
                    Size = new Size(512, 20),
                    ForeColor = Color.FromArgb(148, 163, 184)
                };
                Controls.Add(_statusLabel);

                _progress = new ProgressBar
                {
                    Location = new Point(24, 344),
                    Size = new Size(512, 22),
                    Minimum = 0,
                    Maximum = 100
                };
                Controls.Add(_progress);

                _installBtn = new Button
                {
                    Text = "开始安装",
                    Location = new Point(328, 388),
                    Size = new Size(102, 34),
                    FlatStyle = FlatStyle.Flat,
                    BackColor = Color.FromArgb(202, 138, 4),
                    ForeColor = Color.White,
                    Font = new Font("Microsoft YaHei UI", 9.5f, FontStyle.Bold)
                };
                _installBtn.Click += OnInstallClick;
                Controls.Add(_installBtn);

                _cancelBtn = new Button
                {
                    Text = "取消",
                    Location = new Point(438, 388),
                    Size = new Size(98, 34),
                    FlatStyle = FlatStyle.Flat,
                    BackColor = Color.FromArgb(35, 44, 62),
                    ForeColor = Color.White
                };
                _cancelBtn.Click += (s, e) =>
                {
                    if (_installing) return;
                    if (!InstallSucceeded) Cancelled = true;
                    Close();
                };
                Controls.Add(_cancelBtn);
            }

            private void OnInstallClick(object sender, EventArgs e)
            {
                if (InstallSucceeded)
                {
                    if (_chkLaunch.Checked)
                    {
                        string exe = Path.Combine(_dirBox.Text.Trim(), "SlayTheSpireCpp.exe");
                        if (File.Exists(exe))
                        {
                            Process.Start(new ProcessStartInfo(exe)
                            {
                                WorkingDirectory = _dirBox.Text.Trim(),
                                UseShellExecute = true
                            });
                        }
                    }
                    Close();
                    return;
                }

                if (_installing) return;
                _installing = true;
                _installBtn.Enabled = false;
                _cancelBtn.Enabled = false;
                _browseBtn.Enabled = false;
                _dirBox.Enabled = false;
                _chkDesktop.Enabled = false;
                _chkStartMenu.Enabled = false;
                _chkDevTools.Enabled = false;

                string dir = _dirBox.Text.Trim();
                bool desk = _chkDesktop.Checked;
                bool sm = _chkStartMenu.Checked;
                bool dev = _chkDevTools.Checked;

                ThreadPool.QueueUserWorkItem(_ =>
                {
                    string err;
                    bool ok = InstallCore(
                        dir,
                        desk,
                        sm,
                        dev,
                        !_noReg,
                        _regKeyName,
                        (pct, msg) =>
                        {
                            if (!IsDisposed)
                            {
                                BeginInvoke((Action)(() =>
                                {
                                    _progress.Value = Math.Max(0, Math.Min(100, pct));
                                    _statusLabel.Text = msg;
                                }));
                            }
                        },
                        out err);

                    if (!IsDisposed)
                    {
                        BeginInvoke((Action)(() =>
                        {
                            _installing = false;
                            if (ok)
                            {
                                InstallSucceeded = true;
                                _progress.Value = 100;
                                _statusLabel.ForeColor = Color.FromArgb(134, 239, 172);
                                _statusLabel.Text = "安装完成！已部署至：" + dir;
                                _installBtn.Text = "完成";
                                _installBtn.BackColor = Color.FromArgb(22, 163, 74);
                                _installBtn.Enabled = true;
                                _cancelBtn.Visible = false;
                            }
                            else
                            {
                                _statusLabel.ForeColor = Color.FromArgb(248, 113, 113);
                                _statusLabel.Text = "安装失败：" + err;
                                MessageBox.Show(this, "安装失败：\n" + err, AppDisplayName, MessageBoxButtons.OK, MessageBoxIcon.Error);
                                _installBtn.Enabled = true;
                                _cancelBtn.Enabled = true;
                                _browseBtn.Enabled = true;
                                _dirBox.Enabled = true;
                                _chkDesktop.Enabled = true;
                                _chkStartMenu.Enabled = true;
                                _chkDevTools.Enabled = true;
                            }
                        }));
                    }
                });
            }
        }
#endif
    }
}
