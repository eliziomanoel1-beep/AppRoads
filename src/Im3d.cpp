#include "Im3d.h"
#include "LandXml.h"

#include "Document.h"
#include "Dxf.h"
#include "LayerStandard.h"
#include "Modeler.h"
#include "Solid3D.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>

namespace im3d {

namespace {
const char* kDrawing = "desenho.dxf";
const char* kProject = "projeto.json";
QString tr(const char* s) { return QCoreApplication::translate("im3d", s); }
} // namespace

bool isIm3dPath(const QString& path)
{
    return path.endsWith(QLatin1String(".im3d"), Qt::CaseInsensitive);
}

QStringList dxfLosses(const Document& doc)
{
    QStringList out;
    if (layerstd::hasCivil(doc.civilData()))
        out << tr("civil data (alignments, profiles, surfaces from LandXML)");
    return out;
}

bool writeFile(const QString& path, const Document& doc, const QString& projectFolder, QString* error)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QZipWriter zip(&buffer);
        zip.setCompressionPolicy(QZipWriter::AutoCompress);
        QJsonObject project{{QStringLiteral("format"), QStringLiteral("InfoModel 3D")},
                            {QStringLiteral("version"), 1},
                            {QStringLiteral("drawing"), QString::fromLatin1(kDrawing)}};
        if (!projectFolder.isEmpty())
            project.insert(QStringLiteral("projectFolder"), projectFolder);
        zip.addFile(QString::fromLatin1(kProject), QJsonDocument(project).toJson());
        zip.addFile(QString::fromLatin1(kDrawing), writeDxfData(doc));
        int n = 0;
        for (const auto& [id, e] : doc.entities())
            if (e->type() == EntityType::Modeler) {
                const auto& m = static_cast<const ModelerEntity&>(*e);
                if (m.isOwnSolid())
                    zip.addFile(QStringLiteral("solidos/%1.brep").arg(++n), solid3d::currentBrep(m));
            }
        for (const auto& [name, data] : doc.civilData())
            zip.addFile(QStringLiteral("civil/") + name, data);
        zip.close();
        if (zip.status() != QZipWriter::NoError) {
            if (error)
                *error = tr("could not build the file");
            return false;
        }
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(buffer.data()) != buffer.data().size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool readFile(const QString& path, DxfDrawing& out, QString* projectFolder, QString* error)
{
    QZipReader zip(path);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        if (error)
            *error = tr("this is not an InfoModel 3D file");
        return false;
    }
    const QJsonObject project = QJsonDocument::fromJson(zip.fileData(QString::fromLatin1(kProject))).object();
    if (project.value(QStringLiteral("format")).toString() != QLatin1String("InfoModel 3D")) {
        if (error)
            *error = tr("this is not an InfoModel 3D file");
        return false;
    }
    if (project.value(QStringLiteral("version")).toInt() > 1)
        out.warnings << tr("This file was made by a newer InfoModel 3D: some data may not be shown.");
    const QByteArray dxf = zip.fileData(project.value(QStringLiteral("drawing")).toString(QString::fromLatin1(kDrawing)));
    if (dxf.isEmpty() || !readDxfData(dxf, out, error))
        return false;
    for (const QZipReader::FileInfo& fi : zip.fileInfoList())
        if (fi.isFile && fi.filePath.startsWith(QLatin1String("civil/")))
            out.tables.civil[fi.filePath.mid(6)] = zip.fileData(fi.filePath);
    layerstd::keepOldNames(out.tables.layers, out.tables.civil);
    landxml::regroup(out.entities, out.tables.civil); // objetos de civil refeitos do LandXML
    layerstd::addMissing(out.tables.layers, out.entities, &out.tables.civil);
    if (projectFolder)
        *projectFolder = project.value(QStringLiteral("projectFolder")).toString();
    return true;
}

} // namespace im3d
