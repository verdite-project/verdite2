using System.Globalization;
using System.Text;
using RecompOne.Runtime;
using RecompOne.Runtime.Assets;
using RecompOne.Runtime.Events;
using RecompOne.Runtime.Hle;
using RecompOne.Runtime.Host.Window;
using RecompOne.Runtime.Memory;

namespace Kf2;

/// <summary>
/// Writes the current area's models and map as Wavefront OBJ with their UVs, and the
/// texture pages they use as PNGs, so they open in a modelling program (issue #78).
/// Every model the slot table at <c>0x8018E1A0</c> holds resident is read as the TMD it
/// is (GAME_INTERNALS, "Equipping a weapon or an attack spell, and an item's model"),
/// one OBJ each; the map is <see cref="RetainedMap"/>'s world-space triangles, one OBJ.
/// A face's texture is its texture page decoded through its palette from VRAM as it is
/// now, one PNG per page and palette, which the OBJ's material names. Debug ▸ GPU ▸
/// Export models and map, or the shell's <c>export</c>. Runs on the game thread: the
/// menu only asks, and the next VSync does it. See "Exporting models and the map" in
/// docs/PATCHES_AND_MODS.md.
/// </summary>
public static class ModelExport
{
    const uint ModelSlots = 0x8018E1A0;
    const int ModelSlotCount = 576;
    const uint TmdId = 0x41;
    const uint AreaNumber = 0x8017E060, PlayerMaxHp = 0x80199426;

    /// <summary>OBJ units per game unit: a map tile (1024 game units) is one unit.</summary>
    const float Scale = 1f / 1024f;

    static volatile bool _requested;

    /// <summary>What one export wrote, for the shell's reply and the toast.</summary>
    public sealed record Result(string Folder, int Models, int ModelFaces, int MapFaces, int Textures,
                                int Skipped, int WindingAgrees, int WindingChecked);

    public static void Install()
    {
        Event.AddListener<RuntimeReadyEvent>(_ =>
        {
            Localization.Merge("""
            {
              "strings": {
                "kf2.export.models": { "en": "Export models and map", "pt-BR": "Exportar modelos e mapa",
                                       "es-419": "Exportar modelos y mapa" },
                "kf2.export.models.tooltip": {
                  "en": "Writes this area's models and map as OBJ with their textures, into dump/<game>/export in the data folder",
                  "pt-BR": "Grava os modelos e o mapa desta área como OBJ com as texturas, em dump/<jogo>/export na pasta de dados",
                  "es-419": "Guarda los modelos y el mapa de esta área como OBJ con sus texturas, en dump/<juego>/export en la carpeta de datos" }
              }
            }
            """);
            MenuRegistry.Menu("menu.debug").Submenu("menu.debug.gpu")
                .Separator("kf2.export.separator")
                .Item("kf2.export.models", static () => _requested = true)
                .Tooltip("kf2.export.models.tooltip");
        });

        // The game thread, where the VRAM read and guest memory belong.
        Event.AddListener<VSyncEvent>(_ =>
        {
            if (!_requested) return;
            _requested = false;
            var r = Export();
            ToastNotifications.ShowText("Export", r == null
                ? "Nothing to export: no area is loaded."
                : $"{r.Models} models, {r.MapFaces} map faces, {r.Textures} textures in {r.Folder}");
        });

        AgentServer.FastVerbs["export"] = _ => Reply(Export());
    }

    static string Reply(Result? r)
    {
        if (r == null) return "{\"ok\":false,\"error\":\"no area is loaded\"}";
        return "{\"ok\":true,\"cmd\":\"export\",\"folder\":" + Json(r.Folder) +
               $",\"models\":{r.Models},\"modelFaces\":{r.ModelFaces},\"mapFaces\":{r.MapFaces}," +
               $"\"textures\":{r.Textures},\"skipped\":{r.Skipped}," +
               $"\"windingAgrees\":{r.WindingAgrees},\"windingChecked\":{r.WindingChecked}}}";
    }

    static string Json(string s) => "\"" + s.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";

