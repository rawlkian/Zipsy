using System.ComponentModel;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Originium;

public partial class PasswordBookWindow : Window
{
    private readonly bool pick;
    internal string? SelectedPassword { get; private set; }

    internal PasswordBookWindow(bool pick = false)
    {
        this.pick = pick;
        InitializeComponent();
        DialogChrome.Apply(this);
        if (pick)
        {
            Title = "选择已保存的密码";
            Manage.Visibility = Visibility.Collapsed;
            UseButton.Visibility = Visibility.Visible;
        }
        RefreshEntries();
    }

    private void RefreshEntries(string? selection = null)
    {
        try
        {
            string[] labels = PasswordBook.Labels();
            Entries.ItemsSource = labels;
            Entries.SelectedItem = labels.FirstOrDefault(label => string.Equals(label, selection, StringComparison.OrdinalIgnoreCase))
                ?? labels.FirstOrDefault();
            Status.Visibility = labels.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
        }
        catch (Win32Exception ex) { Status.Text = ex.Message; Status.Visibility = Visibility.Visible; }
        UpdateButtons();
    }

    private void EntryChanged(object sender, SelectionChangedEventArgs e) => UpdateButtons();

    private void UpdateButtons() =>
        EditButton.IsEnabled = DeleteButton.IsEnabled = UseButton.IsEnabled = Entries.SelectedItem is string;

    private void AddClick(object sender, RoutedEventArgs e) => EditEntry(null);

    private void EditClick(object sender, RoutedEventArgs e)
    {
        if (Entries.SelectedItem is string label) EditEntry(label);
    }

    private void EditEntry(string? label)
    {
        try
        {
            var editor = new ArchivePasswordWindow(label == null ? "添加密码" : "编辑密码",
                label == null ? "输入条目名称和密码。" : $"编辑「{label}」的密码。", enterName: label == null,
                initialPassword: label == null ? "" : PasswordBook.Read(label)) { Owner = this };
            if (editor.ShowDialog() != true) return;
            if (label == null && PasswordBook.Labels().Contains(editor.Label, StringComparer.OrdinalIgnoreCase))
                throw new ArgumentException("该名称已存在，请选中该条目后编辑。");
            PasswordBook.Write(label ?? editor.Label, editor.EnteredPassword);
            RefreshEntries(label ?? editor.Label);
        }
        catch (Exception ex) when (ex is Win32Exception or ArgumentException or IOException) { ShowError(ex.Message); }
    }

    private void DeleteClick(object sender, RoutedEventArgs e)
    {
        if (Entries.SelectedItem is not string label ||
            MessageBox.Show(this, $"删除已保存的密码「{label}」？", Title, MessageBoxButton.YesNo,
                MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        try { PasswordBook.Delete(label); RefreshEntries(); }
        catch (Win32Exception ex) { ShowError(ex.Message); }
    }

    private void UseClick(object sender, RoutedEventArgs e)
    {
        if (Entries.SelectedItem is not string label) return;
        try { SelectedPassword = PasswordBook.Read(label); DialogResult = true; }
        catch (Exception ex) when (ex is Win32Exception or IOException) { ShowError(ex.Message); }
    }

    private void EntryDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (e.OriginalSource is not DependencyObject source || ItemsControl.ContainerFromElement(Entries, source) is not ListBoxItem) return;
        if (pick) UseClick(sender, e);
        else EditClick(sender, e);
    }

    private void ShowError(string message) => MessageBox.Show(this, message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
}
