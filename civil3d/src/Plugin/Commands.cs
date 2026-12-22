using System;
using System.IO;
using System.Linq;
using Autodesk.AutoCAD.DatabaseServices;
using Autodesk.AutoCAD.EditorInput;
using Autodesk.AutoCAD.Runtime;
using InfoModel3D.Core;
using Acad = Autodesk.AutoCAD.ApplicationServices.Core.Application;
using Exception = System.Exception;

[assembly: ExtensionApplication(typeof(InfoModel3D.Civil3D.Plugin))]
[assembly: CommandClass(typeof(InfoModel3D.Civil3D.ScriptCommands))]
[assembly: CommandClass(typeof(InfoModel3D.Civil3D.WindowCommands))]

namespace InfoModel3D.Civil3D
{
    public sealed class Plugin : IExtensionApplication
    {
        public void Initialize()
        {
            // No accoreconsole não há janela nem faixa: só os comandos com hífen.
            try { RibbonTabs.Install(); }
            catch (Exception) { }
        }
        public void Terminate() { }
    }

    /// <summary>Sem janela, para scripts e testes: -IM3DIMPORT "arquivo" e -IM3DEXPORT "arquivo".</summary>
    public sealed class ScriptCommands
    {
        [CommandMethod("INFOMODEL3D", "-IM3DIMPORT", CommandFlags.Modal)]
        public void Import()
        {
            var doc = Acad.DocumentManager.MdiActiveDocument;
            string path = Ask(doc.Editor);
            if (path == null)
                return;
            try { new Importer(doc.Database, doc.Editor).Run(path, new ImportOptions()).Print(doc.Editor, "IM3DIMPORT OK"); }
            catch (Exception e) { doc.Editor.WriteMessage("\nIM3DIMPORT ERROR: " + e.Message + "\n"); }
        }

        [CommandMethod("INFOMODEL3D", "-IM3DEXPORT", CommandFlags.Modal)]
        public void Export()
        {
            var doc = Acad.DocumentManager.MdiActiveDocument;
            string path = Ask(doc.Editor);
            if (path == null)
                return;
            try { new Exporter(doc.Database, doc.Editor).Run(path).Print(doc.Editor, "IM3DEXPORT OK"); }
            catch (Exception e) { doc.Editor.WriteMessage("\nIM3DEXPORT ERROR: " + e.Message + "\n"); }
        }

        static string Ask(Editor ed)
        {
            var r = ed.GetString(new PromptStringOptions("\n" + L.T(".im3d file: ", "Arquivo .im3d: ")) { AllowSpaces = true });
            return r.Status == PromptStatus.OK && r.StringResult.Trim('"', ' ').Length > 0 ? r.StringResult.Trim('"', ' ') : null;
        }
    }

    public sealed class WindowCommands
    {
        const string Filter = "InfoModel 3D (*.im3d)|*.im3d";

        [CommandMethod("INFOMODEL3D", "IM3DIMPORT", CommandFlags.Modal)]
        public void Import()
        {
            var doc = Acad.DocumentManager.MdiActiveDocument;
            string title = L.T("Import InfoModel 3D", "Importar do InfoModel 3D");
            try
            {
                string path;
                using (var f = new System.Windows.Forms.OpenFileDialog { Filter = Filter, Title = title })
                {
                    if (f.ShowDialog() != System.Windows.Forms.DialogResult.OK)
                        return;
                    path = f.FileName;
                }
                var items = Importer.Items(Im3dPackage.Read(path), new Report());
                ImportOptions opt;
                using (var d = new ImportDialog(path, items))
                {
                    if (Autodesk.AutoCAD.ApplicationServices.Application.ShowModalDialog(d) != System.Windows.Forms.DialogResult.OK)
                        return;
                    opt = d.Options(items);
                }
                var r = Busy(() => new Importer(doc.Database, doc.Editor).Run(path, opt));
                Show(doc.Editor, title, r);
                doc.SendStringToExecute("_.ZOOM _E ", true, false, false);
            }
            catch (Exception e) { Error(title, e); }
        }

        [CommandMethod("INFOMODEL3D", "IM3DEXPORT", CommandFlags.Modal)]
        public void Export()
        {
            var doc = Acad.DocumentManager.MdiActiveDocument;
            string title = L.T("Export to InfoModel 3D", "Exportar para o InfoModel 3D");
            try
            {
                string path;
                using (var f = new System.Windows.Forms.SaveFileDialog { Filter = Filter, Title = title, DefaultExt = "im3d", FileName = Path.GetFileNameWithoutExtension(doc.Name) + ".im3d" })
                {
                    if (f.ShowDialog() != System.Windows.Forms.DialogResult.OK)
                        return;
                    path = f.FileName;
                }
                Show(doc.Editor, title, Busy(() => new Exporter(doc.Database, doc.Editor).Run(path)));
            }
            catch (Exception e) { Error(title, e); }
        }

        static Report Busy(Func<Report> work)
        {
            var before = System.Windows.Forms.Cursor.Current;
            System.Windows.Forms.Cursor.Current = System.Windows.Forms.Cursors.WaitCursor;
            try { return work(); }
            finally { System.Windows.Forms.Cursor.Current = before; }
        }

        static void Show(Editor ed, string title, Report r)
        {
            r.Print(ed, title);
            using (var d = new ReportDialog(title, r))
                Autodesk.AutoCAD.ApplicationServices.Application.ShowModalDialog(d);
        }

        static void Error(string title, Exception e)
        {
            System.Windows.Forms.MessageBox.Show(e.Message, title, System.Windows.Forms.MessageBoxButtons.OK, System.Windows.Forms.MessageBoxIcon.Warning);
        }
    }
}
