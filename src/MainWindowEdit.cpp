// Área de transferência (Ctrl+C, Ctrl+X, Ctrl+Shift+C, Ctrl+V, colar nas
// coordenadas originais, colar como bloco), seleção (similar, rápida, contar),
// isolar/esconder objetos, ordem de desenho e o menu do botão direito.
#include "MainWindow.h"
#include "CivilStyles.h"
#include "XrefDialogs.h"

#include "ClipboardData.h"
#include "CommandLine.h"
#include "Document.h"
#include "BlockDialogs.h"
#include "ColorDialog.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "Icons.h"
#include "ToolManager.h"
#include "Modeler.h"

#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QSpinBox>
#include <QSlider>
#include <QLabel>
#include <QListWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QCoreApplication>
#include <QDateTime>
#include <QGroupBox>
#include <QRadioButton>
#include <QUrl>
#include <QFileDialog>
#include <QSettings>
#include <QImage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <functional>
#include <map>
#include <set>

namespace {

bool isAny(const QString& name, std::initializer_list<const char*> names)
{
    for (const char* n : names)
        if (name == QLatin1String(n))
            return true;
    return false;
}

// ---- Colar o que foi copiado no AutoCAD / Civil 3D ----
// O AutoCAD guarda os objetos copiados num DWG temporário (A$C....DWG) e põe o
// caminho dele na área de transferência, num formato próprio ("AutoCAD.r24"...).
// O AppRoads lê esse caminho, converte o DWG em DXF com o conversor que vem com
// o próprio AutoCAD (accoreconsole.exe, sem abrir janela) e cola como DXF.

QString autoCadClipboardFormat(const QMimeData* mime)
{
    if (!mime)
        return {};
    for (const QString& f : mime->formats())
        if (f.contains(QLatin1String("AutoCAD.r"), Qt::CaseInsensitive))
            return f;
    return {};
}

QString dwgPathIn(const QByteArray& raw)
{
    static const QRegularExpression re(QStringLiteral("[A-Za-z]:\\\\[^\\x00-\\x1f<>\"|?*]*?\\.dwg"),
                                       QRegularExpression::CaseInsensitiveOption);
    // O caminho pode estar em UTF-16 ou em ANSI.
    const QString wide = QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.constData()), raw.size() / 2);
    for (const QString& text : {wide, QString::fromLocal8Bit(raw)}) {
        const QRegularExpressionMatch m = re.match(text);
        if (m.hasMatch() && QFileInfo::exists(m.captured(0)))
            return m.captured(0);
    }
    return {};
}

QString findDwgConverter()
{
    // accoreconsole.exe vem com o AutoCAD (e o Civil 3D): usa a versão mais nova instalada.
    QStringList found;
    const QDir root(QStringLiteral("C:/Program Files/Autodesk"));
    for (const QString& d : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString exe = root.filePath(d + QStringLiteral("/accoreconsole.exe"));
        if (QFileInfo::exists(exe))
            found << exe;
    }
    return found.isEmpty() ? QString() : found.last();
}

std::optional<clipboard::Data> dwgClipboardData(const QString& dwg, QString* error);

// Roda um script no conversor do AutoCAD (accoreconsole, sem janela) sobre o arquivo e espera
// ele terminar sem travar a tela. outputs: arquivos que ele grava (para saber quando acabou).
void runAcadScript(const QString& converter, const QString& input, const QString& commands, const QStringList& outputs)
{
    static QTemporaryDir scripts;
    QFile scr(scripts.filePath(QStringLiteral("approads.scr")));
    if (scr.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream t(&scr);
        t << "FILEDIA 0\nCMDECHO 0\n" << commands << "_.QUIT\n_Y\n";
    }
    scr.close();
    QProcess p;
#ifdef Q_OS_WIN
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW; });
#endif
    p.start(converter, {QStringLiteral("/i"), QDir::toNativeSeparators(input), QStringLiteral("/s"),
                        QDir::toNativeSeparators(scr.fileName()), QStringLiteral("/l"), QStringLiteral("en-US")});
    p.closeWriteChannel(); // sem isso o conversor fica esperando comandos no fim
    // Espera sem travar a tela. Se os arquivos já saíram e pararam de crescer e o conversor
    // não fecha sozinho, fecha ele depois de um tempo.
    QElapsedTimer timer, since;
    timer.start();
    since.start();
    qint64 lastSize = -1;
    while (!p.waitForFinished(100)) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (p.state() == QProcess::NotRunning || timer.elapsed() > 180000)
            break;
        qint64 size = 0;
        bool any = false;
        for (const QString& o : outputs) {
            const QFileInfo fi(o);
            if (fi.exists()) {
                any = true;
                size += fi.size();
            }
        }
        if (!any)
            continue;
        if (size != lastSize) {
            lastSize = size;
            since.start();
        } else if (since.elapsed() > 8000) {
            break;
        }
    }
    if (p.state() != QProcess::NotRunning)
        p.kill();
}

// Sólidos 3D sem malha (ou sem o SAT, em DXF 2013 ou mais novo): o conversor do AutoCAD faz a malha
// e grava o SAT. Sem AutoCAD instalado, os sólidos ficam guardados mas não aparecem.
} // namespace

int fillModelerFromAcad(const QString& file, DxfDrawing& drawing)
{
    std::vector<EntityPtr> all = drawing.entities;
    for (const auto& [name, def] : drawing.tables.blocks)
        if (def)
            all.insert(all.end(), def->entities.begin(), def->entities.end());
    int missing = 0;
    for (const EntityPtr& e : all)
        if (e->type() == EntityType::Modeler) {
            const auto* m = static_cast<const ModelerEntity*>(e.get());
            missing += (!m->hasMesh() || m->sat.empty()) ? 1 : 0;
        }
    if (missing == 0)
        return 0;
    const QString converter = findDwgConverter();
    if (converter.isEmpty())
        return -1;
    static QTemporaryDir work;
    const QString satOut = work.filePath(QStringLiteral("open_sat.dxf"));
    const QString meshOut = work.filePath(QStringLiteral("open_mesh.dxf"));
    QFile::remove(satOut);
    QFile::remove(meshOut);
    runAcadScript(converter, file, modeler::converterScript(satOut, meshOut), {satOut, meshOut});
    QFile s(satOut), m(meshOut);
    const QByteArray satData = s.open(QIODevice::ReadOnly) ? s.readAll() : QByteArray();
    const QByteArray meshData = m.open(QIODevice::ReadOnly) ? m.readAll() : QByteArray();
    modeler::attach(all, modeler::readSat(satData), modeler::readMeshes(meshData));
    return missing;
}

namespace {

std::optional<clipboard::Data> autoCadClipboard(QString* error)
{
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    const QString format = autoCadClipboardFormat(mime);
    if (format.isEmpty())
        return std::nullopt;
    const QString dwg = dwgPathIn(mime->data(format));
    if (dwg.isEmpty()) {
        *error = QCoreApplication::translate("MainWindow", "Could not read the objects copied in AutoCAD (temporary file not found).");
        return std::nullopt;
    }
    return dwgClipboardData(dwg, error);
}

std::optional<clipboard::Data> dwgClipboardData(const QString& dwg, QString* error)
{
    const QString converter = findDwgConverter();
    if (converter.isEmpty()) {
        *error = QCoreApplication::translate("MainWindow", "To paste from AutoCAD, AutoCAD must be installed on this computer (its DWG converter is used).");
        return std::nullopt;
    }
    static QTemporaryDir work;
    const QString in = work.filePath(QStringLiteral("acadclip.dwg"));
    const QString out = work.filePath(QStringLiteral("acadclip.dxf"));
    QFile::remove(in);
    QFile::remove(out);
    if (!QFile::copy(dwg, in)) {
        *error = QCoreApplication::translate("MainWindow", "Could not read the objects copied in AutoCAD.");
        return std::nullopt;
    }
    const QString satOut = work.filePath(QStringLiteral("acadclip_sat.dxf"));
    const QString meshOut = work.filePath(QStringLiteral("acadclip_mesh.dxf"));
    QFile::remove(satOut);
    QFile::remove(meshOut);
    runAcadScript(converter, in, QStringLiteral("_.DXFOUT\n\"") + QDir::toNativeSeparators(out) + QStringLiteral("\"\n16\n")
                                    + modeler::converterScript(satOut, meshOut), {out, satOut, meshOut});
    QFile f(out);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QCoreApplication::translate("MainWindow", "The AutoCAD DWG converter did not produce the DXF.");
        return std::nullopt;
    }
    clipboard::Data d;
    d.dxf = f.readAll();
    {
        QFile s(satOut), m(meshOut);
        if (s.open(QIODevice::ReadOnly))
            d.satDxf = s.readAll();
        if (m.open(QIODevice::ReadOnly))
            d.meshDxf = m.readAll();
    }
    // Ponto base: $INSBASE do arquivo (o AutoCAD grava ali o ponto base da cópia).
    const QList<QByteArray> lines = d.dxf.split('\n');
    for (int i = 0; i + 4 < lines.size(); ++i) {
        if (lines[i].trimmed() == "$INSBASE") {
            d.base = {lines[i + 2].trimmed().toDouble(), lines[i + 4].trimmed().toDouble()};
            break;
        }
    }
    return d;
}

std::optional<clipboard::Data> clipboardData()
{
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(QString::fromLatin1(clipboard::kMime)))
        return std::nullopt;
    clipboard::Data d;
    d.dxf = mime->data(QString::fromLatin1(clipboard::kMime));
    const QList<QByteArray> base = mime->data(QString::fromLatin1(clipboard::kBaseMime)).split(',');
    if (base.size() == 2)
        d.base = {base[0].toDouble(), base[1].toDouble()};
    return d;
}

// Nome da camada para comparar (Selecionar semelhantes / Seleção rápida).
QString typeKey(const Entity& e)
{
    if (e.type() == EntityType::BlockReference) {
        const auto& r = static_cast<const BlockReference&>(e);
        return QStringLiteral("INSERT:") + (r.block ? r.block->name.toUpper() : QString());
    }
    return QString::number(int(e.type()));
}

} // namespace

