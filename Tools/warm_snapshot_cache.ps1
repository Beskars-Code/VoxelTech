# Run in a hidden helper; reads are confined to this reviewed immutable snapshot.
# Reports aggregate logical reads, not physical disk throughput or recovery speedup.
param([ValidateRange(1, 600)][int]$TimeoutSeconds = 120)

$ErrorActionPreference = 'Stop'
$expected = 'Z:\Dev\VoxelTech\.spacetime-data\replicas\6000000\snapshots\00000000000000364506.snapshot_dir'
$snapshot = Get-Item -LiteralPath $expected -ErrorAction Stop
if ($snapshot.FullName -ine [IO.Path]::GetFullPath($expected)) { throw 'Snapshot path did not match the exact allowlist.' }
for ($ancestor = $snapshot; $ancestor; $ancestor = $ancestor.Parent) {
    if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Snapshot ancestry contains a reparse point.' }
}

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Threading.Tasks;

public sealed class SnapshotWarmupCounts
{
    public long Files;
    public long Bytes;
    public long Errors;
    public int Timeouts;
    public double Seconds;
}

public static class SnapshotCacheWarmup
{
    private static IEnumerable<string> Files(string root, SnapshotWarmupCounts counts, CancellationToken token)
    {
        var pending = new Stack<string>();
        pending.Push(root);
        string prefix = root.TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
        while (pending.Count > 0)
        {
            foreach (string entry in Directory.EnumerateFileSystemEntries(pending.Pop()))
            {
                token.ThrowIfCancellationRequested();
                string path = Path.GetFullPath(entry);
                if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) { throw new IOException(); }
                FileAttributes attributes = File.GetAttributes(path);
                if ((attributes & FileAttributes.ReparsePoint) != 0) { Interlocked.Increment(ref counts.Errors); continue; }
                if ((attributes & FileAttributes.Directory) != 0) { pending.Push(path); continue; }
                yield return path;
            }
        }
    }

    private static void Read(string path, byte[] buffer, SnapshotWarmupCounts counts, CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        try
        {
            using (var input = new FileStream(path, FileMode.Open, FileAccess.Read,
                FileShare.ReadWrite | FileShare.Delete, 1, FileOptions.SequentialScan))
            {
                int size;
                while ((size = input.Read(buffer, 0, buffer.Length)) > 0)
                {
                    Interlocked.Add(ref counts.Bytes, size);
                    token.ThrowIfCancellationRequested();
                }
            }
            Interlocked.Increment(ref counts.Files);
        }
        catch (IOException) { Interlocked.Increment(ref counts.Errors); }
        catch (UnauthorizedAccessException) { Interlocked.Increment(ref counts.Errors); }
    }

    public static SnapshotWarmupCounts Run(string root, int seconds)
    {
        var counts = new SnapshotWarmupCounts();
        var watch = Stopwatch.StartNew();
        using (var cancel = new CancellationTokenSource(TimeSpan.FromSeconds(seconds)))
        {
            var options = new ParallelOptions { MaxDegreeOfParallelism = 8, CancellationToken = cancel.Token };
            try
            {
                Parallel.ForEach<string, byte[]>(Files(root, counts, cancel.Token), options,
                    () => new byte[64 * 1024],
                    (path, state, buffer) => { Read(path, buffer, counts, cancel.Token); return buffer; },
                    buffer => { });
            }
            catch (OperationCanceledException) { counts.Timeouts = 1; }
            catch (AggregateException error) { counts.Errors += error.Flatten().InnerExceptions.Count; }
            catch (IOException) { ++counts.Errors; }
            catch (UnauthorizedAccessException) { ++counts.Errors; }
        }
        counts.Seconds = watch.Elapsed.TotalSeconds;
        return counts;
    }
}
'@

$result = [SnapshotCacheWarmup]::Run($snapshot.FullName, $TimeoutSeconds)
$result | ConvertTo-Json -Compress
if ($result.Errors -or $result.Timeouts) { exit 1 }
