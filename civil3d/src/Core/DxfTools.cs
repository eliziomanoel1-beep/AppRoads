using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace InfoModel3D.Core
{
    /// <summary>Limpa o DXF gravado pelo Civil 3D: os objetos AECC_* só o Civil 3D entende (vão no LandXML).</summary>
    public static class DxfTools
    {
        /// <summary>Marca do InfoModel nas linhas que são desenho de um objeto de civil: XDATA "X;CV;arquivo|nome".</summary>
        public const string XDataApp = "APPROADS_DYN";
        const string Mark = "X;CV;";

        /// <summary>Começo do nome dos blocos que o plugin cria para os bueiros.</summary>
        public const string CulvertBlock = "InfoModel Culvert - ";

        public static string TagOf(string file, string name) { return Mark + file + "|" + name; }

        public static string FileOfTag(string xdata)
        {
            if (xdata == null || !xdata.StartsWith(Mark, StringComparison.Ordinal))
                return null;
            int bar = xdata.IndexOf('|', Mark.Length);
            return bar < 0 ? xdata.Substring(Mark.Length) : xdata.Substring(Mark.Length, bar - Mark.Length);
        }

        static bool IsCivil(string type)
        {
            return type.StartsWith("AECC_", StringComparison.Ordinal) || type.StartsWith("AEC_", StringComparison.Ordinal)
                || type == "ACAD_PROXY_ENTITY";
        }

        /// <summary>Copia o DXF sem os objetos do Civil 3D e sem os sólidos dos bueiros (o InfoModel refaz os dele); devolve quantos de cada tipo saíram.</summary>
        public static byte[] StripCivil(Stream dxf, IDictionary<string, int> removed)
        {
            // Latin-1 vai e volta byte a byte: os textos em UTF-8 passam intactos.
            var latin = Encoding.GetEncoding(28591);
            using (var r = new StreamReader(dxf, latin, false, 1 << 16))
            using (var m = new MemoryStream())
            {
                using (var w = new StreamWriter(m, latin, 1 << 16, true) { NewLine = "\r\n" })
                {
                    bool section = false, skip = false, inEntities = false, blockStart = false, inCulvert = false;
                    string code;
                    while ((code = r.ReadLine()) != null)
                    {
                        string value = r.ReadLine();
                        if (value == null)
                            throw new InvalidDataException("Incomplete DXF.");
                        string c = code.Trim();
                        if (section && c == "2")
                            inEntities = value.Trim() == "ENTITIES" || value.Trim() == "BLOCKS";
                        section = false;
                        if (blockStart && c == "2")
                            inCulvert = value.StartsWith(CulvertBlock, StringComparison.OrdinalIgnoreCase);
                        if (c == "0")
                        {
                            string type = value.Trim();
                            section = type == "SECTION";
                            if (type == "ENDSEC")
                                inEntities = false;
                            if (type == "BLOCK" || type == "ENDSEC")
                                inCulvert = false;
                            blockStart = type == "BLOCK";
                            bool civil = inEntities && IsCivil(type);
                            skip = civil || (inCulvert && type != "ENDBLK");
                            if (civil)
                            {
                                int n;
                                removed.TryGetValue(type, out n);
                                removed[type] = n + 1;
                            }
                        }
                        if (!skip)
                        {
                            w.WriteLine(code);
                            w.WriteLine(value);
                        }
                    }
                }
                return m.ToArray();
            }
        }
    }
}