bool MainWindow::runEditCommand(const QString& name, const QString& args)
{
    if (isAny(name, {"LAYISO", "LAYUNISO", "LAYOFF", "LAYFRZ", "LAYLCK", "LAYULK", "LAYON", "LAYTHW"})) {
        layerTool(name);
        return true;
    }
    if (isAny(name, {"REFEDIT", "EDITARREF"})) {
        refEdit();
        return true;
    }
    if (isAny(name, {"REFCLOSE"})) {
        const QString a = args.trimmed().toUpper();
        if (a.startsWith(QLatin1Char('S')))
            refClose(true);
        else if (a.startsWith(QLatin1Char('D')))
            refClose(false);
        else
            refClose(true);
        return true;
    }
    if (isAny(name, {"REFSET"})) {
        const QString a = args.trimmed().toUpper();
        if (a.startsWith(QLatin1Char('R')))
            refSet(false);
        else if (a.startsWith(QLatin1Char('A')))
            refSet(true);
        else
            refSet(true);
        return true;
    }
    if (isAny(name, {"XCLIPFRAME"})) {
        bool ok = false;
        const int v = args.trimmed().toInt(&ok);
        if (!ok || v < 0 || v > 2) {
            m_commandLine->print(tr("Requires an integer between 0 and 2."));
            return true;
        }
        m_doc->setXclipFrame(v);
        m_commandLine->print(v == 0 ? tr("Clipping boundaries hidden.") : v == 1 ? tr("Clipping boundaries shown and plotted.")
                                                                      : tr("Clipping boundaries shown, not plotted."));
        return true;
    }
    if (isAny(name, {"FRAME", "IMAGEFRAME", "MOLDURA"})) {
        // Moldura das imagens: 0 = escondida, 1 = mostra e imprime, 2 = mostra e não imprime.
        int& frame = BlockDefinition::imageFrame();
        bool ok = false;
        const int v = args.trimmed().toInt(&ok);
        if (args.trimmed().isEmpty()) {
            m_commandLine->print(tr("Enter new value for FRAME <%1>: (0 = hidden, 1 = shown and plotted, 2 = shown, not plotted)").arg(frame));
            return true;
        }
        if (!ok || v < 0 || v > 2) {
            m_commandLine->print(tr("Requires an integer between 0 and 2."));
            return true;
        }
        frame = v;
        QSettings().setValue(QStringLiteral("imageFrame"), v);
        m_doc->setXclipFrame(v); // FRAME vale também para o contorno do XCLIP (como no AutoCAD)
        m_doc->regen();
        m_commandLine->print(v == 0 ? tr("Image frames hidden.") : v == 1 ? tr("Image frames shown and plotted.") : tr("Image frames shown, not plotted."));
        return true;
    }
    if (isAny(name, {"ADJUST", "IMAGEADJUST", "IAD", "AJUSTAR"})) {
        if (askSelection([this, name] { runEditCommand(name, QString()); }))
            return true;
        std::vector<std::shared_ptr<const ImageEntity>> images;
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Image)
                images.push_back(std::static_pointer_cast<const ImageEntity>(e));
        if (images.empty()) {
            m_commandLine->print(tr("Select an image to adjust."));
            return true;
        }
        adjustImages();
        return true;
    }
    if (isAny(name, {"LAYMCH", "LAYCUR", "COPYTOLAYER", "LAYDEL", "LAYWALK", "LAYERP"})) {
        layerCommand(name);
        return true;
    }
    auto unquote = [](QString s) {
        s = s.trimmed();
        if (s.startsWith(QLatin1Char('"')))
            s = s.mid(1).chopped(s.endsWith(QLatin1Char('"')) ? 1 : 0);
        return s;
    };
    if (isAny(name, {"IMAGEATTACH", "IAT", "INSERIRIMAGEM", "ATTACH"})) {
        const QString path = unquote(args);
        if (path.isEmpty())
            attachImageDialog();
        else
            m_tools->startImageAttach(path);
        return true;
    }
    if (isAny(name, {"XATTACH", "XA", "ANEXARXREF"})) {
        QString a = args.trimmed();
        const bool dialog = a.startsWith(QLatin1String("/D "), Qt::CaseInsensitive);
        if (dialog)
            a = a.mid(3).trimmed();
        attachXref(unquote(a), dialog);
        return true;
    }
    if (isAny(name, {"XREF", "XR", "ER", "EXTERNALREFERENCES", "IMAGE", "IM", "REFEXTERNA"})) {
        xrefManager();
        return true;
    }
    if (isAny(name, {"-XREF", "-XR"})) {
        const QString a = args.trimmed();
        const QString option = a.section(QLatin1Char(' '), 0, 0).toUpper();
        const QString target = unquote(a.section(QLatin1Char(' '), 1));
        auto names = [this] {
            QStringList list;
            for (const auto& [key, def] : m_doc->blocks())
                if (def->isXref())
                    list << def->name;
            return list;
        };
        if (option.isEmpty()) {
            m_commandLine->print(tr("Enter an option [?/Bind/Detach/Reload/Attach]: type -XREF followed by the option and the name, e.g. -XREF R BASE"));
        } else if (option == QLatin1String("?")) {
            const QStringList list = names();
            if (list.isEmpty())
                m_commandLine->print(tr("No external references found."));
            for (const QString& n : list) {
                const BlockDefPtr def = m_doc->block(n);
                m_commandLine->print(QStringLiteral("%1   %2   %3").arg(n, def->xrefOverlay ? tr("Overlay") : tr("Attach"), def->xrefPath));
            }
        } else if (option.startsWith(QLatin1Char('A'))) {
            attachXref(target);
        } else {
            QStringList targets = target == QLatin1String("*") ? names() : QStringList{target};
            for (const QString& n : targets) {
                const BlockDefPtr def = m_doc->block(n);
                if (!def || !def->isXref()) {
                    m_commandLine->print(tr("No matching external reference found: %1").arg(n));
                    continue;
                }
                if (option.startsWith(QLatin1Char('R')))
                    reloadXref(def->name);
                else if (option.startsWith(QLatin1Char('D')))
                    m_doc->detachXref(def->name, tr("Detach Reference"));
                else if (option.startsWith(QLatin1Char('B')))
                    m_doc->bindXref(def->name, false, tr("Bind Reference"));
                else if (option.startsWith(QLatin1Char('I')))
                    m_doc->bindXref(def->name, true, tr("Bind Reference"));
            }
        }
        return true;
    }
    if (isAny(name, {"TABLE", "TB", "TABELA"})) {
        insertTable();
        return true;
    }
    if (isAny(name, {"TABLESTYLE", "TS", "ESTILOTABELA"})) {
        openTableStyles();
        return true;
    }
    if (isAny(name, {"TABLEEXPORT"})) {
        exportTable();
        return true;
    }
    if (isAny(name, {"MLEADERSTYLE", "MLS", "ESTILOCHAMADA"})) {
        openMLeaderStyles();
        return true;
    }
    if (isAny(name, {"DIMSTYLE", "D", "DDIM", "DST", "ESTILOCOTA"})) {
        openDimStyles();
        return true;
    }
    if (isAny(name, {"STYLE", "ST", "ESTILOTEXTO"})) {
        openTextStyles();
        return true;
    }
    if (isAny(name, {"BATTMAN", "GERATRIB"})) {
        QString block;
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::BlockReference)
                if (const auto& r = static_cast<const BlockReference&>(*e); r.block)
                    block = r.block->name;
        bool any = false;
        for (const auto& [key, def] : m_doc->blocks())
            any |= !def->attributeDefinitions().empty();
        if (!any) {
            m_commandLine->print(tr("This drawing has no blocks with attributes."));
            return true;
        }
        BlockAttributeManager(m_doc, block, this).exec();
        return true;
    }
    if (isAny(name, {"WBLOCK", "W", "GRAVARBLOCO"})) {
        writeBlock();
        return true;
    }
    if (isAny(name, {"LAYERSTATE", "LAS", "ESTADOLAYER"})) {
        openLayerStates();
        return true;
    }
    if (isAny(name, {"CETRANSPARENCY"})) {
        int t = 0;
        if (!parseTransparency(args, t)) {
            m_commandLine->print(tr("Requires ByLayer, ByBlock or an integer between 0 and 90."));
            return true;
        }
        EntityProps p = m_doc->currentProps();
        p.transparency = t;
        m_doc->setCurrentProps(p);
        m_commandLine->print(tr("Transparency of new objects: %1").arg(transparencyName(t)));
        return true;
    }
    if (isAny(name, {"XDWGFADECTL"})) {
        bool ok = false;
        const int v = args.trimmed().toInt(&ok);
        if (!ok || v < -90 || v > 90) {
            m_commandLine->print(tr("Requires an integer between -90 and 90."));
            return true;
        }
        setXrefFade(v);
        m_commandLine->print(tr("Xref fading: %1").arg(v > 0 ? QStringLiteral("%1%").arg(v) : tr("off")));
        return true;
    }
    if (isAny(name, {"LAYLOCKFADECTL"})) {
        // Variável: 0 a 90 (negativo = desligado), como no CAD.
        const QString value = args.trimmed();
        bool ok = false;
        const int v = value.trimmed().toInt(&ok);
        if (!ok || v < -90 || v > 90) {
            m_commandLine->print(tr("Requires an integer between -90 and 90."));
            return true;
        }
        setLockFade(v);
        m_commandLine->print(tr("Locked layer fading: %1").arg(v > 0 ? QStringLiteral("%1%").arg(v) : tr("off")));
        return true;
    }
    if (isAny(name, {"PARAMETERS", "PAR", "PARAMETROS"})) {
        openParameters();
        return true;
    }
    if (isAny(name, {"DCDISPLAY"})) {
        const bool on = !m_view->dynamicConstraintsShown();
        for (DrawingView* v : m_views)
            v->setDynamicConstraintsShown(on);
        m_commandLine->print(on ? tr("Dimensional constraints shown.") : tr("Dimensional constraints hidden."));
        return true;
    }
    if (isAny(name, {"HATCHEDIT", "EDITARHACHURA"})) {
        // Seleciona a hachura (antes ou depois) e abre a aba de edição dela.
        if (askSelection([this, name] { runEditCommand(name, QString()); }))
            return true;
        if (selectedHatches().empty())
            m_commandLine->print(tr("Select a hatch first."));
        else
            refreshHatchUi();
        return true;
    }
    if (isAny(name, {"COPYCLIP", "CTRL+C"})) {
        copyToClipboard(false, false);
    } else if (isAny(name, {"CUTCLIP", "RECORTAR"})) {
        copyToClipboard(true, false);
    } else if (isAny(name, {"COPYBASE"})) {
        copyToClipboard(false, true);
    } else if (isAny(name, {"PASTECLIP", "COLAR"})) {
        pasteFromClipboard(0);
    } else if (isAny(name, {"PASTEORIG"})) {
        pasteFromClipboard(1);
    } else if (isAny(name, {"PASTEBLOCK"})) {
        pasteFromClipboard(2);
    } else if (isAny(name, {"PASTESPEC", "PA", "COLARESPECIAL"})) {
        pasteSpecial();
    } else if (isAny(name, {"COLOR", "COL", "COLOUR", "COR"})) {
        // Cor atual dos objetos novos (CECOLOR), pela janela Select Color.
        EntityProps props = m_doc->currentProps();
        if (ColorDialog::choose(props.color, true, this)) {
            m_doc->setCurrentProps(props);
            m_commandLine->print(tr("Current color: %1").arg(props.color.displayName()));
            refreshPropertyCombos();
        }
    } else if (isAny(name, {"-COLOR"})) {
        Color c;
        const QString opt = args.trimmed().toUpper();
        if (opt == QLatin1String("T") || opt == QLatin1String("TRUECOLOR")) {
            m_pendingCommand = QStringLiteral("-COLOR");
            m_commandLine->print(tr("Red, Green, Blue:"));
        } else if (opt == QLatin1String("CO") || opt == QLatin1String("COLORBOOK")) {
            runCommand(QStringLiteral("COLOR"));
        } else if (!Color::parse(args, c)) {
            m_commandLine->print(tr("Invalid color. Type a number from 1 to 255, a name, ByLayer, ByBlock or R,G,B."));
        } else {
            EntityProps props = m_doc->currentProps();
            props.color = c;
            m_doc->setCurrentProps(props);
            m_commandLine->print(tr("Current color: %1").arg(c.displayName()));
            refreshPropertyCombos();
        }
    } else if (isAny(name, {"SELECTSIMILAR", "SELECIONARSIMILAR"})) {
        selectSimilar();
    } else if (isAny(name, {"QSELECT", "SELECAORAPIDA"})) {
        quickSelect();
    } else if (isAny(name, {"COUNT", "CONTAR"})) {
        countSelection();
    } else if (isAny(name, {"ISOLATEOBJECTS", "ISOLAR"})) {
        isolateObjects(0);
    } else if (isAny(name, {"HIDEOBJECTS", "ESCONDER"})) {
        isolateObjects(1);
    } else if (isAny(name, {"UNISOLATEOBJECTS", "UNHIDEOBJECTS", "MOSTRARTUDO"})) {
        isolateObjects(2);
    } else if (isAny(name, {"DRAWORDER", "DR", "ORDEM"}) && !args.trimmed().isEmpty()) {
        // Atalho "DRAWORDER F/B"; sem opção, o comando completo (Above/Under/Front/Back) segue.
        const QString a = args.trimmed().toUpper();
        if (a.startsWith(QLatin1Char('F')))
            drawOrder(true);
        else if (a.startsWith(QLatin1Char('B')) || a.startsWith(QLatin1Char('T')))
            drawOrder(false);
        else if (a.startsWith(QLatin1Char('A')) || a.startsWith(QLatin1Char('U'))) {
            runCommand(QStringLiteral("DRAWORDER"));
            m_tools->input(a.left(1));
        } else
            return false;
    } else if (isAny(name, {"HATCHTOBACK", "HACHURASTRAS"})) {
        // Todas as hachuras do espaço atual vão para trás.
        std::vector<quint64> hatches;
        for (const auto& [id, e] : m_doc->entities())
            if (e->space == m_doc->editSpace() && e->type() == EntityType::Hatch)
                hatches.push_back(id);
        m_doc->setDrawOrder(3, hatches, 0, tr("Send Hatches to Back"));
        m_commandLine->print(tr("%n hatch object(s) sent to back.", nullptr, int(hatches.size())));    } else {
        return false;
    }
    return true;
}

