using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Windows;
using System.Collections.Concurrent;

namespace Originium;

internal static class FileBoxArchiveDrag
{
    internal const string Format = "Originium.FileBox.ArchiveSelection";
    private static readonly ConcurrentDictionary<string, byte> ActiveDrags = new();
    private static readonly ConcurrentDictionary<string, byte> InternalDrops = new();

    internal static async Task DragAsync(DependencyObject source, Func<Task> stage, string sourcePane)
    {
        string id = Guid.NewGuid().ToString("N");
        using var data = new MemoryStream(Encoding.ASCII.GetBytes(id), writable: false);
        var payload = new DataObject();
        payload.SetData(Format, data, false);
        payload.SetData(FileBoxWindow.WorkspaceDragFormat, sourcePane + ":" + id, false);
        ActiveDrags[id] = 0;
        await using var pipe = new NamedPipeServerStream(PipeName(id), PipeDirection.Out, 1, PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        using var connection = new CancellationTokenSource();
        Task accept = pipe.WaitForConnectionAsync(connection.Token);
        try
        {
            DragDropEffects result = DragDrop.DoDragDrop(source, payload, DragDropEffects.Copy | DragDropEffects.Move);
            if (InternalDrops.TryRemove(id, out _)) return;
            if (result != DragDropEffects.Copy) return;
            connection.CancelAfter(TimeSpan.FromSeconds(5));
            await accept;
            await stage();
            await pipe.WriteAsync(new byte[] { 1 });
        }
        catch (OperationCanceledException) when (connection.IsCancellationRequested) { }
        catch (IOException) { }
        finally
        {
            ActiveDrags.TryRemove(id, out _);
            InternalDrops.TryRemove(id, out _);
            await connection.CancelAsync();
            try { await accept; } catch (OperationCanceledException) { } catch (IOException) { }
        }
    }

    internal static void AcceptInternalDrop(string marker)
    {
        int separator = marker.IndexOf(':');
        if (separator < 0) return;
        string id = marker[(separator + 1)..];
        if (ActiveDrags.ContainsKey(id)) InternalDrops[id] = 0;
    }

    internal static async Task<bool> ReceiveAsync(IDataObject payload)
    {
        if (payload.GetData(Format, false) is not MemoryStream { Length: 32 } data ||
            !Guid.TryParseExact(Encoding.ASCII.GetString(data.ToArray()), "N", out Guid token)) return false;
        await using var pipe = new NamedPipeClientStream(".", PipeName(token.ToString("N")), PipeDirection.In,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            await pipe.ConnectAsync(timeout.Token);
            var complete = new byte[1];
            return await pipe.ReadAsync(complete) == 1 && complete[0] == 1;
        }
        catch (OperationCanceledException) { return false; }
        catch (IOException) { return false; }
    }

    private static string PipeName(string id) => "Originium.FileBox." + id;
}
