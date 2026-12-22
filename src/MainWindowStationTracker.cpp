// Station Tracker: com o cursor no desenho, mostra a estaca e o afastamento do cursor em relação
// aos alinhamentos (os mais próximos, ou só o escolhido), a cota das superfícies sob o cursor e,
// dentro de uma vista de perfil, a estaca e a cota do cursor com a cota do greide naquela estaca.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "LandXml.h"

#include <QLabel>

#include <algorithm>
#include <cmath>

struct StationTrackerCache
{
    struct Align
    {
        QString file;
        landxml::Path path;
    };
    struct Surface
    {
        landxml::Tin tin;
    };
    struct View
    {
        civildesign::ProfileView view;
        QString alignment;
        landxml::Path path;
    };
    std::map<QString, std::pair<const char*, qsizetype>> keys; // arquivo -> (dados, tamanho): refaz se mudou
    std::vector<Align> aligns;
    std::vector<Surface> surfaces;
    std::vector<View> views;
};

namespace {
bool sameKeys(const StationTrackerCache& c, const std::map<QString, QByteArray>& civil)
{
    if (c.keys.size() != civil.size())
        return false;
    for (const auto& [file, xml] : civil) {
        const auto it = c.keys.find(file);
        if (it == c.keys.end() || it->second.first != xml.constData() || it->second.second != xml.size())
            return false;
    }
    return true;
}
} // namespace

void MainWindow::civStationTracker(const QString& arg)
{
    const QString a = arg.trimmed().toUpper();
    int mode = m_stationTracker == 0 ? 1 : 0; // sem opção: liga/desliga
    if (a == QLatin1String("ALL") || a == QLatin1String("TODOS") || a == QLatin1String("ON"))
        mode = 1;
    else if (a == QLatin1String("SELECTED") || a == QLatin1String("SELECIONADO") || a == QLatin1String("CURRENT"))
        mode = 2;
    else if (a == QLatin1String("OFF") || a == QLatin1String("DESLIGAR"))
        mode = 0;
    if (mode == 2) {
        m_trackerAlignment = selectedCivilFile(QStringLiteral("Alignment"));
        if (m_trackerAlignment.isEmpty()) {
            m_commandLine->print(tr("STATIONTRACKER: select an alignment first, or use the option All."));
            return;
        }
    }
    m_stationTracker = mode;
    m_trackerCache.reset();
    if (m_trackerLabel)
        m_trackerLabel->hide();
    m_commandLine->print(mode == 0   ? tr("Station Tracker off.")
                         : mode == 1 ? tr("Station Tracker on: all alignments. STATIONTRACKER again turns it off; options All, Selected, Off.")
                                     : tr("Station Tracker on: selected alignment only."));
}