bool MainWindow::askSelection(std::function<void()> again)
{
    if (!m_doc->selection().empty())
        return false;
    if (m_tools->isActive())
        m_tools->cancel();
    m_tools->startSelectObjects([this, again] {
        if (!m_doc->selection().empty())
            again();
    });
    return true;
}

void MainWindow::copyToClipboard(bool cut, bool askBase)
{
    if (m_tools->isActive())
        m_tools->cancel();
    if (askSelection([this, cut, askBase] { copyToClipboard(cut, askBase); }))
        return;
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    if (ids.empty()) {
        m_commandLine->print(tr("Select the objects first, then copy."));
        return;
    }
    auto put = [this, ids, cut](std::optional<WorldPoint> base) {
        const clipboard::Data d = clipboard::copy(*m_doc, ids, base);
        auto* mime = new QMimeData;
        mime->setData(QString::fromLatin1(clipboard::kMime), d.dxf);
        mime->setData(QString::fromLatin1(clipboard::kBaseMime),
                      QByteArray::number(d.base.x, 'g', 17) + ',' + QByteArray::number(d.base.y, 'g', 17));
        QApplication::clipboard()->setMimeData(mime);
        if (cut)
            m_doc->removeEntities(ids, tr("Cut"));
        m_commandLine->print(cut ? tr("%n object(s) cut to the clipboard.", nullptr, int(ids.size()))
                                 : tr("%n object(s) copied (base point %1, %2).", nullptr, int(ids.size()))
                                       .arg(QLocale().toString(d.base.x, 'f', 3), QLocale().toString(d.base.y, 'f', 3)));
    };
    if (!askBase) {
        put(std::nullopt);
        return;
    }
    m_tools->startPickPoints({tr("Specify base point:")}, [put](const std::vector<WorldPoint>& pts) {
        if (!pts.empty())
            put(pts.front());
    });
}

namespace {
bool isPastableImageFile(const QString& file)
{
    static const QStringList ext = {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                    QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("gif")};
    return !file.isEmpty() && ext.contains(QFileInfo(file).suffix().toLower()) && QFileInfo::exists(file);
}
} // namespace

bool MainWindow::pasteImage(const QImage& image)
{
    if (image.isNull())
        return false;
    QDir dir = m_filePath.isEmpty()
                   ? QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/InfoModel 3D/Imagens"))
                   : QDir(QFileInfo(m_filePath).absolutePath() + QLatin1Char('/') + QFileInfo(m_filePath).completeBaseName() + QStringLiteral("_imagens"));
    dir.mkpath(QStringLiteral("."));
    const QString file = dir.filePath(QStringLiteral("imagem_%1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"))));
    if (!image.save(file))
        return false;
    m_commandLine->print(tr("Image pasted from the clipboard, saved in %1").arg(QDir::toNativeSeparators(file)));
    m_tools->startImageAttach(file);
    return true;
}