    /// <summary>Write everything; null when no area is loaded. Game thread only.</summary>
    public static Result? Export()
    {
        if (Runtime.Mem is not PSMemory mem) return null;
        if (mem.ReadU16(PlayerMaxHp) == 0) return null;   // not in an area (AgentBeacon's test)
        int area = mem.ReadU8(AreaNumber);

        var vram = ReadVram();
        if (vram == null) return null;

        string game = AssetReplacerManager.Instance.GameId;
        string folder = Path.GetFullPath(Path.Combine("dump", game, "export", $"area{area:D2}"));
        Directory.CreateDirectory(folder);
        var pages = new TexturePages(vram, folder);

        int models = 0, modelFaces = 0, skipped = 0, agrees = 0, checkedFaces = 0;
        for (int id = 0; id < ModelSlotCount; id++)
        {
            if (!ModelWalk.Resident(mem, (uint)id)) continue;
            var obj = new ObjWriter($"model_{id:D3}");
            var tally = WriteModel(mem, id, obj, pages);
            if (tally.Faces == 0) continue;
            obj.Save(folder);
            models++;
            modelFaces += tally.Faces;
            skipped += tally.Skipped;
            agrees += tally.Agrees;
            checkedFaces += tally.Checked;
        }

        int mapFaces = WriteMap(folder, pages);
        pages.SaveMaterials(folder);
        Console.WriteLine($"[KF2] export: {models} models ({modelFaces} faces, {skipped} skipped), " +
                          $"{mapFaces} map faces, {pages.Count} textures in {folder}; " +
                          $"winding agrees with the normal on {agrees} of {checkedFaces}");
        return new Result(folder, models, modelFaces, mapFaces, pages.Count, skipped, agrees, checkedFaces);
    }

    static ushort[]? ReadVram()
    {
        var be = GpuHle.Backend;
        if (be is not { Ready: true }) return null;
        var vram = new ushort[1024 * 512];
        if (be is GlCore gl) gl.ReadVram(0, 0, 1024, 512, vram, snapshot: false);
        else be.ReadVram(0, 0, 1024, 512, vram);
        return vram;
    }

    // ---- models ----------------------------------------------------------------------

    readonly record struct Tally(int Faces, int Skipped, int Agrees, int Checked);

    /// <summary>One model's TMD objects into <paramref name="obj"/>.</summary>
    static Tally WriteModel(PSMemory mem, int id, ObjWriter obj, TexturePages pages)
    {
        uint entry = mem.ReadU32(ModelSlots + (uint)id * 4u);
        uint tmd = entry + mem.ReadU32(entry + 8u);
        if (mem.ReadU32(tmd) != TmdId) return new Tally(0, 1, 0, 0);
        uint count = mem.ReadU32(tmd + 8u);
        if (count == 0 || count > 64) return new Tally(0, 1, 0, 0);

        var tally = new Tally();
        uint table = tmd + 0xCu;
        for (uint i = 0; i < count; i++)
        {
            var o = TmdObject.Read(mem, table, table + i * 28u);
            if (o == null) { tally = tally with { Skipped = tally.Skipped + 1 }; continue; }
            obj.Object($"obj{i}");
            var t = WriteObject(mem, o, obj, pages);
            tally = new Tally(tally.Faces + t.Faces, tally.Skipped + t.Skipped,
                              tally.Agrees + t.Agrees, tally.Checked + t.Checked);
        }
        return tally;
    }

    /// <summary>A TMD object: where its vertices, normals and primitives are.</summary>
    sealed record TmdObject(uint Vertices, uint VertexCount, uint Normals, uint NormalCount,
                            uint Primitives, uint PrimitiveCount)
    {
        public static TmdObject? Read(PSMemory mem, uint table, uint at)
        {
            var o = new TmdObject(table + mem.ReadU32(at), mem.ReadU32(at + 4u), table + mem.ReadU32(at + 8u),
                                  mem.ReadU32(at + 12u), table + mem.ReadU32(at + 16u), mem.ReadU32(at + 20u));
            bool sane = o.VertexCount is > 0 and < 8192 && o.NormalCount < 8192 && o.PrimitiveCount < 16384
                        && InRam(o.Vertices) && InRam(o.Primitives) && InRam(o.Normals);
            return sane ? o : null;
        }
    }

    static bool InRam(uint a) => a >= 0x80000000u && a < 0x80000000u + Runtime.RamSize;

