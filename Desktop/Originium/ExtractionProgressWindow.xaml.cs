using System.IO;
using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Threading;

namespace Originium;

public partial class ExtractionProgressWindow : Window
{
    private readonly CancellationTokenSource cancellation = new();
    private readonly Stopwatch watch = new();
    private readonly DispatcherTimer clock = new() { Interval = TimeSpan.FromSeconds(1) };
    private readonly string archivePath;
    private System.Windows.Forms.NotifyIcon? tray;
    private string? outputPath;
    private bool running;
    private int currentArchive;
    private int archiveCount;
    internal bool LowPriority { get; private set; }
    internal bool DeleteArchiveAfterFinish { get; set; }
    internal Func<CancellationToken, Task>? ExecuteAsync { get; set; }

    internal ExtractionProgressWindow(string archive, int count)
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        archivePath = archive;
        FileLabel.Text = count == 1 ? Path.GetFileName(archive) : $"{count} 个压缩包";
        archiveCount = count;
        clock.Tick += (_, _) => UpdateElapsed();
        Loaded += Start;
        Closed += (_, _) => { tray?.Dispose(); cancellation.Dispose(); };
    }

    private async void Start(object sender, RoutedEventArgs e)
    {
        Loaded -= Start;
        if (ExecuteAsync == null) { Close(); return; }
        running = true;
        watch.Start();
        clock.Start();
        try
        {
            await ExecuteAsync(cancellation.Token);
            running = false;
            clock.Stop();
            Progress.Value = CurrentProgress.Value = 100;
            OverallPercent.Text = ArchivePercent.Text = "100%";
            Title = "已解压";
            ResultText.Text = "解压操作已成功完成。";
            CancelButton.Content = "关闭";
            UpdateElapsed();
            if (OpenAfterFinish.IsChecked == true) OpenFolder(outputPath);
            if (KeepOpen.IsChecked != true) Close();
        }
        catch (OperationCanceledException)
        {
            running = false;
            clock.Stop();
            Title = "已取消解压";
            ResultText.Text = "解压已取消，目标文件夹中可能保留部分已解压文件。";
            CancelButton.IsEnabled = true;
            CancelButton.Content = "关闭";
        }
        catch (Exception ex)
        {
            running = false;
            clock.Stop();
            Title = "解压失败";
            ResultText.Text = "解压失败：" + ex.Message;
            CancelButton.Content = "关闭";
        }
    }

    internal void Report(int current, int total, string name)
    {
        currentArchive = current;
        archiveCount = total;
        FileLabel.Text = name;
        ArchiveIndex.Text = $"{current} / {total}";
        ResultText.Text = $"正在解压 {name}";
        ReportPercent(current - 1, total, 0);
    }

    internal void ReportOutput(string path)
    {
        outputPath = path;
        OpenOutputButton.IsEnabled = true;
    }

    internal void ReportPercent(int completed, int total, int archivePercent)
    {
        int overall = (int)Math.Round((completed * 100d + archivePercent) / total);
        Progress.Value = overall;
        CurrentProgress.Value = completed >= total ? 100 : archivePercent;
        OverallPercent.Text = $"{overall}%";
        ArchivePercent.Text = $"{CurrentProgress.Value:0}%";
        UpdateElapsed();
    }

    private void UpdateElapsed()
    {
        string elapsed = watch.Elapsed.ToString(@"hh\:mm\:ss");
        double fraction = Progress.Value / 100;
        string estimated = fraction > .01 && fraction < 1
            ? TimeSpan.FromTicks((long)(watch.Elapsed.Ticks / fraction)).ToString(@"hh\:mm\:ss")
            : fraction >= 1 ? elapsed : "--:--:--";
        ElapsedText.Text = $"{elapsed} / {estimated}";
    }

    private void CancelClick(object sender, RoutedEventArgs e)
    {
        if (running)
        {
            cancellation.Cancel();
            CancelButton.IsEnabled = false;
            ResultText.Text = "正在取消…";
        }
        else Close();
    }

    private static void OpenFolder(string? path)
    {
        if (path == null || !Directory.Exists(path)) return;
        Process.Start(new ProcessStartInfo("explorer.exe") { UseShellExecute = true, ArgumentList = { path } });
    }

    private void OpenArchiveFolderClick(object sender, RoutedEventArgs e) => OpenFolder(Path.GetDirectoryName(archivePath));
    private void OpenOutputFolderClick(object sender, RoutedEventArgs e) => OpenFolder(outputPath);

    private void MoreSettingsClick(object sender, RoutedEventArgs e)
    {
        if (sender is not Button button) return;
        var menu = new ContextMenu { PlacementTarget = button, Placement = PlacementMode.Top };
        var minimize = new MenuItem { Header = "最小化至系统托盘区" };
        minimize.Click += (_, _) => MinimizeToTray();
        var priority = new MenuItem { Header = "低优先级", IsCheckable = true, IsChecked = LowPriority, IsEnabled = running };
        priority.Click += (_, _) => LowPriority = priority.IsChecked;
        menu.Items.Add(minimize);
        menu.Items.Add(priority);
        menu.IsOpen = true;
    }

    private void MinimizeToTray()
    {
        tray ??= new System.Windows.Forms.NotifyIcon
        {
            Icon = System.Drawing.Icon.ExtractAssociatedIcon(Path.Combine(AppContext.BaseDirectory, "Originium.exe")),
            Text = "Originium 解压进度"
        };
        tray.DoubleClick -= RestoreFromTray;
        tray.DoubleClick += RestoreFromTray;
        tray.Visible = true;
        ShowInTaskbar = false;
        WindowState = WindowState.Minimized;
    }

    private void RestoreFromTray(object? sender, EventArgs e)
    {
        Dispatcher.BeginInvoke(() =>
        {
            ShowInTaskbar = true;
            WindowState = WindowState.Normal;
            Activate();
            if (tray != null) tray.Visible = false;
        });
    }

    protected override void OnClosing(System.ComponentModel.CancelEventArgs e)
    {
        if (running) { cancellation.Cancel(); e.Cancel = true; }
        base.OnClosing(e);
    }
}