// PASTESPEC: como no AutoCAD, mostra os formatos que estão na área de transferência e cola no escolhido.
void MainWindow::pasteSpecial()
{
    if (m_tools->isActive())
        m_tools->cancel();
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    enum Kind { Objects, AcadObjects, Picture, Text, File };
    struct Format { Kind kind; QString name; QString result; QString file; };
    std::vector<Format> formats;
    if (clipboardData())
        formats.push_back({Objects, tr("InfoModel 3D drawing objects"), tr("Inserts the copied objects at the point you pick."), {}});
    else if (!autoCadClipboardFormat(mime).isEmpty())
        formats.push_back({AcadObjects, tr("AutoCAD Entities"), tr("Inserts the objects copied in AutoCAD at the point you pick."), {}});
    if (mime && mime->hasImage())
        formats.push_back({Picture, tr("Image Entity (Picture)"),
                           tr("Saves the picture as a PNG file next to the drawing and inserts it as an image."), {}});
    if (mime && mime->hasUrls())
        for (const QUrl& url : mime->urls())
            if (const QString f = url.toLocalFile(); isPastableImageFile(f))
                formats.push_back({File, tr("Image file (%1)").arg(QFileInfo(f).fileName()),
                                   tr("Inserts the image file as an attached image."), f});
    if (mime && mime->hasText() && !mime->text().trimmed().isEmpty())
        formats.push_back({Text, tr("Text"), tr("Inserts the text as a text object at the point you pick."), {}});
    if (formats.empty()) {
        m_commandLine->print(tr("The clipboard is empty or has nothing that can be pasted."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Paste Special"));
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(tr("Source: %1").arg(formats.front().kind == AcadObjects ? QStringLiteral("AutoCAD")
                                                                                         : tr("Clipboard")), &dlg));
    auto* row = new QHBoxLayout;
    auto* modes = new QVBoxLayout;
    auto* pasteRadio = new QRadioButton(tr("Paste"), &dlg);
    auto* linkRadio = new QRadioButton(tr("Paste Link"), &dlg);
    pasteRadio->setChecked(true);
    linkRadio->setEnabled(false);
    linkRadio->setToolTip(tr("Linked objects are not supported."));
    modes->addWidget(pasteRadio);
    modes->addWidget(linkRadio);
    modes->addStretch();
    row->addLayout(modes);
    auto* list = new QListWidget(&dlg);
    for (const Format& f : formats)
        list->addItem(f.name);
    list->setCurrentRow(0);
    auto* asBox = new QVBoxLayout;
    asBox->addWidget(new QLabel(tr("As:"), &dlg));
    asBox->addWidget(list);
    row->addLayout(asBox, 1);
    lay->addLayout(row);
    auto* resultBox = new QGroupBox(tr("Result"), &dlg);
    auto* resultLay = new QVBoxLayout(resultBox);
    auto* result = new QLabel(resultBox);
    result->setWordWrap(true);
    resultLay->addWidget(result);
    lay->addWidget(resultBox);
    auto update = [&] {
        const int r = list->currentRow();
        result->setText(r >= 0 && r < int(formats.size()) ? formats[size_t(r)].result : QString());
    };
    QObject::connect(list, &QListWidget::currentRowChanged, &dlg, update);
    update();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    lay->addWidget(buttons);
    dlg.resize(460, 320);
    if (dlg.exec() != QDialog::Accepted || list->currentRow() < 0)
        return;
    const Format f = formats[size_t(list->currentRow())];
    switch (f.kind) {
    case Objects:
    case AcadObjects:
        pasteFromClipboard(0);
        break;
    case Picture:
        if (!pasteImage(qvariant_cast<QImage>(mime->imageData())))
            m_commandLine->print(tr("Could not save the picture."));
        break;
    case File:
        m_tools->startImageAttach(f.file);
        break;
    case Text: {
        const QString text = mime->text().replace(QStringLiteral("\r\n"), QStringLiteral("\n")).trimmed();
        m_tools->startPickPoints({tr("Specify insertion point:")}, [this, text](const std::vector<WorldPoint>& pts) {
            if (pts.empty())
                return;
            auto t = std::make_shared<TextEntity>(pts.front(), 2.5, 0.0, text);
            m_doc->applyCurrentTextStyle(*t);
            m_doc->addNewEntities({t}, tr("Paste Special"));
        });
        break;
    }
    }
}

void MainWindow::pasteFromClipboard(int mode)
{
    if (m_tools->isActive())
        m_tools->cancel();
    auto data = clipboardData();
    if (const QString testDwg = qEnvironmentVariable("APPROADS_TEST_ACAD_DWG"); !testDwg.isEmpty()) {
        QString error; // testes: finge que o AutoCAD copiou este DWG
        data = dwgClipboardData(testDwg, &error);
        if (!data)
            m_commandLine->print(error);
    }
    if (!data && !autoCadClipboardFormat(QApplication::clipboard()->mimeData()).isEmpty()) {
        m_commandLine->print(tr("Reading the objects copied in AutoCAD..."));
        QString error;
        data = autoCadClipboard(&error);
        if (!data) {
            m_commandLine->print(error);
            return;
        }
    }
    if (!data) {
        const QMimeData* mime = QApplication::clipboard()->mimeData();
        if (mime && mime->hasImage() && mode == 0) {
            // Imagem copiada (print, foto...): salva como PNG perto do desenho e insere.
            if (pasteImage(qvariant_cast<QImage>(mime->imageData())))
                return;
        }
        if (mime && mime->hasUrls() && mode == 0) {
            // Arquivo de imagem copiado no Explorador: insere o próprio arquivo.
            for (const QUrl& url : mime->urls())
                if (const QString f = url.toLocalFile(); isPastableImageFile(f)) {
                    m_tools->startImageAttach(f);
                    return;
                }
        }
        if (mime && mime->hasText() && mode == 0) {
            m_commandLine->insertText(mime->text().simplified());
            return;
        }
        m_commandLine->print(tr("The clipboard has no drawing objects. Copy objects with Ctrl+C first."));
        return;
    }
    auto doPaste = [this, data, mode](const WorldPoint& to) {
        QString error;
        const auto ids = clipboard::paste(*m_doc, *data, to, mode == 2, &error);
        if (ids.empty())
            m_commandLine->print(error);
        else
            m_commandLine->print(tr("%n object(s) pasted.", nullptr, int(ids.size())));
    };
    if (mode == 1) {
        doPaste(data->base); // mesmas coordenadas
        return;
    }
    m_tools->startPickPoints({tr("Specify insertion point:")}, [doPaste](const std::vector<WorldPoint>& pts) {
        if (!pts.empty())
            doPaste(pts.front());
    });
}

void MainWindow::selectSimilar()
{
    std::set<std::pair<QString, QString>> keys; // (tipo, layer)
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            keys.insert({typeKey(*e), e->props.layer.toUpper()});
    if (keys.empty()) {
        askSelection([this] { selectSimilar(); });
        return;
    }
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities())
        if (m_doc->isSelectable(*e) && keys.count({typeKey(*e), e->props.layer.toUpper()}))
            ids.push_back(id);
    m_doc->select(ids);
    m_commandLine->print(tr("%n similar object(s) selected.", nullptr, int(m_doc->selection().size())));
}

void MainWindow::quickSelect()
{
    // Tipos e layers presentes no espaço atual.
    std::map<QString, QString> types; // chave -> nome mostrado
    QStringList layers;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        QString shown = e->typeName();
        if (e->type() == EntityType::BlockReference) {
            const auto& r = static_cast<const BlockReference&>(*e);
            shown += QStringLiteral(" (") + (r.block ? r.block->name : QString()) + QLatin1Char(')');
        }
        types[typeKey(*e)] = shown;
        if (!layers.contains(e->props.layer, Qt::CaseInsensitive))
            layers << e->props.layer;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Quick Select"));
    auto* form = new QFormLayout(&dialog);
    auto* typeCombo = new QComboBox(&dialog);
    typeCombo->addItem(tr("Multiple (any type)"), QString());
    for (const auto& [key, shown] : types)
        typeCombo->addItem(shown, key);
    auto* layerCombo = new QComboBox(&dialog);
    layerCombo->addItem(tr("Any layer"), QString());
    layers.sort(Qt::CaseInsensitive);
    for (const QString& l : layers)
        layerCombo->addItem(l, l);
    auto* colorCombo = new QComboBox(&dialog);
    colorCombo->addItem(tr("Any color"), QString());
    colorCombo->addItem(QStringLiteral("ByLayer"), QStringLiteral("BYLAYER"));
    for (int i = 1; i <= 9; ++i)
        colorCombo->addItem(Color::fromIndex(i).displayName(), Color::fromIndex(i).displayName());
    auto* how = new QComboBox(&dialog);
    how->addItem(tr("Include in new selection set"));
    how->addItem(tr("Exclude from new selection set"));
    auto* scope = new QComboBox(&dialog);
    scope->addItem(tr("Entire drawing (this space)"));
    scope->addItem(tr("Current selection"));
    scope->setEnabled(!m_doc->selection().empty());
    form->addRow(tr("Apply to:"), scope);
    form->addRow(tr("Object type:"), typeCombo);
    form->addRow(tr("Layer:"), layerCombo);
    form->addRow(tr("Color:"), colorCombo);
    form->addRow(tr("How to apply:"), how);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QString type = typeCombo->currentData().toString();
    const QString layer = layerCombo->currentData().toString();
    const QString color = colorCombo->currentData().toString();
    const bool exclude = how->currentIndex() == 1;
    const std::set<quint64> current = m_doc->selection();
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        if (scope->currentIndex() == 1 && !current.count(id))
            continue;
        bool match = (type.isEmpty() || typeKey(*e) == type)
                     && (layer.isEmpty() || e->props.layer.compare(layer, Qt::CaseInsensitive) == 0)
                     && (color.isEmpty() || (color == QLatin1String("BYLAYER") ? e->props.color.isByLayer()
                                                                                : e->props.color.displayName() == color));
        if (match != exclude)
            ids.push_back(id);
    }
    m_doc->clearSelection();
    m_doc->select(ids);
    m_commandLine->print(tr("%n object(s) selected.", nullptr, int(ids.size())));
}

void MainWindow::countSelection()
{
    std::vector<EntityPtr> list;
    if (m_doc->selection().empty()) {
        for (const auto& [id, e] : m_doc->entities())
            if (m_doc->isVisible(*e))
                list.push_back(e);
    } else {
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id))
                list.push_back(e);
    }
    std::map<QString, int> counts;
    for (const EntityPtr& e : list) {
        QString shown = e->typeName();
        if (e->type() == EntityType::BlockReference) {
            const auto& r = static_cast<const BlockReference&>(*e);
            shown = tr("Block %1").arg(r.block ? r.block->name : QString());
        }
        ++counts[shown];
    }
    m_commandLine->print(m_doc->selection().empty() ? tr("Count (whole space): %n object(s)", nullptr, int(list.size()))
                                                    : tr("Count (selection): %n object(s)", nullptr, int(list.size())));
    for (const auto& [shown, n] : counts)
        m_commandLine->print(QStringLiteral("   %1: %2").arg(shown).arg(n));
}

void MainWindow::isolateObjects(int mode)
{
    if (mode == 2) {
        m_doc->setTempHidden({});
        m_commandLine->print(tr("Object isolation ended: everything is visible again."));
        m_view->update();
        return;
    }
    if (askSelection([this, mode] { isolateObjects(mode); }))
        return;
    std::vector<EntityPtr> hidden;
    if (mode == 1) {
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id))
                hidden.push_back(e);
    } else {
        for (const auto& [id, e] : m_doc->entities())
            if (!m_doc->isSelected(id) && e->space == m_doc->editSpace())
                hidden.push_back(e);
    }
    // Junta com o que já estava escondido.
    for (const auto& [id, e] : m_doc->entities())
        if (m_doc->isTempHidden(e.get()))
            hidden.push_back(e);
    m_doc->setTempHidden(hidden);
    m_commandLine->print(mode == 0 ? tr("Objects isolated. Right-click > Isolate > End Object Isolation to show everything.")
                                   : tr("Objects hidden. Right-click > Isolate > End Object Isolation to show them."));
    m_view->update();
}

