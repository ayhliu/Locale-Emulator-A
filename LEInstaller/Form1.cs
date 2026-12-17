using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using System.Xml.Linq;
using LEInstaller.Properties;
using System.Security.Principal;

namespace LEInstaller
{
    public partial class Form1 : Form
    {
        private int cmdMode = 0;
        private readonly string crtDir = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
        
        public Form1(int CmdMode=0)
        {
            // We need to remove all ADS first.
            // https://github.com/xupefei/Locale-Emulator/issues/22.
            foreach (var f in Directory.GetFiles(crtDir, "*", SearchOption.AllDirectories))
                RemoveADS(f);

            DisableDPIScale();

            InitializeComponent();
            cmdMode = CmdMode;
        }

        private bool RunAsAdmin(string Arguments="")
        {
            var startup = new ProcessStartInfo();
            startup.WindowStyle = ProcessWindowStyle.Normal;
            startup.UseShellExecute = true;
            startup.WorkingDirectory = Environment.CurrentDirectory;
            startup.Arguments = Arguments;
            startup.FileName = Application.ExecutablePath;
            startup.Verb = "runas";

            try
            {
                using (var proc = Process.Start(startup))
                {
                    return proc != null;
                }
            }
            catch (SystemException)
            {
                MessageBox.Show(this,"Error with Launching Application as administrator\r\n"+ 
                    "\r\n"+
                    "Please run this application as administrator and try again.",
                    "LE Context Menu Installer",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);
                return false;
            }
        }

        private void Form1_Load(object sender, EventArgs e)
        {
            if (Environment.OSVersion.Version.CompareTo(new Version(6, 0)) <= 0)
            {
                MessageBox.Show(this, "Sorry, Locale Emulator is only for Windows 7, 8/8.1 and 10.",
                    "OS Outdated",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);

                Environment.Exit(0);
            }

            if (!Environment.Is64BitOperatingSystem)
            {
                MessageBox.Show(this,
                    "The native Locale Emulator context-menu extension requires 64-bit Windows.",
                    "Unsupported Windows Architecture",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);

                Environment.Exit(0);
            }

            Text += " - V" + GetLEVersion();

            if (IsAdministrator())
            {
                Text += " (Administrator)";

                buttonInstall.Enabled = false;
            }

            DeleteOldFiles();

            AddShieldToButton(buttonInstallAllUsers);
            AddShieldToButton(buttonUninstallAllUsers);

            buttonUninstall.Enabled = ShellExtensionManager.IsInstalled(false);
            buttonUninstallAllUsers.Enabled = ShellExtensionManager.IsInstalled(true);
            buttonEditGlobal.Enabled = ShellExtensionManager.IsInstalled(true) ||
                                       ShellExtensionManager.IsInstalled(false);

            switch (cmdMode)
            {
                case 1:
                    buttonInstallAllUsers.PerformClick();
                    break;
                case 2:
                    buttonUninstallAllUsers.PerformClick();
                    break;
                default:
                    break;
            }
        }

        private void buttonInstall_Click(object sender, EventArgs e)
        {
            if (!DoRegister(false))
                return;

            NotifyShell();

            MessageBox.Show(this, "Install finished. Right click any executable and enjoy :)\r\n" +
                            "\r\n" +
                            "Restart \"explorer.exe\" if the menu does not appear.",
                "LE Context Menu Installer",
                MessageBoxButtons.OK,
                MessageBoxIcon.Information);

            buttonUninstall.Enabled = true;
            buttonEditGlobal.Enabled = true;
        }

        private void buttonInstallAllUsers_Click(object sender, EventArgs e)
        {
            if (!IsAdministrator())
            {
                /*MessageBox.Show(this, "Please run this application as administrator and try again.",
                    "LE Context Menu Installer",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);*/
                
                if (RunAsAdmin("--InstallAll"))
                    Environment.Exit(0);
                return;
            }

            if (!DoRegister(true))
                return;

            NotifyShell();

            MessageBox.Show(this, "Install finished. Right click any executable and enjoy :)\r\n" +
                            "\r\n" +
                            "Restart \"explorer.exe\" if the menu does not appear.",
                "LE Context Menu Installer",
                MessageBoxButtons.OK,
                MessageBoxIcon.Information);

            buttonUninstall.Enabled = false;
            buttonUninstallAllUsers.Enabled = true;
            buttonEditGlobal.Enabled = true;
        }

        private void buttonEditGlobal_Click(object sender, EventArgs e)
        {
            Process.Start(Path.Combine(crtDir, "LEGUI.exe"));
            Application.Exit();
        }

        public static void DisableDPIScale()
        {
            SetProcessDPIAware();
        }

        private void RemoveADS(string s)
        {
            File.SetAttributes(s, FileAttributes.Normal);

            if (DeleteFile(s + ":Zone.Identifier") == 0)
            {
                SetLastError(0);
            }
        }

        private void buttonUninstall_Click(object sender, EventArgs e)
        {
            if (!DoUnRegister(false))
                return;

            NotifyShell();

            MessageBox.Show(this, "Uninstall finished. Thanks for using Locale Emulator :)\r\n" +
                            "\r\n" +
                            "PS: A reboot is required to unlock some components.",
                "LE Context Menu Installer",
                MessageBoxButtons.OK,
                MessageBoxIcon.Information);

            buttonUninstall.Enabled = false;
        }

