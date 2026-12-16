using Microsoft.Win32;
using System.IO;
using System.Windows;
using System.Windows.Controls;

namespace Originium;

internal sealed record CompressionOptions(string Level, string? Password, bool EncryptNames, string ZipEncryption,
    string Method, string? DictionarySize, string? Threads, bool Solid, string? VolumeSize);

public partial class CompressionOptionsWindow : Window
{
    private const string CreationKey = @"Software\Originium\Options";
    private readonly string[] sources;
    private bool ready;
    internal string OutputPath { get; private set; } = "";
    internal string Format => (string)((ComboBoxItem)FormatChoice.SelectedItem).Tag;
    internal string[] Sources => sources;
    private string PasswordValue => VisiblePassword.Visibility == Visibility.Visible ? VisiblePassword.Text : PasswordInput.Password;

    internal CompressionOptionsWindow(string[] initialSources, string initialDirectory)
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        Destination.Text = Directory.Exists(initialDirectory)
            ? Path.GetFullPath(initialDirectory)
            : Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        FormatChoice.SelectedIndex = 0;
        Level.SelectedIndex = 3;
        Threads.Items.Add(new ComboBoxItem { Content = "自动", Tag = null });
        foreach (int count in new[] { 1, 2, 4, 8, 16, 32 }.Where(count => count <= Environment.ProcessorCount))
            Threads.Items.Add(new ComboBoxItem { Content = count.ToString(), Tag = count.ToString() });
        Threads.SelectedIndex = 0;
        sources = initialSources.Select(path =>
        {
            try { return Path.GetFullPath(path); }
            catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException) { return ""; }
        }).Where(path => path.Length > 0 && (File.Exists(path) || Directory.Exists(path)))
          .Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        ArchiveName.Text = Sources.Length == 1 ? SuggestedName(Sources[0]) : "新建压缩包";
        ready = true;
        UpdateFormatOptions();
        UpdatePasswordState();
        using RegistryKey? saved = Registry.CurrentUser.OpenSubKey(CreationKey);
        SetDetailedView(saved?.GetValue("CreationDetailedView") is 1);
    }

    internal CompressionOptions Options => new(
        (string)((ComboBoxItem)Level.SelectedItem).Tag,
        PasswordValue.Length > 0 ? PasswordValue : null,
        EncryptNames.Visibility == Visibility.Visible && EncryptNames.IsEnabled && EncryptNames.IsChecked == true,
        (string)((ComboBoxItem)ZipEncryption.SelectedItem).Tag,
        (string)((ComboBoxItem)Method.SelectedItem).Tag,
        DictionarySize.IsEnabled ? (string?)((ComboBoxItem)DictionarySize.SelectedItem).Tag : null,
        (string?)((ComboBoxItem)Threads.SelectedItem).Tag,
        Solid.IsEnabled && Solid.IsChecked == true,
        VolumeSizeValue());

    private static string SuggestedName(string path)
    {
        string name = Path.GetFileName(path.TrimEnd(Path.DirectorySeparatorChar));
        if (File.Exists(path)) name = Path.GetFileNameWithoutExtension(name);
        return name.Length == 0 || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 ? "新建压缩包" : name;
    }

    private void BrowseDestinationClick(object sender, RoutedEventArgs e)
    {
        var picker = new OpenFolderDialog { Title = "选择压缩包保存位置" };
        if (Directory.Exists(Destination.Text)) picker.InitialDirectory = Destination.Text;
        if (picker.ShowDialog(this) == true) Destination.Text = picker.FolderName;
    }

    private void DetailedToggleClick(object sender, RoutedEventArgs e)
    {
        bool detailed = AdvancedPanel.Visibility != Visibility.Visible;
        SetDetailedView(detailed);
        using RegistryKey key = Registry.CurrentUser.CreateSubKey(CreationKey);
        key.SetValue("CreationDetailedView", detailed ? 1 : 0, RegistryValueKind.DWord);
    }

    private void SetDetailedView(bool detailed)
    {
        AdvancedPanel.Visibility = detailed ? Visibility.Visible : Visibility.Collapsed;
        string target = detailed ? "简洁模式" : "详细模式";
        DetailedToggle.ToolTip = "切换到" + target;
        System.Windows.Automation.AutomationProperties.SetName(DetailedToggle, "切换到" + target);
        Height = detailed ? 830 : 620;
        OptionsScroll.ScrollToTop();
    }

    private void PresetClick(object sender, RoutedEventArgs e)
    {
        if (sender is not Button { Tag: string preset }) return;
        string[] parts = preset.Split(':');
        FormatChoice.SelectedItem = FormatChoice.Items.OfType<ComboBoxItem>().First(item => (string)item.Tag == parts[0]);
        Level.SelectedItem = Level.Items.OfType<ComboBoxItem>().First(item => (string)item.Tag == parts[1]);
        UpdatePresetStyles();
    }

    private void FormatChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!ready) return;
        UpdateFormatOptions();
    }

    private void LevelChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ready) UpdatePresetStyles();
    }

    private void UpdatePresetStyles()
    {
        if (!ready) return;
        string key = Format + ":" + ((ComboBoxItem)Level.SelectedItem).Tag;
        foreach (Button button in new[] { PresetShare, PresetFast, PresetSmall, PresetStore })
            button.Style = (Style)FindResource(Equals(button.Tag, key) ? "PresetButtonSelected" : "PresetButton");
    }

    private void UpdateFormatOptions()
    {
        string format = Format;
        EncryptNames.Visibility = format == "7z" ? Visibility.Visible : Visibility.Collapsed;
        ZipOptions.Visibility = format == "zip" ? Visibility.Visible : Visibility.Collapsed;
        Solid.IsEnabled = format == "7z";
        Solid.IsChecked = format == "7z";
        Method.Items.Clear();
        var methods = format == "7z"
            ? new[] { ("LZMA2（推荐）", "LZMA2"), ("LZMA", "LZMA"), ("PPMd", "PPMd"), ("BZip2", "BZip2") }
            : new[] { ("Deflate（兼容性最好）", "Deflate"), ("BZip2", "BZip2") };
        foreach (var (label, value) in methods) Method.Items.Add(new ComboBoxItem { Content = label, Tag = value });
        Method.SelectedIndex = 0;
        UpdateMethodOptions();
        UpdatePasswordState();
        UpdatePresetStyles();
    }

    private void MethodChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ready) UpdateMethodOptions();
    }

    private void UpdateMethodOptions()
    {
        string? method = (Method.SelectedItem as ComboBoxItem)?.Tag as string;
        DictionarySize.Items.Clear();
        DictionarySize.Items.Add(new ComboBoxItem { Content = "自动", Tag = null });
        if (method is "LZMA2" or "LZMA")
            foreach (int size in new[] { 4, 8, 16, 32, 64, 128, 256 })
                DictionarySize.Items.Add(new ComboBoxItem { Content = $"{size} MB", Tag = $"{size}m" });
        DictionarySize.SelectedIndex = 0;
        DictionarySize.IsEnabled = DictionarySize.Items.Count > 1;
    }

    private string? VolumeSizeValue()
    {
        string text = VolumeSize.SelectedItem is ComboBoxItem item &&
            string.Equals(VolumeSize.Text, item.Content?.ToString(), StringComparison.CurrentCulture)
            ? (string)item.Tag : VolumeSize.Text.Trim();
        return text.Length == 0 ? null : text.ToLowerInvariant();
    }

    private void PasswordChanged(object sender, RoutedEventArgs e)
    {
        if (ready) UpdatePasswordState();
    }

    private void VisiblePasswordChanged(object sender, TextChangedEventArgs e)
    {
        if (ready) UpdatePasswordState();
    }

    private void PasswordRevealClick(object sender, RoutedEventArgs e)
    {
        bool show = VisiblePassword.Visibility != Visibility.Visible;
        if (show)
        {
            VisiblePassword.Text = PasswordInput.Password;
            PasswordInput.Clear();
        }
        else
        {
            PasswordInput.Password = VisiblePassword.Text;
            VisiblePassword.Clear();
        }
        VisiblePassword.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        PasswordInput.Visibility = show ? Visibility.Collapsed : Visibility.Visible;
        EyeSlash.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        PasswordRevealButton.ToolTip = show ? "隐藏密码" : "显示密码";
        System.Windows.Automation.AutomationProperties.SetName(PasswordRevealButton, show ? "隐藏密码" : "显示密码");
        if (show) { VisiblePassword.Focus(); VisiblePassword.CaretIndex = VisiblePassword.Text.Length; }
        else { PasswordInput.Focus(); PasswordInput.SelectAll(); }
        UpdatePasswordState();
    }

    private void UpdatePasswordState()
    {
        if (PasswordInput == null || ConfirmButton == null) return;
        EncryptNames.IsEnabled = PasswordValue.Length > 0;
        ZipOptions.IsEnabled = EncryptNames.IsEnabled;
    }

    private void ConfirmClick(object sender, RoutedEventArgs e)
    {
        string[] sources = Sources;
        if (sources.FirstOrDefault(path => !File.Exists(path) && !Directory.Exists(path)) is { } missing)
        { MessageBox.Show(this, "源文件已不存在：" + missing, Title); return; }
        string directory;
        try { directory = Path.GetFullPath(Destination.Text.Trim()); }
        catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
        { MessageBox.Show(this, "保存位置无效：" + ex.Message, Title); return; }
        if (!Directory.Exists(directory)) { MessageBox.Show(this, "请选择已有的保存文件夹。", Title); return; }
        string name = ArchiveName.Text.Trim();
        if (name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) ||
            name.EndsWith(".7z", StringComparison.OrdinalIgnoreCase))
            name = Path.GetFileNameWithoutExtension(name);
        if (name.Length == 0 || name is "." or ".." || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
        { MessageBox.Show(this, "请输入有效的压缩包名称。", Title); ArchiveName.Focus(); return; }
        string output = Path.Combine(directory, name + "." + Format);
        if (sources.Any(path => string.Equals(path, output, StringComparison.OrdinalIgnoreCase)))
        { MessageBox.Show(this, "输出归档不能与输入文件相同。", Title); return; }
        string? volume = VolumeSizeValue();
        if (sources.Length == 0 && volume != null)
        { MessageBox.Show(this, "空压缩包不能分卷，请选择“不分卷”。", Title); VolumeSize.Focus(); return; }
        if (volume != null && (FileVolumes.ParseSizes(volume) is not { Length: 1 } sizes || sizes[0] < 1024))
        { MessageBox.Show(this, "分卷大小请输入不小于 1K 的单个数值，例如 500M 或 2G。", Title); VolumeSize.Focus(); return; }
        if (File.Exists(output) && MessageBox.Show(this, "同名压缩包已存在，是否覆盖？", Title,
            MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        OutputPath = output;
        DialogResult = true;
    }
}
