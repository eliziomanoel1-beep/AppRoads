// Drenagem superficial (aba Drainage): a biblioteca DNIT IPR-736 de sarjetas, valetas, meios-fios,
// descidas, entradas, caixas... e as ferramentas para desenhar, editar e listar. Veja SurfaceDrainage.h.
#include "MainWindow.h"

#include "CivilEntity.h"
#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Drainage.h"
#include "LandXml.h"
#include "SurfaceDrainage.h"
#include "SurfaceFlow.h"
#include "ToolManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

struct Dr
{
    Q_DECLARE_TR_FUNCTIONS(drainage)
};

constexpr int kCodeRole = Qt::UserRole + 1;

QColor materialColor(const QString& m)
{
    if (m == QLatin1String("grass"))
        return QColor(0x4d, 0x9a, 0x45);
    if (m == QLatin1String("stone"))
        return QColor(0x8a, 0x7f, 0x72);
    if (m == QLatin1String("soil"))
        return QColor(0xa0, 0x74, 0x48);
    if (m == QLatin1String("steel"))
        return QColor(0x4b, 0x6b, 0x8f);
    return QColor(0xb8, 0xbf, 0xc9);
}

// A seção (linear) ou a planta (por unidade) do dispositivo, em escala, com as medidas externas.
class DevicePreview : public QWidget
{
public:
    explicit DevicePreview(QWidget* parent) : QWidget(parent) { setMinimumSize(420, 260); }
    void show(const surfdrain::Device* d, bool flip)
    {
        m_device = d;
        m_flip = flip;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::white);
        if (!m_device)
            return;
        const double side = m_flip ? -1 : 1;
        struct Shape
        {
            QPainterPath path;
            QString material;
        };
        std::vector<Shape> shapes;
        for (const surfdrain::Part& part : m_device->parts) {
            QPainterPath path;
            path.setFillRule(Qt::OddEvenFill);
            auto add = [&](const std::vector<std::pair<double, double>>& pts) {
                QPolygonF poly;
                for (const auto& [x, y] : pts)
                    poly << (m_device->linear ? QPointF(x * side, -y) : QPointF(x, -y * side));
                poly << poly.front();
                path.addPolygon(poly);
            };
            if (!m_device->linear && part.profile) {
                double lo = 1e9, hi = -1e9;
                for (const auto& q : part.outline.pts) {
                    lo = std::min(lo, q.first);
                    hi = std::max(hi, q.first);
                }
                add({{lo, part.from}, {hi, part.from}, {hi, part.to}, {lo, part.to}});
            } else {
                add(part.outline.pts);
                for (const surfdrain::Ring& h : part.holes)
                    add(h.pts);
            }
            shapes.push_back({path, part.material});
        }
        QRectF box;
        for (const Shape& s : shapes)
            box |= s.path.boundingRect();
        if (box.width() <= 0 || box.height() <= 0)
            return;
        const double k = std::min((width() - 110) / box.width(), (height() - 80) / box.height());
        const QPointF c(width() / 2.0 - 15, height() / 2.0 - 12);
        auto at = [&](double x, double y) { return QPointF(c.x() + (x - box.center().x()) * k, c.y() + (y - box.center().y()) * k); };
        QTransform t;
        t.translate(c.x() - box.center().x() * k, c.y() - box.center().y() * k);
        t.scale(k, k);
        if (m_device->linear) { // nível do ponto desenhado
            p.setPen(QPen(QColor(0x8b, 0x5a, 0x2b), 1, Qt::DashLine));
            p.drawLine(QPointF(8, at(0, 0).y()), QPointF(width() - 8, at(0, 0).y()));
        }
        for (const Shape& s : shapes) {
            p.setPen(QPen(QColor(0x1f, 0x29, 0x37), 1.4));
            p.setBrush(materialColor(s.material));
            p.drawPath(t.map(s.path));
        }
        p.setPen(QPen(QColor(0xc0, 0x26, 0x26), 2));
        const QPointF o = at(0, 0);
        p.drawLine(o - QPointF(6, 0), o + QPointF(6, 0));
        p.drawLine(o - QPointF(0, 6), o + QPointF(0, 6));
        // Medidas externas (cm).
        p.setPen(QPen(QColor(0x1d, 0x4e, 0x89), 1));
        const QPointF a = at(box.left(), box.bottom()), b = at(box.right(), box.bottom()), r = at(box.right(), box.top());
        const double y = a.y() + 16, x = b.x() + 16;
        p.drawLine(QPointF(a.x(), y), QPointF(b.x(), y));
        p.drawLine(QPointF(a.x(), y - 4), QPointF(a.x(), y + 4));
        p.drawLine(QPointF(b.x(), y - 4), QPointF(b.x(), y + 4));
        p.drawText(QRectF(a.x() - 40, y + 2, b.x() - a.x() + 80, 18), Qt::AlignCenter, QString::number(std::round(box.width() * 10) / 10));
        p.drawLine(QPointF(x, r.y()), QPointF(x, b.y()));
        p.drawLine(QPointF(x - 4, r.y()), QPointF(x + 4, r.y()));
        p.drawLine(QPointF(x - 4, b.y()), QPointF(x + 4, b.y()));
        p.drawText(QRectF(x + 4, r.y(), 50, b.y() - r.y()), Qt::AlignVCenter | Qt::AlignLeft, QString::number(std::round(box.height() * 10) / 10));
        p.setPen(QColor(0x47, 0x55, 0x69));
        p.drawText(QRectF(8, 4, width() - 16, 18), Qt::AlignLeft, m_device->linear ? Dr::tr("Section (cm)") : Dr::tr("Plan (cm)"));
    }

