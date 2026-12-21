// STEP (AP214) com a forma exata dos sólidos. O módulo de STEP do Open CASCADE é carregado só na hora
// (delay load): se faltar alguma biblioteca dele, o programa abre normalmente e só o STEP avisa.
#include "Export3D.h"

#include "Document.h"
#include "Modeler.h"
#include "Solid3D.h"

#include <QCoreApplication>
#include <QDir>

#include <BRep_Builder.hxx>
#include <BRepTools.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Interface_Static.hxx>
#include <STEPControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>

#include <sstream>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace export3d {

namespace {
QString tr(const char* s) { return QCoreApplication::translate("export3d", s); }

bool stepAvailable()
{
#ifdef Q_OS_WIN
    static int ok = -1;
    if (ok < 0) {
        HMODULE h = LoadLibraryW(L"TKDESTEP.dll");
        ok = h != nullptr;
    }
    return ok == 1;
#else
    return true;
#endif
}

int transfer(const QString& path, const Document& doc, QString* error)
{
    Interface_Static::SetCVal("xstep.cascade.unit", "M");
    Interface_Static::SetCVal("write.step.unit", "M");
    STEPControl_Writer writer;
    int n = 0;
    for (const auto& [id, e] : doc.entities()) {
        if (e->type() != EntityType::Modeler || e->space != 0)
            continue;
        const auto& m = static_cast<const ModelerEntity&>(*e);
        if (!m.isOwnSolid())
            continue;
        const QByteArray b = solid3d::currentBrep(m);
        std::istringstream in(std::string(b.constData(), size_t(b.size())));
        TopoDS_Shape shape;
        BRep_Builder builder;
        BRepTools::Read(shape, in, builder);
        if (shape.IsNull())
            continue;
        if (writer.Transfer(shape, STEPControl_AsIs) == IFSelect_RetDone)
            ++n;
    }
    if (n == 0) {
        if (error)
            *error = tr("there are no 3D solids in the Model");
        return 0;
    }
    if (writer.Write(QDir::toNativeSeparators(path).toLocal8Bit().constData()) != IFSelect_RetDone) {
        if (error)
            *error = tr("could not write the file");
        return 0;
    }
    return n;
}
} // namespace

int writeStep(const QString& path, const Document& doc, QString* error)
{
    if (!stepAvailable()) {
        if (error)
            *error = tr("the STEP module of Open CASCADE is not installed");
        return -1;
    }
    try {
        return transfer(path, doc, error);
    } catch (const Standard_Failure& f) {
        if (error)
            *error = QString::fromLatin1(f.GetMessageString());
        return 0;
    }
}

} // namespace export3d
