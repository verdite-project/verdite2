namespace Kf2.Text;

/// <summary>Reads the emulated video memory back, to ask whether a font page is there.</summary>
static class Vram
{
    const int Width = 1024;

    /// <summary>Whether a 4-bit picture <paramref name="w"/> by <paramref name="h"/> pixels
    /// is at halfword <paramref name="x"/>, line <paramref name="y"/>.</summary>
    public static bool Holds(int x, int y, int w, int h, Func<int, int, byte> pixel)
    {
        if (RecompOne.Runtime.Runtime.Gpu?.Vram is not { } vram) return false;
        for (int v = 0; v < h; v++)
            for (int u = 0; u < w; u++)
                if ((vram[(y + v) * Width + x + u / 4] >> (u % 4 * 4) & 0xF) != (pixel(u, v) & 0xF)) return false;
        return true;
    }
}