private:
    const surfdrain::Device* m_device = nullptr;
    bool m_flip = false;
};

QString freeName(const std::map<QString, QByteArray>& civil, const QString& code)
{
    surfdrain::Drain d;
    for (int k = 1;; ++k) {
        d.name = QStringLiteral("%1 - %2").arg(code).arg(k);
        if (!civil.count(surfdrain::fileName(d)))
            return d.name;
    }
}

} // namespace

std::vector<quint64> MainWindow::selectedSurfaceDrains() const
{
    std::vector<quint64> out;
    for (quint64 id : m_doc->selection()) {
        const Entity* e = m_doc->entity(id).get();
        if (e && e->type() == EntityType::Civil && static_cast<const CivilEntity*>(e)->kind == CivilEntity::Kind::SurfaceDrain)
            out.push_back(id);
    }
    return out;
}

bool MainWindow::runSurfaceDrainageCommand(const QString& name, const QString& args)
{
    if (name == QLatin1String("SURFACEDRAINAGE") || name == QLatin1String("DRENAGEMSUPERFICIAL")) {
        surfaceDrainLibrary(args.trimmed(), 0); // args: grupo, família ou dispositivo
    } else if (name == QLatin1String("CREATECOLLECTORBOX") || name == QLatin1String("CAIXATALVEGUE")) {
        surfaceDrainLibrary(QStringLiteral("CCT A"), 0);
    } else if (name == QLatin1String("-SURFACEDRAINAGE") || name == QLatin1String("-DRENAGEMSUPERFICIAL")) {
        // Direto na linha de comando, sem a janela: -SURFACEDRAINAGE STC 100-20
        const surfdrain::Device* dev = surfdrain::device(args.trimmed());
        if (!dev) {
            m_commandLine->print(Dr::tr("-SURFACEDRAINAGE: type the device code after the command, for example STC 100-20."));
            return true;
        }
        const auto surfaces = civItemList(QStringLiteral("Surface"));
        const QString last = QSettings().value(QStringLiteral("drainage/surfaceDrainSurface")).toString();
        surfdrain::Drain d;
        d.code = dev->code;
        for (const auto& [f, n] : surfaces)
            if (d.surfaceFile.isEmpty() || f == last)
                d.surfaceFile = f;
        if (dev->linear) {
            const QSettings s;
            d.catchWidth = s.value(QStringLiteral("drainage/surfaceCatchWidth")).toDouble();
            d.runoff = s.value(QStringLiteral("drainage/surfaceRunoff")).toDouble();
            d.rainfall = s.value(QStringLiteral("drainage/surfaceRainfall")).toDouble();
        }
        drawSurfaceDrain(d);
    } else if (name == QLatin1String("EDITSURFACEDRAIN") || name == QLatin1String("EDITARDISPOSITIVO")) {
        const auto ids = selectedSurfaceDrains();
        if (ids.empty())
            m_commandLine->print(Dr::tr("EDITSURFACEDRAIN: select a surface drainage device first."));
        else
            surfaceDrainLibrary(QString(), ids.front());
    } else if (name == QLatin1String("SURFACEDRAINSIZE") || name == QLatin1String("DIMENSIONARDISPOSITIVO")) {
        sizeSurfaceDrains();
    } else if (name == QLatin1String("SURFACEDRAINSCHEDULE") || name == QLatin1String("NOTADISPOSITIVOS")) {
        civilReport(int(CivilEntity::Kind::SurfaceDrain), Dr::tr("Surface Drainage Schedule"));
    } else {
        return false;
    }
    return true;
}