void MainWindow::drawOrder(bool front)
{
    if (askSelection([this, front] { drawOrder(front); }))
        return;
    // Só a ordem muda: os objetos continuam os mesmos e selecionados.
    const std::set<quint64> selected = m_doc->selection();
    m_doc->setDrawOrder(front ? 2 : 3, std::vector<quint64>(selected.begin(), selected.end()), 0,
                        front ? tr("Bring to Front") : tr("Send to Back"));
    m_commandLine->print(front ? tr("Brought to front.") : tr("Sent to back."));
}

void MainWindow::showDrawingContextMenu(const QPoint& globalPos)
{
    const bool selected = !m_doc->selection().empty();
    const bool canPaste = clipboardData().has_value();
    QMenu menu(this);
    auto run = [this](const char* c) { return [this, c] { runCommand(QString::fromLatin1(c)); }; };

    if (!m_lastCommand.isEmpty())
        menu.addAction(tr("Repeat %1").arg(m_lastCommand.section(QLatin1Char(' '), 0, 0).toUpper()), this,
                       [this] { runCommand(QString()); });
    menu.addSeparator();

    QMenu* clip = menu.addMenu(Icons::get(QStringLiteral("copy")), tr("Clipboard"));
    QAction* a = clip->addAction(tr("Cut") + QStringLiteral("\tCtrl+X"), this, run("CUTCLIP"));
    a->setEnabled(selected);
    a = clip->addAction(tr("Copy") + QStringLiteral("\tCtrl+C"), this, run("COPYCLIP"));
    a->setEnabled(selected);
    a = clip->addAction(tr("Copy with Base Point") + QStringLiteral("\tCtrl+Shift+C"), this, run("COPYBASE"));
    a->setEnabled(selected);
    clip->addSeparator();
    a = clip->addAction(tr("Paste") + QStringLiteral("\tCtrl+V"), this, run("PASTECLIP"));
    a->setEnabled(canPaste);
    a = clip->addAction(tr("Paste as Block") + QStringLiteral("\tCtrl+Shift+V"), this, run("PASTEBLOCK"));
    a->setEnabled(canPaste);
    a = clip->addAction(tr("Paste to Original Coordinates"), this, run("PASTEORIG"));
    clip->addAction(tr("Paste Special..."), this, run("PASTESPEC"));
    a->setEnabled(canPaste);

    QMenu* iso = menu.addMenu(tr("Isolate"));
    a = iso->addAction(tr("Isolate Objects"), this, run("ISOLATEOBJECTS"));
    a->setEnabled(selected);
    a = iso->addAction(tr("Hide Objects"), this, run("HIDEOBJECTS"));
    a->setEnabled(selected);
    a = iso->addAction(tr("End Object Isolation"), this, run("UNISOLATEOBJECTS"));
    a->setEnabled(m_doc->hasTempHidden());
    menu.addSeparator();

    // Norte selecionado: ligar/desligar da viewport (ele gira junto com a vista dela).
    if (m_doc->selection().size() == 1)
        if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(*m_doc->selection().begin()));
            ref && ref->block && ref->block->name.startsWith(QLatin1String("_NorthArrow"), Qt::CaseInsensitive)) {
            bool linked = false;
            for (const auto& at : ref->attributes)
                if (at.tag.compare(QLatin1String("VIEWPORT"), Qt::CaseInsensitive) == 0 && !at.value.isEmpty())
                    linked = true;
            menu.addAction(Icons::get(QStringLiteral("northarrow")), tr("Link North Arrow to Viewport..."), this, run("NORTHARROWLINK"));
            QAction* un = menu.addAction(tr("Unlink North Arrow from Viewport"), this, run("NORTHARROWUNLINK"));
            un->setEnabled(linked);
            menu.addSeparator();
        }
    if (selected) {
        // Objetos de civil (e sólidos): ver em 3D, como no Civil 3D.
        menu.addAction(Icons::get(QStringLiteral("civ_surface")), tr("Object Viewer..."), this, run("OBJECTVIEWER"));
        if (const QString file = civSelectedObjectFile(); !file.isEmpty()) {
            const auto d = m_doc->civilData().find(file);
            if (d != m_doc->civilData().end() && civilstyle::kindOfItem(d->second) == QLatin1String("Alignment"))
                menu.addAction(Icons::get(QStringLiteral("civ_alignment")), tr("Alignment Properties..."), this, run("ALIGNMENTPROPERTIES"));
            menu.addAction(tr("Object Style..."), this, run("OBJECTSTYLE"));
            menu.addAction(tr("Edit Object Style..."), this, run("EDITOBJECTSTYLE"));
            menu.addAction(tr("Edit Labels..."), this, run("EDITLABELS"));
        }
        menu.addSeparator();
        menu.addAction(Icons::get(QStringLiteral("erase")), tr("Erase"), this, run("ERASE"));
        menu.addAction(Icons::get(QStringLiteral("move")), tr("Move"), this, run("MOVE"));
        menu.addAction(Icons::get(QStringLiteral("copy")), tr("Copy Selection"), this, run("COPY"));
        menu.addAction(Icons::get(QStringLiteral("scale")), tr("Scale"), this, run("SCALE"));
        menu.addAction(Icons::get(QStringLiteral("rotate")), tr("Rotate"), this, run("ROTATE"));
        menu.addAction(Icons::get(QStringLiteral("mirror")), tr("Mirror"), this, run("MIRROR"));
        QMenu* order = menu.addMenu(tr("Draw Order"));
        order->addAction(tr("Bring to Front"), this, [this] { drawOrder(true); });
        order->addAction(tr("Send to Back"), this, [this] { drawOrder(false); });
        order->addAction(tr("Bring Above Objects"), this, [this] { runCommand(QStringLiteral("DRAWORDER")); m_tools->input(QStringLiteral("A")); });
        order->addAction(tr("Send Under Objects"), this, [this] { runCommand(QStringLiteral("DRAWORDER")); m_tools->input(QStringLiteral("U")); });
        // Bloco selecionado: abrir no Editor de blocos.
        if (m_doc->selection().size() == 1)
            if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(*m_doc->selection().begin()));
                ref && ref->block)
            {
                menu.addAction(Icons::get(QStringLiteral("bedit")), tr("Block Editor"), this, [this] { blockEditor(QString(), false); });
                menu.addAction(Icons::get(QStringLiteral("bedit")), tr("Edit Block In-place"), this, [this] { refEdit(); });
            }
        menu.addSeparator();
        menu.addAction(tr("Deselect All"), this, [this] { m_doc->clearSelection(); });
        menu.addAction(tr("Select Similar"), this, run("SELECTSIMILAR"));
    } else {
        menu.addAction(Icons::get(QStringLiteral("undo")), tr("Undo"), this, &MainWindow::undo)
            ->setEnabled(m_doc->undoStack()->canUndo());
        menu.addAction(Icons::get(QStringLiteral("redo")), tr("Redo"), this, &MainWindow::redo)
            ->setEnabled(m_doc->undoStack()->canRedo());
        menu.addAction(Icons::get(QStringLiteral("zoomext")), tr("Zoom Extents"), this, [this] { m_view->zoomExtents(); });
        menu.addAction(tr("Select All") + QStringLiteral("\tCtrl+A"), this, run("SELECTALL"));
        menu.addSeparator();
    }
    menu.addAction(tr("Quick Select..."), this, run("QSELECT"));
    menu.addAction(tr("Count"), this, run("COUNT"));
    menu.addSeparator();
    menu.addAction(Icons::get(QStringLiteral("properties")), tr("Properties"), this, [this] { showProperties(); });
    menu.addAction(Icons::get(QStringLiteral("options")), tr("Options..."), this, [this] { openOptions(0); });
    menu.exec(globalPos);
}

void MainWindow::layerTool(const QString& name)
{
    std::vector<Layer> layers = m_doc->layers();
    QString current = m_doc->currentLayer();
    auto apply = [&](const QString& description) {
        pushLayerPrevious();
        m_doc->setLayers(layers, current, {}, description);
        refreshLayerCombo();
    };
    if (name == QLatin1String("LAYON") || name == QLatin1String("LAYTHW")) {
        for (Layer& l : layers)
            (name == QLatin1String("LAYON") ? l.on : l.frozen) = name == QLatin1String("LAYTHW") ? false : true;
        apply(name == QLatin1String("LAYON") ? tr("Turn All Layers On") : tr("Thaw All Layers"));
        m_commandLine->print(name == QLatin1String("LAYON") ? tr("All layers are on.") : tr("All layers are thawed."));
        return;
    }
    if (name == QLatin1String("LAYUNISO")) {
        if (m_layIsoSaved.empty()) {
            m_commandLine->print(tr("No layers were isolated with LAYISO."));
            return;
        }
        for (Layer& l : layers)
            for (const Layer& s : m_layIsoSaved)
                if (s.name.compare(l.name, Qt::CaseInsensitive) == 0) {
                    l.on = s.on;
                    l.locked = s.locked;
                }
        m_layIsoSaved.clear();
        apply(tr("Unisolate Layers"));
        m_commandLine->print(tr("Layers restored."));
        return;
    }
    // As outras usam os layers dos objetos selecionados.
    std::set<QString> chosen;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            chosen.insert(e->props.layer.toUpper());
    if (chosen.empty()) {
        askSelection([this, name] { layerTool(name); });
        return;
    }
    const bool hasCurrent = chosen.count(current.toUpper()) > 0;
    int count = 0;
    for (Layer& l : layers) {
        const bool in = chosen.count(l.name.toUpper()) > 0;
        if (name == QLatin1String("LAYISO")) {
            if (!in && l.on) {
                l.on = false;
                ++count;
            }
        } else if (in) {
            if (name == QLatin1String("LAYOFF"))
                l.on = false;
            else if (name == QLatin1String("LAYFRZ") && l.name.compare(current, Qt::CaseInsensitive) != 0)
                l.frozen = true;
            else if (name == QLatin1String("LAYLCK"))
                l.locked = true;
            else if (name == QLatin1String("LAYULK"))
                l.locked = false;
            else
                continue;
            ++count;
        }
    }
    if (name == QLatin1String("LAYISO")) {
        m_layIsoSaved = m_doc->layers();
        if (!hasCurrent)
            current = *chosen.begin() == current.toUpper() ? current : [&] {
                for (const Layer& l : layers)
                    if (chosen.count(l.name.toUpper()))
                        return l.name;
                return current;
            }();
        apply(tr("Isolate Layers"));
        m_doc->clearSelection();
        m_commandLine->print(tr("Layers isolated: %1. LAYUNISO brings the others back.").arg(int(chosen.size())));
        return;
    }
    const QString description = name == QLatin1String("LAYOFF")   ? tr("Layer Off")
                                : name == QLatin1String("LAYFRZ") ? tr("Freeze Layer")
                                : name == QLatin1String("LAYLCK") ? tr("Lock Layer")
                                                                  : tr("Unlock Layer");
    if (name == QLatin1String("LAYFRZ") && hasCurrent)
        m_commandLine->print(tr("The current layer cannot be frozen."));
    m_doc->clearSelection();
    apply(description);
    m_commandLine->print(tr("%1: %2 layer(s).").arg(description).arg(count));
}

