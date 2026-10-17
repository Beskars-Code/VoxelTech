# Compares two screenshots of the same view (before and after a change, or two runs) and prints one line:
# the mean difference per channel (0 to 255), the share of pixels where a channel moved more than -Threshold,
# and the largest difference. Two captures of an unchanged view still differ a little (lighting and
# antialiasing are noisy), so compare against two runs of the old version to know what counts as the same.
#
#   powershell -File Tools\diagnostics\compare_screenshots.ps1 -Before Saved\Screenshots\a_close.png -After Saved\Screenshots\b_close.png
#
# -Diff <file.png> also saves where they differ, brightened 4 times.
param(
    [Parameter(Mandatory = $true)][string]$Before,
    [Parameter(Mandatory = $true)][string]$After,
    [int]$Threshold = 16,
    [string]$Diff = ''
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class VoxelScreenshotDiff
{
    static byte[] Pixels(Bitmap Image)
    {
        var Area = new Rectangle(0, 0, Image.Width, Image.Height);
        var Data = Image.LockBits(Area, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        var Bytes = new byte[Data.Stride * Image.Height];
        Marshal.Copy(Data.Scan0, Bytes, 0, Bytes.Length);
        Image.UnlockBits(Data);
        return Bytes;
    }

    public static string Compare(string BeforePath, string AfterPath, int Threshold, string DiffPath)
    {
        using (var Before = new Bitmap(BeforePath))
        using (var After = new Bitmap(AfterPath))
        {
            if (Before.Width != After.Width || Before.Height != After.Height)
            {
                throw new ArgumentException(string.Format("sizes differ: {0}x{1} and {2}x{3}", Before.Width, Before.Height, After.Width, After.Height));
            }
            byte[] A = Pixels(Before), B = Pixels(After);
            var Out = new byte[A.Length];
            long Sum = 0, Changed = 0;
            int Largest = 0;
            for (int At = 0; At < A.Length; At += 4)
            {
                int Pixel = 0;
                for (int Channel = 0; Channel < 3; Channel++)
                {
                    int Delta = Math.Abs(A[At + Channel] - B[At + Channel]);
                    Sum += Delta;
                    Pixel = Math.Max(Pixel, Delta);
                    Out[At + Channel] = (byte)Math.Min(255, Delta * 4);
                }
                Out[At + 3] = 255;
                Largest = Math.Max(Largest, Pixel);
                if (Pixel > Threshold) { Changed++; }
            }
            if (!string.IsNullOrEmpty(DiffPath))
            {
                using (var Image = new Bitmap(Before.Width, Before.Height, PixelFormat.Format32bppArgb))
                {
                    var Data = Image.LockBits(new Rectangle(0, 0, Image.Width, Image.Height), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                    Marshal.Copy(Out, 0, Data.Scan0, Out.Length);
                    Image.UnlockBits(Data);
                    Image.Save(DiffPath, ImageFormat.Png);
                }
            }
            long Count = A.Length / 4;
            return string.Format(System.Globalization.CultureInfo.InvariantCulture, "mean {0:0.00}, changed {1:0.00}% (over {2}), largest {3}",
                Sum / (3.0 * Count), 100.0 * Changed / Count, Threshold, Largest);
        }
    }
}
'@
# .NET resolves relative paths against its own folder, not PowerShell's: resolve them here.
$diffPath = if ($Diff) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Diff) } else { '' }
[VoxelScreenshotDiff]::Compare((Resolve-Path -LiteralPath $Before).ProviderPath, (Resolve-Path -LiteralPath $After).ProviderPath, $Threshold, $diffPath)