// Troca os canais que não atendem pelo menor dispositivo que atende (os selecionados, ou todos).
void MainWindow::sizeSurfaceDrains()
{
    std::vector<QString> files;
    for (quint64 id : selectedSurfaceDrains())
        files.push_back(static_cast<const CivilEntity*>(m_doc->entity(id).get())->file);
    const bool all = files.empty();
    if (all)
        for (const auto& [file, xml] : m_doc->civilData())
            if (surfdrain::isSurfaceDrain(xml))
                files.push_back(file);
    std::map<QString, QByteArray> changes;
    std::set<QString> taken;
    int stuck = 0;
    for (const QString& file : files) {
        const auto it = m_doc->civilData().find(file);
        surfdrain::Drain d;
        if (it == m_doc->civilData().end() || !surfdrain::fromXml(it->second, d))
            continue;
        const surfdrain::Flow f = surfdrain::flowOf(file, d, &m_doc->civilData());
        if (!f.overflow && !f.erosion)
            continue;
        if (f.suggestion.isEmpty()) {
            ++stuck;
            m_commandLine->print(Dr::tr("%1: no device of the library meets this flow. Shorten it with an outlet along the way.").arg(d.name));
            continue;
        }
        const QString old = d.name;
        const bool automatic = d.name.startsWith(d.code + QStringLiteral(" - "));
        d.code = f.suggestion;
        if (automatic)
            for (int k = 1;; ++k) {
                d.name = QStringLiteral("%1 - %2").arg(d.code).arg(k);
                if (!m_doc->civilData().count(surfdrain::fileName(d)) && !taken.count(surfdrain::fileName(d)))
                    break;
            }
        const QString to = surfdrain::fileName(d);
        taken.insert(to);
        if (to != file)
            changes[file] = QByteArray();
        changes[to] = civilstyle::carry(it->second, surfdrain::toXml(d));
        m_commandLine->print(Dr::tr("%1 replaced by %2.").arg(old, d.name));
    }
    if (!changes.empty())
        applyCivil(changes, Dr::tr("Size Surface Drainage Devices"), false);
    else if (!stuck)
        m_commandLine->print(all ? Dr::tr("SURFACEDRAINSIZE: every device with a given flow already meets it.")
                                 : Dr::tr("SURFACEDRAINSIZE: the selected devices need no change. Clear the selection to check all of them."));
}

