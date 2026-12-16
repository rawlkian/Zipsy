using System.ComponentModel;
using System.Windows;

namespace Originium;

public partial class ArchivePasswordWindow : Window
{
    internal ArchivePasswordWindow(string title, string prompt, bool offerBook = false, bool enterName = false,
        string initialPassword = "")
    {
        InitializeComponent();
        DialogChrome.Apply(this);
        Title = title;
        Prompt.Text = prompt;
        EntryName.Visibility = enterName ? Visibility.Visible : Visibility.Collapsed;
        BookActions.Visibility = offerBook ? Visibility.Visible : Visibility.Collapsed;
        MaskedPassword.Password = initialPassword;
        Loaded += (_, _) => { if (enterName) EntryName.Focus(); else MaskedPassword.Focus(); };
    }

    internal string Label => EntryName.Text.Trim();
    internal string EnteredPassword => Reveal.IsChecked == true ? VisiblePassword.Text : MaskedPassword.Password;

    private void RevealClick(object sender, RoutedEventArgs e)
    {
        bool show = Reveal.IsChecked == true;
        if (show)
        {
            VisiblePassword.Text = MaskedPassword.Password;
            MaskedPassword.Clear();
        }
        else
        {
            MaskedPassword.Password = VisiblePassword.Text;
            VisiblePassword.Clear();
        }
        VisiblePassword.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        MaskedPassword.Visibility = show ? Visibility.Collapsed : Visibility.Visible;
        if (show) { VisiblePassword.Focus(); VisiblePassword.CaretIndex = VisiblePassword.Text.Length; }
        else { MaskedPassword.Focus(); MaskedPassword.SelectAll(); }
    }

    private void ChooseSavedClick(object sender, RoutedEventArgs e)
    {
        var picker = new PasswordBookWindow(pick: true) { Owner = this };
        if (picker.ShowDialog() != true || picker.SelectedPassword is not { } password) return;
        if (Reveal.IsChecked == true) VisiblePassword.Text = password;
        else MaskedPassword.Password = password;
        ErrorMessage.Visibility = Visibility.Collapsed;
    }

    private void SaveEntryClick(object sender, RoutedEventArgs e)
    {
        if (EnteredPassword.Length == 0) { ShowError("请输入要保存的密码。"); return; }
        var save = new ArchivePasswordWindow("保存到密码簿", "为这条密码输入名称。", enterName: true,
            initialPassword: EnteredPassword) { Owner = this };
        if (save.ShowDialog() != true) return;
        try
        {
            if (PasswordBook.Labels().Contains(save.Label, StringComparer.OrdinalIgnoreCase) &&
                MessageBox.Show(this, $"替换密码簿中的「{save.Label}」？", Title,
                    MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes) return;
            PasswordBook.Write(save.Label, save.EnteredPassword);
            ErrorMessage.Visibility = Visibility.Collapsed;
        }
        catch (Exception ex) when (ex is Win32Exception or ArgumentException) { ShowError(ex.Message); }
    }

    private void AcceptClick(object sender, RoutedEventArgs e)
    {
        if (EntryName.Visibility == Visibility.Visible && Label.Length == 0)
        { ShowError("请输入条目名称。"); return; }
        if (EnteredPassword.Length == 0) { ShowError("请输入密码。"); return; }
        DialogResult = true;
    }

    private void ShowError(string message)
    {
        ErrorMessage.Text = message;
        ErrorMessage.Visibility = Visibility.Visible;
    }
}
