using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using Autodesk.AutoCAD.DatabaseServices;
using Autodesk.AutoCAD.EditorInput;
using Autodesk.Civil.ApplicationServices;
using Autodesk.Civil.DatabaseServices.Styles;
using Autodesk.Civil.Settings;
using InfoModel3D.Core;

namespace InfoModel3D.Civil3D
{
    /// <summary>Textos: em português se o Civil 3D está em português, senão em inglês.</summary>
    static class L
    {
        public static readonly bool Pt = IsPortuguese();
        static bool IsPortuguese()
        {
            try { return (Autodesk.AutoCAD.Runtime.SystemObjects.DynamicLinker.ProductLcid & 0x3ff) == 0x16; }
            catch { return false; }
        }
        public static string T(string en, string pt) { return Pt ? pt : en; }
    }

    /// <summary>O que aconteceu, para mostrar no fim (linha de comando e janela).</summary>
    sealed class Report
    {
        public readonly List<string> Done = new List<string>(), Notes = new List<string>(), Failed = new List<string>();
        public void Ok(string s) { Done.Add(s); }
        public void Note(string s) { Notes.Add(s); }
        public void Fail(string what, Exception e) { Failed.Add(what + ": " + e.Message); }

        public override string ToString()
        {
            var b = new StringBuilder();
            foreach (var s in Done) b.Append("  ").AppendLine(s);
            if (Notes.Count > 0) b.AppendLine().AppendLine(L.T("Notes:", "Observações:"));
            foreach (var s in Notes) b.Append("  - ").AppendLine(s);
            if (Failed.Count > 0) b.AppendLine().AppendLine(L.T("Could not be done:", "Não deu para fazer:"));
            foreach (var s in Failed) b.Append("  - ").AppendLine(s);
            return b.ToString();
        }

        public void Print(Editor ed, string title) { ed.WriteMessage("\n" + title + "\n" + ToString().Replace("{", "{{").Replace("}", "}}")); }
    }

    static class Civil
    {
        public static ObjectId LayerOf(CivilDocument cd, Database db, SettingsObjectLayerType type)
        {
            try
            {
                var id = cd.Settings.DrawingSettings.ObjectLayerSettings.GetObjectLayerSetting(type).LayerId;
                if (!id.IsNull)
                    return id;
            }
            catch { /* modelo sem a configuração: layer atual */ }
            return db.Clayer;
        }

        /// <summary>O estilo pedido, se o desenho tem; senão "Standard"; senão o primeiro; senão cria um.</summary>
        public static ObjectId StyleOf(StyleCollectionBase styles, params string[] wanted)
        {
            foreach (var n in wanted.Concat(new[] { "Standard", "Padrão", "Basic" }))
                if (!string.IsNullOrEmpty(n) && styles.Contains(n))
                    return styles[n];
            return styles.Count > 0 ? styles[0] : styles.Add("Standard");
        }

        public static string UniqueName(string name, ICollection<string> taken)
        {
            string unique = name;
            for (int n = 2; taken.Any(t => string.Equals(t, unique, StringComparison.OrdinalIgnoreCase)); ++n)
                unique = name + " (" + n + ")";
            return unique;
        }

        public static List<string> Names(Transaction tr, ObjectIdCollection ids)
        {
            var o = new List<string>();
            foreach (ObjectId id in ids)
            {
                var e = tr.GetObject(id, OpenMode.ForRead) as Autodesk.Civil.DatabaseServices.Entity;
                if (e != null)
                    o.Add(e.Name);
            }
            return o;
        }

        /// <summary>Arquivo (civil/*.xml) marcado nesta entidade pelo InfoModel; null se não é de civil.</summary>
        public static string TagOf(DBObject o)
        {
            using (var data = o.GetXDataForApplication(DxfTools.XDataApp))
            {
                if (data == null)
                    return null;
                // Textos longos vêm em pedaços de 255.
                return DxfTools.FileOfTag(string.Concat(data.AsArray().Where(v => v.TypeCode == 1000).Select(v => (string)v.Value)));
            }
        }

        /// <summary>Marca a entidade como desenho de um item do InfoModel, do mesmo jeito que o DXF dele.</summary>
        public static void SetTag(Transaction tr, Database db, DBObject o, string file, string name)
        {
            var apps = (RegAppTable)tr.GetObject(db.RegAppTableId, OpenMode.ForRead);
            if (!apps.Has(DxfTools.XDataApp))
            {
                apps.UpgradeOpen();
                var app = new RegAppTableRecord { Name = DxfTools.XDataApp };
                apps.Add(app);
                tr.AddNewlyCreatedDBObject(app, true);
            }
            string tag = DxfTools.TagOf(file, name);
            using (var data = new ResultBuffer(new TypedValue(1001, DxfTools.XDataApp)))
            {
                for (int i = 0; i < tag.Length; i += 250)
                    data.Add(new TypedValue(1000, tag.Substring(i, Math.Min(250, tag.Length - i))));
                o.XData = data;
            }
        }
    }