// LAYMCH, LAYCUR, COPYTOLAYER, LAYDEL, LAYWALK e LAYERP, como no AutoCAD.
void MainWindow::layerCommand(const QString& name)
{
    const QString cmd = name.toUpper();
    auto selectedIds = [this] { return std::vector<quint64>(m_doc->selection().begin(), m_doc->selection().end()); };
    // Pergunta o layer de destino: clicando num objeto, ou [Name] digitando o nome.
    auto askLayer = [this](const QString& promptText, std::function<void(const QString&)> done) {
        auto byName = [this, done](const QString& text) {
            const QString t = text.trimmed();
            const QString u = t.toUpper();
            if (u == QLatin1String("N") || u == QLatin1String("NAME") || u == QLatin1String("NOME")) {
                m_tools->startPickObject(tr("Enter layer name:"), [this, done](quint64 id) {
                    if (const EntityPtr e = m_doc->entity(id))
                        done(e->props.layer);
                }, [this, done](const QString& n) {
                    const Layer* l = m_doc->layer(n.trimmed());
                    if (!l) {
                        m_commandLine->print(tr("Layer \"%1\" not found.").arg(n.trimmed()));
                        return true;
                    }
                    const QString layerName = l->name;
                    QTimer::singleShot(0, this, [done, layerName] { done(layerName); });
                    m_tools->cancel();
                    return true;
                });
                return true;
            }
            if (const Layer* l = m_doc->layer(t)) {
                const QString layerName = l->name;
                m_tools->cancel();
                QTimer::singleShot(0, this, [done, layerName] { done(layerName); });
                return true;
            }
            return false;
        };
        m_tools->startPickObject(promptText, [this, done](quint64 id) {
            if (const EntityPtr e = m_doc->entity(id))
                done(e->props.layer);
        }, byName);
    };
    auto moveTo = [this](const std::vector<quint64>& ids, const QString& layer, bool copy, const QString& description) {
        std::vector<std::pair<quint64, EntityPtr>> changed;
        std::vector<EntityPtr> copies;
        for (quint64 id : ids)
            if (const EntityPtr e = m_doc->entity(id)) {
                std::shared_ptr<Entity> c = e->clone();
                c->props.layer = layer;
                if (copy)
                    copies.push_back(c);
                else
                    changed.push_back({id, c});
            }
        if (copy)
            m_doc->addEntities(copies, description);
        else if (!changed.empty())
            m_doc->replaceEntities(changed, description);
        m_doc->clearSelection();
        return int(copy ? copies.size() : changed.size());
    };

    if (cmd == QLatin1String("LAYCUR")) {
        if (askSelection([this, name] { layerCommand(name); }))
            return;
        const QString cur = m_doc->currentLayer();
        const int n = moveTo(selectedIds(), cur, false, tr("Change to Current Layer"));
        m_commandLine->print(tr("%n object(s) changed to layer \"%1\" (the current layer).", nullptr, n).arg(cur));
        return;
    }
    if (cmd == QLatin1String("LAYMCH") || cmd == QLatin1String("COPYTOLAYER")) {
        const bool copy = cmd == QLatin1String("COPYTOLAYER");
        if (m_doc->selection().empty()) {
            m_commandLine->print(copy ? tr("Select objects to copy:") : tr("Select objects to be changed:"));
            if (askSelection([this, name] { layerCommand(name); }))
                return;
        }
        const std::vector<quint64> ids = selectedIds();
        m_commandLine->print(tr("%n found", nullptr, int(ids.size())));
        askLayer(copy ? tr("Select object on destination layer or [Name] <Name>:") : tr("Select object on destination layer or [Name]:"),
                 [this, ids, copy, moveTo](const QString& layer) {
                     const int n = moveTo(ids, layer, copy, copy ? tr("Copy to Layer") : tr("Layer Match"));
                     m_commandLine->print(copy ? tr("%n object(s) copied and placed on layer \"%1\".", nullptr, n).arg(layer)
                                               : tr("%n object(s) changed to layer \"%1\".", nullptr, n).arg(layer));
                 });
        return;
    }
    if (cmd == QLatin1String("LAYDEL")) {
        auto chosen = std::make_shared<QStringList>();
        auto step = std::make_shared<std::function<void()>>();
        auto confirm = [this, chosen] {
            if (chosen->isEmpty())
                return;
            int objects = 0;
            for (const auto& [id, e] : m_doc->entities())
                if (chosen->contains(e->props.layer, Qt::CaseInsensitive))
                    ++objects;
            m_tools->startPickObject(
                tr("******** WARNING ********\nYou are about to delete layer \"%1\" from this drawing (%n object(s) on it).\nDo you wish to continue? [Yes/No] <No>:",
                   nullptr, objects).arg(chosen->join(QStringLiteral(", "))),
                [](quint64) {},
                [this, chosen](const QString& t) {
                    const QString u = t.trimmed().toUpper();
                    if (u == QLatin1String("N") || u == QLatin1String("NO") || u == QLatin1String("NAO") || u == QStringLiteral("NÃO")) {
                        m_tools->cancel();
                        return true;
                    }
                    if (!(u == QLatin1String("Y") || u == QLatin1String("YES") || u == QLatin1String("S") || u == QLatin1String("SIM")))
                        return false;
                    std::vector<quint64> ids;
                    for (const auto& [id, e] : m_doc->entities())
                        if (chosen->contains(e->props.layer, Qt::CaseInsensitive))
                            ids.push_back(id);
                    std::vector<Layer> layers;
                    for (const Layer& l : m_doc->layers())
                        if (!chosen->contains(l.name, Qt::CaseInsensitive))
                            layers.push_back(l);
                    m_tools->cancel();
                    m_doc->undoStack()->beginMacro(tr("Delete Layer"));
                    if (!ids.empty())
                        m_doc->removeEntities(ids, tr("Delete Layer"));
                    pushLayerPrevious();
                    m_doc->setLayers(layers, m_doc->currentLayer(), {}, tr("Delete Layer"));
                    m_doc->undoStack()->endMacro();
                    refreshLayerCombo();
                    m_commandLine->print(tr("Deleting layer \"%1\".\n%n object(s) deleted.", nullptr, int(ids.size())).arg(chosen->join(QStringLiteral(", "))));
                    return true;
                });
        };
        auto addLayer = [this, chosen](const QString& layer) {
            if (layer.compare(QLatin1String("0"), Qt::CaseInsensitive) == 0 || layer.compare(QLatin1String("Defpoints"), Qt::CaseInsensitive) == 0
                || layer.compare(m_doc->currentLayer(), Qt::CaseInsensitive) == 0) {
                m_commandLine->print(tr("Layer \"%1\" cannot be deleted (layer 0, Defpoints and the current layer stay).").arg(layer));
                return;
            }
            if (!chosen->contains(layer, Qt::CaseInsensitive)) {
                chosen->append(layer);
                m_commandLine->print(tr("Selected layers: %1").arg(chosen->join(QStringLiteral(", "))));
            }
        };
        *step = [this, chosen, addLayer, confirm, weak = std::weak_ptr<std::function<void()>>(step)] {
            auto again = weak.lock();
            m_tools->startPickObject(
                chosen->isEmpty() ? tr("Select object on layer to delete or [Name]:") : tr("Select object on layer to delete or [Name/Undo]:"),
                [this, addLayer, again](quint64 id) {
                    if (const EntityPtr e = m_doc->entity(id))
                        addLayer(e->props.layer);
                    QTimer::singleShot(0, this, [again] { if (again) (*again)(); });
                },
                [this, chosen, addLayer, again](const QString& t) {
                    const QString u = t.trimmed().toUpper();
                    if ((u == QLatin1String("U") || u == QLatin1String("UNDO") || u == QLatin1String("DESFAZER")) && !chosen->isEmpty()) {
                        chosen->removeLast();
                        m_tools->cancel();
                        QTimer::singleShot(0, this, [again] { if (again) (*again)(); });
                        return true;
                    }
                    if (u == QLatin1String("N") || u == QLatin1String("NAME") || u == QLatin1String("NOME")) {
                        m_tools->startPickObject(tr("Enter name of layer to delete:"), [](quint64) {}, [this, addLayer, again](const QString& n) {
                            if (const Layer* l = m_doc->layer(n.trimmed()))
                                addLayer(l->name);
                            else
                                m_commandLine->print(tr("Layer \"%1\" not found.").arg(n.trimmed()));
                            m_tools->cancel();
                            QTimer::singleShot(0, this, [again] { if (again) (*again)(); });
                            return true;
                        });
                        return true;
                    }
                    return false;
                },
                [this, confirm] { QTimer::singleShot(0, this, confirm); });
        };
        m_layerDelStep = step; // fica vivo enquanto o comando roda
        (*step)();
        return;
    }
    if (cmd == QLatin1String("LAYERP")) {
        if (m_layerPrevious.empty()) {
            m_commandLine->print(tr("*No previous layer states*"));
            return;
        }
        const std::vector<Layer> back = m_layerPrevious.back();
        m_layerPrevious.pop_back();
        // Os layers que sumiram não voltam com objetos: só as configurações (como no AutoCAD).
        std::vector<Layer> layers = m_doc->layers();
        for (Layer& l : layers)
            for (const Layer& b : back)
                if (b.name.compare(l.name, Qt::CaseInsensitive) == 0)
                    l = b;
        m_doc->setLayers(layers, m_doc->currentLayer(), {}, tr("Layer Previous"));
        refreshLayerCombo();
        m_commandLine->print(tr("Restored previous layer states."));
        return;
    }
    if (cmd == QLatin1String("LAYWALK"))
        layerWalk();
}

