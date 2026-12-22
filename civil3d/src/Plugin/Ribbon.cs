using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using Autodesk.Windows;
using Acad = Autodesk.AutoCAD.ApplicationServices.Application;

namespace InfoModel3D.Civil3D
{
    /// <summary>Aba "InfoModel 3D" na faixa, com Importar e Exportar.</summary>
    static class RibbonTabs
    {
        const string Id = "INFOMODEL3D_TAB";

        public static void Install()
        {
            Acad.Idle += OnIdle;
            // Trocar de workspace refaz a faixa: a aba volta.
            Acad.SystemVariableChanged += (s, e) =>
            {
                if (string.Equals(e.Name, "WSCURRENT", StringComparison.OrdinalIgnoreCase))
                    Acad.Idle += OnIdle;
            };
        }

        static void OnIdle(object sender, EventArgs e)
        {
            var ribbon = ComponentManager.Ribbon;
            if (ribbon == null)
                return; // ainda abrindo: tenta de novo no próximo
            Acad.Idle -= OnIdle;
            if (ribbon.Tabs.Any(t => t.Id == Id))
                return;
            var source = new RibbonPanelSource { Title = "InfoModel 3D" };
            source.Items.Add(Button(L.T("Import\n.im3d", "Importar\n.im3d"), "IM3DIMPORT",
                L.T("Bring an InfoModel 3D file into this drawing as Civil 3D objects.", "Traz um arquivo do InfoModel 3D para este desenho, como objetos do Civil 3D.")));
            source.Items.Add(Button(L.T("Export\n.im3d", "Exportar\n.im3d"), "IM3DEXPORT",
                L.T("Save this drawing as an InfoModel 3D file.", "Salva este desenho como arquivo do InfoModel 3D.")));
            var tab = new RibbonTab { Title = "InfoModel 3D", Id = Id };
            tab.Panels.Add(new RibbonPanel { Source = source });
            ribbon.Tabs.Add(tab);
        }

        static RibbonButton Button(string text, string command, string tip)
        {
            return new RibbonButton
            {
                Text = text, ShowText = true, ShowImage = true, Size = RibbonItemSize.Large, Orientation = Orientation.Vertical,
                LargeImage = Icon(32), Image = Icon(16), CommandParameter = command, CommandHandler = new Run(),
                ToolTip = new RibbonToolTip { Title = command, Content = tip, Command = command }
            };
        }

        static BitmapImage Icon(int size)
        {
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("icone.png"))
            {
                var b = new BitmapImage();
                b.BeginInit();
                b.CacheOption = BitmapCacheOption.OnLoad;
                b.DecodePixelWidth = size;
                b.StreamSource = s;
                b.EndInit();
                b.Freeze();
                return b;
            }
        }

        sealed class Run : ICommand
        {
            public event EventHandler CanExecuteChanged { add { } remove { } }
            public bool CanExecute(object p) { return true; }
            public void Execute(object p)
            {
                var item = p as RibbonCommandItem;
                var doc = Acad.DocumentManager.MdiActiveDocument;
                if (item != null && doc != null)
                    doc.SendStringToExecute("\x1b\x1b_." + item.CommandParameter + " ", true, false, true);
            }
        }
    }
}
