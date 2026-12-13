using System.IO;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace NuRcade.Editor;

internal static class ModelTextureEncoder
{
    public static byte[] ToWorldPng(byte[] image)
    {
        const int maxSize = 512;
        using var source = new MemoryStream(image);
        var decoder = BitmapDecoder.Create(source, BitmapCreateOptions.PreservePixelFormat, BitmapCacheOption.OnLoad);
        BitmapSource bitmap = decoder.Frames[0];
        var longestSide = Math.Max(bitmap.PixelWidth, bitmap.PixelHeight);
        if (longestSide > maxSize) {
            var scale = (double)maxSize / longestSide;
            bitmap = new TransformedBitmap(bitmap, new ScaleTransform(scale, scale));
        }
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using var png = new MemoryStream();
        encoder.Save(png);
        return png.ToArray();
    }

    public static void WriteTexture(string path, byte[] png)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        if (File.Exists(path)) {
            if (!File.ReadAllBytes(path).AsSpan().SequenceEqual(png)) {
                throw new IOException("An existing file has the model texture name but different contents.");
            }
            return;
        }

        var temporaryPath = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try {
            File.WriteAllBytes(temporaryPath, png);
            File.Move(temporaryPath, path);
        }
        finally {
            File.Delete(temporaryPath);
        }
    }
}