void MainWindow::updateStationTracker(double east, double north)
{
    if (m_stationTracker == 0 || !m_view || (m_doc->currentSpace() != 0 && !m_doc->activeViewport())) {
        if (m_trackerLabel)
            m_trackerLabel->hide();
        return;
    }
    const auto& civil = m_doc->civilData();
    if (!m_trackerCache || !sameKeys(*m_trackerCache, civil)) {
        auto c = std::make_shared<StationTrackerCache>();
        for (const auto& [file, xml] : civil) {
            c->keys[file] = {xml.constData(), xml.size()};
            if (civildesign::isProfileView(xml)) {
                StationTrackerCache::View v;
                if (civildesign::profileViewOf(xml, v.view)) {
                    const auto al = civil.find(v.view.alignmentFile);
                    if (al != civil.end()) {
                        landxml::path(al->second, v.path);
                        landxml::kindOf(al->second, &v.alignment);
                    }
                    c->views.push_back(std::move(v));
                }
                continue;
            }
            const QString kind = landxml::kindOf(xml);
            if (kind == QLatin1String("Alignments")) {
                StationTrackerCache::Align al{file, {}};
                if (landxml::path(xml, al.path) && al.path.pts.size() >= 2)
                    c->aligns.push_back(std::move(al));
            } else if (kind == QLatin1String("Surfaces")) {
                StationTrackerCache::Surface s;
                if (landxml::tin(xml, s.tin) && !s.tin.t.empty())
                    c->surfaces.push_back(std::move(s));
            }
        }
        m_trackerCache = c;
    }
    const WorldPoint p{east, north};
    QStringList lines;
    // Dentro de uma vista de perfil: estaca e cota do cursor.
    for (const auto& v : m_trackerCache->views) {
        const civildesign::ProfileView& pv = v.view;
        const WorldPoint lo = civildesign::viewPoint(pv, pv.staStart, pv.zBase), hi = civildesign::viewPoint(pv, pv.staEnd, pv.zTop);
        if (p.x < lo.x || p.x > hi.x || p.y < lo.y || p.y > hi.y)
            continue;
        const double sta = civildesign::viewStation(pv, p), z = civildesign::viewElevation(pv, p);
        lines << QStringLiteral("<b>%1</b>").arg(pv.name.toHtmlEscaped());
        lines << tr("Station %1   Elevation %2").arg(civildesign::stationText(sta), QString::number(z, 'f', 3));
        if (v.path.hasGrade()) {
            const double g = v.path.grade(sta);
            lines << tr("Grade %1   (%2 %3)").arg(QString::number(g, 'f', 3), z >= g ? tr("above") : tr("below"),
                                                QString::number(std::abs(z - g), 'f', 3));
        }
        break;
    }
    // Alinhamentos: os mais próximos (até 3) dentro de 300 pixels, ou o escolhido.
    struct Hit
    {
        const StationTrackerCache::Align* a;
        double sta, off;
    };
    std::vector<Hit> hits;
    const double reach = 300.0 / std::max(1e-9, m_view->pixelsPerMeter());
    for (const auto& al : m_trackerCache->aligns) {
        if (m_stationTracker == 2 && al.file != m_trackerAlignment)
            continue;
        double sta = 0, off = 0;
        if (!al.path.stationOf(p, sta, off))
            continue;
        const bool outside = sta <= al.path.staStart + 1e-6 || sta >= al.path.staEnd() - 1e-6;
        if (outside && m_stationTracker != 2)
            continue;
        if (std::abs(off) > reach && m_stationTracker != 2)
            continue;
        hits.push_back({&al, sta, off});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return std::abs(a.off) < std::abs(b.off); });
    if (hits.size() > 3)
        hits.resize(3);
    for (const Hit& h : hits) {
        lines << QStringLiteral("<b>%1</b>").arg(h.a->path.name.toHtmlEscaped());
        QString line = tr("Station %1   Offset %2 %3")
                           .arg(civildesign::stationText(h.sta), QString::number(std::abs(h.off), 'f', 3),
                                std::abs(h.off) < 0.0005 ? QString() : h.off > 0 ? tr("R") : tr("L"));
        if (h.a->path.hasGrade())
            line += tr("   Grade %1").arg(QString::number(h.a->path.grade(h.sta), 'f', 3));
        lines << line;
    }
    // Superfícies sob o cursor (até 3).
    int n = 0;
    for (const auto& s : m_trackerCache->surfaces) {
        double z = 0;
        if (!s.tin.elevation(p.x, p.y, z))
            continue;
        lines << tr("%1: elevation %2").arg(s.tin.name.toHtmlEscaped(), QString::number(z, 'f', 3));
        if (++n == 3)
            break;
    }
    if (lines.isEmpty()) {
        if (m_trackerLabel)
            m_trackerLabel->hide();
        return;
    }
    if (!m_trackerLabel) {
        m_trackerLabel = new QLabel(m_view);
        m_trackerLabel->setObjectName(QStringLiteral("stationTracker"));
        m_trackerLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_trackerLabel->setStyleSheet(QStringLiteral("QLabel#stationTracker{background:rgba(15,23,42,215);color:#e2e8f0;"
                                                     "border:1px solid #2bc46a;border-radius:4px;padding:4px 6px;}"));
    }
    if (m_trackerLabel->parentWidget() != m_view)
        m_trackerLabel->setParent(m_view);
    m_trackerLabel->setText(lines.join(QStringLiteral("<br>")));
    m_trackerLabel->adjustSize();
    QPoint at = m_view->worldToScreen(p).toPoint() + QPoint(22, 22);
    if (at.x() + m_trackerLabel->width() > m_view->width())
        at.setX(at.x() - m_trackerLabel->width() - 44);
    if (at.y() + m_trackerLabel->height() > m_view->height())
        at.setY(at.y() - m_trackerLabel->height() - 44);
    m_trackerLabel->move(at);
    m_trackerLabel->show();
    m_trackerLabel->raise();
}
