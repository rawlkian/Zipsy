using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;

namespace Originium;

internal static class PasswordBook
{
    private const string Prefix = "Pawzip/PasswordBook/";
    private const string LegacyPrefix = "Originium/PasswordBook/";
    private const int NotFound = 1168;
    private const int MaxBlobBytes = 2560;
    private const uint Generic = 1;
    private const uint LocalMachine = 2;

    internal static string ArchiveLabel(string path)
    {
        string fullPath = Path.GetFullPath(path);
        string name = Path.GetFileName(fullPath);
        string hash = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(fullPath.ToUpperInvariant())));
        return $"归档 · {name[..Math.Min(name.Length, 124)]} [{hash}]";
    }

    internal static string? ReadArchive(string label)
    {
        try { return Read(label); }
        catch (Exception ex) when (ex is Win32Exception or IOException) { return null; }
    }

    internal static string[] Labels()
    {
        var labels = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Enumerate(Prefix, labels);
        Enumerate(LegacyPrefix, labels);
        return labels.OrderBy(label => label, StringComparer.CurrentCultureIgnoreCase).ToArray();
    }

    private static void Enumerate(string prefix, HashSet<string> labels)
    {
        if (!CredEnumerate(prefix + "*", 0, out uint count, out nint list))
        {
            int error = Marshal.GetLastWin32Error();
            if (error != NotFound) throw new Win32Exception(error);
            return;
        }
        try
        {
            for (int i = 0; i < count; i++)
            {
                Credential credential = Marshal.PtrToStructure<Credential>(Marshal.ReadIntPtr(list, i * IntPtr.Size));
                try
                {
                    string? target = Marshal.PtrToStringUni(credential.Target);
                    if (target != null && target.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
                        labels.Add(target[prefix.Length..]);
                }
                finally { ClearBlob(credential); }
            }
        }
        finally { CredFree(list); }
    }

    internal static string Read(string label)
    {
        if (!CredRead(Prefix + label, Generic, 0, out nint pointer))
        {
            int error = Marshal.GetLastWin32Error();
            if (error != NotFound || !CredRead(LegacyPrefix + label, Generic, 0, out pointer))
                throw new Win32Exception(error == NotFound ? Marshal.GetLastWin32Error() : error);
        }
        Credential credential = Marshal.PtrToStructure<Credential>(pointer);
        try
        {
            if (credential.BlobSize == 0 || credential.BlobSize > MaxBlobBytes || credential.BlobSize % 2 != 0)
                throw new IOException("这条密码凭据的格式无效。");
            return Marshal.PtrToStringUni(credential.Blob, (int)credential.BlobSize / 2) ?? "";
        }
        finally
        {
            ClearBlob(credential);
            CredFree(pointer);
        }
    }

    internal static void Write(string label, string password)
    {
        label = label.Trim();
        if (label.Length is < 1 or > 200 || label.Contains('\0')) throw new ArgumentException("请输入 1–200 个字符的条目名称。");
        if (password.Length == 0 || password.Length > MaxBlobBytes / 2 || password.Contains('\0'))
            throw new ArgumentException("密码为空或超出了 Windows 凭据限制。");
        nint target = Marshal.StringToCoTaskMemUni(Prefix + label);
        nint blob = Marshal.StringToCoTaskMemUni(password);
        try
        {
            var credential = new Credential { Type = Generic, Target = target, Persist = LocalMachine,
                BlobSize = (uint)password.Length * 2, Blob = blob };
            if (!CredWrite(ref credential, 0)) throw new Win32Exception(Marshal.GetLastWin32Error());
        }
        finally
        {
            Marshal.ZeroFreeCoTaskMemUnicode(blob);
            Marshal.FreeCoTaskMem(target);
        }
    }

    internal static void Delete(string label)
    {
        foreach (string prefix in new[] { Prefix, LegacyPrefix })
            if (!CredDelete(prefix + label, Generic, 0) && Marshal.GetLastWin32Error() is int error && error != NotFound)
                throw new Win32Exception(error);
    }

    private static void ClearBlob(Credential credential)
    {
        if (credential.Blob != 0 && credential.BlobSize is > 0 and <= MaxBlobBytes)
            Marshal.Copy(new byte[(int)credential.BlobSize], 0, credential.Blob, (int)credential.BlobSize);
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Credential
    {
        internal uint Flags, Type;
        internal nint Target, Comment;
        internal System.Runtime.InteropServices.ComTypes.FILETIME LastWritten;
        internal uint BlobSize;
        internal nint Blob;
        internal uint Persist, AttributeCount;
        internal nint Attributes, TargetAlias, UserName;
    }

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CredEnumerate(string filter, uint flags, out uint count, out nint credentials);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CredRead(string target, uint type, uint flags, out nint credential);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CredWrite(ref Credential credential, uint flags);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CredDelete(string target, uint type, uint flags);

    [DllImport("advapi32.dll")]
    private static extern void CredFree(nint buffer);
}