// ADJUST (Image Adjust): brilho, contraste e esmaecimento da imagem, como no AutoCAD.
void MainWindow::adjustImages()
{
    std::vector<quint64> ids;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Image)
            ids.push_back(id);
    if (ids.empty())
        return;
    const auto first = std::static_pointer_cast<const ImageEntity>(m_doc->entity(ids.front()));
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Image Adjust"));
    auto* form = new QFormLayout(&dialog);
    auto row = [&](const QString& label, int value) {
        auto* box = new QWidget(&dialog);
        auto* h = new QHBoxLayout(box);
        h->setContentsMargins(0, 0, 0, 0);
        auto* slider = new QSlider(Qt::Horizontal, box);
        slider->setRange(0, 100);
        slider->setValue(value);
        slider->setMinimumWidth(220);
        auto* spin = new QSpinBox(box);
        spin->setRange(0, 100);
        spin->setValue(value);
        connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        h->addWidget(slider, 1);
        h->addWidget(spin);
        form->addRow(label, box);
        return spin;
    };
    QSpinBox* brightness = row(tr("Brightness"), first->brightness);
    QSpinBox* contrast = row(tr("Contrast"), first->contrast);
    QSpinBox* fade = row(tr("Fade"), first->fade);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Reset, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, &dialog, [=] {
        brightness->setValue(50);
        contrast->setValue(50);
        fade->setValue(0);
    });
    if (dialog.exec() != QDialog::Accepted)
        return;
    std::vector<std::pair<quint64, EntityPtr>> changed;
    for (quint64 id : ids) {
        auto copy = std::static_pointer_cast<ImageEntity>(m_doc->entity(id)->clone());
        copy->brightness = brightness->value();
        copy->contrast = contrast->value();
        copy->fade = fade->value();
        changed.push_back({id, copy});
    }
    m_doc->replaceEntities(changed, tr("Image Adjust"));
}

// LAYWALK: lista dos layers; só os escolhidos ficam visíveis enquanto a janela está aberta.
void MainWindow::layerWalk()
{
    const std::vector<Layer> original = m_doc->layers();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("LayerWalk - %1 Layers").arg(int(original.size())));
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    for (const Layer& l : original)
        list->addItem(l.name);
    auto* restore = new QCheckBox(tr("Restore on exit"), &dialog);
    restore->setChecked(true);
    auto* hint = new QLabel(tr("Click a layer to show only it; Ctrl or Shift + click to show several."), &dialog);
    hint->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout->addWidget(hint);
    layout->addWidget(list, 1);
    layout->addWidget(restore);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // Mostra só os escolhidos (sem desfazer a cada clique: só a vista muda).
    auto show = [this, list, original] {
        std::set<QString> chosen;
        for (QListWidgetItem* it : list->selectedItems())
            chosen.insert(it->text().toUpper());
        std::vector<Layer> layers = original;
        if (!chosen.empty())
            for (Layer& l : layers) {
                l.on = chosen.count(l.name.toUpper()) > 0;
                if (l.on)
                    l.frozen = false;
            }
        m_doc->setLayersQuiet(layers);
    };
    connect(list, &QListWidget::itemSelectionChanged, &dialog, show);
    dialog.resize(320, 460);
    dialog.exec();
    if (restore->isChecked()) {
        m_doc->setLayersQuiet(original);
    } else {
        const std::vector<Layer> walked = m_doc->layers();
        m_doc->setLayersQuiet(original);
        pushLayerPrevious();
        m_doc->setLayers(walked, m_doc->currentLayer(), {}, tr("Layer Walk"));
    }
    refreshLayerCombo();
}

// WBLOCK: grava um bloco, o desenho inteiro ou os objetos selecionados num DXF novo.
void MainWindow::writeBlock()
{
    static WblockDialog::Settings last;
    WblockDialog::Settings initial = last;
    std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    initial.source = !ids.empty() ? WblockDialog::Source::Objects
                     : initial.source == WblockDialog::Source::Objects ? WblockDialog::Source::Drawing
                                                                       : initial.source;
    auto run = std::make_shared<std::function<void(WblockDialog::Settings)>>();
    *run = [this, ids, weak = std::weak_ptr<std::function<void(WblockDialog::Settings)>>(run)](WblockDialog::Settings s) {
        WblockDialog dialog(m_doc, s, int(ids.size()), this);
        if (dialog.exec() != QDialog::Accepted)
            return;
        s = dialog.settings();
        last = s;
        if (dialog.pickRequested()) {
            auto self = weak.lock();
            m_tools->startPickPoints({tr("Specify insertion base point:")}, [this, s, self, ids](const std::vector<WorldPoint>& pts) mutable {
                s.base = pts.front();
                m_doc->select(ids);
                (*self)(s);
            });
            return;
        }
        if (QFileInfo::exists(s.path)
            && QMessageBox::question(this, tr("Write Block"), tr("%1 already exists. Replace it?").arg(QDir::toNativeSeparators(s.path)))
                   != QMessageBox::Yes)
            return;
        QString err;
        bool ok = false;
        int count = 0;
        if (s.source == WblockDialog::Source::Drawing) {
            ok = writeDxfFile(s.path, *m_doc, &err);
            count = int(m_doc->entities().size());
        } else {
            std::vector<EntityPtr> list;
            if (s.source == WblockDialog::Source::Block) {
                const BlockDefPtr def = m_doc->block(s.block);
                if (!def)
                    return;
                for (const EntityPtr& e : def->entities) {
                    std::shared_ptr<Entity> c = e->clone();
                    c->move(-def->base.x, -def->base.y);
                    list.push_back(c);
                }
            } else {
                for (quint64 id : ids)
                    if (const EntityPtr e = m_doc->entity(id)) {
                        std::shared_ptr<Entity> c = e->clone();
                        c->move(-s.base.x, -s.base.y);
                        list.push_back(c);
                    }
            }
            count = int(list.size());
            ok = writeEntitiesDxfFile(s.path, *m_doc, list, &err);
            if (ok && s.source == WblockDialog::Source::Objects) {
                if (s.keep == WblockDialog::Keep::Delete) {
                    std::vector<std::pair<quint64, EntityPtr>> del;
                    for (quint64 id : ids)
                        del.push_back({id, nullptr});
                    m_doc->modifyEntities(del, {}, tr("Write Block"));
                } else if (s.keep == WblockDialog::Keep::Convert) {
                    BlockDefinition def;
                    def.name = QFileInfo(s.path).completeBaseName();
                    def.base = s.base;
                    for (quint64 id : ids)
                        if (const EntityPtr e = m_doc->entity(id))
                            def.entities.push_back(e->clone());
                    if (isValidName(def.name) && !m_doc->block(def.name)) {
                        m_doc->defineBlock(def, ids, true, tr("Write Block"));
                    } else {
                        m_commandLine->print(tr("The objects were kept: a block named \"%1\" already exists.").arg(def.name));
                    }
                }
            }
        }
        if (ok)
            m_commandLine->print(tr("Block written: %1 (%n object(s)).", nullptr, count).arg(QDir::toNativeSeparators(s.path)));
        else
            m_commandLine->print(tr("Could not write the file: %1").arg(err));
    };
    (*run)(initial);
}

// ---------------------------------------------------------------- referências externas

QString MainWindow::hostDir() const
{
    return m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath();
}

void MainWindow::attachImageDialog()
{
    QSettings settings;
    const QString path = QFileDialog::getOpenFileName(this, tr("Select Image File"), settings.value(QStringLiteral("lastImageDir")).toString(),
                                                      tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.gif);;All files (*.*)"));
    m_commandLine->focusInput();
    if (path.isEmpty())
        return;
    settings.setValue(QStringLiteral("lastImageDir"), QFileInfo(path).absolutePath());
    m_tools->startImageAttach(path);
}