    /// <summary>One TMD primitive: its corners' vertex and normal indices, UVs, and
    /// texture. The layouts are the standard lit ones, which the game's own fix-up
    /// (<c>func_8002E314</c>) walks: it turns each index into a byte offset (x 8).</summary>
    readonly record struct Face(int Corners, int[] V, int[] N, (int U, int V)[] Uv, int Texpage, int Clut,
                                bool Textured, uint Rgb);

    static Tally WriteObject(PSMemory mem, TmdObject o, ObjWriter obj, TexturePages pages)
    {
        var faces = new List<Face>();
        int skipped = 0;
        bool scaled = true;
        uint p = o.Primitives;
        for (uint k = 0; k < o.PrimitiveCount; k++)
        {
            uint head = mem.ReadU32(p);
            uint ilen = (head >> 8) & 0xFFu, flag = (head >> 16) & 0xFFu, mode = head >> 24;
            uint packet = p + 4u;
            p = packet + ilen * 4u;
            var f = ReadFace(mem, packet, mode, flag);
            if (f == null) { skipped++; continue; }
            if (f.Value.V.Any(v => v % 8 != 0) || f.Value.N.Any(n => n % 8 != 0)) scaled = false;
            faces.Add(f.Value);
        }

        int baseV = obj.AddVertices(mem, o.Vertices, (int)o.VertexCount);
        int faceCount = 0, agrees = 0, checkedFaces = 0;
        foreach (var f in faces)
        {
            var v = f.V.Select(i => scaled ? i / 8 : i).ToArray();
            var n = f.N.Select(i => scaled ? i / 8 : i).ToArray();
            if (v.Any(i => i < 0 || i >= o.VertexCount)) { skipped++; continue; }
            string material = f.Textured ? pages.Material(f.Texpage, f.Clut) : pages.Flat(f.Rgb);
            foreach (var tri in Triangles(f.Corners))
            {
                obj.Face(material, tri.Select(c => baseV + v[c]).ToArray(), tri.Select(c => f.Uv[c]).ToArray(), f.Textured);
                if (n.Length > 0 && n[0] >= 0 && n[0] < o.NormalCount)
                {
                    checkedFaces++;
                    if (Agrees(mem, o, tri.Select(c => v[c]).ToArray(), n[0])) agrees++;
                }
            }
            faceCount++;
        }
        return new Tally(faceCount, skipped, agrees, checkedFaces);
    }

    /// <summary>A quad's corners are drawn as (0, 1, 2) and (1, 3, 2), the GPU's Z order.
    /// Each triangle is written reversed, since the PlayStation's front face is
    /// clockwise on screen and OBJ's is counter-clockwise; <see cref="Agrees"/> checks
    /// that against the model's own normals.</summary>
    static IEnumerable<int[]> Triangles(int corners)
    {
        yield return [0, 2, 1];
        if (corners == 4) yield return [1, 2, 3];
    }

    static Face? ReadFace(PSMemory mem, uint at, uint mode, uint flag)
    {
        if ((mode & 0xE0u) != 0x20u || (flag & 1u) != 0u) return null;  // a polygon, lit
        bool quad = (mode & 0x08u) != 0, textured = (mode & 0x04u) != 0, gouraud = (mode & 0x10u) != 0;
        int corners = quad ? 4 : 3;

        var uv = new (int, int)[corners];
        int texpage = 0, clut = 0;
        uint rgb = 0xFFFFFFu;
        uint indices;
        if (textured)
        {
            for (int c = 0; c < corners; c++)
                uv[c] = (mem.ReadU8(at + (uint)c * 4u), mem.ReadU8(at + (uint)c * 4u + 1u));
            clut = mem.ReadU16(at + 2u);
            texpage = mem.ReadU16(at + 6u);
            indices = at + (quad ? 16u : 12u);
        }
        else
        {
            rgb = mem.ReadU32(at) & 0xFFFFFFu;
            indices = at + 4u;
        }

        // Gouraud: (N, V) a word per corner. Flat: N0 V0, then the other vertices packed.
        var v = new int[corners];
        var n = new int[gouraud ? corners : 1];
        if (gouraud)
        {
            for (int c = 0; c < corners; c++)
            {
                n[c] = mem.ReadU16(indices + (uint)c * 4u);
                v[c] = mem.ReadU16(indices + (uint)c * 4u + 2u);
            }
        }
        else
        {
            n[0] = mem.ReadU16(indices);
            for (int c = 0; c < corners; c++) v[c] = mem.ReadU16(indices + 2u + (uint)c * 2u);
        }
        return new Face(corners, v, n, uv, texpage, clut, textured, rgb);
    }