// A biblioteca: escolher o dispositivo e desenhar; com editId, as propriedades do objeto (e os vértices).
void MainWindow::surfaceDrainLibrary(const QString& start, quint64 editId)
{
    const auto& devices = surfdrain::catalog();
    if (devices.empty()) {
        m_commandLine->print(Dr::tr("SURFACEDRAINAGE: the DNIT surface drainage library was not found in the program."));
        return;
    }
    surfdrain::Drain edit;
    QString oldFile;
    if (editId) {
        const auto* e = dynamic_cast<const CivilEntity*>(m_doc->entity(editId).get());
        if (!e || !surfdrain::fromXml(e->source, edit)) {
            m_commandLine->print(Dr::tr("EDITSURFACEDRAIN: the device data was not found in the drawing."));
            return;
        }
        oldFile = e->file;
    }
    QSettings settings;
    QDialog dlg(this);
    dlg.setWindowTitle(editId ? Dr::tr("Edit Surface Drainage Device") : Dr::tr("Surface Drainage - DNIT IPR-736 Library"));
    dlg.resize(1180, 720);
    auto* tree = new QTreeWidget;
    tree->setMinimumWidth(520); // cabe o nome da família
    tree->setHeaderLabels({Dr::tr("Device"), Dr::tr("Drawing")});
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto* filter = new QLineEdit;
    filter->setPlaceholderText(Dr::tr("Search (code or name)"));
    filter->setClearButtonEnabled(true);
    std::map<QString, QTreeWidgetItem*> groups, families;
    QTreeWidgetItem* first = nullptr;
    const QString wanted = editId ? edit.code : start.isEmpty() ? settings.value(QStringLiteral("drainage/surfaceDevice")).toString() : start;
    for (const surfdrain::Device& d : devices) {
        QTreeWidgetItem*& g = groups[d.group];
        if (!g)
            g = new QTreeWidgetItem(tree, {d.group});
        QTreeWidgetItem*& f = families[d.group + QLatin1Char('|') + d.family];
        if (!f)
            f = new QTreeWidgetItem(g, {QStringLiteral("%1 - %2").arg(d.family, d.familyName)});
        auto* it = new QTreeWidgetItem(f, {d.code, d.drawing});
        it->setData(0, kCodeRole, d.code);
        const bool match = d.code.compare(wanted, Qt::CaseInsensitive) == 0 || d.family.compare(wanted, Qt::CaseInsensitive) == 0
                           || d.group.compare(wanted, Qt::CaseInsensitive) == 0;
        if (!first && match)
            first = it;
    }
    if (!first)
        first = tree->topLevelItem(0)->child(0)->child(0);

    auto* preview = new DevicePreview(&dlg);
    auto* title = new QLabel;
    title->setWordWrap(true);
    auto* data = new QTableWidget(0, 2);
    data->setHorizontalHeaderLabels({Dr::tr("Item"), Dr::tr("Value")});
    data->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    data->verticalHeader()->hide();
    data->setEditTriggers(QAbstractItemView::NoEditTriggers);

    auto* form = new QFormLayout;
    auto* nameEdit = new QLineEdit(edit.name);
    auto* surface = new QComboBox;
    surface->addItem(Dr::tr("None (elevation of the points)"), QString());
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        surface->addItem(n, f);
    if (editId)
        surface->setCurrentIndex(std::max(0, surface->findData(edit.surfaceFile)));
    else if (const int last = surface->findData(settings.value(QStringLiteral("drainage/surfaceDrainSurface")).toString()); last > 0)
        surface->setCurrentIndex(last);
    else if (surface->count() > 1)
        surface->setCurrentIndex(1);
    auto spin = [](double lo, double hi, int decimals, double value) {
        auto* s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(decimals);
        s->setValue(value);
        s->setSuffix(QStringLiteral(" m"));
        return s;
    };
    auto* depth = spin(-50, 50, 3, edit.depth);
    auto* sampling = spin(0, 1000, 2, edit.sampling);
    sampling->setSpecialValueText(Dr::tr("only at the vertices"));
    auto* flip = new QCheckBox(Dr::tr("Mirror the section (left / right)"));
    flip->setChecked(edit.flip);
    if (editId)
        form->addRow(Dr::tr("Name:"), nameEdit);
    form->addRow(Dr::tr("Surface for the elevations:"), surface);
    form->addRow(Dr::tr("Depth below the surface:"), depth);
    form->addRow(Dr::tr("Follow the surface every:"), sampling);
    form->addRow(QString(), flip);
    // Água que chega ao longo do canal: com isso o objeto confere a própria capacidade (IPR-724).
    auto value = [&](double v, const char* key, double hi, int decimals, const QString& suffix) {
        auto* s = spin(0, hi, decimals, editId ? v : settings.value(QLatin1String(key)).toDouble());
        s->setSuffix(suffix);
        s->setSpecialValueText(Dr::tr("not given"));
        return s;
    };
    auto* width = value(edit.catchWidth, "drainage/surfaceCatchWidth", 10000, 2, QStringLiteral(" m"));
    auto* runoff = value(edit.runoff, "drainage/surfaceRunoff", 1, 2, QString());
    auto* rainfall = value(edit.rainfall, "drainage/surfaceRainfall", 1000, 1, QStringLiteral(" mm/h"));
    auto* extra = spin(0, 1000, 4, edit.extraFlow);
    extra->setSuffix(QStringLiteral(" m³/s"));
    auto pair = [](QWidget* a, const QString& between, QWidget* b) {
        auto* l = new QHBoxLayout;
        l->addWidget(a, 1);
        l->addWidget(new QLabel(between));
        l->addWidget(b, 1);
        return l;
    };
    form->addRow(Dr::tr("Contributing width:"), pair(width, Dr::tr("Runoff coefficient:"), runoff));
    form->addRow(Dr::tr("Rainfall intensity:"), pair(rainfall, Dr::tr("Extra flow:"), extra));

    // Vértices (só ao editar): coordenadas e cota; cota digitada não segue mais a superfície.
    QTableWidget* verts = nullptr;
    if (editId) {
        verts = new QTableWidget(int(edit.points.size()), 4);
        verts->setHorizontalHeaderLabels({Dr::tr("Easting"), Dr::tr("Northing"), Dr::tr("Elevation"), Dr::tr("Fixed elevation")});
        verts->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        const auto it = m_doc->civilData().find(edit.surfaceFile);
        const landxml::Tin* tin = it != m_doc->civilData().end() ? drainage::tinOf(it->first, it->second) : nullptr;
        for (int r = 0; r < verts->rowCount(); ++r) {
            surfdrain::Vertex& v = edit.points[size_t(r)];
            double z = 0;
            if (!v.fixedZ && tin && tin->elevation(v.p.x, v.p.y, z))
                v.z = z - edit.depth;
            verts->setItem(r, 0, new QTableWidgetItem(QString::number(v.p.x, 'f', 3)));
            verts->setItem(r, 1, new QTableWidgetItem(QString::number(v.p.y, 'f', 3)));
            verts->setItem(r, 2, new QTableWidgetItem(QString::number(v.z, 'f', 3)));
            auto* fixed = new QTableWidgetItem;
            fixed->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            fixed->setCheckState(v.fixedZ ? Qt::Checked : Qt::Unchecked);
            verts->setItem(r, 3, fixed);
        }
        QObject::connect(verts, &QTableWidget::itemChanged, &dlg, [verts](QTableWidgetItem* i) {
            if (i->column() == 2)
                verts->item(i->row(), 3)->setCheckState(Qt::Checked);
        });
    }

    auto* buttons = new QDialogButtonBox;
    int mode = 0; // 1 desenhar (ou salvar), 2 a partir de um objeto
    QPushButton* go = buttons->addButton(editId ? Dr::tr("OK") : Dr::tr("Draw now"), QDialogButtonBox::AcceptRole);
    go->setDefault(true);
    QPushButton* object = editId ? nullptr : buttons->addButton(Dr::tr("From polyline"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(go, &QPushButton::clicked, &dlg, [&] { mode = 1; dlg.accept(); });
    if (object)
        connect(object, &QPushButton::clicked, &dlg, [&] { mode = 2; dlg.accept(); });

    const surfdrain::Device* current = nullptr;
    auto refresh = [&] {
        QTreeWidgetItem* it = tree->currentItem();
        const surfdrain::Device* d = it ? surfdrain::device(it->data(0, kCodeRole).toString()) : nullptr;
        // Ao editar, não troca um dispositivo linear por um pontual (nem o contrário).
        const surfdrain::Device* before = editId ? surfdrain::device(edit.code) : nullptr;
        current = d && before && d->linear != before->linear ? nullptr : d;
        go->setEnabled(current);
        if (object)
            object->setEnabled(current && current->linear);
        if (!d)
            return;
        preview->show(d, flip->isChecked());
        title->setText(QStringLiteral("<b>%1</b> - %2<br>%3 %4%5").arg(d->code.toHtmlEscaped(), d->familyName.toHtmlEscaped(), Dr::tr("Album drawing").toHtmlEscaped(),
                                                                       d->drawing.toHtmlEscaped(),
                                                                       d->note.isEmpty() ? QString() : QStringLiteral("<br><i>%1</i>").arg(d->note.toHtmlEscaped())));
        data->setRowCount(0);
        auto row = [&](const QString& a, const QString& b) {
            const int r = data->rowCount();
            data->insertRow(r);
            data->setItem(r, 0, new QTableWidgetItem(a));
            data->setItem(r, 1, new QTableWidgetItem(b));
        };
        for (const auto& [k, v] : d->dims)
            row(QStringLiteral("%1 (cm)").arg(k), QString::number(v));
        for (const auto& [k, v] : d->quantities)
            row(d->linear ? Dr::tr("%1 per metre").arg(k) : Dr::tr("%1 per unit").arg(k), QString::number(v));
        for (QWidget* w : {width, runoff, rainfall})
            w->setEnabled(d->linear);
        sampling->setEnabled(d->linear && !surface->currentData().toString().isEmpty());
    };
    connect(tree, &QTreeWidget::currentItemChanged, &dlg, refresh);
    connect(flip, &QCheckBox::toggled, &dlg, refresh);
    connect(surface, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(filter, &QLineEdit::textChanged, &dlg, [&](const QString& t) {
        for (auto& [gk, g] : groups) {
            bool anyG = false;
            for (int i = 0; i < g->childCount(); ++i) {
                QTreeWidgetItem* f = g->child(i);
                const bool fam = f->text(0).contains(t, Qt::CaseInsensitive);
                bool any = false;
                for (int j = 0; j < f->childCount(); ++j) {
                    const bool on = fam || f->child(j)->text(0).contains(t, Qt::CaseInsensitive);
                    f->child(j)->setHidden(!on);
                    any = any || on;
                }
                f->setHidden(!any);
                f->setExpanded(any && !t.isEmpty());
                anyG = anyG || any;
            }
            g->setHidden(!anyG);
            g->setExpanded(anyG);
        }
    });

    auto* left = new QVBoxLayout;
    left->addWidget(filter);
    left->addWidget(tree, 1);
    auto* right = new QVBoxLayout;
    right->addWidget(title);
    right->addWidget(preview, 3);
    right->addWidget(data, 2);
    right->addLayout(form);
    if (verts)
        right->addWidget(verts, 2);
    right->addWidget(buttons);
    auto* lay = new QHBoxLayout(&dlg);
    lay->addLayout(left, 2);
    lay->addLayout(right, 3);
    tree->setCurrentItem(first);
    tree->scrollToItem(first);
    refresh();
    if (dlg.exec() != QDialog::Accepted || !current || !mode)
        return;

    surfdrain::Drain d = edit;
    d.code = current->code;
    d.surfaceFile = surface->currentData().toString();
    d.depth = depth->value();
    d.sampling = sampling->value();
    d.flip = flip->isChecked();
    d.catchWidth = width->value();
    d.runoff = runoff->value();
    d.rainfall = rainfall->value();
    d.extraFlow = extra->value();
    if (editId) {
        for (int r = 0; r < verts->rowCount(); ++r) {
            bool a = false, b = false, c = false;
            surfdrain::Vertex v;
            v.p = {verts->item(r, 0)->text().toDouble(&a), verts->item(r, 1)->text().toDouble(&b)};
            v.z = verts->item(r, 2)->text().toDouble(&c);
            v.fixedZ = verts->item(r, 3)->checkState() == Qt::Checked;
            if (!a || !b || !c) {
                QMessageBox::warning(this, dlg.windowTitle(), Dr::tr("Vertex %1 has an invalid number. Nothing was changed.").arg(r + 1));
                return;
            }
            d.points[size_t(r)] = v;
        }
        // Nome automático acompanha a troca de dispositivo.
        d.name = nameEdit->text().trimmed().isEmpty() ? edit.name : nameEdit->text().trimmed();
        if (d.name == edit.name && d.code != edit.code && edit.name.startsWith(edit.code + QStringLiteral(" - ")))
            d.name = freeName(m_doc->civilData(), d.code);
        saveSurfaceDrain(d, oldFile, Dr::tr("Edit Surface Drainage Device"));
        return;
    }
    settings.setValue(QStringLiteral("drainage/surfaceDevice"), d.code);
    settings.setValue(QStringLiteral("drainage/surfaceDrainSurface"), d.surfaceFile);
    if (current->linear) {
        settings.setValue(QStringLiteral("drainage/surfaceCatchWidth"), d.catchWidth);
        settings.setValue(QStringLiteral("drainage/surfaceRunoff"), d.runoff);
        settings.setValue(QStringLiteral("drainage/surfaceRainfall"), d.rainfall);
    }
    d.points.clear();
    if (mode == 2)
        surfaceDrainFromObject(d);
    else
        drawSurfaceDrain(d);
}

void MainWindow::saveSurfaceDrain(const surfdrain::Drain& drain, const QString& oldFile, const QString& what)
{
    surfdrain::Drain d = drain;
    if (d.name.isEmpty())
        d.name = freeName(m_doc->civilData(), d.code);
    const QString base = d.name;
    for (int k = 2; m_doc->civilData().count(surfdrain::fileName(d)) && surfdrain::fileName(d) != oldFile; ++k)
        d.name = QStringLiteral("%1 (%2)").arg(base).arg(k);
    const QString file = surfdrain::fileName(d);
    QByteArray xml = surfdrain::toXml(d);
    std::map<QString, QByteArray> changes;
    if (const auto old = m_doc->civilData().find(oldFile); old != m_doc->civilData().end()) {
        xml = civilstyle::carry(old->second, xml); // o estilo e o label do objeto continuam
        if (oldFile != file)
            changes[oldFile] = QByteArray();
    }
    changes[file] = xml;
    // O que estava encostado neste dispositivo vai junto.
    if (surfdrain::Drain before; m_doc->civilData().count(oldFile) && surfdrain::fromXml(m_doc->civilData().at(oldFile), before))
        for (const auto& [f, moved] : surfdrain::follow(oldFile, before, d, m_doc->civilData()))
            changes[f] = civilstyle::carry(m_doc->civilData().at(f), surfdrain::toXml(moved));
    applyCivil(changes, what, false);
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities())
        if (landxml::fileOfTag(e->xinfo) == file)
            ids.push_back(id);
    m_doc->clearSelection();
    m_doc->select(ids);
    const surfdrain::Device* dev = surfdrain::device(d.code);
    if (dev && !dev->linear) {
        m_commandLine->print(Dr::tr("%1 placed.").arg(d.name));
        return;
    }
    const auto it = m_doc->civilData().find(d.surfaceFile);
    const surfdrain::Measure m = surfdrain::measure(d, it != m_doc->civilData().end() ? drainage::tinOf(it->first, it->second) : nullptr);
    m_commandLine->print(Dr::tr("%1: L = %2 m, i = %3%").arg(d.name, QString::number(m.length, 'f', 2), QString::number(std::abs(m.grade), 'f', 2)));
    if (m.lowPoints > 0)
        m_commandLine->print(Dr::tr("%1: %2 low point(s) along the way, where the water stops. Check the elevations or place an outlet there.").arg(d.name).arg(m.lowPoints));
}

bool MainWindow::surfaceDrainGripCommit(quint64 id, const EntityPtr& result)
{
    const auto* e = dynamic_cast<const CivilEntity*>(result.get());
    surfdrain::Drain d;
    if (!e || e->kind != CivilEntity::Kind::SurfaceDrain || !surfdrain::fromXml(e->source, d))
        return false;
    const auto* old = dynamic_cast<const CivilEntity*>(m_doc->entity(id).get());
    saveSurfaceDrain(d, old ? old->file : QString(), Dr::tr("Grip edit"));
    return true;
}

// Dispositivo apagado: os dados saem junto, e os vizinhos deixam de receber a água dele.
void MainWindow::surfaceDrainsErased(const std::vector<EntityPtr>& erased)
{
    std::map<QString, QByteArray> changes;
    for (const EntityPtr& e : erased)
        if (const auto* c = dynamic_cast<const CivilEntity*>(e.get()); c && c->kind == CivilEntity::Kind::SurfaceDrain && !c->file.isEmpty())
            changes[c->file] = QByteArray();
    if (changes.empty())
        return;
    for (const auto& [id, e] : m_doc->entities())
        if (const auto* c = dynamic_cast<const CivilEntity*>(e.get()))
            changes.erase(c->file); // ainda há outra cópia dele no desenho
    if (!changes.empty())
        applyCivil(changes, Dr::tr("Erase Surface Drainage Device"), false);
}

// Desenho ponto a ponto, como um alinhamento (ou ponto e direção), com o dispositivo aparecendo no cursor.
void MainWindow::drawSurfaceDrain(const surfdrain::Drain& start)
{
    const surfdrain::Device* dev = surfdrain::device(start.code);
    if (!dev)
        return;
    const bool linear = dev->linear;
    auto d = std::make_shared<surfdrain::Drain>(start);
    d->name = freeName(m_doc->civilData(), d->code);
    const QString what = Dr::tr("Create Surface Drainage Device");
    auto finish = [this, d, what] {
        m_tools->endCivilPick();
        saveSurfaceDrain(*d, QString(), what);
    };
    ToolManager::CivilPick pick;
    pick.prompt = [d, linear] {
        if (!linear)
            return d->points.empty() ? Dr::tr("%1 - specify the position:").arg(d->code) : Dr::tr("Specify the flow direction:");
        if (d->points.empty())
            return Dr::tr("%1 - specify the start point:").arg(d->code);
        return d->points.size() < 2 ? Dr::tr("Specify the next point or [Undo]:") : Dr::tr("Specify the next point or [Undo] (Enter = finish):");
    };
    pick.point = [this, d, linear, finish](const WorldPoint& p, double z) {
        if (!d->points.empty() && std::hypot(p.x - d->points.back().p.x, p.y - d->points.back().p.y) < 1e-3)
            return; // o mesmo ponto
        // Perto da saída de outro dispositivo: encaixa nela.
        const double reach = std::clamp(12 / m_view->pixelsPerMeter(), 0.25, 1.0);
        const auto near = surfdrain::nearestPort(p, reach, m_doc->civilData(), !linear);
        if (near && !linear && d->points.empty()) {
            surfdrain::attach(*d, near->port);
            m_commandLine->print(Dr::tr("Connected to %1: position and direction follow its flow.").arg(near->name));
            finish();
            return;
        }
        if (near && linear && (d->points.empty() || std::hypot(near->port.p.x - d->points.back().p.x, near->port.p.y - d->points.back().p.y) > 0.01)) {
            const surfdrain::Device* dev = surfdrain::device(d->code);
            const double fall = near->port.invert && dev ? dev->invertZ / 100 : 0.0; // fundo com fundo
            d->points.push_back({near->port.p, near->port.z - fall, near->port.invert});
            m_commandLine->print(Dr::tr("Connected to %1.").arg(near->name));
            return;
        }
        if (!linear && !d->points.empty()) {
            d->direction = std::atan2(p.y - d->points.front().p.y, p.x - d->points.front().p.x);
            finish();
            return;
        }
        d->points.push_back({p, z, false});
    };
    pick.text = [d](const QString& t) {
        const QString u = t.trimmed().toUpper();
        if (u != QLatin1String("U") && u != QLatin1String("UNDO") && u != QLatin1String("D") && u != QLatin1String("DESFAZER"))
            return false;
        if (!d->points.empty())
            d->points.pop_back();
        return true;
    };
    pick.enter = [this, d, linear, finish] {
        if (linear ? d->points.size() >= 2 : !d->points.empty())
            finish();
        else
            m_tools->endCivilPick();
    };
    pick.preview = [this, d, linear](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        surfdrain::Drain t = *d;
        t.sampling = 0; // prévia leve
        if (linear || t.points.empty()) {
            if (t.points.empty() || std::hypot(cursor.x - t.points.back().p.x, cursor.y - t.points.back().p.y) > 1e-3)
                t.points.push_back({cursor, t.points.empty() ? 0.0 : t.points.back().z, false});
        } else {
            t.direction = std::atan2(cursor.y - t.points.front().p.y, cursor.x - t.points.front().p.x);
        }
        for (const EntityPtr& e : surfdrain::entities(surfdrain::fileName(t), surfdrain::toXml(t), &m_doc->civilData(), false))
            out.push_back(e);
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::surfaceDrainFromObject(const surfdrain::Drain& start)
{
    auto use = [this, start](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        surfdrain::Drain d = start;
        if (e && e->type() == EntityType::Line) {
            const auto& l = static_cast<const LineEntity&>(*e);
            d.points = {{l.start, l.elevation, false}, {l.end, l.endZ, false}};
        } else if (e && e->type() == EntityType::Polyline) {
            const auto& src = static_cast<const PolylineEntity&>(*e);
            const PolylineEntity pl = src.hasArcs() ? src.flattened() : src;
            for (size_t i = 0; i < pl.points.size(); ++i)
                d.points.push_back({pl.points[i], pl.vertexZ(i), false});
            if (pl.closed && !d.points.empty())
                d.points.push_back(d.points.front());
        } else if (const auto* c = dynamic_cast<const CivilEntity*>(e.get()); c && c->kind == CivilEntity::Kind::Alignment) {
            const auto it = m_doc->civilData().find(c->file);
            const landxml::Path* path = it != m_doc->civilData().end() ? drainage::pathOf(it->first, it->second) : nullptr;
            if (path)
                for (size_t i = 0; i < path->pts.size(); ++i)
                    d.points.push_back({path->pts[i], path->hasGrade() ? path->grade(path->staStart + path->cum[i] / path->scale) : 0.0, false});
        }
        if (d.points.size() < 2) {
            m_commandLine->print(Dr::tr("Select a line, a polyline or an alignment."));
            return;
        }
        saveSurfaceDrain(d, QString(), Dr::tr("Create Surface Drainage Device"));
    };
    if (m_doc->selection().size() == 1) {
        use(*m_doc->selection().begin());
        return;
    }
    showDrawing();
    m_tools->startPickObject(Dr::tr("Select the line, polyline or alignment of the %1:").arg(start.code), use);
}