void MainWindow::attachXref(const QString& givenFile, bool dialogWithFile)
{
    if (m_tools->isActive())
        m_tools->cancel();
    QSettings settings;
    QString file = givenFile;
    if (file.isEmpty()) {
        file = QFileDialog::getOpenFileName(this, tr("Select Reference File"),
                                            settings.value(QStringLiteral("lastXrefDir"), hostDir()).toString(), tr("Drawings (*.dxf)"));
        if (file.isEmpty()) {
            m_commandLine->focusInput();
            return;
        }
        settings.setValue(QStringLiteral("lastXrefDir"), QFileInfo(file).absolutePath());
    }
    if (!m_filePath.isEmpty() && QFileInfo(file) == QFileInfo(m_filePath)) {
        m_commandLine->print(tr("A drawing cannot reference itself."));
        return;
    }
    XattachDialog::Settings s;
    if (givenFile.isEmpty() || dialogWithFile) {
        XattachDialog dialog(m_doc, file, hostDir(), this);
        if (dialog.exec() != QDialog::Accepted) {
            m_commandLine->focusInput();
            return;
        }
        s = dialog.settings();
    } else { // XATTACH arquivo (script): anexar, caminho relativo, indicar o ponto
        s.file = file;
        s.name = QFileInfo(file).completeBaseName();
        s.pathType = hostDir().isEmpty() ? xref::PathType::Full : xref::PathType::Relative;
    }
    BlockDefinition def;
    if (const BlockDefPtr existing = m_doc->block(s.name))
        def = *existing;
    def.name = s.name;
    def.base = {0, 0};
    def.xrefOverlay = s.overlay;
    def.xrefPath = xref::storedPath(s.file, hostDir(), s.pathType);
    std::vector<Layer> layers = m_doc->layers();
    QString error;
    if (!xref::load(def, hostDir().isEmpty() ? QFileInfo(s.file).absolutePath() : hostDir(), layers, &error)) {
        m_commandLine->print(tr("Could not load the reference: %1").arg(error));
        return;
    }
    m_doc->setXref(def, layers, tr("Attach Reference"));
    m_commandLine->print(tr("Attach Xref \"%1\": %2").arg(def.name, QDir::toNativeSeparators(s.file)));
    m_commandLine->print(tr("\"%1\" loaded.").arg(def.name));
    if (s.onScreen || s.scaleOnScreen || s.rotationOnScreen) {
        // Como no AutoCAD: só pergunta na tela o que ficou com "Specify On-screen" marcado.
        runFromMenu(QStringLiteral("-INSERT"));
        m_tools->presetInsert(s.scaleOnScreen, s.scale, s.scaleY, s.rotationOnScreen, s.rotationDeg * kPi / 180.0);
        runCommand(def.name);
        if (!s.onScreen)
            runCommand(QStringLiteral("%1,%2").arg(s.point.x, 0, 'f', 6).arg(s.point.y, 0, 'f', 6));
        return;
    }
    auto ref = std::make_shared<BlockReference>(m_doc->block(def.name), s.point);
    ref->scaleX = s.scale;
    ref->scaleY = s.scaleY;
    ref->rotation = s.rotationDeg * kPi / 180.0;
    m_doc->addNewEntities({ref}, tr("Attach Reference"));
    // Se a referência ficou fora da tela (desenho em UTM), mostra ela: senão parece que nada entrou.
    const Box box = ref->bounds(m_view->pixelsPerMeter());
    if (box.valid()) {
        double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
        for (const QPointF& c : {QPointF(0, 0), QPointF(m_view->width(), 0), QPointF(0, m_view->height()),
                                 QPointF(m_view->width(), m_view->height())}) {
            const WorldPoint w = m_view->screenToWorld(c);
            minX = (std::min)(minX, w.x);
            maxX = (std::max)(maxX, w.x);
            minY = (std::min)(minY, w.y);
            maxY = (std::max)(maxY, w.y);
        }
        if (box.maxX < minX || box.minX > maxX || box.maxY < minY || box.minY > maxY) {
            m_view->zoomExtents();
            m_commandLine->print(tr("The reference was outside the view: zoomed to show it (ZOOM Extents)."));
        }
    }
}

bool MainWindow::reloadXref(const QString& name)
{
    const BlockDefPtr existing = m_doc->block(name);
    if (!existing || !existing->isXref())
        return false;
    BlockDefinition def = *existing;
    std::vector<Layer> layers = m_doc->layers();
    QString error;
    const bool ok = xref::load(def, hostDir(), layers, &error);
    m_doc->setXref(def, layers, tr("Reload Reference"));
    m_commandLine->print(ok ? tr("Reload Xref \"%1\": %2").arg(def.name, QDir::toNativeSeparators(xref::resolvePath(def.xrefPath, hostDir())))
                            : tr("Could not load the reference: %1").arg(error));
    return ok;
}

void MainWindow::xrefManager()
{
    if (m_tools->isActive())
        m_tools->cancel();
    XrefManager::Actions actions;
    actions.attachDrawing = [this] { attachXref(); };
    actions.attachImage = [this] { attachImageDialog(); };
    actions.reload = [this](const QString& n) { return reloadXref(n); };
    actions.open = [this](const QString& f) { openDrawing(f); };
    XrefManager dialog(m_doc, hostDir(), actions, this);
    dialog.exec();
    m_commandLine->focusInput();
}

// ---------------------------------------------------------------- paramétrico

void MainWindow::deleteConstraint(int index)
{
    std::vector<gc::Constraint> list = m_doc->constraints();
    if (index < 0 || index >= int(list.size()))
        return;
    const gc::Kind kind = list[size_t(index)].kind;
    list.erase(list.begin() + index);
    for (DrawingView* v : m_views)
        v->clearSelectedConstraint();
    m_doc->setConstraints(list, m_doc->userParams(), tr("Delete Constraint"));
    m_commandLine->print(tr("%1 constraint removed.").arg(gc::kindLabel(kind)));
}

void MainWindow::editConstraintValue(int index)
{
    std::vector<gc::Constraint> list = m_doc->constraints();
    if (index < 0 || index >= int(list.size()) || !gc::isDimensional(list[size_t(index)].kind))
        return;
    gc::Constraint& c = list[size_t(index)];
    bool ok = false;
    const QString text = QInputDialog::getText(this, gc::kindLabel(c.kind), tr("Name = expression (e.g. d1=12.5 or d1=d2*2):"),
                                               QLineEdit::Normal, c.name + QStringLiteral("=") + c.expression, &ok);
    if (!ok || text.trimmed().isEmpty())
        return;
    QString expr = text.trimmed();
    const int eq = expr.indexOf(QLatin1Char('='));
    if (eq > 0) {
        const QString name = expr.left(eq).trimmed();
        if (!gc::validName(name)) {
            QMessageBox::warning(this, gc::kindLabel(c.kind), tr("Invalid parameter name."));
            return;
        }
        c.name = name;
        expr = expr.mid(eq + 1).trimmed();
    }
    c.expression = expr;
    std::set<quint64> drivers;
    if (!c.points.empty())
        drivers.insert(c.points[0].id);
    QString error;
    if (!m_doc->setConstraints(list, m_doc->userParams(), tr("Change %1").arg(c.name), &error, drivers))
        QMessageBox::warning(this, gc::kindLabel(c.kind), error);
}

// PARAMETERS: as cotas paramétricas e os parâmetros do usuário numa tabela (nome,
// expressão e valor), como o gerenciador de parâmetros do CAD.
void MainWindow::openParameters()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Parameters Manager"));
    dialog.resize(560, 380);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTableWidget(&dialog);
    table->setColumnCount(4);
    table->setHorizontalHeaderLabels({tr("Name"), tr("Expression"), tr("Value"), tr("Type")});
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    layout->addWidget(table);
    std::vector<gc::Constraint> list = m_doc->constraints();
    std::vector<gc::UserParam> params = m_doc->userParams();
    // Linhas: as cotas (índice na lista) e depois os parâmetros do usuário (-1 - índice).
    std::vector<int> rowSource;
    auto fill = [&] {
        table->setRowCount(0);
        rowSource.clear();
        auto addRow = [&](const QString& name, const QString& expr, double value, const QString& type, int src) {
            const int r = table->rowCount();
            table->insertRow(r);
            table->setItem(r, 0, new QTableWidgetItem(name));
            table->setItem(r, 1, new QTableWidgetItem(expr));
            auto* v = new QTableWidgetItem(QLocale().toString(value, 'f', 4));
            v->setFlags(v->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 2, v);
            auto* t = new QTableWidgetItem(type);
            t->setFlags(t->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 3, t);
            rowSource.push_back(src);
        };
        for (size_t i = 0; i < list.size(); ++i)
            if (gc::isDimensional(list[i].kind))
                addRow(list[i].name, list[i].expression, list[i].value, gc::kindLabel(list[i].kind), int(i));
        for (size_t i = 0; i < params.size(); ++i)
            addRow(params[i].name, params[i].expression, params[i].value, tr("User parameter"), -1 - int(i));
    };
    fill();
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton(tr("New User Parameter"), &dialog);
    auto* remove = new QPushButton(tr("Delete"), &dialog);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    layout->addLayout(buttons);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(box);
    auto readBack = [&] {
        for (int r = 0; r < table->rowCount() && r < int(rowSource.size()); ++r) {
            const QString name = table->item(r, 0)->text().trimmed();
            const QString expr = table->item(r, 1)->text().trimmed();
            if (rowSource[size_t(r)] >= 0) {
                list[size_t(rowSource[size_t(r)])].name = name;
                list[size_t(rowSource[size_t(r)])].expression = expr;
            } else {
                params[size_t(-1 - rowSource[size_t(r)])].name = name;
                params[size_t(-1 - rowSource[size_t(r)])].expression = expr;
            }
        }
    };
    connect(add, &QPushButton::clicked, &dialog, [&] {
        readBack();
        params.push_back({gc::nextName(list, params, gc::Kind::Fix), QStringLiteral("1"), 1.0});
        fill();
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int r = table->currentRow();
        if (r < 0 || r >= int(rowSource.size()))
            return;
        readBack();
        const int src = rowSource[size_t(r)];
        if (src >= 0)
            list.erase(list.begin() + src);
        else
            params.erase(params.begin() + (-1 - src));
        fill();
    });
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, &dialog, [&] {
        readBack();
        // Nomes válidos e sem repetir.
        std::set<QString> names;
        for (const gc::Constraint& c : list)
            if (gc::isDimensional(c.kind) && (!gc::validName(c.name) || !names.insert(c.name.toUpper()).second)) {
                QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Invalid or repeated name: %1").arg(c.name));
                return;
            }
        for (const gc::UserParam& p : params)
            if (!gc::validName(p.name) || !names.insert(p.name.toUpper()).second) {
                QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Invalid or repeated name: %1").arg(p.name));
                return;
            }
        QString error;
        if (!m_doc->setConstraints(list, params, tr("Parameters"), &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        dialog.accept();
    });
    dialog.exec();
}
