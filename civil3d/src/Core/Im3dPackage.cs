using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace InfoModel3D.Core
{
    /// <summary>O arquivo .im3d: um ZIP com projeto.json, desenho.dxf e civil/*.xml (ver src/Im3d.h).</summary>
    public sealed class Im3dPackage
    {
        public const int Version = 1;
        public byte[] Drawing;                 // desenho.dxf
        public bool Newer;                     // feito por um InfoModel mais novo
        public int Solids;                     // solidos/*.brep (forma exata, só o InfoModel lê)
        public readonly SortedDictionary<string, byte[]> Civil = new SortedDictionary<string, byte[]>(StringComparer.Ordinal);

        public static Im3dPackage Read(string path)
        {
            var p = new Im3dPackage();
            // O arquivo pode estar aberto no InfoModel 3D: só leitura, sem travar.
            using (var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            {
                ZipArchive zip;
                try { zip = new ZipArchive(fs, ZipArchiveMode.Read); }
                catch (InvalidDataException) { throw new InvalidDataException("This is not an InfoModel 3D file."); }
                using (zip)
                {
                    var project = zip.GetEntry("projeto.json");
                    string json = project == null ? "" : Encoding.UTF8.GetString(Bytes(project));
                    if (Value(json, "format") != "InfoModel 3D")
                        throw new InvalidDataException("This is not an InfoModel 3D file.");
                    int v;
                    p.Newer = int.TryParse(Value(json, "version"), out v) && v > Version;
                    var drawing = zip.GetEntry(Value(json, "drawing") ?? "desenho.dxf");
                    if (drawing != null)
                        p.Drawing = Bytes(drawing);
                    foreach (var e in zip.Entries)
                    {
                        if (e.FullName.StartsWith("civil/", StringComparison.Ordinal) && e.Name.Length > 0)
                            p.Civil[e.FullName.Substring(6)] = Bytes(e);
                        else if (e.FullName.StartsWith("solidos/", StringComparison.Ordinal) && e.Name.Length > 0)
                            p.Solids++;
                    }
                }
            }
            return p;
        }

        public void Write(string path)
        {
            // Primeiro num arquivo ao lado: se algo falhar, o .im3d antigo continua inteiro.
            string temp = path + ".tmp";
            try
            {
                using (var fs = new FileStream(temp, FileMode.Create, FileAccess.Write))
                using (var zip = new ZipArchive(fs, ZipArchiveMode.Create))
                {
                    Add(zip, "projeto.json", Encoding.UTF8.GetBytes(
                        "{\n    \"drawing\": \"desenho.dxf\",\n    \"format\": \"InfoModel 3D\",\n    \"version\": " + Version + "\n}\n"));
                    Add(zip, "desenho.dxf", Drawing);
                    foreach (var c in Civil)
                        Add(zip, "civil/" + c.Key, c.Value);
                }
                if (File.Exists(path))
                    File.Replace(temp, path, null);
                else
                    File.Move(temp, path);
            }
            finally
            {
                if (File.Exists(temp))
                    File.Delete(temp);
            }
        }

        static void Add(ZipArchive zip, string name, byte[] data)
        {
            using (var s = zip.CreateEntry(name, CompressionLevel.Optimal).Open())
                s.Write(data, 0, data.Length);
        }

        static byte[] Bytes(ZipArchiveEntry e)
        {
            using (var s = e.Open())
            using (var m = new MemoryStream())
            {
                s.CopyTo(m);
                return m.ToArray();
            }
        }

        // projeto.json é um objeto simples (texto e número): não precisa de uma biblioteca de JSON.
        static string Value(string json, string key)
        {
            var m = Regex.Match(json, "\"" + key + "\"\\s*:\\s*(?:\"((?:[^\"\\\\]|\\\\.)*)\"|(-?[0-9.]+))");
            return !m.Success ? null : m.Groups[1].Success ? m.Groups[1].Value : m.Groups[2].Value;
        }

        /// <summary>Nome de arquivo do item, com a mesma regra do InfoModel 3D (safeName em LandXml.cpp).</summary>
        public static string FileName(string prefix, string name)
        {
            string s = Regex.Replace(prefix + " - " + name, "[<>:\"/\\\\|?*\\x00-\\x1f]", "_").Trim();
            return (s.Length == 0 ? "_" : s) + ".xml";
        }

        /// <summary>Guarda o item; se o nome já existe, vira "nome (2).xml". Devolve o nome usado.</summary>
        public string AddCivil(string file, byte[] xml)
        {
            string stem = Path.GetFileNameWithoutExtension(file), unique = file;
            for (int n = 2; Civil.Keys.Any(k => string.Equals(k, unique, StringComparison.OrdinalIgnoreCase)); ++n)
                unique = stem + " (" + n + ").xml";
            Civil[unique] = xml;
            return unique;
        }
    }
}