    /// <summary>Whether the triangle as written faces the way the model's normal for it
    /// does, in the exported axes.</summary>
    static bool Agrees(PSMemory mem, TmdObject o, int[] tri, int normal)
    {
        var a = Exported(mem, o.Vertices, tri[0]);
        var b = Exported(mem, o.Vertices, tri[1]);
        var c = Exported(mem, o.Vertices, tri[2]);
        var nrm = Exported(mem, o.Normals, normal);
        var e1 = (b.X - a.X, b.Y - a.Y, b.Z - a.Z);
        var e2 = (c.X - a.X, c.Y - a.Y, c.Z - a.Z);
        var cross = (e1.Item2 * e2.Item3 - e1.Item3 * e2.Item2, e1.Item3 * e2.Item1 - e1.Item1 * e2.Item3,
                     e1.Item1 * e2.Item2 - e1.Item2 * e2.Item1);
        return cross.Item1 * nrm.X + cross.Item2 * nrm.Y + cross.Item3 * nrm.Z > 0;
    }

    /// <summary>A game vector as written: X kept, Y and Z negated, a half turn about X
    /// that keeps handedness, so up is up and the model faces -Z.</summary>
    static (float X, float Y, float Z) Exported(PSMemory mem, uint array, int index)
    {
        uint at = array + (uint)index * 8u;
        return ((short)mem.ReadU16(at), -(short)mem.ReadU16(at + 2u), -(short)mem.ReadU16(at + 4u));
    }

    // ---- the map ---------------------------------------------------------------------

    static int WriteMap(string folder, TexturePages pages)
    {
        var tris = RetainedMap.Triangles;
        if (tris.Length < 3) return 0;
        var obj = new ObjWriter("map");
        obj.Object("map");
        int faces = 0;
        for (int i = 0; i + 2 < tris.Length; i += 3)
        {
            ref readonly var a = ref tris[i];
            int texpage = (int)a.Texpage, clut = (int)a.Clut;
            bool textured = (texpage & 0x8000) == 0;
            string material = textured ? pages.Material(texpage, clut) : pages.Flat(0x808080u);
            // Reversed, as the models are: the corners come in the GPU's order.
            int[] order = [0, 2, 1];
            var at = new int[3];
            var uv = new (int U, int V)[3];
            for (int k = 0; k < 3; k++)
            {
                ref readonly var corner = ref tris[i + order[k]];
                at[k] = obj.AddVertex(corner.X, corner.Y, corner.Z);
                uv[k] = ((int)corner.U, (int)corner.V);
            }
            obj.Face(material, at, uv, textured);
            faces++;
        }
        obj.Save(folder);
        return faces;
    }

    // ---- writing ---------------------------------------------------------------------

    /// <summary>An OBJ being built: vertices, UVs and faces grouped by material.</summary>
    sealed class ObjWriter(string name)
    {
        readonly StringBuilder _v = new(), _f = new();
        int _vertices, _uvs;
        string? _material;

        public void Object(string label) => _f.Append("o ").Append(label).Append('\n');

        public int AddVertices(PSMemory mem, uint array, int count)
        {
            int first = _vertices;
            for (int i = 0; i < count; i++)
            {
                var p = Exported(mem, array, i);
                AddVertexExported(p.X, p.Y, p.Z);
            }
            return first;
        }

        /// <summary>A world-space corner in the game's axes; its index.</summary>
        public int AddVertex(float x, float y, float z)
        {
            AddVertexExported(x, -y, -z);
            return _vertices - 1;
        }

        void AddVertexExported(float x, float y, float z)
        {
            _v.Append("v ").Append(F(x * Scale)).Append(' ').Append(F(y * Scale)).Append(' ')
              .Append(F(z * Scale)).Append('\n');
            _vertices++;
        }

