using System;
using System.Collections.Generic;
using System.Collections.Specialized;
using System.Linq;
using System.Runtime.CompilerServices;
using Autodesk.Aec.PropertyData;
using Autodesk.Aec.PropertyData.DatabaseServices;
using Autodesk.AutoCAD.DatabaseServices;
using Autodesk.AutoCAD.Geometry;
using InfoModel3D.Core;
using Cylinder = InfoModel3D.Core.Cylinder;
using DataType = Autodesk.Aec.PropertyData.DataType;

namespace InfoModel3D.Civil3D
{
    /// <summary>
    /// Bueiro no DWG: um bloco só por bueiro, com os sólidos dentro, a marca do InfoModel (volta ao exportar) e os dados
    /// num Property Set (aba Extended Data da janela de propriedades).
    /// </summary>
    static class CulvertDrawer
    {
        const string SetName = "InfoModel 3D Culvert";

        static Point3d Pt(P3 p) { return new Point3d(p.X, p.Y, p.Z); }
        static Vector3d Vec(P3 p) { return new Vector3d(p.X, p.Y, p.Z); }

        /// <summary>Cria o bueiro no espaço do modelo; body e head são os layers do corpo e das bocas.</summary>
        public static ObjectId Draw(Transaction tr, Database db, string file, Culvert c, ObjectId body, ObjectId head)
        {
            var block = new BlockTableRecord { Units = UnitsValue.Meters, Explodable = true };
            var table = (BlockTable)tr.GetObject(db.BlockTableId, OpenMode.ForWrite);
            string name = DxfTools.CulvertBlock + SymbolUtilityServices.RepairSymbolName(string.IsNullOrEmpty(c.Name) ? c.Code : c.Name, false), free = name;
            for (int n = 2; table.Has(free); ++n)
                free = name + " (" + n + ")";
            block.Name = free;
            var id = table.Add(block);
            tr.AddNewlyCreatedDBObject(block, true);
            // Perto da origem: longe dela (coordenadas UTM) o modelador de sólidos perde precisão.
            foreach (var p in c.Parts())
            {
                var s = Solid(p);
                s.SetDatabaseDefaults(db);
                s.LayerId = p.Head ? head : body;
                block.AppendEntity(s);
                tr.AddNewlyCreatedDBObject(s, true);
            }
            var r = new BlockReference(Pt(c.Origin), id);
            r.SetDatabaseDefaults(db);
            r.LayerId = body;
            ((BlockTableRecord)tr.GetObject(SymbolUtilityServices.GetBlockModelSpaceId(db), OpenMode.ForWrite)).AppendEntity(r);
            tr.AddNewlyCreatedDBObject(r, true);
            Civil.SetTag(tr, db, r, file, c.Name);
            return r.ObjectId;
        }

        /// <summary>Apaga uma entidade; se é um bueiro nosso e a única cópia, apaga também a definição do bloco.</summary>
        public static void Erase(Transaction tr, Autodesk.AutoCAD.DatabaseServices.Entity e)
        {
            var r = e as BlockReference;
            if (r != null)
            {
                var block = (BlockTableRecord)tr.GetObject(r.BlockTableRecord, OpenMode.ForRead);
                bool only = block.Name.StartsWith(DxfTools.CulvertBlock, StringComparison.OrdinalIgnoreCase) && block.GetBlockReferenceIds(true, false).Count <= 1;
                e.Erase();
                if (only)
                {
                    block.UpgradeOpen();
                    block.Erase();
                }
            }
            else
                e.Erase();
        }

        static Solid3d Solid(CulvertPart p)
        {
            Solid3d s;
            if (p.Outer != null)
            {
                s = Bar(p.Outer, 0);
                Subtract(s, Bar(p.Inner, 0.1));
            }
            else
            {
                s = Prism(p.Section, p.Sweep, 0);
                foreach (var h in p.Holes)
                    Subtract(s, Prism(h, p.Sweep, 0.01));
            }
            foreach (var b in p.Bores)
                Subtract(s, Bar(b, 0));
            foreach (var k in p.Cuts)
                using (var plane = new Plane(Pt(k.Point), Vec(k.Keep)))
                    s.Slice(plane); // fica o lado da normal
            return s;
        }

        static void Subtract(Solid3d from, Solid3d what)
        {
            using (what)
                from.BooleanOperation(BooleanOperationType.BoolSubtract, what);
        }

