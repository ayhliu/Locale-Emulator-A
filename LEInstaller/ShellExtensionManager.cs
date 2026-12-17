using Microsoft.Win32;
using System;
using System.IO;

namespace LEInstaller
{
    internal static class ShellExtensionManager
    {
        internal const string NativeDllName = "LEContextMenuHandlerNative.dll";

        private const string ClassId = "{C52B9871-E5E9-41FD-B84D-C5ACADBEC7AE}";
        private const string FriendlyName = "LocaleEmulator.LEContextMenuHandler Class";
        private static readonly string ClassKeyName = $@"Software\Classes\CLSID\{ClassId}";
        private static readonly string HandlerKeyName = $@"Software\Classes\*\shellex\ContextMenuHandlers\{ClassId}";
        private const string ApprovedKeyName = @"Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved";

        public static void RegisterShellExtContextMenuHandler(bool allUsers, string dllPath)
        {
            if (string.IsNullOrWhiteSpace(dllPath))
                throw new ArgumentException("The context-menu DLL path is required.", nameof(dllPath));

            dllPath = Path.GetFullPath(dllPath);
            if (!File.Exists(dllPath))
                throw new FileNotFoundException("The native context-menu DLL was not found.", dllPath);

            using (RegistryKey root = OpenRoot(allUsers))
            {
                using (RegistryKey classKey = root.CreateSubKey(ClassKeyName))
                using (RegistryKey inProcessServer = root.CreateSubKey(ClassKeyName + @"\InprocServer32"))
                using (RegistryKey handlerKey = root.CreateSubKey(HandlerKeyName))
                {
                    if (classKey == null || inProcessServer == null || handlerKey == null)
                        throw new UnauthorizedAccessException("Unable to create the shell-extension registry keys.");

                    classKey.SetValue(null, FriendlyName, RegistryValueKind.String);
                    inProcessServer.SetValue(null, dllPath, RegistryValueKind.String);
                    inProcessServer.SetValue("ThreadingModel", "Apartment", RegistryValueKind.String);
                    handlerKey.SetValue(null, FriendlyName, RegistryValueKind.String);
                }

                if (allUsers)
                {
                    using (RegistryKey approvedKey = root.CreateSubKey(ApprovedKeyName))
                    {
                        if (approvedKey == null)
                            throw new UnauthorizedAccessException("Unable to approve the shell extension.");
                        approvedKey.SetValue(ClassId, FriendlyName, RegistryValueKind.String);
                    }
                }
            }
        }

        public static void UnregisterShellExtContextMenuHandler(bool allUsers)
        {
            using (RegistryKey root = OpenRoot(allUsers))
            {
                DeleteSubKeyTreeIfPresent(root, HandlerKeyName);
                DeleteSubKeyTreeIfPresent(root, ClassKeyName);

                if (allUsers)
                {
                    using (RegistryKey approvedKey = root.OpenSubKey(ApprovedKeyName, true))
                    {
                        approvedKey?.DeleteValue(ClassId, false);
                    }
                }
            }
        }

        public static bool IsInstalled(bool allUsers)
        {
            using (RegistryKey root = OpenRoot(allUsers))
            using (RegistryKey classKey = root.OpenSubKey(ClassKeyName + @"\InprocServer32", false))
            using (RegistryKey handlerKey = root.OpenSubKey(HandlerKeyName, false))
            {
                if (classKey == null || handlerKey == null)
                    return false;

                string registeredPath = classKey.GetValue(null) as string;
                string threadingModel = classKey.GetValue("ThreadingModel") as string;
                return !string.IsNullOrWhiteSpace(registeredPath) &&
                       string.Equals(Path.GetFileName(registeredPath), NativeDllName,
                           StringComparison.OrdinalIgnoreCase) &&
                       string.Equals(threadingModel, "Apartment", StringComparison.OrdinalIgnoreCase) &&
                       File.Exists(registeredPath);
            }
        }

        private static RegistryKey OpenRoot(bool allUsers)
        {
            RegistryHive hive = allUsers ? RegistryHive.LocalMachine : RegistryHive.CurrentUser;
            RegistryView view = Environment.Is64BitOperatingSystem ? RegistryView.Registry64 : RegistryView.Registry32;
            return RegistryKey.OpenBaseKey(hive, view);
        }

        private static void DeleteSubKeyTreeIfPresent(RegistryKey root, string path)
        {
            try
            {
                root.DeleteSubKeyTree(path);
            }
            catch (ArgumentException)
            {
                // The key is already absent.
            }
        }
    }
}
