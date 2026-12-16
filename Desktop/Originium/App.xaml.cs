using Microsoft.Win32;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Threading;

namespace Originium;

internal enum ArchiveOpenAction { Workspace = 931, QuickView, ExtractHere }

public partial class App : Application
{
    private FileBoxWindow? fileBox;

    internal static ArchiveOpenAction OpenAction()
    {
        using RegistryKey? current = Registry.CurrentUser.OpenSubKey(@"Software\Pawzip\Workspace");
        using RegistryKey? previous = Registry.CurrentUser.OpenSubKey(@"Software\Originium\Workspace");
        using RegistryKey? oldest = Registry.CurrentUser.OpenSubKey(@"Software\FurZip\Workspace");
        return (current?.GetValue("ArchiveOpenAction") ?? previous?.GetValue("ArchiveOpenAction") ??
                oldest?.GetValue("ArchiveOpenAction")) switch
        {
            (int)ArchiveOpenAction.QuickView => ArchiveOpenAction.QuickView,
            (int)ArchiveOpenAction.ExtractHere => ArchiveOpenAction.ExtractHere,
            _ => ArchiveOpenAction.Workspace
        };
    }

    internal static void SetOpenAction(ArchiveOpenAction action)
    {
        using RegistryKey current = Registry.CurrentUser.CreateSubKey(@"Software\Pawzip\Workspace");
        current.SetValue("ArchiveOpenAction", (int)action, RegistryValueKind.DWord);
    }

    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        EventManager.RegisterClassHandler(typeof(Button), Button.ClickEvent,
            new RoutedEventHandler(ClearMouseButtonFocus), true);
        if (e.Args.FirstOrDefault() == "--file-box")
        {
            Themes.Apply(Resources, Themes.Read());
            ShowFileBox();
            if (fileBox == null) Shutdown();
            return;
        }

        MainWindow = new MainWindow();
        MainWindow.Show();
    }

    private static void ClearMouseButtonFocus(object sender, RoutedEventArgs e)
    {
        if (sender is not Button button || !ReferenceEquals(e.OriginalSource, button) ||
            InputManager.Current.MostRecentInputDevice is not MouseDevice) return;
        button.Dispatcher.BeginInvoke(new Action(() =>
        {
            if (ReferenceEquals(Keyboard.FocusedElement, button)) Keyboard.ClearFocus();
        }), DispatcherPriority.Background);
    }

    internal void ShowFileBox()
    {
        if (fileBox == null)
        {
            using var mutex = new Mutex(false, @"Local\Originium.FileBoxWindow");
            bool taken;
            try { taken = mutex.WaitOne(TimeSpan.FromSeconds(2)); }
            catch (AbandonedMutexException) { taken = true; }
            if (!taken) return;
            try
            {
                if (FileBoxNative.ActivateExisting()) return;
                fileBox = new FileBoxWindow();
                fileBox.Closed += (_, _) => fileBox = null;
                fileBox.Show();
            }
            finally { mutex.ReleaseMutex(); }
        }
        if (fileBox.WindowState == WindowState.Minimized) fileBox.WindowState = WindowState.Normal;
        fileBox.Activate();
    }
}
