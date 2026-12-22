using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;
using InfoModel3D.Core;

namespace InfoModel3D.Civil3D
{
    /// <summary>Escolher o que entra do .im3d.</summary>
    sealed class ImportDialog : Form
    {
        readonly ListView m_list = new ListView();
        readonly CheckBox m_drawing = new CheckBox();
        readonly RadioButton m_rename = new RadioButton(), m_skip = new RadioButton();

        public ImportDialog(string file, IEnumerable<CivilItem> items)
        {
            Text = L.T("Import InfoModel 3D", "Importar do InfoModel 3D");
            Font = SystemFonts.MessageBoxFont;
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(640, 460);
            MinimumSize = new Size(480, 360);
            StartPosition = FormStartPosition.CenterParent;
            ShowInTaskbar = false;
            MinimizeBox = MaximizeBox = false;

            var grid = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(12), ColumnCount = 1, RowCount = 5 };
            grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            for (int i = 0; i < 3; ++i)
                grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            grid.Controls.Add(new Label { Text = file, AutoSize = true, Margin = new Padding(3, 0, 3, 8) });

            m_list.Dock = DockStyle.Fill;
            m_list.View = View.Details;
            m_list.CheckBoxes = true;
            m_list.FullRowSelect = true;
            m_list.HeaderStyle = ColumnHeaderStyle.Nonclickable;
            m_list.Columns.Add(L.T("Item", "Item"), 270);
            m_list.Columns.Add(L.T("Type", "Tipo"), 130);
            m_list.Columns.Add(L.T("In Civil 3D", "No Civil 3D"), 190);
            foreach (var i in items.Where(i => i.Kind != CivilKind.Styles).OrderBy(i => i.Kind).ThenBy(i => i.Name))
                m_list.Items.Add(new ListViewItem(new[] { i.Name, KindName(i.Kind), Fate(i.Kind) }) { Checked = true, Tag = i.File });
            grid.Controls.Add(m_list);

            m_drawing.Text = L.T("2D drawing (lines, texts, blocks, layers)", "Desenho 2D (linhas, textos, blocos, layers)");
            m_drawing.Checked = true;
            m_drawing.AutoSize = true;
            m_drawing.Margin = new Padding(3, 10, 3, 3);
            grid.Controls.Add(m_drawing);

            m_rename.Text = L.T("import with another name", "importar com outro nome");
            m_skip.Text = L.T("skip", "pular");
            m_rename.AutoSize = m_skip.AutoSize = true;
            m_rename.Checked = true;
            var same = new FlowLayoutPanel { AutoSize = true };
            same.Controls.Add(new Label { Text = L.T("If the name is already in the drawing:", "Se o nome já existe no desenho:"), AutoSize = true, Margin = new Padding(3, 5, 8, 0) });
            same.Controls.Add(m_rename);
            same.Controls.Add(m_skip);
            grid.Controls.Add(same);

            var buttons = new FlowLayoutPanel { AutoSize = true, FlowDirection = FlowDirection.RightToLeft, Dock = DockStyle.Fill };
            var cancel = new Button { Text = L.T("Cancel", "Cancelar"), DialogResult = DialogResult.Cancel, AutoSize = true };
            var ok = new Button { Text = L.T("Import", "Importar"), DialogResult = DialogResult.OK, AutoSize = true };
            buttons.Controls.Add(cancel);
            buttons.Controls.Add(ok);
            grid.Controls.Add(buttons);
            Controls.Add(grid);
            AcceptButton = ok;
            CancelButton = cancel;
        }

        public ImportOptions Options(IEnumerable<CivilItem> items)
        {
            var files = new HashSet<string>(m_list.CheckedItems.Cast<ListViewItem>().Select(i => (string)i.Tag));
            foreach (var i in items.Where(i => i.Kind == CivilKind.Styles))
                files.Add(i.File); // os estilos do InfoModel vão sempre junto, guardados
            return new ImportOptions { Drawing = m_drawing.Checked, SkipExisting = m_skip.Checked, Files = files };
        }

        static string KindName(CivilKind k)
        {
            switch (k)
            {
                case CivilKind.Alignment: return L.T("Alignment", "Alinhamento");
                case CivilKind.Surface: return L.T("Surface", "Superfície");
                case CivilKind.Points: return L.T("Point group", "Grupo de pontos");
                case CivilKind.FeatureLines: return "Feature lines";
                case CivilKind.ProfileView: return L.T("Profile view", "Vista de perfil");
                case CivilKind.PipeNetwork: return L.T("Pipe network", "Rede de tubulação");
                case CivilKind.Parcels: return L.T("Parcels", "Lotes");
                case CivilKind.Culvert: return L.T("Culvert", "Bueiro");
                default: return L.T("Other", "Outro");
            }
        }

        static string Fate(CivilKind k)
        {
            switch (k)
            {
                case CivilKind.Culvert: return L.T("3D object with data", "objeto 3D com dados");
                case CivilKind.Parcels: case CivilKind.PipeNetwork: return L.T("plain drawing", "só desenho");
                case CivilKind.Other: return L.T("kept, not shown", "guardado, não aparece");
                default: return L.T("Civil 3D object", "objeto do Civil 3D");
            }
        }
    }

    /// <summary>O resultado, com o que não entrou bem à vista.</summary>
    sealed class ReportDialog : Form
    {
        public ReportDialog(string title, Report r)
        {
            Text = title;
            Font = SystemFonts.MessageBoxFont;
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(640, 420);
            StartPosition = FormStartPosition.CenterParent;
            ShowInTaskbar = false;
            MinimizeBox = MaximizeBox = false;
            var close = new Button { Text = L.T("Close", "Fechar"), DialogResult = DialogResult.OK, AutoSize = true, Dock = DockStyle.Right };
            var bottom = new Panel { Dock = DockStyle.Bottom, Height = 46, Padding = new Padding(8) };
            bottom.Controls.Add(close);
            Controls.Add(new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Dock = DockStyle.Fill, Text = r.ToString(), TabStop = false });
            Controls.Add(bottom);
            AcceptButton = CancelButton = close;
        }
    }
}