        private void buttonUninstallAllUsers_Click(object sender, EventArgs e)
        {
            if (!IsAdministrator())
            {
                /*MessageBox.Show(this, "Please run this application as administrator and try again.",
                    "LE Context Menu Installer",
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);*/

                
                if (RunAsAdmin("--UninstallAll"))
                    Environment.Exit(0);
                return;
            }

            if (!DoUnRegister(true))
                return;

            NotifyShell();

            MessageBox.Show(this, "Uninstall finished. Thanks for using Locale Emulator :)\r\n" +
                            "\r\n" +
                            "PS: A reboot is required to unlock some components.",
                "LE Context Menu Installer",
                MessageBoxButtons.OK,
                MessageBoxIcon.Information);

            buttonUninstallAllUsers.Enabled = false;
        }

        protected override void OnClosing(CancelEventArgs e)
        {
            Environment.Exit(0);
        }

        private bool DoRegister(bool allUsers)
        {
            try
            {
                if (!ReplaceDll())
                    return false;

                ShellExtensionManager.RegisterShellExtContextMenuHandler(
                    allUsers,
                    Path.Combine(crtDir, ShellExtensionManager.NativeDllName));
                return true;
            }
            catch (Exception e)
            {
                MessageBox.Show(this, e.Message + "\r\n\r\n" + e.StackTrace);
                return false;
            }
        }

        private bool DoUnRegister(bool allUsers)
        {
            try
            {
                ShellExtensionManager.UnregisterShellExtContextMenuHandler(allUsers);
                return true;
            }
            catch (Exception e)
            {
                MessageBox.Show(this, e.Message + "\r\n\r\n" + e.StackTrace);
                return false;
            }
        }

        private void DeleteOldFiles()
        {
            foreach (var file in Directory.EnumerateFiles(crtDir, "*.installer.bak"))
            {
                try
                {
                    File.Delete(file);
                }
                catch (Exception)
                {
                }
            }
        }

        private bool ReplaceDll()
        {
            return ReplaceFile(
                       Path.Combine(crtDir, ShellExtensionManager.NativeDllName),
                       Resources.LEContextMenuHandler) &&
                   ReplaceFile(
                       Path.Combine(crtDir, @"LECommonLibrary.dll"),
                       Resources.LECommonLibrary);
        }

        private bool ReplaceFile(string path, byte[] content)
        {
            string temporaryPath = path + "." + Guid.NewGuid() + ".installer.new";
            string backupPath = null;

            try
            {
                // Write the complete replacement before touching the installed file.
                File.WriteAllBytes(temporaryPath, content);

                if (File.Exists(path))
                {
                    backupPath = Path.Combine(crtDir, $"{Guid.NewGuid()}.installer.bak");
                    File.Move(path, backupPath);
                }

                try
                {
                    File.Move(temporaryPath, path);
                }
                catch
                {
                    if (backupPath != null && !File.Exists(path) && File.Exists(backupPath))
                        File.Move(backupPath, path);
                    throw;
                }

                if (backupPath != null)
                {
                    try
                    {
                        File.Delete(backupPath);
                    }
                    catch
                    {
                        // A loaded DLL is removed by DeleteOldFiles after Explorer restarts.
                    }
                }
                return true;
            }
            catch (Exception e)
            {
                MessageBox.Show(this, e.Message + "\r\nPlease try install/uninstall again.");
                return false;
            }
            finally
            {
                try
                {
                    if (File.Exists(temporaryPath))
                        File.Delete(temporaryPath);
                }
                catch
                {
                }
            }
        }

        private void NotifyShell()
        {
            const uint SHCNE_ASSOCCHANGED = 0x08000000;
            const ushort SHCNF_IDLIST = 0x0000;

            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
        }

        static internal void AddShieldToButton(Button b)
        {
            const uint BCM_FIRST = 0x1600; //Normal button
            const uint BCM_SETSHIELD = (BCM_FIRST + 0x000C); //Elevated button

            b.FlatStyle = FlatStyle.System;
            SendMessage(b.Handle, BCM_SETSHIELD, 0, 0xFFFFFFFF);
        }

        // We should not use the LECommonLibrary.
        private static string GetLEVersion()
        {
            try
            {
                var versionPath =
                    Path.Combine(Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location),
                        "LEVersion.xml");

                var doc = XDocument.Load(versionPath);

                return doc.Descendants("LEVersion").First().Attribute("Version").Value;
            }
            catch
            {
                return "0.0.0.0";
            }
        }

        public static bool IsAdministrator()
        {
            var wp = new WindowsPrincipal(WindowsIdentity.GetCurrent());

            return wp.IsInRole(WindowsBuiltInRole.Administrator);
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern int DeleteFile(string name);

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern void SetLastError(int errorCode);

        [DllImport("shell32.dll", SetLastError = true)]
        private static extern void SHChangeNotify(uint wEventId, ushort uFlags, IntPtr dwItem1, IntPtr dwItem2);

        [DllImport("user32.dll", SetLastError = true)]
        static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);

        [DllImport("user32.dll", CharSet = CharSet.Auto, SetLastError = true)]
        static extern IntPtr FindWindow(string lpClassName, string lpWindowName);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern UInt32 SendMessage(IntPtr hWnd, UInt32 msg, UInt32 wParam, UInt32 lParam);

        [DllImport("user32.dll")]
        private static extern bool SetProcessDPIAware();

        private void ButtonExtract_Click(object sender, EventArgs e)
        {

        }
    }
}