    /// <summary>Guarda dentro do DWG o que só o InfoModel 3D usa (bueiros, seções, estilos, lotes...), para voltar igual ao exportar.</summary>
    static class Stash
    {
        const string Dict = "INFOMODEL3D_CIVIL";
        public const string StyleMap = "@styles";   // tipo, nome e estilo de cada objeto criado no Civil 3D

        public static void Write(Database db, IDictionary<string, byte[]> files)
        {
            using (var tr = db.TransactionManager.StartTransaction())
            {
                var nod = (DBDictionary)tr.GetObject(db.NamedObjectsDictionaryId, OpenMode.ForRead);
                DBDictionary dict;
                if (nod.Contains(Dict))
                    dict = (DBDictionary)tr.GetObject(nod.GetAt(Dict), OpenMode.ForWrite);
                else
                {
                    nod.UpgradeOpen();
                    dict = new DBDictionary();
                    nod.SetAt(Dict, dict);
                    tr.AddNewlyCreatedDBObject(dict, true);
                }
                var used = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); // arquivo -> chave
                int next = 1;
                foreach (DBDictionaryEntry e in dict)
                {
                    int n;
                    if (e.Key.StartsWith("F", StringComparison.Ordinal) && int.TryParse(e.Key.Substring(1), out n) && n >= next)
                        next = n + 1;
                    string file;
                    byte[] data;
                    if (Decode((Xrecord)tr.GetObject(e.Value, OpenMode.ForRead), out file, out data))
                        used[file] = e.Key;
                }
                foreach (var f in files)
                {
                    // O nome do arquivo pode ter caracteres que o dicionário não aceita: a chave é um número.
                    string key;
                    if (!used.TryGetValue(f.Key, out key))
                        key = "F" + next++;
                    var x = new Xrecord { Data = Encode(f.Key, f.Value) };
                    dict.SetAt(key, x);
                    tr.AddNewlyCreatedDBObject(x, true);
                }
                tr.Commit();
            }
        }

        public static Dictionary<string, byte[]> Read(Database db)
        {
            var o = new Dictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);
            using (var tr = db.TransactionManager.StartTransaction())
            {
                var nod = (DBDictionary)tr.GetObject(db.NamedObjectsDictionaryId, OpenMode.ForRead);
                if (nod.Contains(Dict))
                    foreach (DBDictionaryEntry e in (DBDictionary)tr.GetObject(nod.GetAt(Dict), OpenMode.ForRead))
                    {
                        string file;
                        byte[] data;
                        if (Decode((Xrecord)tr.GetObject(e.Value, OpenMode.ForRead), out file, out data))
                            o[file] = data;
                    }
                tr.Commit();
            }
            return o;
        }

        static ResultBuffer Encode(string file, byte[] data)
        {
            using (var m = new MemoryStream())
            {
                using (var z = new GZipStream(m, CompressionMode.Compress, true))
                    z.Write(data, 0, data.Length);
                var b = m.ToArray();
                var rb = new ResultBuffer(new TypedValue((int)DxfCode.Text, file));
                for (int i = 0; i < b.Length; i += 127)
                    rb.Add(new TypedValue((int)DxfCode.BinaryChunk, Chunk(b, i, Math.Min(127, b.Length - i))));
                return rb;
            }
        }

        static byte[] Chunk(byte[] b, int from, int n)
        {
            var o = new byte[n];
            Buffer.BlockCopy(b, from, o, 0, n);
            return o;
        }

        static bool Decode(Xrecord x, out string file, out byte[] data)
        {
            file = null;
            data = null;
            using (var rb = x.Data)
            using (var m = new MemoryStream())
            {
                if (rb == null)
                    return false;
                foreach (TypedValue v in rb)
                    if (v.TypeCode == (int)DxfCode.Text)
                        file = (string)v.Value;
                    else if (v.TypeCode == (int)DxfCode.BinaryChunk)
                        m.Write((byte[])v.Value, 0, ((byte[])v.Value).Length);
                if (file == null)
                    return false;
                m.Position = 0;
                using (var z = new GZipStream(m, CompressionMode.Decompress))
                using (var o = new MemoryStream())
                {
                    z.CopyTo(o);
                    data = o.ToArray();
                }
                return true;
            }
        }
    }
}
