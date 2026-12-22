// Rótulos avulsos (ADDLABELS), tabelas (ADDTABLES) e consultas (INQUIRYTOOL) dos objetos de civil.
// Os rótulos e tabelas ficam no LandXML do desenho (CivilAnnotations.cpp) e acompanham o objeto.
#include "MainWindow.h"

#include "CivilAnnotations.h"
#include "CivilDesign.h"
#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "LandXml.h"
#include "SurfaceAnalysis.h"
#include "ToolManager.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>

#include <cmath>
#include <memory>

namespace {
QDialogButtonBox* okCancel(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}
} // namespace

void MainWindow::civAddLabels()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add Labels"));
    dlg.setMinimumWidth(440);
    auto* form = new QFormLayout(&dlg);
    auto* type = new QComboBox(&dlg);
    for (const QString& t : annotations::labelTypes())
        type->addItem(annotations::labelTypeName(t), t);
    auto* object = new QComboBox(&dlg);
    auto* style = new QComboBox(&dlg);
    form->addRow(tr("Label type:"), type);
    form->addRow(tr("Object:"), object);
    form->addRow(tr("Label style:"), style);
    form->addRow(okCancel(&dlg));
    auto refresh = [&] {
        const QString t = type->currentData().toString();
        const QString kind = annotations::objectKindOf(t);
        object->clear();
        for (const auto& [f, n] : civItemList(kind))
            object->addItem(n, f);
        object->setCurrentIndex(std::max(0, object->findData(selectedCivilFile(kind))));
        style->clear();
        style->addItems(civilstyle::names(&m_doc->civilData(), annotations::labelKindOf(t)));
        style->setCurrentIndex(std::max(0, style->findText(civilstyle::kStandard)));
    };
    connect(type, &QComboBox::currentIndexChanged, &dlg, refresh);
    refresh();
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (object->count() == 0) {
        m_commandLine->print(tr("ADDLABELS: the drawing has no object of this kind."));
        return;
    }
    annotations::Label proto;
    proto.type = type->currentData().toString();
    proto.ref = object->currentData().toString();
    proto.style = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    const QString typeName = type->currentText();
    ToolManager::CivilPick pick;
    pick.prompt = [typeName] { return tr("%1: pick the label location (Enter to finish):").arg(typeName); };
    pick.point = [this, proto](const WorldPoint& p, double) {
        const auto it = m_doc->civilData().find(annotations::kLabelsFile);
        std::vector<annotations::Label> labels = it == m_doc->civilData().end() ? std::vector<annotations::Label>{} : annotations::labelsOf(it->second);
        annotations::Label l = proto;
        l.at = p;
        labels.push_back(l);
        // Rótulo que não dá para fazer (fora da superfície...): avisa e não guarda.
        if (annotations::entities(annotations::kLabelsFile, annotations::labelsXml({l}), &m_doc->civilData()).empty()) {
            m_commandLine->print(tr("No label here: the point is outside the object."));
            return;
        }
        applyCivil({{annotations::kLabelsFile, annotations::labelsXml(labels)}}, tr("Add Labels"), false);
    };
    pick.enter = [this] { m_tools->endCivilPick(); };
    if (annotations::objectKindOf(proto.type) == QLatin1String("Alignment")) {
        // Prévia do rótulo no cursor (os de superfície ficam sem prévia: superfícies grandes).
        pick.preview = [this, proto](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
            annotations::Label l = proto;
            l.at = cursor;
            for (EntityPtr& e : annotations::entities(annotations::kLabelsFile, annotations::labelsXml({l}), &m_doc->civilData()))
                out.push_back(e);
        };
    }
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civAddTables()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add Tables"));
    dlg.setMinimumWidth(440);
    auto* form = new QFormLayout(&dlg);
    auto* type = new QComboBox(&dlg);
    for (const QString& t : annotations::tableTypes())
        type->addItem(annotations::tableTypeName(t), t);
    auto* object = new QComboBox(&dlg);
    auto* name = new QLineEdit(&dlg);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("Table")));
    style->setCurrentIndex(std::max(0, style->findText(civilstyle::kStandard)));
    form->addRow(tr("Table type:"), type);
    form->addRow(tr("Object:"), object);
    form->addRow(tr("Table name:"), name);
    form->addRow(tr("Table style:"), style);
    form->addRow(okCancel(&dlg));
    auto refresh = [&] {
        const QString kind = annotations::tableObjectKind(type->currentData().toString());
        object->clear();
        for (const auto& [f, n] : civItemList(kind))
            object->addItem(n, f);
        object->setCurrentIndex(std::max(0, object->findData(selectedCivilFile(kind))));
    };
    auto suggest = [&] {
        QStringList taken;
        for (const auto& [f, x] : m_doc->civilData())
            if (annotations::isTable(x)) {
                annotations::Table t;
                if (annotations::tableOf(x, t))
                    taken << t.name;
            }
        const QString base = annotations::tableTypeName(type->currentData().toString()) + QStringLiteral(" - ") + object->currentText();
        name->setText(taken.contains(base) ? civildesign::uniqueName(base, taken) : base);
    };
    connect(type, &QComboBox::currentIndexChanged, &dlg, [&] {
        refresh();
        suggest();
    });
    connect(object, &QComboBox::activated, &dlg, suggest);
    refresh();
    suggest();
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (object->count() == 0) {
        m_commandLine->print(tr("ADDTABLES: the drawing has no object of this kind."));
        return;
    }
    annotations::Table t;
    t.type = type->currentData().toString();
    t.ref = object->currentData().toString();
    t.name = name->text().trimmed().isEmpty() ? object->currentText() : name->text().trimmed();
    t.style = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    const QString file = annotations::tableFile(t.name);
    if (m_doc->civilData().count(file)) {
        m_commandLine->print(tr("ADDTABLES: there is already a table named \"%1\".").arg(t.name));
        return;
    }
    ToolManager::CivilPick pick;
    pick.prompt = [] { return tr("Table: pick the upper left corner:"); };
    pick.point = [this, t, file](const WorldPoint& p, double) {
        m_tools->endCivilPick();
        annotations::Table placed = t;
        placed.at = p;
        if (!applyCivil({{file, annotations::tableXml(placed)}}, tr("Add Tables"), false))
            return;
        const auto d = annotations::tableData(placed, m_doc->civilData());
        m_commandLine->print(tr("Table \"%1\" created: %n row(s). It updates when the object changes.", nullptr, int(d.rows.size())).arg(t.name));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civInquiry()
{
    static const char* const kinds[] = {
        QT_TR_NOOP("Point: surface elevation and slope"), QT_TR_NOOP("Point: station and offset from the alignments"),
        QT_TR_NOOP("Two points: distance, azimuth and grade on a surface"), QT_TR_NOOP("Three points: angle between two directions")};
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Inquiry Tool"));
    dlg.setMinimumWidth(460);
    auto* form = new QFormLayout(&dlg);
    auto* type = new QComboBox(&dlg);
    for (const char* k : kinds)
        type->addItem(tr(k));
    type->setCurrentIndex(std::clamp(m_inquiryType, 0, type->count() - 1));
    auto* surface = new QComboBox(&dlg);
    surface->addItem(tr("<none>"), QString());
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        surface->addItem(n, f);
    if (surface->count() > 1)
        surface->setCurrentIndex(std::max(1, surface->findData(selectedCivilFile(QStringLiteral("Surface")))));
    form->addRow(tr("Inquiry:"), type);
    form->addRow(tr("Surface (elevations):"), surface);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    m_inquiryType = type->currentIndex();
    const int mode = m_inquiryType;
    auto tin = std::make_shared<landxml::Tin>();
    const QString sfile = surface->currentData().toString();
    const bool hasTin = !sfile.isEmpty() && landxml::tin(m_doc->civilData().at(sfile), *tin);
    // Alinhamentos do desenho (para estaca e afastamento).
    auto paths = std::make_shared<std::vector<landxml::Path>>();
    if (mode == 1)
        for (const auto& [f, n] : civItemList(QStringLiteral("Alignment"))) {
            landxml::Path p;
            if (landxml::path(m_doc->civilData().at(f), p))
                paths->push_back(std::move(p));
        }
    auto pts = std::make_shared<std::vector<WorldPoint>>();
    const int need = mode == 2 ? 2 : mode == 3 ? 3 : 1;
    auto elevationText = [tin, hasTin](const WorldPoint& p) {
        double z = 0;
        if (!hasTin)
            return QString();
        return tin->elevation(p.x, p.y, z) ? QString::number(z, 'f', 3) : tr("outside the surface");
    };
    ToolManager::CivilPick pick;
    pick.prompt = [pts, need, mode] {
        if (mode == 3)
            return pts->empty() ? tr("Angle: vertex point (Enter to finish):") : pts->size() == 1 ? tr("Angle: first direction:") : tr("Angle: second direction:");
        if (need == 2)
            return pts->empty() ? tr("Inquiry: first point (Enter to finish):") : tr("Inquiry: second point:");
        return tr("Inquiry: pick a point (Enter to finish):");
    };
    pick.point = [this, pts, need, mode, tin, hasTin, paths, elevationText](const WorldPoint& p, double) {
        pts->push_back(p);
        if (int(pts->size()) < need)
            return;
        const std::vector<WorldPoint> q = *pts;
        pts->clear();
        if (mode == 0) {
            double z = 0;
            QString line = tr("E %1  N %2").arg(QString::number(p.x, 'f', 3), QString::number(p.y, 'f', 3));
            if (hasTin && tin->elevation(p.x, p.y, z)) {
                const double d = 0.05;
                double zx1 = z, zx0 = z, zy1 = z, zy0 = z;
                tin->elevation(p.x + d, p.y, zx1);
                tin->elevation(p.x - d, p.y, zx0);
                tin->elevation(p.x, p.y + d, zy1);
                tin->elevation(p.x, p.y - d, zy0);
                const double gx = (zx1 - zx0) / (2 * d), gy = (zy1 - zy0) / (2 * d);
                line += tr("  elevation %1  slope %2%  falls toward azimuth %3")
                            .arg(QString::number(z, 'f', 3), QString::number(std::hypot(gx, gy) * 100, 'f', 2), annotations::azimuthText(-gx, -gy));
            } else {
                line += hasTin ? tr("  (outside the surface)") : tr("  (no surface chosen)");
            }
            m_commandLine->print(line);
        } else if (mode == 1) {
            if (paths->empty())
                m_commandLine->print(tr("The drawing has no alignments."));
            for (const landxml::Path& a : *paths) {
                double sta = 0, off = 0;
                if (!a.stationOf(p, sta, off))
                    continue;
                QString line = tr("%1: station %2  offset %3 %4")
                                   .arg(a.name, civildesign::stationText(sta), QString::number(std::abs(off), 'f', 3), off >= 0 ? tr("R") : tr("L"));
                if (sta < a.staStart - 1e-6 || sta > a.staEnd() + 1e-6)
                    line += tr("  (beyond the ends)");
                else if (a.hasGrade())
                    line += tr("  grade elevation %1").arg(QString::number(a.grade(sta), 'f', 3));
                const QString z = elevationText(p);
                if (!z.isEmpty())
                    line += tr("  surface %1").arg(z);
                m_commandLine->print(line);
            }
        } else if (mode == 2) {
            const double dx = q[1].x - q[0].x, dy = q[1].y - q[0].y, dist = std::hypot(dx, dy);
            QString line = tr("Distance %1 m  azimuth %2  ΔE %3  ΔN %4")
                               .arg(QString::number(dist, 'f', 3), annotations::azimuthText(dx, dy), QString::number(dx, 'f', 3), QString::number(dy, 'f', 3));
            double z0 = 0, z1 = 0;
            if (hasTin && tin->elevation(q[0].x, q[0].y, z0) && tin->elevation(q[1].x, q[1].y, z1)) {
                line += tr("  elevations %1 → %2  Δz %3  grade %4%  3D distance %5 m")
                            .arg(QString::number(z0, 'f', 3), QString::number(z1, 'f', 3), QString::number(z1 - z0, 'f', 3),
                                 QString::number(dist > 1e-9 ? (z1 - z0) / dist * 100 : 0, 'f', 2), QString::number(std::hypot(dist, z1 - z0), 'f', 3));
            }
            m_commandLine->print(line);
        } else {
            const double a1 = std::atan2(q[1].y - q[0].y, q[1].x - q[0].x), a2 = std::atan2(q[2].y - q[0].y, q[2].x - q[0].x);
            double ang = std::abs(a2 - a1) * 180 / 3.14159265358979323846;
            if (ang > 180)
                ang = 360 - ang;
            const long long secs = std::llround(ang * 3600);
            m_commandLine->print(tr("Angle %1°%2'%3\" (%4°), deflection %5°")
                                     .arg(secs / 3600)
                                     .arg((secs / 60) % 60, 2, 10, QLatin1Char('0'))
                                     .arg(secs % 60, 2, 10, QLatin1Char('0'))
                                     .arg(QString::number(ang, 'f', 4), QString::number(180 - ang, 'f', 4)));
        }
    };
    pick.enter = [this] { m_tools->endCivilPick(); };
    pick.preview = [pts](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (!pts->empty())
            out.push_back(std::make_shared<LineEntity>(pts->front(), cursor));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}