        public void Face(string material, int[] vertices, (int U, int V)[] uv, bool textured)
        {
            if (material != _material)
            {
                _f.Append("usemtl ").Append(material).Append('\n');
                _material = material;
            }
            _f.Append('f');
            for (int c = 0; c < vertices.Length; c++)
            {
                _f.Append(' ').Append(vertices[c] + 1);
                if (!textured) continue;
                _v.Append("vt ").Append(F((uv[c].U + 0.5f) / 256f)).Append(' ')
                  .Append(F(1f - (uv[c].V + 0.5f) / 256f)).Append('\n');
                _uvs++;
                _f.Append('/').Append(_uvs);
            }
            _f.Append('\n');
        }

        public void Save(string folder)
        {
            var text = new StringBuilder();
            text.Append("# King's Field (SLUS-00158), exported by Verdite2. Y up, 1 unit = 1024 game units.\n");
            text.Append("mtllib materials.mtl\n");
            text.Append(_v).Append(_f);
            File.WriteAllText(Path.Combine(folder, name + ".obj"), text.ToString());
        }

        static string F(float f) => f.ToString("0.######", CultureInfo.InvariantCulture);
    }

    /// <summary>The textures the exported faces use: each texture page decoded through
    /// its palette from the VRAM snapshot, one PNG apiece, and the materials naming them.</summary>
    sealed class TexturePages(ushort[] vram, string folder)
    {
        readonly SortedDictionary<string, string> _materials = new(StringComparer.Ordinal);

        public int Count { get; private set; }

        /// <summary>The material for texture page word <paramref name="texpage"/> (its low
        /// nine bits: X, Y and depth) and palette word <paramref name="clut"/>.</summary>
        public string Material(int texpage, int clut)
        {
            texpage &= 0x19F;   // X, Y and depth; the blend bits do not change the picture
            int depth = (texpage >> 7) & 3;
            if (depth == 2) clut = 0;   // 15-bit texels carry their own colour
            string name = $"tp{texpage:X3}_c{clut:X4}";
            if (_materials.ContainsKey(name)) return name;
            string png = name + ".png";
            PngWriter.WriteRgba(Path.Combine(folder, png), Decode(texpage, clut), 256, 256);
            _materials[name] = $"newmtl {name}\nKd 1 1 1\nmap_Kd {png}\nmap_d {png}\n";
            Count++;
            return name;
        }

        public string Flat(uint rgb)
        {
            string name = $"rgb_{rgb & 0xFFFFFFu:X6}";
            if (!_materials.ContainsKey(name))
                _materials[name] = string.Create(CultureInfo.InvariantCulture,
                    $"newmtl {name}\nKd {(rgb & 0xFF) / 255f:0.###} {((rgb >> 8) & 0xFF) / 255f:0.###} {((rgb >> 16) & 0xFF) / 255f:0.###}\n");
            return name;
        }

        public void SaveMaterials(string at) =>
            File.WriteAllText(Path.Combine(at, "materials.mtl"), string.Join("\n", _materials.Values));

        /// <summary>A 256x256 texture page as RGBA. A texel whose colour is 0 is
        /// transparent, as the GPU draws it.</summary>
        byte[] Decode(int texpage, int clut)
        {
            int px = (texpage & 0xF) * 64, py = ((texpage >> 4) & 1) * 256, depth = (texpage >> 7) & 3;
            int cx = (clut & 0x3F) * 16, cy = (clut >> 6) & 0x1FF;
            var rgba = new byte[256 * 256 * 4];
            for (int v = 0; v < 256; v++)
            {
                int row = Math.Min(py + v, 511) * 1024;
                for (int u = 0; u < 256; u++)
                {
                    ushort c = depth switch
                    {
                        0 => Lookup(cx, cy, (vram[row + ((px + u / 4) & 1023)] >> ((u & 3) * 4)) & 0xF),
                        1 => Lookup(cx, cy, (vram[row + ((px + u / 2) & 1023)] >> ((u & 1) * 8)) & 0xFF),
                        _ => vram[row + ((px + u) & 1023)],
                    };
                    int o = (v * 256 + u) * 4;
                    rgba[o] = (byte)((c & 0x1F) << 3);
                    rgba[o + 1] = (byte)(((c >> 5) & 0x1F) << 3);
                    rgba[o + 2] = (byte)(((c >> 10) & 0x1F) << 3);
                    rgba[o + 3] = c == 0 ? (byte)0 : (byte)255;
                }
            }
            return rgba;
        }

        ushort Lookup(int cx, int cy, int index) => vram[cy * 1024 + ((cx + index) & 1023)];
    }
}