        // Cilindro cheio, passando "more" metros de cada ponta (um furo que termina na face deixa sobra).
        static Solid3d Bar(Cylinder c, double more)
        {
            Point3d a = Pt(c.A), b = Pt(c.B);
            var axis = (b - a).GetNormal();
            var x = axis.GetPerpendicularVector();
            var s = new Solid3d();
            s.CreateFrustum(a.DistanceTo(b) + 2 * more, c.Radius, c.Radius, c.Radius); // centrado na origem, ao longo de Z
            s.TransformBy(Matrix3d.AlignCoordinateSystem(Point3d.Origin, Vector3d.XAxis, Vector3d.YAxis, Vector3d.ZAxis,
                                                         a + (b - a) * 0.5, x, axis.CrossProduct(x), axis));
            return s;
        }

        // Contorno plano varrido por um vetor; more: fração do vetor a passar de cada lado.
        static Solid3d Prism(List<P3> ring, P3 sweep, double more)
        {
            var back = Vec(sweep) * -more;
            using (var lines = new DBObjectCollection())
            {
                for (int i = 0; i < ring.Count; ++i)
                    lines.Add(new Line(Pt(ring[i]) + back, Pt(ring[(i + 1) % ring.Count]) + back));
                try
                {
                    using (var faces = Region.CreateFromCurves(lines))
                    using (var face = (Region)faces[0])
                    using (var how = new SweepOptions())
                    {
                        var s = new Solid3d();
                        s.CreateExtrudedSolid(face, Vec(sweep) * (1 + 2 * more), how);
                        return s;
                    }
                }
                finally
                {
                    foreach (DBObject l in lines)
                        l.Dispose();
                }
            }
        }

        // ---------------------------------------------------------------- dados

        // Num método à parte: se a DLL das propriedades faltar, o erro aparece ao entrar aqui e o sólido continua valendo.
        [MethodImpl(MethodImplOptions.NoInlining)]
        public static void SetData(Transaction tr, Database db, ObjectId id, Culvert c)
        {
            var fields = c.Fields();
            var def = Definition(tr, db, fields);
            var o = tr.GetObject(id, OpenMode.ForWrite);
            PropertyDataServices.AddPropertySet(o, def);
            var set = (PropertySet)tr.GetObject(PropertyDataServices.GetPropertySet(o, def), OpenMode.ForWrite);
            foreach (var f in fields)
                set.SetAt(set.PropertyNameToId(L.T(f.En, f.Pt)), f.Value);
        }

        static ObjectId Definition(Transaction tr, Database db, List<CulvertField> fields)
        {
            // Um conjunto por idioma: os nomes dos campos mudam.
            string name = L.T(SetName, "InfoModel 3D Bueiro");
            var all = new DictionaryPropertySetDefinitions(db);
            if (all.Has(name, tr))
            {
                // De uma versão anterior do plugin: ganha os campos que faltam.
                var old = (PropertySetDefinition)tr.GetObject(all.GetAt(name), OpenMode.ForRead);
                var missing = fields.Where(f => old.Definitions.IndexOf(L.T(f.En, f.Pt)) < 0).ToList();
                if (missing.Count > 0)
                {
                    old.UpgradeOpen();
                    AddFields(db, old, missing);
                }
                return old.ObjectId;
            }
            var def = new PropertySetDefinition();
            def.SetToStandard(db);
            def.SubSetDatabaseDefaults(db);
            def.AlternateName = name;
            def.SetAppliesToFilter(new StringCollection { "AcDbBlockReference" }, false);
            AddFields(db, def, fields);
            all.AddNewRecord(name, def);
            tr.AddNewlyCreatedDBObject(def, true);
            return def.ObjectId;
        }

        static void AddFields(Database db, PropertySetDefinition def, List<CulvertField> fields)
        {
            foreach (var f in fields)
            {
                var p = new PropertyDefinition();
                p.SetToStandard(db);
                p.SubSetDatabaseDefaults(db);
                p.Name = L.T(f.En, f.Pt);
                p.DataType = f.Value is double ? DataType.Real : f.Value is int ? DataType.Integer : DataType.Text;
                p.DefaultData = f.Value is double ? 0.0 : f.Value is int ? (object)0 : "";
                def.Definitions.Add(p);
            }
        }
    }
}
