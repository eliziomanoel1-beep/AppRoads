// Teste automÃ¡tico dos comandos de desenho e ediÃ§Ã£o (sem janela).
// Rode: build\tools_test.exe  (sai com cÃ³digo 0 se tudo passar)

#include <QDomDocument>
#include "../src/CivilSections.h"
#include "../src/DrainageCatchment.h"
#include "../src/SurfaceAnalysis.h"
#include "../src/CivilAnnotations.h"
#include "../src/CivilGrading.h"
#include "../src/CivilSurvey.h"
#include "../src/CivilCorridor.h"
#include "../src/CivilPipes.h"
#include "../src/CivilQuantities.h"
#include <limits>
#include "../src/Gis.h"
#include "../src/Calc.h"
#include "../src/Document.h"
#include "../src/LayerSheet.h"
#include "../src/Dxf.h"
#include "../src/Xref.h"
#include "../src/Geodesy.h"
#include "../src/Plot.h"
#include "../src/ToolManager.h"
#include "../src/FindText.h"
#include "../src/Modify.h"
#include "../src/Buffer.h"
#include "../src/MapTiles.h"

#include <QGuiApplication>
#include <QUndoStack>
#include <QDir>
#include <QImage>
#include <QFile>
#include "../src/ClipboardData.h"
#include "../src/Solid3D.h"
#include "../src/Im3d.h"
#include "../src/CivilEntity.h"
#include "../src/LandXml.h"
#include "../src/LayerStandard.h"
#include "../src/LinkedData.h"
#include "../src/CivilDesign.h"
#include "../src/CivilStyles.h"
#include "../src/Export3D.h"
#include "../src/Drainage.h"
#include "../src/SurfaceDrainage.h"
#include "../src/SurfaceFlow.h"
#include "../src/CivilStyles.h"
#include <QFileInfo>
#include <QPainter>

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::printf("FALHOU linha %d: %s\n", __LINE__, #cond);                 \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

static bool near(double a, double b, double tol = 1e-6) { return std::abs(a - b) <= tol; }

template <typename T>
static const T* lastOf(const Document& doc)
{
    for (auto it = doc.entities().rbegin(); it != doc.entities().rend(); ++it)
        if (auto p = dynamic_cast<const T*>(it->second.get()))
            return p;
    return nullptr;
}

template <typename T>
static quint64 lastIdOf(const Document& doc)
{
    for (auto it = doc.entities().rbegin(); it != doc.entities().rend(); ++it)
        if (dynamic_cast<const T*>(it->second.get()))
            return it->first;
    return 0;
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    Document doc;
    ToolManager tools(&doc);
    const double E = 712345.5, N = 7456789.25;

    // LINHA encadeada: 3 pontos = 2 linhas
    CHECK(tools.start("L"));
    tools.pointPicked({E, N});
    tools.input("712355.5,7456789.25");
    tools.pointPicked({E + 10, N + 10});
    tools.enter();
    CHECK(!tools.isActive());
    CHECK(doc.entities().size() == 2);
    // Ctrl+Z desfaz o comando LINE inteiro (os 2 segmentos) de uma vez.
    CHECK(doc.undoStack()->count() == 1);
    doc.undoStack()->undo();
    CHECK(doc.entities().empty());
    doc.undoStack()->redo();
    CHECK(doc.entities().size() == 2);

    // POLILINHA com D (desfazer ponto) e F (fechar)
    tools.start("PL");
    tools.pointPicked({E, N});
    tools.pointPicked({E + 5, N});
    tools.pointPicked({E + 99, N + 99});
    tools.input("D");
    tools.pointPicked({E + 5, N + 5});
    tools.input("F");
    const auto* pl = lastOf<PolylineEntity>(doc);
    CHECK(pl && pl->points.size() == 3 && pl->closed);

    // CÃRCULO com raio digitado
    tools.start("C");
    tools.pointPicked({E, N});
    tools.input("12.5");
    const auto* circle = lastOf<CircleEntity>(doc);
    CHECK(circle && near(circle->radius, 12.5));

    // ARCO por 3 pontos (semicÃ­rculo de raio 10, sentido horÃ¡rio pelo topo)
    tools.start("A");
    tools.pointPicked({E - 10, N});
    tools.pointPicked({E, N + 10});
    tools.pointPicked({E + 10, N});
    const auto* arc = lastOf<ArcEntity>(doc);
    CHECK(arc && near(arc->radius, 10.0) && near(arc->sweep, kPi, 1e-9));
    CHECK(arc && near(arc->center.x, E) && near(arc->center.y, N));

    // TEXTO: ponto, altura 3, Ã¢ngulo 90, conteÃºdo
    tools.start("T");
    tools.pointPicked({E, N});
    tools.input("3");
    tools.input("90");
    tools.input("Estaca 0+000");
    const auto* text = lastOf<TextEntity>(doc);
    CHECK(text && near(text->height, 3.0) && near(text->angle, kPi / 2) && text->text == "Estaca 0+000");
    CHECK(text && text->width() > 0.0);

    const size_t total = doc.entities().size();
    CHECK(total == 6); // 2 linhas, polilinha, círculo, arco, texto

    // MOVER o cÃ­rculo 100 m para leste
    quint64 circleId = 0;
    for (const auto& [id, e] : doc.entities())
        if (e->type() == EntityType::Circle)
            circleId = id;
    doc.select({circleId});
    tools.start("M");
    tools.pointPicked({E, N});
    tools.pointPicked({E + 100, N});
    circle = static_cast<const CircleEntity*>(doc.entity(circleId).get());
    CHECK(near(circle->center.x, E + 100));

    // DESFAZER / REFAZER do mover
    doc.undoStack()->undo();
    circle = static_cast<const CircleEntity*>(doc.entity(circleId).get());
    CHECK(near(circle->center.x, E));
    doc.undoStack()->redo();
    circle = static_cast<const CircleEntity*>(doc.entity(circleId).get());
    CHECK(near(circle->center.x, E + 100));

    // COPIAR duas vezes
    tools.start("CO");
    tools.pointPicked({0, 0});
    tools.pointPicked({0, 50});
    tools.pointPicked({0, 100});
    tools.enter();
    CHECK(doc.entities().size() == total + 2);

    // GIRAR 90Â° em torno do centro original
    tools.start("RO");
    tools.pointPicked({E, N});
    tools.input("90");
    circle = static_cast<const CircleEntity*>(doc.entity(circleId).get());
    CHECK(near(circle->center.x, E, 1e-6) && near(circle->center.y, N + 100, 1e-6));

    // APAGAR com seleÃ§Ã£o vazia pede seleÃ§Ã£o; Enter sem nada cancela
    doc.clearSelection();
    tools.start("APAGAR");
    CHECK(tools.isSelecting());
    tools.enter();
    CHECK(!tools.isActive());

    // APAGAR com seleÃ§Ã£o
    doc.select({circleId});
    tools.start("E");
    CHECK(!doc.entity(circleId));
    CHECK(doc.selection().empty());
    doc.undoStack()->undo();
    CHECK(doc.entity(circleId) != nullptr);

    // SeleÃ§Ã£o por janela e cruzada
    const Box window = Box::fromCorners({E - 1, N - 1}, {E + 11, N + 11});
    int inside = 0, crossing = 0;
    for (const auto& [id, e] : doc.entities()) {
        inside += e->insideBox(window, 1.0);
        crossing += e->insideBox(window, 1.0) || e->crossesBox(window, 1.0);
    }
    CHECK(inside >= 2);
    CHECK(crossing > inside);

    // RETÂNGULO com canto relativo @20,10
    tools.start("REC");
    tools.pointPicked({E, N});
    tools.input("@20,10");
    const auto* rect = lastOf<PolylineEntity>(doc);
    CHECK(rect && rect->closed && rect->points.size() == 4 && near(rect->points[2].x, E + 20) && near(rect->points[2].y, N + 10));

    // LINHA com coordenada polar @10<90
    tools.start("LINE");
    tools.pointPicked({E, N});
    tools.input("@10<90");
    tools.enter();
    const auto* polar = lastOf<LineEntity>(doc);
    CHECK(polar && near(polar->end.x, E, 1e-9) && near(polar->end.y, N + 10, 1e-9));

    // POLÍGONO hexágono inscrito raio 5
    tools.start("POL");
    tools.input("6");
    tools.pointPicked({E, N});
    tools.enter(); // inscrito (padrão)
    tools.input("5");
    const auto* hex = lastOf<PolylineEntity>(doc);
    CHECK(hex && hex->points.size() == 6 && near(distance(hex->points[0], {E, N}), 5.0));

    // ESCALA 2x no círculo, em torno do centro dele
    doc.clearSelection();
    doc.select({circleId});
    const double r0 = static_cast<const CircleEntity*>(doc.entity(circleId).get())->radius;
    const WorldPoint c0 = static_cast<const CircleEntity*>(doc.entity(circleId).get())->center;
    tools.start("SC");
    tools.pointPicked(c0);
    tools.input("2");
    CHECK(near(static_cast<const CircleEntity*>(doc.entity(circleId).get())->radius, 2 * r0));

    // ESPELHAR mantendo o original (eixo vertical em E)
    const size_t before = doc.entities().size();
    tools.start("MI");
    tools.pointPicked({E, N});
    tools.pointPicked({E, N + 1});
    tools.input("N");
    CHECK(doc.entities().size() == before + 1);
    const auto* mirrored = lastOf<CircleEntity>(doc);
    CHECK(mirrored && near(mirrored->center.x, 2 * E - c0.x, 1e-6));

    // ESPELHAR um arco: extremos refletidos
    {
        ArcEntity a({0, 0}, 1.0, 0.0, kPi / 2); // de (1,0) a (0,1)
        a.mirror({0, 0}, {0, 1});               // espelho no eixo vertical
        const WorldPoint s = a.pointAt(a.startAngle), e = a.pointAt(a.startAngle + a.sweep);
        CHECK(near(s.x, 0.0, 1e-9) && near(s.y, 1.0, 1e-9)); // começa em (0,1)
        CHECK(near(e.x, -1.0, 1e-9) && near(e.y, 0.0, 1e-9)); // termina em (-1,0)
    }

    // DIST não cria objetos
    const size_t beforeDist = doc.entities().size();
    tools.start("DI");
    tools.pointPicked({E, N});
    tools.pointPicked({E + 3, N + 4});
    CHECK(doc.entities().size() == beforeDist && !tools.isActive());

    // Outro comando digitado no meio: input() devolve falso
    tools.start("PL");
    tools.pointPicked({E, N});
    CHECK(!tools.input("CIRCULO"));
    CHECK(tools.input("abc")); // lixo: avisa e continua no comando
    tools.cancel();

    // Esc cancela no meio
    tools.start("L");
    tools.pointPicked({E, N});
    tools.cancel();
    CHECK(!tools.isActive());


    // ================= LAYERS, PROPRIEDADES, BLOCOS =================
    {
        Document d;
        ToolManager t(&d);

        // Layer novo, atual: objetos novos vão para ele
        std::vector<Layer> layers = d.layers();
        Layer road;
        road.name = "PISTA";
        road.color = Color::fromIndex(1);
        road.linetype = "Dashed";
        layers.push_back(road);
        CHECK(d.setLayers(layers, "PISTA", {}, "layers"));
        CHECK(d.currentLayer() == "PISTA");
        t.start("L");
        t.pointPicked({0, 0});
        t.pointPicked({10, 0});
        t.enter();
        const auto* line = lastOf<LineEntity>(d);
        CHECK(line && line->props.layer == "PISTA" && line->props.color.isByLayer());

        // Renomear layer leva os objetos junto; desfazer volta
        std::vector<Layer> renamed = d.layers();
        renamed[1].name = "EIXO";
        CHECK(d.setLayers(renamed, "EIXO", {{"PISTA", "EIXO"}}, "rename"));
        CHECK(lastOf<LineEntity>(d)->props.layer == "EIXO");
        d.undoStack()->undo();
        CHECK(lastOf<LineEntity>(d)->props.layer == "PISTA" && d.currentLayer() == "PISTA");
        d.undoStack()->redo();

        // Layer desligado: objeto invisível e não selecionável
        std::vector<Layer> off = d.layers();
        off[1].on = false;
        d.setLayers(off, "0", {}, "off");
        CHECK(!d.isVisible(*lastOf<LineEntity>(d)));
        off[1].on = true;
        off[1].locked = true;
        d.setLayers(off, "0", {}, "lock");
        CHECK(d.isVisible(*lastOf<LineEntity>(d)) && !d.isSelectable(*lastOf<LineEntity>(d)));
        off[1].locked = false;
        d.setLayers(off, "0", {}, "unlock");
        CHECK(d.isLayerUsed("EIXO") && !d.isLayerUsed("NADA"));

        // Cor por índice e por nome
        Color c;
        CHECK(Color::parse("red", c) && c.kind == Color::Kind::Index && c.index == 1);
        CHECK(Color::parse("30", c) && c.index == 30);
        CHECK(Color::parse("10,20,30", c) && c.kind == Color::Kind::True);
        CHECK(Color::parse("ByLayer", c) && c.isByLayer());

        // ATTDEF: etiqueta ESTACA, prompt, valor padrão, ponto, altura, rotação
        t.start("ATTDEF");
        CHECK(t.expectsText());
        t.input("estaca");
        t.input("Numero da estaca");
        t.input("0+000");
        t.pointPicked({2, 2});
        t.input("1.5");
        t.input("0");
        const auto* att = lastOf<AttributeDefinition>(d);
        CHECK(att && att->tag == "ESTACA" && att->defaultValue == "0+000" && near(att->height, 1.5));

        // Um círculo + o atributo viram o bloco MARCO (base 0,0)
        t.start("C");
        t.pointPicked({0, 0});
        t.input("1");
        d.clearSelection();
        std::vector<quint64> all;
        for (const auto& [id, e] : d.entities())
            if (e->type() != EntityType::Line)
                all.push_back(id);
        d.select(all);
        const size_t beforeBlock = d.entities().size();
        t.start("BLOCK");
        t.input("MARCO");
        t.pointPicked({0, 0});
        CHECK(!t.isActive());
        CHECK(d.block("marco") && d.block("MARCO")->entities.size() == 2);
        CHECK(d.entities().size() == beforeBlock - 2 + 1); // 2 objetos viram 1 inserção
        const auto* converted = lastOf<BlockReference>(d);
        CHECK(converted && converted->block == d.block("MARCO"));

        // INSERT com escala 2 e rotação 90, valor do atributo
        t.start("I");
        t.input("marco");
        t.pointPicked({100, 100});
        t.input("2");
        t.enter();          // Y = X
        t.input("90");
        CHECK(t.isActive()); // pergunta o atributo
        t.input("1+020");
        CHECK(!t.isActive());
        const auto* ref = lastOf<BlockReference>(d);
        CHECK(ref && near(ref->scaleX, 2) && near(ref->scaleY, 2) && near(ref->rotation, kPi / 2));
        CHECK(ref && ref->attributeValue(*ref->block->attributeDefinitions()[0]) == "1+020");
        const Box b = ref->bounds(100.0);
        CHECK(near(b.minX, 98, 1e-3) || b.minX < 98.01); // círculo raio 2 em volta de (100,100)
        CHECK(b.maxY >= 101.99);
        std::vector<SnapPoint> snaps;
        ref->snapPoints(snaps);
        bool hasCenter = false;
        for (const SnapPoint& sp : snaps)
            hasCenter |= sp.type == SnapType::Center && near(sp.point.x, 100) && near(sp.point.y, 100);
        CHECK(hasCenter);

        // Bloco dentro de bloco: PAR = duas inserções de MARCO
        auto r1 = std::make_shared<BlockReference>(d.block("MARCO"), WorldPoint{0, 0});
        auto r2 = std::make_shared<BlockReference>(d.block("MARCO"), WorldPoint{10, 0});
        const auto ids = d.addEntities({r1, r2}, "two");
        d.clearSelection();
        d.select(ids);
        t.start("B");
        t.input("PAR");
        t.pointPicked({0, 0});
        CHECK(d.block("PAR") && d.block("PAR")->uses("MARCO"));

        // Um bloco não pode conter a si mesmo
        d.clearSelection();
        d.select({lastOf<BlockReference>(d) ? std::prev(d.entities().end())->first : 0});
        t.start("B");
        t.input("MARCO");
        t.input("Y");
        t.pointPicked({0, 0});
        CHECK(d.block("MARCO")->entities.size() == 2); // não mudou

        // Redefinir MARCO (agora um círculo de raio 3) atualiza todas as inserções, até dentro de PAR
        t.start("C");
        t.pointPicked({0, 0});
        t.input("3");
        d.clearSelection();
        d.select({std::prev(d.entities().end())->first});
        t.start("B");
        t.input("MARCO");
        t.input("S");
        t.pointPicked({0, 0});
        CHECK(d.block("MARCO")->entities.size() == 1);
        bool parUpdated = false;
        for (const EntityPtr& e : d.block("PAR")->entities)
            if (auto r = dynamic_cast<const BlockReference*>(e.get()))
                parUpdated = r->block == d.block("MARCO");
        CHECK(parUpdated);
        size_t staleRefs = 0;
        for (const auto& [id, e] : d.entities())
            if (auto r = dynamic_cast<const BlockReference*>(e.get()))
                if (r->block->name == "MARCO" && r->block != d.block("MARCO"))
                    ++staleRefs;
        CHECK(staleRefs == 0);
        // Desfazer a redefinição volta o bloco antigo
        d.undoStack()->undo();
        CHECK(d.block("MARCO")->entities.size() == 2);
        d.undoStack()->redo();

        // EXPLODE da inserção escalada/girada: círculo de raio 2*3=6 no lugar certo
        d.clearSelection();
        quint64 refId = 0;
        for (const auto& [id, e] : d.entities())
            if (auto r = dynamic_cast<const BlockReference*>(e.get()))
                if (r->block->name == "MARCO" && near(r->position.x, 100))
                    refId = id;
        CHECK(refId != 0);
        d.select({refId});
        t.start("X");
        const auto* piece = lastOf<CircleEntity>(d);
        CHECK(piece && near(piece->radius, 6, 1e-9) && near(piece->center.x, 100, 1e-9) && near(piece->center.y, 100, 1e-9));

        // Explodir polilinha vira linhas
        t.start("REC");
        t.pointPicked({0, 0});
        t.pointPicked({4, 2});
        d.clearSelection();
        d.select({std::prev(d.entities().end())->first});
        const size_t beforeX = d.entities().size();
        t.start("X");
        CHECK(d.entities().size() == beforeX - 1 + 4);

        // MA: copia layer e cor de um objeto para outro
        auto src = std::make_shared<LineEntity>(WorldPoint{0, 50}, WorldPoint{10, 50});
        src->props.layer = "EIXO";
        src->props.color = Color::fromIndex(3);
        auto dst = std::make_shared<LineEntity>(WorldPoint{0, 60}, WorldPoint{10, 60});
        const auto pair = d.addEntities({src, dst}, "ma");
        t.setPicker([&](const WorldPoint& p) -> quint64 { return p.y < 55 ? pair[0] : pair[1]; });
        t.start("MA");
        t.pointPicked({5, 50});
        d.select({pair[1]});
        t.enter();
        const EntityPtr matched = d.entity(pair[1]);
        CHECK(matched && matched->props.layer == "EIXO" && matched->props.color.index == 3);

        // Transformação genérica: espelho + rotação + escala
        {
            CircleEntity circle({1, 0}, 1);
            const Affine m = Affine::translation(5, 5) * Affine::rotation(kPi / 2) * Affine::scaling(2, -2);
            auto tc = transformedClone(circle, m);
            const auto* cc = dynamic_cast<const CircleEntity*>(tc.get());
            CHECK(cc && near(cc->radius, 2) && near(cc->center.x, 5, 1e-9) && near(cc->center.y, 7, 1e-9));
        }

        // PURGE tira o bloco PAR? Não: ainda tem inserção. Layer sem uso sai.
        std::vector<Layer> extra = d.layers();
        Layer unused;
        unused.name = "SOBRA";
        extra.push_back(unused);
        d.setLayers(extra, "0", {}, "extra");
        const auto purged = d.purge();
        CHECK(purged.second == 1 && !d.layer("SOBRA") && d.block("PAR"));
    }

    // HATCH: clicar dentro de um retângulo com um círculo dentro (ilha),
    // em coordenadas UTM; e uma área formada só por 4 linhas soltas.
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager t(&d);
        t.setViewScale(10.0);
        const double E = 500000, N = 7500000;
        t.start("REC");
        t.pointPicked({E, N});
        t.pointPicked({E + 20, N + 10});
        t.start("C");
        t.pointPicked({E + 10, N + 5});
        t.input("2");
        t.start("H");
        t.input("P");
        t.input("SOLID");
        t.pointPicked({E + 2, N + 2});
        t.enter();
        const HatchEntity* h = lastOf<HatchEntity>(d);
        CHECK(h && h->loops.size() == 2 && h->isSolid());
        CHECK(h && near(h->area(), 200.0 - kPi * 4.0, 0.3));
        CHECK(h && h->contains({E + 2, N + 2}) && !h->contains({E + 10, N + 5}));

        // Clicar dentro do círculo: hachura só o círculo.
        t.start("H");
        t.pointPicked({E + 10, N + 5});
        t.enter();
        h = lastOf<HatchEntity>(d);
        CHECK(h && h->loops.size() == 1 && near(h->area(), kPi * 4.0, 0.3) && h->pattern == "SOLID");

        // Linhas soltas que se cruzam (passando das pontas) formam a área.
        t.start("L");
        t.pointPicked({E + 30, N - 1});
        t.pointPicked({E + 30, N + 11});
        t.enter();
        t.start("L");
        t.pointPicked({E + 29, N + 10});
        t.pointPicked({E + 41, N + 10});
        t.pointPicked({E + 40, N - 1});
        t.pointPicked({E + 40, N + 11});
        t.enter();
        t.start("L");
        t.pointPicked({E + 29, N});
        t.pointPicked({E + 41, N});
        t.enter();
        t.start("H");
        t.input("P");
        t.input("ANSI31");
        t.pointPicked({E + 35, N + 5});
        t.enter();
        h = lastOf<HatchEntity>(d);
        CHECK(h && h->loops.size() == 1 && near(h->area(), 100.0, 1e-6) && h->pattern == "ANSI31");
        std::vector<Segment> segs;
        if (h)
            h->segments(segs, 10.0);
        CHECK(segs.size() >= 3);

        // Fora de qualquer área: nada é criado.
        const size_t before = d.entities().size();
        t.start("H");
        t.pointPicked({E + 100, N + 100});
        t.enter();
        CHECK(d.entities().size() == before);

        // Opção Selecionar objetos e transformação: escala dobra a área.
        d.select({d.entities().begin()->first}); // o retângulo
        t.start("H");
        t.input("S");
        t.enter();
        t.enter();
        h = lastOf<HatchEntity>(d);
        CHECK(h && h->loops.size() == 1 && near(h->area(), 200.0, 1e-6));
        if (h) {
            auto copy = std::static_pointer_cast<HatchEntity>(h->clone());
            copy->scale({E, N}, 2.0);
            CHECK(near(copy->area(), 800.0, 1e-6) && near(copy->patternScale, 2.0));
        }
        // Associativa: esticar o retângulo pela alça muda a hachura junto.
        CHECK(h && h->associative && h->boundaryIds.size() == 1 && h->seeds.empty());
        if (h) {
            const quint64 hid = lastIdOf<HatchEntity>(d);
            const quint64 rid = h->boundaryIds.front();
            auto r = d.entity(rid)->clone();
            CHECK(r->moveGrip(2, {E + 40, N + 10})); // canto (20,10) vai para (40,10)
            d.replaceEntities({{rid, r}}, QStringLiteral("grip"));
            const auto* h2 = static_cast<const HatchEntity*>(d.entity(hid).get());
            CHECK(near(h2->area(), 300.0, 1e-6) && h2->associative);
            d.undoStack()->undo();
            CHECK(near(static_cast<const HatchEntity*>(d.entity(hid).get())->area(), 200.0, 1e-6));
        }
        // Clicando dentro: o contorno (retângulo + círculo) é guardado; mover o círculo refaz a ilha.
        {
            const HatchEntity* first = nullptr;
            quint64 firstId = 0;
            for (const auto& [id, e] : d.entities())
                if (e->type() == EntityType::Hatch && static_cast<const HatchEntity&>(*e).loops.size() == 2) {
                    first = static_cast<const HatchEntity*>(e.get());
                    firstId = id;
                    break;
                }
            CHECK(first && first->associative && first->boundaryIds.size() == 2 && first->seeds.size() == 1);
            if (first) {
                quint64 cid = 0;
                for (quint64 b : first->boundaryIds)
                    if (d.entity(b)->type() == EntityType::Circle)
                        cid = b;
                auto c = d.entity(cid)->clone();
                c->move(5, 0);
                d.replaceEntities({{cid, c}}, QStringLiteral("move"));
                const auto* hh = static_cast<const HatchEntity*>(d.entity(firstId).get());
                CHECK(hh->contains({E + 10, N + 5}) && !hh->contains({E + 15, N + 5}));
                // Gravar e abrir de novo: continua associativa (contorno + ponto clicado).
                {
                    DxfDrawing back;
                    QString err;
                    CHECK(readDxfData(writeDxfData(d), back, &err));
                    Document re;
                    re.load(back.tables, back.entities, back.ltscale);
                    quint64 rh = 0, rc = 0;
                    for (const auto& [id, e] : re.entities()) {
                        if (e->type() == EntityType::Hatch && static_cast<const HatchEntity&>(*e).loops.size() == 2)
                            rh = id;
                        if (e->type() == EntityType::Circle)
                            rc = id;
                    }
                    const auto* rhh = rh ? static_cast<const HatchEntity*>(re.entity(rh).get()) : nullptr;
                    CHECK(rhh && rhh->associative && rhh->boundaryIds.size() == 2 && rhh->seeds.size() == 1);
                    int assocCount = 0;
                    for (const auto& [id, e] : re.entities())
                        if (e->type() == EntityType::Hatch && static_cast<const HatchEntity&>(*e).associative)
                            ++assocCount;
                    CHECK(assocCount >= 2); // a do "selecionar objetos" também
                    if (rhh && rc) {
                        auto c2 = re.entity(rc)->clone();
                        c2->move(-5, 0);
                        re.replaceEntities({{rc, c2}}, QStringLiteral("move"));
                        const auto* moved = static_cast<const HatchEntity*>(re.entity(rh).get());
                        CHECK(moved->contains({E + 15, N + 5}) && !moved->contains({E + 10, N + 5}));
                    }
                }
                // Apagar o contorno: a hachura fica, mas deixa de ser associativa.
                d.removeEntities({cid}, QStringLiteral("erase"));
                hh = static_cast<const HatchEntity*>(d.entity(firstId).get());
                CHECK(hh && !hh->associative);
            }
        }
    }

    // DXF: grava e lê de volta (layers, blocos com atributo, hachura, arco, texto com acento).
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager t(&d);
        t.setViewScale(10.0);
        const double E = 712345.25, N = 7456789.5;
        std::vector<Layer> layers = d.layers();
        Layer eixo;
        eixo.name = "EIXO";
        eixo.color = Color::fromIndex(1);
        eixo.linetype = "Center";
        eixo.locked = true;
        layers.push_back(eixo);
        Layer off;
        off.name = "DESLIGADO";
        off.on = false;
        off.color = Color::fromRgb(QColor(10, 20, 30));
        layers.push_back(off);
        d.setLayers(layers, "0", {}, "layers");
        t.start("C");
        t.pointPicked({E, N});
        t.input("1");
        t.start("ATTDEF");
        t.input("ESTACA");
        t.input("");
        t.input("0+000");
        t.pointPicked({E + 2, N});
        t.input("0.5");
        t.input("0");
        t.start("BLOCK");
        t.input("MARCO");
        t.pointPicked({E, N});
        t.input("ALL");
        t.enter();
        t.start("INSERT");
        t.input("MARCO");
        t.pointPicked({E + 100, N + 50});
        t.input("2");
        t.enter();
        t.input("90");
        t.input("0+100");
        t.start("REC");
        t.pointPicked({E + 10, N + 10});
        t.pointPicked({E + 30, N + 20});
        t.start("H");
        t.input("P");
        t.input("ANSI37");
        t.input("C");
        t.input("0.5");
        t.pointPicked({E + 15, N + 15});
        t.enter();
        t.start("A");
        t.pointPicked({E + 50, N});
        t.pointPicked({E + 55, N + 5});
        t.pointPicked({E + 60, N});
        t.start("T");
        t.pointPicked({E, N - 10});
        t.input("2");
        t.input("30");
        t.input("Interseção 1/2");
        const size_t count = d.entities().size();

        const QByteArray data = writeDxfData(d);
        DxfDrawing back;
        QString error;
        CHECK(readDxfData(data, back, &error));
        CHECK(back.entities.size() == count);
        QUndoStack stack2;
        Document d2(&stack2);
        d2.load(back.tables, back.entities, back.ltscale);
        const Layer* le = d2.layer("EIXO");
        CHECK(le && le->color.index == 1 && le->linetype == "Center" && le->locked);
        const Layer* lo = d2.layer("DESLIGADO");
        CHECK(lo && !lo->on && lo->color.kind == Color::Kind::True && QColor(lo->color.rgb) == QColor(10, 20, 30));
        CHECK(d2.block("MARCO") && d2.block("MARCO")->attributeDefinitions().size() == 1);
        const BlockReference* ref = lastOf<BlockReference>(d2);
        CHECK(ref && near(ref->position.x, E + 100) && near(ref->scaleX, 2) && near(ref->rotation, kPi / 2)
              && ref->attributes.size() == 1 && ref->attributes[0].value == "0+100");
        const HatchEntity* hb = lastOf<HatchEntity>(d2);
        CHECK(hb && hb->pattern == "ANSI37" && near(hb->patternScale, 0.5) && near(hb->area(), 200.0, 1e-6));
        const ArcEntity* ab = lastOf<ArcEntity>(d2);
        CHECK(ab && near(ab->radius, 5) && near(ab->sweep, kPi, 1e-9) && near(ab->center.x, E + 55, 1e-6));
        const TextEntity* tb = lastOf<TextEntity>(d2);
        CHECK(tb && tb->text == QStringLiteral("Interseção 1/2") && near(tb->angle, kPi / 6) && near(tb->height, 2));
        CHECK(data.contains("AC1032") && data.contains("\\U+00E7"));

        // Texto com várias linhas e outra fonte (vira MTEXT no DXF).
        {
            QUndoStack s3;
            Document d3(&s3);
            auto mt = std::make_shared<TextEntity>(WorldPoint{E, N}, 3.0, 0.0, QStringLiteral("Linha {1}\nÁrea 2"));
            mt->fontFamily = "Times New Roman";
            mt->bold = true;
            d3.addEntities({mt}, "t");
            DxfDrawing r3;
            CHECK(readDxfData(writeDxfData(d3), r3, &error) && r3.entities.size() == 1);
            const auto* t3 = r3.entities.empty() ? nullptr : dynamic_cast<const TextEntity*>(r3.entities[0].get());
            CHECK(t3 && t3->text == QStringLiteral("Linha {1}\nÁrea 2") && t3->fontFamily == "Times New Roman" && t3->bold
                  && !t3->italic && near(t3->position.x, E) && near(t3->position.y, N, 1e-6) && near(t3->height, 3.0));
        }

        // Leitura de recursos do AutoCAD: LWPOLYLINE com arco (bulge), MTEXT, cor 62 negativa.
        const QByteArray acad =
            "0\nSECTION\n2\nENTITIES\n"
            "0\nLWPOLYLINE\n8\nPISTA\n90\n2\n70\n0\n10\n0\n20\n0\n42\n1\n10\n10\n20\n0\n"
            "0\nMTEXT\n8\n0\n10\n5\n20\n5\n40\n1\n71\n1\n1\n{\\fArial|b0;Linha 1\\PLinha 2}\n"
            "0\nENDSEC\n0\nEOF\n";
        DxfDrawing a;
        CHECK(readDxfData(acad, a, &error));
        CHECK(a.entities.size() == 2);
        if (a.entities.size() == 2) {
            const auto* pl = dynamic_cast<const PolylineEntity*>(a.entities[0].get());
            CHECK(pl && pl->points.size() == 2 && near(pl->bulge(0), 1.0) && near(pl->length(), 5 * kPi, 1e-9) && pl->props.layer == "PISTA");
            const auto* t1 = dynamic_cast<const TextEntity*>(a.entities[1].get());
            CHECK(t1 && t1->text == "Linha 1\nLinha 2" && t1->fontFamily == "Arial" && near(t1->position.y, 4.0));
        }
        CHECK(std::any_of(a.tables.layers.begin(), a.tables.layers.end(), [](const Layer& l) { return l.name == "PISTA"; }));
    }

    // ---------------------------------------------------------------- lote de edição
    {
        QUndoStack s5;
        Document d(&s5);
        ToolManager t(&d);
        auto add = [&](std::shared_ptr<Entity> e) { return d.addEntities({e}, "add").front(); };
        auto lineOf = [&](quint64 id) { return dynamic_cast<const LineEntity*>(d.entity(id).get()); };

        // TRIM: linha horizontal cortada por duas verticais; clica no meio -> 2 pedaços.
        const quint64 h = add(std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 30, N}));
        add(std::make_shared<LineEntity>(WorldPoint{E + 10, N - 5}, WorldPoint{E + 10, N + 5}));
        add(std::make_shared<LineEntity>(WorldPoint{E + 20, N - 5}, WorldPoint{E + 20, N + 5}));
        CHECK(t.start("TR"));
        t.pointPicked({E + 15, N});
        t.enter();
        CHECK(!d.entity(h) || lineOf(h)->end.x <= E + 10 + 1e-6);
        int pieces = 0;
        for (const auto& [id, e] : d.entities())
            if (auto l = dynamic_cast<const LineEntity*>(e.get()); l && near(l->start.y, N) && near(l->end.y, N))
                ++pieces;
        CHECK(pieces == 2);
        CHECK(lineOf(h) && near(lineOf(h)->start.x, E) && near(lineOf(h)->end.x, E + 10));
        d.undoStack()->undo();
        CHECK(lineOf(h) && near(lineOf(h)->end.x, E + 30));
        d.undoStack()->redo();

        // TRIM na ponta: tira o pedaço de E+20 a E+30.
        quint64 right = 0;
        for (const auto& [id, e] : d.entities())
            if (auto l = dynamic_cast<const LineEntity*>(e.get()); l && near(l->start.x, E + 20) && near(l->start.y, N))
                right = id;
        CHECK(right != 0);
        t.start("TRIM");
        t.pointPicked({E + 25, N});
        t.enter();
        CHECK(!d.entity(right));

        // TRIM em círculo: duas linhas cortam, sobra um arco.
        const quint64 circ = add(std::make_shared<CircleEntity>(WorldPoint{E + 100, N}, 10.0));
        add(std::make_shared<LineEntity>(WorldPoint{E + 95, N - 20}, WorldPoint{E + 95, N + 20}));
        t.start("TR");
        t.pointPicked({E + 90, N}); // lado esquerdo do círculo
        t.enter();
        const auto* arcLeft = dynamic_cast<const ArcEntity*>(d.entity(circ).get());
        CHECK(arcLeft && near(arcLeft->radius, 10.0) && near(arcLeft->sweep, 2 * std::acos(-0.5), 1e-9));

        // EXTEND: linha curta até a vertical em E+60.
        const quint64 wall = add(std::make_shared<LineEntity>(WorldPoint{E + 60, N + 40}, WorldPoint{E + 60, N + 60}));
        const quint64 shortLine = add(std::make_shared<LineEntity>(WorldPoint{E + 40, N + 50}, WorldPoint{E + 50, N + 50}));
        CHECK(t.start("EX"));
        t.pointPicked({E + 49, N + 50});
        t.enter();
        CHECK(lineOf(shortLine) && near(lineOf(shortLine)->end.x, E + 60) && near(lineOf(shortLine)->start.x, E + 40));
        (void)wall;

        // OFFSET 5 para cima de uma linha e de um círculo para dentro; polilinha (retângulo) para fora.
        const quint64 base = add(std::make_shared<LineEntity>(WorldPoint{E, N + 200}, WorldPoint{E + 50, N + 200}));
        size_t before = d.entities().size();
        CHECK(t.start("O"));
        t.input("5");
        t.pointPicked({E + 25, N + 200});
        t.pointPicked({E + 25, N + 210});
        const auto* off = dynamic_cast<const LineEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(d.entities().size() == before + 1 && off && near(off->start.y, N + 205) && near(off->end.x, E + 50));
        const quint64 rect = add(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{E, N + 300}, {E + 20, N + 300}, {E + 20, N + 310}, {E, N + 310}}, true));
        t.pointPicked({E + 10, N + 300});
        t.pointPicked({E + 10, N + 290});
        t.enter();
        const auto* bigger = dynamic_cast<const PolylineEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(bigger && bigger->closed && bigger->points.size() == 4 && near(bigger->area(), 30.0 * 20.0));
        (void)base;
        (void)rect;

        // OFFSET "Através" de um círculo, por um ponto a 3 m para fora.
        const quint64 c2 = add(std::make_shared<CircleEntity>(WorldPoint{E + 500, N}, 4.0));
        t.start("OFFSET");
        t.input("T");
        t.pointPicked({E + 504, N});
        t.pointPicked({E + 507, N});
        t.enter();
        const auto* c3 = dynamic_cast<const CircleEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(c3 && near(c3->radius, 7.0) && d.entity(c2));

        // OFFSET com o objeto já selecionado (PICKFIRST): distância e já pede o lado.
        {
            const quint64 pl = add(std::make_shared<LineEntity>(WorldPoint{E + 700, N}, WorldPoint{E + 720, N}));
            d.clearSelection();
            d.select({pl});
            const size_t n0 = d.entities().size();
            t.start("O");
            t.input("2");
            t.pointPicked({E + 710, N + 1});
            CHECK(d.entities().size() == n0 + 1 && near(lineOf(std::prev(d.entities().end())->first)->start.y, N + 2));
            t.cancel();
            // Enter aceita a última distância (2); Múltiplo; Desfazer; Apagar o original; Layer atual.
            t.start("O");
            t.enter();
            t.pointPicked({E + 710, N});
            t.input("M");
            t.pointPicked({E + 710, N - 1});
            t.pointPicked({E + 710, N - 5});
            CHECK(d.entities().size() == n0 + 3);
            t.input("U");
            CHECK(d.entities().size() == n0 + 2);
            t.input("E");
            CHECK(!t.isActive());
            t.start("O");
            t.input("E");
            t.input("Y");
            t.input("L");
            t.input("C");
            t.enter();
            const quint64 src = add(std::make_shared<LineEntity>(WorldPoint{E + 800, N}, WorldPoint{E + 820, N}));
            t.pointPicked({E + 810, N});
            t.pointPicked({E + 810, N + 3});
            CHECK(!d.entity(src));
            t.cancel();
            t.start("O");
            t.input("E");
            t.input("N");
            t.input("L");
            t.input("S");
            t.cancel();
        }

        // MOVE/COPY/ROTATE/SCALE com as opções do CAD.
        {
            const quint64 m1 = add(std::make_shared<LineEntity>(WorldPoint{E + 900, N}, WorldPoint{E + 910, N}));
            auto sel = [&] { d.clearSelection(); d.select({m1}); };
            sel();
            t.start("M");
            t.input("D");
            t.input("5,0"); // deslocamento
            CHECK(near(lineOf(m1)->start.x, E + 905));
            sel();
            t.start("M");
            t.enter();
            t.enter(); // <Deslocamento> mantém o último (5,0)
            CHECK(near(lineOf(m1)->start.x, E + 910));
            sel();
            const size_t n1 = d.entities().size();
            t.start("CO");
            t.pointPicked({0, 0});
            t.input("A");
            t.input("4");
            t.pointPicked({0, 10}); // 3 cópias a cada 10
            CHECK(d.entities().size() == n1 + 3);
            t.pointPicked({0, -10});
            t.input("U");
            CHECK(d.entities().size() == n1 + 3);
            t.enter();
            CHECK(!t.isActive());
            sel();
            t.start("RO");
            t.pointPicked({E + 910, N});
            t.input("C");
            t.input("90");
            CHECK(d.entities().size() == n1 + 4 && near(lineOf(m1)->end.y, N));
            sel();
            t.start("RO");
            t.pointPicked({E + 910, N});
            t.input("R");
            t.input("0");
            t.input("45");
            CHECK(near(lineOf(m1)->end.x, E + 910 + 10 * std::cos(kPi / 4)));
            sel();
            t.start("RO");
            t.pointPicked({E + 910, N});
            t.enter(); // último ângulo (45) de novo: agora a 90
            CHECK(near(lineOf(m1)->end.x, E + 910, 1e-6) && near(lineOf(m1)->end.y, N + 10));
            sel();
            t.start("SC");
            t.pointPicked({E + 910, N});
            t.input("R");
            t.input("10");
            t.input("20");
            CHECK(near(lineOf(m1)->end.y, N + 20));
            d.clearSelection();
        }

        // FILLET raio 2 em duas linhas que se cruzam em canto (L).
        const quint64 fa = add(std::make_shared<LineEntity>(WorldPoint{E + 1000, N}, WorldPoint{E + 1012, N}));
        const quint64 fb = add(std::make_shared<LineEntity>(WorldPoint{E + 1010, N - 2}, WorldPoint{E + 1010, N + 10}));
        before = d.entities().size();
        CHECK(t.start("F"));
        t.input("R");
        t.input("2");
        t.pointPicked({E + 1002, N});
        t.pointPicked({E + 1010, N + 8});
        CHECK(!t.isActive() && d.entities().size() == before + 1);
        CHECK(lineOf(fa) && near(lineOf(fa)->end.x, E + 1008) && near(lineOf(fa)->start.x, E + 1000));
        CHECK(lineOf(fb) && near(lineOf(fb)->start.y, N + 2) && near(lineOf(fb)->end.y, N + 10));
        const auto* fil = dynamic_cast<const ArcEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(fil && near(fil->radius, 2.0) && near(fil->center.x, E + 1008) && near(fil->center.y, N + 2)
              && near(fil->sweep, kPi / 2));

        // FILLET raio 0: estende as duas até o canto.
        const quint64 ga = add(std::make_shared<LineEntity>(WorldPoint{E + 2000, N}, WorldPoint{E + 2005, N}));
        const quint64 gb = add(std::make_shared<LineEntity>(WorldPoint{E + 2010, N + 3}, WorldPoint{E + 2010, N + 9}));
        t.start("F");
        t.input("R");
        t.input("0");
        t.pointPicked({E + 2001, N});
        t.pointPicked({E + 2010, N + 8});
        CHECK(lineOf(ga) && near(lineOf(ga)->end.x, E + 2010));
        CHECK(lineOf(gb) && near(lineOf(gb)->start.y, N));

        // CHAMFER 3 e 4 num retângulo (dois segmentos da mesma polilinha).
        const quint64 box = add(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{E + 3000, N}, {E + 3020, N}, {E + 3020, N + 10}, {E + 3000, N + 10}}, true));
        CHECK(t.start("CHA"));
        t.input("D");
        t.input("3");
        t.input("4");
        t.pointPicked({E + 3010, N});      // segmento de baixo
        t.pointPicked({E + 3020, N + 5});  // segmento da direita
        const auto* ch = dynamic_cast<const PolylineEntity*>(d.entity(box).get());
        CHECK(ch && ch->points.size() == 5 && near(ch->points[1].x, E + 3017) && near(ch->points[2].y, N + 4));

        // FILLET sem aparar e Múltiplo; Desfazer dentro do comando; TRIM com Desfazer.
        {
            const quint64 a1 = add(std::make_shared<LineEntity>(WorldPoint{E + 5000, N}, WorldPoint{E + 5012, N}));
            const quint64 a2 = add(std::make_shared<LineEntity>(WorldPoint{E + 5010, N - 2}, WorldPoint{E + 5010, N + 10}));
            const size_t n0 = d.entities().size();
            t.start("F");
            t.input("T");
            t.input("N"); // sem aparar
            t.input("M");
            t.input("R");
            t.input("2");
            t.pointPicked({E + 5002, N});
            t.pointPicked({E + 5010, N + 8});
            CHECK(t.isActive() && d.entities().size() == n0 + 1 && near(lineOf(a1)->end.x, E + 5012));
            t.input("U");
            CHECK(d.entities().size() == n0);
            t.enter();
            CHECK(!t.isActive());
            t.start("F");
            t.input("T");
            t.input("T"); // volta a aparar
            t.cancel();
            t.start("TR");
            t.pointPicked({E + 5011, N});
            CHECK(near(lineOf(a1)->end.x, E + 5010));
            t.input("U");
            CHECK(near(lineOf(a1)->end.x, E + 5012));
            t.cancel();
            (void)a2;
        }

        // FILLET linha + círculo (o círculo fica inteiro), linhas paralelas, dentro da polilinha,
        // opção Polyline, CHAMFER por ângulo e polilinha + linha virando uma polilinha só.
        {
            const quint64 ln = add(std::make_shared<LineEntity>(WorldPoint{E + 6000, N}, WorldPoint{E + 6020, N}));
            const quint64 ci = add(std::make_shared<CircleEntity>(WorldPoint{E + 6025, N + 8}, 5.0));
            t.start("F");
            t.input("R");
            t.input("2");
            t.pointPicked({E + 6005, N});
            t.pointPicked({E + 6025 - 3.5, N + 8 - 3.5});
            const auto* fa2 = dynamic_cast<const ArcEntity*>(std::prev(d.entities().end())->second.get());
            CHECK(!t.isActive() && fa2 && near(fa2->radius, 2.0) && near(fa2->center.y, N + 2, 1e-6)
                  && near(distance(fa2->center, {E + 6025, N + 8}), 7.0, 1e-6));
            CHECK(lineOf(ln) && near(lineOf(ln)->start.x, E + 6000) && near(lineOf(ln)->end.x, fa2->center.x, 1e-6));
            CHECK(dynamic_cast<const CircleEntity*>(d.entity(ci).get()));

            const quint64 p1 = add(std::make_shared<LineEntity>(WorldPoint{E + 7000, N}, WorldPoint{E + 7010, N}));
            const quint64 p2 = add(std::make_shared<LineEntity>(WorldPoint{E + 7000, N + 4}, WorldPoint{E + 7012, N + 4}));
            t.start("F");
            t.pointPicked({E + 7008, N});
            t.pointPicked({E + 7008, N + 4});
            const auto* half = dynamic_cast<const ArcEntity*>(std::prev(d.entities().end())->second.get());
            CHECK(half && near(half->radius, 2.0) && near(half->sweep, kPi, 1e-9) && near(half->center.x, E + 7010)
                  && near(half->center.y, N + 2));
            CHECK(lineOf(p2) && near(lineOf(p2)->end.x, E + 7010) && near(lineOf(p1)->end.x, E + 7010));

            const quint64 rect = add(std::make_shared<PolylineEntity>(
                std::vector<WorldPoint>{{E + 7100, N}, {E + 7120, N}, {E + 7120, N + 10}, {E + 7100, N + 10}}, true));
            t.start("F");
            t.pointPicked({E + 7110, N});
            t.pointPicked({E + 7120, N + 5});
            const auto* rp = dynamic_cast<const PolylineEntity*>(d.entity(rect).get());
            CHECK(rp && rp->points.size() == 5 && near(rp->points[1].x, E + 7118) && near(rp->points[2].y, N + 2)
                  && near(rp->bulge(1), std::tan(kPi / 8), 1e-9) && near(rp->area(), 200.0 - (4.0 - kPi), 1e-6));

            const quint64 ell = add(std::make_shared<PolylineEntity>(
                std::vector<WorldPoint>{{E + 7200, N}, {E + 7210, N}, {E + 7210, N + 10}, {E + 7220, N + 10}}, false));
            t.start("F");
            t.input("R");
            t.input("1");
            t.input("P");
            t.pointPicked({E + 7205, N});
            const auto* ep = dynamic_cast<const PolylineEntity*>(d.entity(ell).get());
            CHECK(!t.isActive() && ep && ep->points.size() == 6 && ep->hasArcs());

            const quint64 ca = add(std::make_shared<LineEntity>(WorldPoint{E + 8000, N}, WorldPoint{E + 8010, N}));
            const quint64 cb = add(std::make_shared<LineEntity>(WorldPoint{E + 8010, N}, WorldPoint{E + 8010, N + 10}));
            t.start("CHA");
            t.input("A");
            t.input("2");
            t.input("45");
            t.pointPicked({E + 8005, N});
            t.pointPicked({E + 8010, N + 5});
            CHECK(!t.isActive() && near(lineOf(ca)->end.x, E + 8008, 1e-9) && near(lineOf(cb)->start.y, N + 2, 1e-9));
            t.start("CHA");
            t.input("E");
            t.input("D"); // volta ao método de distâncias
            t.cancel();

            const quint64 pl = add(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{E + 9000, N}, {E + 9010, N}}, false));
            const quint64 lj = add(std::make_shared<LineEntity>(WorldPoint{E + 9012, N + 2}, WorldPoint{E + 9012, N + 10}));
            t.start("F");
            t.input("R");
            t.input("2");
            t.pointPicked({E + 9005, N});
            t.pointPicked({E + 9012, N + 6});
            const auto* jp = dynamic_cast<const PolylineEntity*>(d.entity(pl).get());
            CHECK(!d.entity(lj) && jp && jp->points.size() == 4 && near(jp->points[3].y, N + 10)
                  && near(jp->bulge(1), std::tan(kPi / 8), 1e-9));
        }

        // ARRAY retangular 2 x 3 (espaços 10 e 20) de um ponto; polar com 4 itens.
        const quint64 pt = add(std::make_shared<PointEntity>(WorldPoint{E + 4000, N}));
        before = d.entities().size();
        d.select({pt});
        CHECK(t.start("AR"));
        t.input("R");
        t.input("2");
        t.input("3");
        t.input("10");
        t.input("20");
        CHECK(!t.isActive() && d.entities().size() == before + 5);
        const auto* corner = dynamic_cast<const PointEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(corner && near(corner->position.x, E + 4040) && near(corner->position.y, N + 10));
        before = d.entities().size();
        d.select({pt});
        t.start("ARRAYPOLAR");
        t.pointPicked({E + 3990, N});
        t.input("4");
        t.enter();   // 360
        t.enter();   // girar = sim
        CHECK(d.entities().size() == before + 3);
        const auto* polarLast = dynamic_cast<const PointEntity*>(std::prev(d.entities().end())->second.get());
        CHECK(polarLast && near(polarLast->position.x, E + 3990, 1e-6) && near(polarLast->position.y, N - 10, 1e-6));

        // STRETCH: janela pega só a ponta direita da linha e o canto do retângulo.
        const quint64 sl = add(std::make_shared<LineEntity>(WorldPoint{E + 5000, N}, WorldPoint{E + 5010, N}));
        CHECK(t.start("S"));
        t.pointPicked({E + 5008, N - 1});
        t.pointPicked({E + 5012, N + 1});
        t.pointPicked({E + 5010, N});
        t.pointPicked({E + 5015, N});
        CHECK(!t.isActive() && lineOf(sl) && near(lineOf(sl)->end.x, E + 5015) && near(lineOf(sl)->start.x, E + 5000));
    }

    // Layouts: viewport inicial, objetos da folha, MVIEW, DXF ida e volta.
    {
        QUndoStack s6;
        Document d(&s6);
        ToolManager t(&d);
        d.addNewEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 300, N + 150})}, "L");
        CHECK(d.layouts().size() == 1 && d.layouts()[0].name == "Layout1");
        d.initializeLayout(1, 1.0);
        d.setCurrentSpace(1);
        const ViewportEntity* vp = lastOf<ViewportEntity>(d);
        CHECK(vp && vp->space == 1 && near(vp->viewCenter.x, E + 150) && near(vp->viewCenter.y, N + 75));
        // 400 x 277 mm para 300 x 150 m: cabe em 1:1000 (1 mm por metro).
        CHECK(vp && near(vp->scaleDenominator(), 1000.0) && near(vp->modelToPaper().apply({E + 150, N + 75}).x, 210.0));
        // Linha nova na folha fica na folha; o Model não a vê.
        CHECK(t.start("L"));
        t.pointPicked({20, 20});
        t.pointPicked({100, 20});
        t.enter();
        const LineEntity* pl = lastOf<LineEntity>(d);
        CHECK(pl && pl->space == 1);
        // MVIEW: dois cantos.
        CHECK(t.start("MVIEW"));
        t.pointPicked({300, 200});
        t.pointPicked({400, 280});
        const ViewportEntity* vp2 = lastOf<ViewportEntity>(d);
        CHECK(vp2 && vp2 != vp && near(vp2->width, 100) && near(vp2->height, 80) && vp2->space == 1);
        // Nova folha A1 deitada.
        const int l2 = d.addLayout("Planta", "New");
        CHECK(l2 == 2 && d.layoutDef(l2) && d.layoutDef(l2)->name == "Planta");
        d.setLayoutPaper(l2, "A1", true);
        CHECK(near(d.layoutDef(l2)->paperWidth, 841) && near(d.layoutDef(l2)->paperHeight, 594));
        d.initializeLayout(l2, 1.0);
        const size_t count = d.entities().size();

        const QByteArray data = writeDxfData(d);
        DxfDrawing back;
        QString error;
        CHECK(readDxfData(data, back, &error));
        CHECK(back.entities.size() == count);
        CHECK(back.tables.layouts.size() == 2 && back.tables.layouts[1].name == "Planta"
              && back.tables.layouts[1].paper == "A1" && near(back.tables.layouts[1].paperWidth, 841));
        int vps = 0, onPaper = 0;
        for (const EntityPtr& e : back.entities) {
            if (e->type() == EntityType::Viewport) {
                ++vps;
                const auto& v = static_cast<const ViewportEntity&>(*e);
                if (near(v.width, 100))
                    CHECK(v.space == 1);
            }
            if (e->space != 0)
                ++onPaper;
        }
        CHECK(vps == 3 && onPaper == 4);
        CHECK(data.contains("*Paper_Space0") && data.contains("VIEWPORT"));
    }

    // Impressão: configuração de página, escala, CTB e PDF.
    {
        QUndoStack s7;
        Document d(&s7);
        d.addNewEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 300, N + 150})}, "L");
        // Model 1:1000 em A3 deitado: 300 m viram 300 mm, centrado.
        PlotSettings ms = d.plotSettings(0);
        CHECK(ms.area == PlotSettings::Area::Extents && ms.fit);
        ms.fit = false;
        ms.scaleDenominator = 1000.0;
        ms.penTable = "acad.ctb";
        d.setPlotSettings(0, ms);
        PlotJob job;
        QString error;
        CHECK(preparePlot(d, 0, d.plotSettings(0), Box(), job, &error));
        CHECK(near(job.unitsToMm, 1.0) && near(job.toPage.apply({E, N}).x, 60.0) && near(job.toPage.apply({E, N}).y, 73.5));
        // Ajustar ao papel: 420/300 = 1,4 mm por metro.
        ms.fit = true;
        CHECK(preparePlot(d, 0, ms, Box(), job, &error) && near(job.unitsToMm, 1.4));
        // Layout 1:1, área Layout: identidade.
        d.initializeLayout(1, 1.0);
        CHECK(preparePlot(d, 1, d.plotSettings(1), Box(), job, &error) && job.toPage.isIdentity()
              && near(job.pageWidth, 420));
        // Janela sem cantos: erro explicado.
        PlotSettings win = d.plotSettings(1);
        win.area = PlotSettings::Area::Window;
        CHECK(!preparePlot(d, 1, win, Box(), job, &error) && !error.isEmpty());

        // CTB: grava e lê de volta (formato do AutoCAD).
        PenTable t;
        t.name = "teste.ctb";
        t.pens[1].objectColor = false;
        t.pens[1].color = QColor(0, 0, 0);
        t.pens[1].lineweight = 0.5;
        t.pens[2].grayscale = true;
        t.pens[3].screen = 50;
        const QString ctb = QDir::temp().filePath("approads_teste.ctb");
        CHECK(writeCtbFile(ctb, t, &error));
        PenTable back;
        CHECK(readCtbFile(ctb, back, &error));
        CHECK(!back.pens[1].objectColor && back.pens[1].color == QColor(0, 0, 0) && near(back.pens[1].lineweight, 0.5)
              && back.pens[2].grayscale && back.pens[3].screen == 50 && back.pens[4].objectColor
              && back.pens[4].lineweight < 0);
        QFile::remove(ctb);
        // CTB de verdade do AutoCAD, se houver no computador.
        const QString acadCtb = qEnvironmentVariable("APPDATA") + "/Autodesk/C3D 2023/enu/Plotters/Plot Styles/monochrome.ctb";
        if (QFileInfo::exists(acadCtb)) {
            PenTable mono;
            CHECK(readCtbFile(acadCtb, mono, &error) && !mono.pens[1].objectColor && mono.pens[1].color == QColor(0, 0, 0)
                  && mono.pens[1].lineweight < 0);
        }
        CHECK(findPenTable("monochrome.ctb") && findPenTable("acad.ctb"));

        // PDF com duas folhas (Layout1 e Model).
        const int l2 = d.addLayout("Planta", "New");
        d.setLayoutPaper(l2, "A1", true);
        d.initializeLayout(l2, 1.0);
        std::vector<PlotJob> jobs;
        for (int sp : {1, l2, 0}) {
            PlotJob j;
            CHECK(preparePlot(d, sp, d.plotSettings(sp), Box(), j, &error));
            jobs.push_back(j);
        }
        const QString pdf = QDir::temp().filePath("approads_teste.pdf");
        QFile::remove(pdf);
        CHECK(plotToPdf(pdf, d, jobs, &error));
        QFile f(pdf);
        CHECK(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        CHECK(bytes.startsWith("%PDF") && bytes.count("/Type /Page") - bytes.count("/Type /Pages") == 3);
        f.close();
        QFile::remove(pdf);
        const QImage prev = plotPreview(d, jobs[0], 400);
        CHECK(prev.width() == 400 && prev.height() == 282);

        // DXF guarda a configuração de página.
        PlotSettings ls = d.plotSettings(l2);
        ls.penTable = "Grayscale.ctb";
        ls.lineweights = false;
        ls.center = false;
        ls.offsetX = 5;
        d.setPlotSettings(l2, ls);
        DxfDrawing dx;
        CHECK(readDxfData(writeDxfData(d), dx, &error));
        CHECK(dx.tables.modelPlot.penTable == "acad.ctb" && !dx.tables.modelPlot.fit && near(dx.tables.modelPlot.scaleDenominator, 1000)
              && dx.tables.modelPlot.area == PlotSettings::Area::Extents);
        CHECK(dx.tables.layouts.size() == 2 && dx.tables.layouts[1].plot.penTable == "Grayscale.ctb"
              && !dx.tables.layouts[1].plot.lineweights && !dx.tables.layouts[1].plot.center
              && near(dx.tables.layouts[1].plot.offsetX, 5) && near(dx.tables.layouts[1].plot.scaleDenominator, 1)
              && dx.tables.layouts[1].plot.area == PlotSettings::Area::Layout);
        ms = d.plotSettings(0);
        ms.fit = false;
        ms.scaleDenominator = 2000;
        d.setPlotSettings(0, ms);
        CHECK(readDxfData(writeDxfData(d), dx, &error) && !dx.tables.modelPlot.fit
              && near(dx.tables.modelPlot.scaleDenominator, 2000));
    }

    // Calculadora (CAL / QUICKCALC)
    {
        Calc calc;
        auto val = [&](const char* e) { const auto v = calc.evaluate(QString::fromLatin1(e)); return v ? v->x : -999.0; };
        CHECK(near(val("2*(3+4)"), 14));
        CHECK(near(val("2^3^2"), 512));
        CHECK(near(val("-3+10/4"), -0.5));
        CHECK(near(val("sin(30)"), 0.5));
        CHECK(near(val("dist([0,0],[3,4])"), 5));
        CHECK(near(val("az([0,0],[1,1])"), 45));
        CHECK(near(val("ang([0,0],[0,1])"), 90));
        CHECK(near(val("az([0,0],[-1,0])"), 270));
        CHECK(near(val("lado = 12.5"), 12.5));
        CHECK(near(val("LADO*2 + ans"), 37.5));
        const auto polar = calc.evaluate(QStringLiteral("[0,0]+[10<90]"));
        CHECK(polar && polar->point && near(polar->x, 0) && near(polar->y, 10));
        const auto mid = calc.evaluate(QStringLiteral("mid([500000,7500000],[500010,7500020])"));
        CHECK(mid && Calc::formatInput(*mid) == QStringLiteral("500005,7500010"));
        QString err;
        CHECK(!calc.evaluate(QStringLiteral("2+"), &err) && !err.isEmpty());
        CHECK(!calc.evaluate(QStringLiteral("1/0"), &err));
        CHECK(!calc.evaluate(QStringLiteral("foo(1)"), &err));
    }

    // Planilha de layers (Excel): grava, lê de volta e entende valores digitados à mão.
    {
        CHECK(LayerSheet::parseColor(QStringLiteral("180")) == Color::fromIndex(180));
        CHECK(LayerSheet::parseColor(QStringLiteral("vermelho")) == Color::fromIndex(1));
        CHECK(LayerSheet::parseColor(QStringLiteral("255,128,0")) == Color::fromRgb(QColor(255, 128, 0)));
        CHECK(!LayerSheet::parseColor(QStringLiteral("300")));
        CHECK(LayerSheet::parseLineweight(QStringLiteral("0,35")) == 35);
        CHECK(LayerSheet::parseLineweight(QStringLiteral("25")) == 25);
        CHECK(LayerSheet::parseLineweight(QStringLiteral("Padrão")) == kLineweightDefault);
        CHECK(LayerSheet::parseYesNo(QStringLiteral("Não")) == false);
        CHECK(LayerSheet::parseYesNo(QStringLiteral("sim")) == true);
        std::vector<Layer> in(2);
        in[0].name = QStringLiteral("0");
        in[1].name = QStringLiteral("EIXO_PISTA");
        in[1].color = Color::fromIndex(204);
        in[1].linetype = QStringLiteral("CENTER");
        in[1].lineweight = 50;
        in[1].plot = false;
        in[1].frozen = true;
        in[1].description = QStringLiteral("Eixo & bordo <teste>");
        const QStringList lts = {QStringLiteral("Continuous"), QStringLiteral("CENTER"), QStringLiteral("DASHED")};
        const QString xlsx = QDir::temp().filePath(QStringLiteral("approads_layers_test.xlsx"));
        QString err;
        CHECK(LayerSheet::write(xlsx, in, lts, &err));
        QStringList warnings;
        const auto back = LayerSheet::read(xlsx, lts, &warnings, &err);
        CHECK(back && back->size() == 2 && warnings.isEmpty());
        if (back && back->size() == 2)
            CHECK((*back)[1] == in[1]);
        // CSV escrito à mão (Excel em português usa ponto e vírgula).
        const QString csv = QDir::temp().filePath(QStringLiteral("approads_layers_test.csv"));
        QFile f(csv);
        if (f.open(QIODevice::WriteOnly)) {
            f.write("Nome;Cor;Tipo de linha;Espessura;Plotar;Ligado;Congelado;Travado;Descri\xc3\xa7\xc3\xa3o\n"
                    "BORDO;3;dashed;0,25;Sim;Sim;N\xc3\xa3o;N\xc3\xa3o;Bordo da pista\n"
                    "COTA;999;XYZ;0.13;talvez;;;;\n");
            f.close();
        }
        warnings.clear();
        const auto fromCsv = LayerSheet::read(csv, lts, &warnings, &err);
        CHECK(fromCsv && fromCsv->size() == 2);
        if (fromCsv && fromCsv->size() == 2) {
            CHECK((*fromCsv)[0].color == Color::fromIndex(3) && (*fromCsv)[0].linetype == QStringLiteral("DASHED")
                  && (*fromCsv)[0].lineweight == 25 && (*fromCsv)[0].description == QStringLiteral("Bordo da pista"));
            CHECK((*fromCsv)[1].lineweight == 13);
        }
        CHECK(warnings.size() == 3); // cor 999, tipo XYZ, "talvez"
    }

    // Distância direta: LINE, um ponto, cursor para cima, digita 50 = linha de 50 para cima.
    {
        Document dd;
        ToolManager dt(&dd);
        CHECK(dt.start(QStringLiteral("LINE")));
        dt.pointPicked({10, 10});
        dt.setCursor({10, 30});
        CHECK(dt.input(QStringLiteral("50")));
        dt.enter();
        const auto* line = lastOf<LineEntity>(dd);
        CHECK(line && near(line->end.x, 10) && near(line->end.y, 60));
        // CIRCLE: centro e 50 = raio 50.
        CHECK(dt.start(QStringLiteral("CIRCLE")));
        dt.pointPicked({0, 0});
        CHECK(dt.input(QStringLiteral("50")));
        const auto* circle = lastOf<CircleEntity>(dd);
        CHECK(circle && near(circle->radius, 50));
        // MOVE: base e 25 na direção do cursor (para a direita).
        dd.select({dd.entities().rbegin()->first});
        CHECK(dt.start(QStringLiteral("MOVE")));
        dt.pointPicked({0, 0});
        dt.setCursor({7, 0});
        CHECK(dt.input(QStringLiteral("25")));
        const auto* moved = lastOf<CircleEntity>(dd);
        CHECK(moved && near(moved->center.x, 25) && near(moved->center.y, 0));
        // POLYLINE: dois trechos digitados.
        CHECK(dt.start(QStringLiteral("PLINE")));
        dt.pointPicked({0, 0});
        dt.setCursor({-1, 0});
        dt.input(QStringLiteral("30"));
        dt.setCursor({-30, 5});
        dt.input(QStringLiteral("12"));
        dt.enter();
        const auto* pl = lastOf<PolylineEntity>(dd);
        CHECK(pl && pl->points.size() == 3 && near(pl->points[1].x, -30) && near(pl->points[2].y, 12));
        // OSNAP nos trechos da polilinha que ainda está sendo desenhada.
        CHECK(dt.start(QStringLiteral("PLINE")));
        dt.pointPicked({0, 0});
        CHECK(dt.snapGeometry().size() == 1);
        dt.pointPicked({10, 0});
        dt.pointPicked({10, 10});
        const auto geo = dt.snapGeometry();
        CHECK(geo.size() == 1);
        if (!geo.empty()) {
            std::vector<SnapPoint> sp;
            geo.front()->snapPoints(sp);
            bool end = false, mid = false;
            for (const SnapPoint& s : sp) {
                end = end || (s.type == SnapType::Endpoint && near(s.point.x, 0) && near(s.point.y, 0));
                mid = mid || (s.type == SnapType::Midpoint && near(s.point.x, 10) && near(s.point.y, 5));
            }
            CHECK(end && mid);
        }
        dt.cancel();
    }

    // Copiar e colar entre desenhos: coordenadas originais, deslocado e como bloco.
    {
        Document src;
        Layer roads;
        roads.name = QStringLiteral("Ruas");
        roads.color = Color::fromIndex(3);
        std::vector<Layer> layers = src.layers();
        layers.push_back(roads);
        src.setLayers(layers, QStringLiteral("0"), {}, QStringLiteral("layers"));
        auto line = std::make_shared<LineEntity>(WorldPoint{500000, 7500000}, WorldPoint{500100, 7500050});
        line->props.layer = QStringLiteral("Ruas");
        const auto ids = src.addEntities({line, std::make_shared<CircleEntity>(WorldPoint{500010, 7500010}, 5)}, QStringLiteral("x"));
        const clipboard::Data data = clipboard::copy(src, ids);
        CHECK(near(data.base.x, 500000) && near(data.base.y, 7500000));
        Document dst;
        CHECK(clipboard::paste(dst, data, data.base, false).size() == 2);
        CHECK(dst.layer(QStringLiteral("Ruas")) != nullptr);
        const auto* l2 = lastOf<LineEntity>(dst);
        CHECK(l2 && near(l2->start.x, 500000) && near(l2->end.y, 7500050) && l2->props.layer == QStringLiteral("Ruas"));
        CHECK(dst.undoStack()->count() == 1); // uma etapa de desfazer
        clipboard::paste(dst, data, data.base + WorldPoint{10, 0}, false);
        CHECK(lastOf<LineEntity>(dst) && near(lastOf<LineEntity>(dst)->start.x, 500010));
        const auto blockIds = clipboard::paste(dst, data, {0, 0}, true);
        CHECK(blockIds.size() == 1);
        const auto* ref = lastOf<BlockReference>(dst);
        CHECK(ref && ref->block && ref->block->entities.size() == 2 && ref->block->name.startsWith(QStringLiteral("A$C")));
        if (ref) {
            const auto content = ref->content();
            Box b;
            for (const auto& e : content)
                b.add(e->bounds(1.0));
            CHECK(near(ref->transform().apply({b.minX, b.minY}).x, 0.0));
        }
        // Isolar: escondidos não aparecem nem são selecionáveis.
        dst.setTempHidden({dst.entity(*dst.selection().begin())});
        CHECK(dst.hasTempHidden());
        dst.setTempHidden({});
        CHECK(!dst.hasTempHidden());
    }

    // Alças (grips): vértice de polilinha, meio de trecho, raio do círculo, canto da viewport.
    {
        PolylineEntity pl({{0, 0}, {10, 0}, {10, 10}}, false);
        std::vector<WorldPoint> g;
        pl.grips(g);
        CHECK(g.size() == 5);
        CHECK(pl.moveGrip(1, {12, 0}) && near(pl.points[1].x, 12));
        CHECK(pl.moveGrip(4, {11, 7}) && near(pl.points[1].y, 2) && near(pl.points[2].y, 12)); // meio do 2º trecho
        CircleEntity c({0, 0}, 5);
        CHECK(c.moveGrip(1, {8, 0}) && near(c.radius, 8));
        ViewportEntity vp({100, 100}, 40, 20, {500, 500}, 0.5);
        const WorldPoint modelAt = vp.paperToModel().apply({90, 95});
        CHECK(vp.moveGrip(2, {140, 130})); // canto de cima à direita
        CHECK(near(vp.width, 60) && near(vp.height, 40));
        CHECK(near(vp.paperToModel().apply({90, 95}).x, modelAt.x) && near(vp.paperToModel().apply({90, 95}).y, modelAt.y));
        // Viewport poligonal: contém / não contém; DXF guarda o contorno.
        ViewportEntity poly({0, 0}, 1, 1, {0, 0}, 1);
        poly.clip = {{0, 0}, {100, 0}, {0, 100}};
        poly.setBox(Box::fromCorners({0, 0}, {100, 100}));
        CHECK(poly.containsPaper({10, 10}) && !poly.containsPaper({80, 80}));
        Document pd;
        const int lay = pd.layouts().front().id;
        auto pv = std::static_pointer_cast<ViewportEntity>(poly.clone());
        pd.setCurrentSpace(lay);
        pd.addEntities({pv}, QStringLiteral("vp"));
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(pd), back, &err));
        bool found = false;
        for (const EntityPtr& e : back.entities)
            if (const auto* v = dynamic_cast<const ViewportEntity*>(e.get()))
                found = v->clip.size() == 3 && near(v->clip[1].x, 100);
        if (!found) {
            int n = 0;
            for (const EntityPtr& e : back.entities)
                if (const auto* v = dynamic_cast<const ViewportEntity*>(e.get()))
                    std::printf("vp clip=%d\n", int(v->clip.size())), ++n;
            std::printf("viewports=%d has CLIP=%d\n", n, int(writeDxfData(pd).contains("CLIP;")));
        }
        CHECK(found);
    }

    // 3D: elevação da polilinha, Z das pontas da linha e do círculo vão e voltam no DXF.
    {
        Document zd;
        auto pl = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{0, 0}, {10, 0}, {10, 10}}, false);
        pl->elevation = 12.5;
        auto ln = std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0});
        ln->elevation = 2.0;
        ln->endZ = 6.0;
        auto ci = std::make_shared<CircleEntity>(WorldPoint{5, 5}, 2.0);
        ci->elevation = -3.0;
        zd.addEntities({pl, ln, ci}, QStringLiteral("z"));
        CHECK(near(ln->zAt({5, 0}), 4.0));
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(zd), back, &err));
        int ok = 0;
        for (const EntityPtr& e : back.entities) {
            if (e->type() == EntityType::Polyline && near(e->elevation, 12.5))
                ++ok;
            if (const auto* l = dynamic_cast<const LineEntity*>(e.get()); l && near(l->elevation, 2.0) && near(l->endZ, 6.0))
                ++ok;
            if (e->type() == EntityType::Circle && near(e->elevation, -3.0))
                ++ok;
        }
        CHECK(ok == 3);
    }

    // Polilinha com arcos (bulge): comprimento, área, arco por um ponto, vértices.
    {
        PolylineEntity q({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
        CHECK(near(q.area(), 100.0));
        // Trecho de baixo vira meia-volta para fora (passa por (5,-5)): área + meio círculo.
        q.setSegmentThrough(0, {5, -5});
        CHECK(near(q.bulge(0), -1.0, 1e-9) || near(q.bulge(0), 1.0, 1e-9));
        CHECK(near(q.area(), 100.0 + kPi * 25 / 2, 1e-6));
        CHECK(near(q.length(), 30.0 + 5 * kPi, 1e-6));
        CHECK(near(q.segmentMid(0).y, -5.0, 1e-9));
        // Para dentro: tira o meio círculo.
        q.setSegmentThrough(0, {5, 5});
        CHECK(near(q.area(), 100.0 - kPi * 25 / 2, 1e-6));
        // Espelhar troca o sentido; a área continua.
        q.mirror({0, 20}, {10, 20});
        CHECK(near(q.area(), 100.0 - kPi * 25 / 2, 1e-6));
        // Adicionar e remover vértice.
        PolylineEntity w({{0, 0}, {10, 0}, {20, 0}}, false);
        w.insertVertex(0, {5, 3});
        CHECK(w.points.size() == 4 && near(w.points[1].y, 3.0));
        CHECK(w.removeVertex(1) && w.points.size() == 3 && near(w.length(), 20.0));
        // DXF: o arco volta igual.
        Document bd;
        auto arcPl = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{0, 0}, {10, 0}, {10, 5}}, false);
        arcPl->setBulge(0, 0.5);
        bd.addEntities({arcPl}, QStringLiteral("p"));
        const QByteArray bdata = writeDxfData(bd);
        DxfDrawing br;
        QString berr;
        CHECK(readDxfData(bdata, br, &berr));
        const PolylineEntity* back = nullptr;
        for (const auto& e : br.entities)
            if (auto* x = dynamic_cast<const PolylineEntity*>(e.get()))
                back = x;
        CHECK(back && near(back->bulge(0), 0.5) && near(back->bulge(1), 0.0) && near(back->length(), arcPl->length(), 1e-9));
        // EXPLODE: o trecho em arco vira arco.
        ToolManager bt(&bd);
        bd.select({lastIdOf<PolylineEntity>(bd)}, false);
        bt.start("X");
        CHECK(lastOf<ArcEntity>(bd) && lastOf<LineEntity>(bd));
    }

    // Elipse: eixo e fim, centro, rotação, arco; DXF; espelho.
    {
        Document ed;
        ToolManager et(&ed);
        et.start("EL");
        et.pointPicked({0, 0});
        et.pointPicked({20, 0});
        et.input("5");
        auto el = lastOf<EllipseEntity>(ed);
        CHECK(el && near(el->center.x, 10.0) && near(el->majorRadius(), 10.0) && near(el->minorRadius(), 5.0) && el->isFull());
        CHECK(near(el->area(), kPi * 50.0) && el->length() > 48.4 && el->length() < 48.5); // perímetro ≈ 48,442
        et.start("EL");
        et.input("C");
        et.pointPicked({100, 100});
        et.pointPicked({100, 104});   // eixo de 4 para cima
        et.pointPicked({112, 100});   // outro eixo maior (12): troca
        el = lastOf<EllipseEntity>(ed);
        CHECK(el && near(el->majorRadius(), 12.0) && near(el->minorRadius(), 4.0));
        et.start("EL");
        et.input("C");
        et.pointPicked({0, 0});
        et.pointPicked({10, 0});
        et.input("R");
        et.input("60");
        CHECK(near(lastOf<EllipseEntity>(ed)->minorRadius(), 5.0));
        // Arco de elipse de 0° a 90°.
        et.start("EL");
        et.input("A");
        et.pointPicked({-10, 0});
        et.pointPicked({10, 0});
        et.input("5");
        et.input("0");
        et.input("90");
        el = lastOf<EllipseEntity>(ed);
        CHECK(el && !el->isFull() && near(el->pointAt(el->startParam).x, 10.0) && near(el->pointAt(el->endParam).y, 5.0));
        // DXF ida e volta.
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(ed), back, &err));
        int ellipses = 0;
        for (const auto& e : back.entities)
            if (dynamic_cast<const EllipseEntity*>(e.get()))
                ++ellipses;
        CHECK(ellipses == 4);
        // Espelho do arco no eixo X: o fim (0,5) vai para (0,-5).
        auto m = std::static_pointer_cast<EllipseEntity>(el->clone());
        m->mirror({0, 0}, {1, 0});
        const WorldPoint a0 = m->pointAt(m->startParam), a1 = m->pointAt(m->endParam);
        CHECK((near(a0.y, -5.0) && near(a1.x, 10.0)) || (near(a1.y, -5.0) && near(a0.x, 10.0)));
    }

    // SPLINE: passa pelos pontos; CV; DXF ida e volta; alça move ponto de ajuste.
    {
        Document sd;
        ToolManager st(&sd);
        st.start("SPL");
        st.pointPicked({0, 0});
        st.pointPicked({10, 5});
        st.pointPicked({20, 0});
        st.pointPicked({30, 5});
        st.enter();
        auto sp = lastOf<SplineEntity>(sd);
        CHECK(sp && sp->fit.size() == 4 && sp->control.size() == 4 && sp->degree == 3);
        // A curva passa pelos pontos.
        const auto pts = sp->evaluate(4000);
        for (WorldPoint f : sp->fit) {
            double best = 1e9;
            for (WorldPoint q : pts)
                best = std::min(best, distance(q, f));
            CHECK(best < 0.05);
        }
        CHECK(near(pts.front().x, 0.0) && near(pts.back().x, 30.0));
        st.start("SPL");
        st.input("M");
        st.pointPicked({0, 0});
        st.pointPicked({10, 10});
        st.pointPicked({20, 10});
        st.pointPicked({30, 0});
        st.pointPicked({40, 0});
        st.enter();
        sp = lastOf<SplineEntity>(sd);
        CHECK(sp && sp->fit.empty() && sp->control.size() == 5 && sp->knots.size() == 9);
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(sd), back, &err));
        int splines = 0;
        for (const auto& e : back.entities)
            if (auto* q = dynamic_cast<const SplineEntity*>(e.get()); q && q->control.size() >= 4)
                ++splines;
        CHECK(splines == 2);
        // Paralela de spline e de elipse vira polilinha.
        CHECK(modify::offset(*lastOf<SplineEntity>(sd), 1.0, {20, -5}) != nullptr);
        CHECK(modify::offset(EllipseEntity({0, 0}, {10, 0}, 0.5), 1.0, {20, 0}) != nullptr);
        auto moved = std::static_pointer_cast<SplineEntity>(lastOf<SplineEntity>(sd)->clone());
        CHECK(moved->moveGrip(0, {-5, 0}) && near(moved->evaluate(16).front().x, -5.0));
    }

    // WIPEOUT: pontos; DXF ida e volta com o contorno certo; molduras.
    {
        Document wd;
        ToolManager wt(&wd);
        wt.start("WIPEOUT");
        wt.pointPicked({100, 200});
        wt.pointPicked({110, 200});
        wt.pointPicked({110, 205});
        wt.pointPicked({100, 207});
        wt.enter();
        auto w = lastOf<HatchEntity>(wd);
        CHECK(w && w->wipeout && w->loops.front().size() == 4);
        DxfDrawing back;
        QString err;
        const QByteArray data = writeDxfData(wd);
        CHECK(data.contains("WIPEOUT") && data.contains("AcDbWipeout"));
        CHECK(readDxfData(data, back, &err));
        const HatchEntity* rb = nullptr;
        for (const auto& e : back.entities)
            if (auto* h = dynamic_cast<const HatchEntity*>(e.get()); h && h->wipeout)
                rb = h;
        CHECK(rb && rb->loops.front().size() == 4 && near(rb->loops.front()[3].y, 207.0) && near(rb->loops.front()[1].x, 110.0));
        wt.start("WIPEOUT");
        wt.input("F");
        wt.input("OFF");
        CHECK(!lastOf<HatchEntity>(wd)->wipeoutFrame);
    }

    // DONUT, DIVIDE, MEASURE, REVCLOUD, BOUNDARY.
    {
        Document dd;
        ToolManager dt(&dd);
        dt.start("DONUT");
        dt.input("2");
        dt.input("4");
        dt.pointPicked({0, 0});
        dt.enter();
        auto h = lastOf<HatchEntity>(dd);
        CHECK(h && h->loops.size() == 2);
        dd.addNewEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0})}, QStringLiteral("t"));
        const quint64 lineId = lastIdOf<LineEntity>(dd);
        dt.setViewScale(10.0);
        dt.start("DIVIDE");
        dt.pointPicked({5, 0});
        dt.input("4");
        int pts = 0;
        for (const auto& [id, e] : dd.entities())
            if (auto* p = dynamic_cast<const PointEntity*>(e.get()); p && std::abs(p->position.y) < 1e-9)
                ++pts;
        CHECK(pts == 3 && !dt.isActive());
        dt.start("MEASURE");
        dt.pointPicked({4, 0}); // longe dos pontos do DIVIDE
        dt.input("3");
        pts = 0;
        for (const auto& [id, e] : dd.entities())
            if (dynamic_cast<const PointEntity*>(e.get()))
                ++pts;
        CHECK(pts == 6); // 3 do DIVIDE + 3 do MEASURE (3, 6, 9)
        (void)lineId;
        // Nuvem retangular: polilinha fechada com arcos.
        dt.start("REVCLOUD");
        dt.pointPicked({0, 0});
        dt.pointPicked({20, 10});
        auto cloud = lastOf<PolylineEntity>(dd);
        CHECK(cloud && cloud->closed && cloud->hasArcs() && cloud->area() > 200.0);
        // Objeto: retângulo vira nuvem; "Reverse direction" Sim inverte os arcos.
        {
            const quint64 rect = dd.addEntities({std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{100, 0}, {120, 0}, {120, 10}, {100, 10}}, true)}, "r").front();
            dt.setViewScale(10.0);
            CHECK(dt.start("REVCLOUD"));
            dt.enter();                 // <Object>
            dt.pointPicked({110, 0});
            dt.input("Y");
            auto c = std::dynamic_pointer_cast<const PolylineEntity>(dd.entity(rect));
            CHECK(c && c->hasArcs() && c->bulge(0) < 0 && !dt.isActive());
            // Modify: troca o lado de baixo por um caminho mais baixo.
            CHECK(dt.start("REVCLOUD"));
            dt.input("M");
            dt.pointPicked({110, 0});
            dt.pointPicked({101, 0});
            dt.pointPicked({110, -8});
            dt.pointPicked({119, 0});
            dt.enter();
            dt.pointPicked({110, 0.5}); // lado para apagar: o de baixo antigo
            dt.enter();                 // <No>
            auto m = std::dynamic_pointer_cast<const PolylineEntity>(dd.entity(rect));
            double minY = 1e9;
            for (const WorldPoint& q : m->points)
                minY = std::min(minY, q.y);
            CHECK(m && minY < -5.0);
            // Poligonal com Undo e o tipo lembrado.
            CHECK(dt.start("REVCLOUD"));
            dt.input("P");
            dt.pointPicked({200, 0});
            dt.pointPicked({220, 0});
            dt.pointPicked({999, 999});
            dt.input("U");
            dt.pointPicked({210, 15});
            dt.enter();
            auto pg = lastOf<PolylineEntity>(dd);
            CHECK(pg && pg->closed && pg->hasArcs() && std::abs(pg->area()) > 100.0 && std::abs(pg->area()) < 400.0);
            CHECK(dt.start("REVCLOUD"));
            dt.input("R"); // volta ao retangular para os outros testes
            dt.cancel();
        }
        // Contorno de um quadrado feito de linhas.
        Document bd2;
        ToolManager bt2(&bd2);
        bt2.setViewScale(10.0);
        for (auto [a, b] : std::vector<std::pair<WorldPoint, WorldPoint>>{{{0, 0}, {10, 0}}, {{10, 0}, {10, 10}}, {{10, 10}, {0, 10}}, {{0, 10}, {0, 0}}})
            bd2.addNewEntities({std::make_shared<LineEntity>(a, b)}, QStringLiteral("t"));
        bt2.start("BO");
        bt2.pointPicked({5, 5});
        bt2.enter();
        auto bo = lastOf<PolylineEntity>(bd2);
        CHECK(bo && bo->closed && near(std::abs(bo->area()), 100.0, 1e-6));
    }

    // XLINE e RAY.
    {
        Document xd;
        ToolManager xt(&xd);
        xt.start("XL");
        xt.input("H");
        xt.pointPicked({5, 7});
        xt.enter();
        auto x = lastOf<XLineEntity>(xd);
        CHECK(x && !x->ray && near(x->dir.x, 1.0) && near(x->base.y, 7.0));
        xt.start("XL");
        xt.input("B");
        xt.pointPicked({0, 0});
        xt.pointPicked({10, 0});
        xt.pointPicked({0, 10});
        xt.enter();
        x = lastOf<XLineEntity>(xd);
        CHECK(x && near(x->dir.x, std::sqrt(0.5)) && near(x->dir.y, std::sqrt(0.5)));
        xt.start("XL");
        xt.input("O");
        xt.input("3");
        xt.pointPicked({20, 7}); // a horizontal y=7
        xt.pointPicked({20, 0}); // lado de baixo
        xt.enter();
        x = lastOf<XLineEntity>(xd);
        CHECK(x && near(x->base.y, 4.0) && near(std::abs(x->dir.x), 1.0));
        xt.start("RAY");
        xt.pointPicked({1, 1});
        xt.pointPicked({1, 5});
        xt.enter();
        x = lastOf<XLineEntity>(xd);
        CHECK(x && x->ray && near(x->dir.y, 1.0));
        // Zoom tudo ignora o infinito; DXF ida e volta.
        CHECK(xd.bounds(1.0).maxX - xd.bounds(1.0).minX < 100.0);
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(xd), back, &err));
        int rays = 0, xls = 0;
        for (const auto& e : back.entities)
            if (auto* q = dynamic_cast<const XLineEntity*>(e.get()))
                (q->ray ? rays : xls)++;
        CHECK(rays == 1 && xls == 3);
    }

    // Variantes de círculo e arco (como no CAD).
    {
        Document cd;
        ToolManager ct(&cd);
        ct.start("C");
        ct.pointPicked({0, 0});
        ct.input("D");
        ct.input("10");
        CHECK(lastOf<CircleEntity>(cd) && near(lastOf<CircleEntity>(cd)->radius, 5.0));
        ct.start("C");
        ct.input("2P");
        ct.pointPicked({0, 0});
        ct.pointPicked({10, 0});
        CHECK(near(lastOf<CircleEntity>(cd)->radius, 5.0) && near(lastOf<CircleEntity>(cd)->center.x, 5.0));
        ct.start("C");
        ct.input("3P");
        ct.pointPicked({-3, 0});
        ct.pointPicked({0, 3});
        ct.pointPicked({3, 0});
        CHECK(near(lastOf<CircleEntity>(cd)->radius, 3.0) && near(lastOf<CircleEntity>(cd)->center.y, 0.0));
        // TTR entre duas linhas em L: centro em (2,2) com raio 2.
        cd.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{20, 0}),
                        std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{0, 20})}, QStringLiteral("l"));
        ct.start("C");
        ct.input("TTR");
        ct.pointPicked({3, 0});
        ct.pointPicked({0, 3});
        ct.input("2");
        const auto* ttr = lastOf<CircleEntity>(cd);
        CHECK(ttr && near(ttr->radius, 2.0) && near(ttr->center.x, 2.0, 1e-6) && near(ttr->center.y, 2.0, 1e-6));
        // TTT: duas linhas em L e a linha x + y = 10 → círculo inscrito no triângulo.
        cd.addEntities({std::make_shared<LineEntity>(WorldPoint{10, 0}, WorldPoint{0, 10})}, QStringLiteral("l"));
        ct.start("C");
        ct.input("TTT");
        ct.pointPicked({4, 0});
        ct.pointPicked({0, 4});
        ct.pointPicked({5, 5});
        const auto* ttt = lastOf<CircleEntity>(cd);
        const double rin = 10.0 / (2.0 + std::sqrt(2.0)); // raio do inscrito (catetos 10)
        CHECK(ttt && near(ttt->radius, rin, 1e-5) && near(ttt->center.x, rin, 1e-5));
        // Arco Início, Centro, Fim: quarto de círculo anti-horário.
        ct.start("A");
        ct.pointPicked({10, 0});
        ct.input("C");
        ct.pointPicked({0, 0});
        ct.pointPicked({0, 10});
        const auto* sce = lastOf<ArcEntity>(cd);
        CHECK(sce && near(sce->radius, 10.0) && near(sce->sweep, kPi / 2, 1e-9));
        // Início, Fim, Raio.
        ct.start("A");
        ct.pointPicked({10, 0});
        ct.input("E");
        ct.pointPicked({-10, 0});
        ct.input("R");
        ct.input("10");
        const auto* ser = lastOf<ArcEntity>(cd);
        CHECK(ser && near(ser->radius, 10.0) && near(ser->sweep, kPi, 1e-9));
        // Início, Centro, Ângulo (menu): 90 graus.
        ct.start("A");
        ct.setArcStartMode(QStringLiteral("CA"));
        ct.pointPicked({5, 0});
        ct.pointPicked({0, 0});
        ct.input("90");
        CHECK(near(lastOf<ArcEntity>(cd)->sweep, kPi / 2, 1e-9) && near(lastOf<ArcEntity>(cd)->radius, 5.0));
        // Continuar: arco tangente ao fim da última linha (0,0)-(10,0), indo até (20,10).
        cd.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0})}, QStringLiteral("l"));
        ct.start("A");
        ct.enter();
        ct.pointPicked({20, 10});
        const auto* cont = lastOf<ArcEntity>(cd);
        CHECK(cont && near(cont->radius, 10.0) && near(cont->center.x, 10.0) && near(cont->center.y, 10.0));
    }

    // Layouts: copiar (com o que tem dentro), mover, apagar vários de uma vez.
    {
        Document ld;
        const int a = ld.layouts().front().id;
        const int b = ld.addLayout(QStringLiteral("B"), QStringLiteral("n"));
        const int c = ld.addLayout(QStringLiteral("C"), QStringLiteral("n"));
        ld.setCurrentSpace(a);
        ld.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0})}, QStringLiteral("l"));
        ld.setCurrentSpace(0);
        const int copy = ld.copyLayout(a, 1);
        CHECK(ld.layouts().size() == 4 && ld.layouts()[1].id == copy);
        int inCopy = 0;
        for (const auto& [id, e] : ld.entities())
            inCopy += e->space == copy;
        CHECK(inCopy == 1);
        CHECK(ld.moveLayout(a, 3) && ld.layouts().back().id == a);
        CHECK(ld.deleteLayouts({b, c}) && ld.layouts().size() == 2);
        CHECK(!ld.deleteLayouts({a, copy})); // sempre fica um
        ld.undoStack()->undo();
        CHECK(ld.layouts().size() == 4);
    }

    // Editor de blocos (BEDIT) e bloco dinâmico: parâmetro linear + esticar, visibilidade.
    {
        Document bd;
        ToolManager bt(&bd);
        BlockDefinition gate;
        gate.name = QStringLiteral("PORTAO");
        gate.entities.push_back(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{0, 0}, {4, 0}, {4, 1}, {0, 1}}, true));
        gate.entities.push_back(std::make_shared<CircleEntity>(WorldPoint{2, 3}, 0.5));
        bd.defineBlock(gate, {}, false, QStringLiteral("test"));
        CHECK(bd.openBlockEditor(QStringLiteral("PORTAO"), 0.2));
        CHECK(bd.inBlockEditor() && bd.editSpace() == kBlockEditorSpace);
        const int before = bd.drawingUndoStack()->count();
        // Parâmetro linear de (0,0) a (4,0).
        CHECK(bt.start(QStringLiteral("BPARAMLINEAR")));
        bt.pointPicked({0, 0});
        bt.pointPicked({4, 0});
        CHECK(!bt.isActive());
        quint64 polyId = 0, circleId = 0;
        for (const auto& [id, e] : bd.entities()) {
            if (e->space == kBlockEditorSpace && e->type() == EntityType::Polyline)
                polyId = id;
            if (e->space == kBlockEditorSpace && e->type() == EntityType::Circle)
                circleId = id;
        }
        CHECK(polyId && circleId);
        // Ação Esticar: objetos, parâmetro, janela em volta do lado direito.
        bd.select({polyId});
        CHECK(bt.start(QStringLiteral("BACTIONSTRETCH")));
        bt.pointPicked({2, 0}); // clica no parâmetro (no meio da linha dele)
        bt.pointPicked({3.5, -0.5});
        bt.pointPicked({4.5, 1.5});
        CHECK(!bt.isActive());
        // Visibilidade: estado "SemCirculo" esconde o círculo.
        CHECK(bt.start(QStringLiteral("BPARAMVISIBILITY")));
        bt.pointPicked({-1, 2});
        const quint64 vis = bd.visibilityParameterId();
        CHECK(vis != 0);
        if (vis) {
            auto pe = std::static_pointer_cast<BlockParameterEntity>(bd.entity(vis)->clone());
            pe->param.states = {QStringLiteral("ComCirculo"), QStringLiteral("SemCirculo")};
            pe->hiddenIds = {{}, {}};
            bd.replaceEntities({{vis, pe}}, QStringLiteral("states"));
            bd.setBlockEditorState(1);
            bd.select({circleId});
            CHECK(bt.start(QStringLiteral("BVHIDE")));
            CHECK(bd.blockEditorHidden().count(circleId) == 1);
        }
        CHECK(bd.blockEditorModified());
        CHECK(bd.saveBlockEditor(QStringLiteral("PORTAO")));
        CHECK(bd.drawingUndoStack()->count() == before + 1);
        bd.closeBlockEditor();
        CHECK(!bd.inBlockEditor());
        for (const auto& [id, e] : bd.entities())
            CHECK(e->space != kBlockEditorSpace);
        const BlockDefPtr def = bd.block(QStringLiteral("PORTAO"));
        CHECK(def && def->isDynamic() && def->parameters.size() == 2 && def->actions.size() == 1);
        if (def && def->isDynamic() && !def->actions.empty()) {
            CHECK(def->actions[0].kind == BlockAction::Kind::Stretch && def->actions[0].entities == std::vector<int>{0});
            BlockReference ref(def, {100, 100});
            CHECK(ref.content().size() == 2); // estado padrão mostra tudo
            const BlockParameter* dist = def->parameter(QStringLiteral("Distance1"));
            CHECK(dist && near(ref.value(*dist).a, 4.0));
            if (dist) {
                DynValue v = ref.value(*dist);
                v.a = 6.5;
                ref.setValue(*dist, v);
                const auto* poly = dynamic_cast<const PolylineEntity*>(ref.content()[0].get());
                CHECK(poly && near(poly->points[1].x, 6.5) && near(poly->points[2].x, 6.5) && near(poly->points[3].x, 0.0));
                CHECK(ref.isCustomized());
                // Alça na posição do valor; arrastar a alça para x=5 dá 5.
                CHECK(near(dynGripPoint(*dist, ref.value(*dist)).x, 6.5));
                CHECK(near(dynValueFromPoint(*dist, {5, 3}, v).a, 5.0));
            }
            const BlockParameter* visp = def->parameter(QStringLiteral("Visibility1"));
            CHECK(visp && visp->states.size() == 2);
            if (visp) {
                DynValue s = ref.value(*visp);
                s.state = QStringLiteral("SemCirculo");
                ref.setValue(*visp, s);
                CHECK(ref.content().size() == 1);
            }
            // Ajuste do valor: incremento e limites.
            BlockParameter lim = *dist;
            lim.minValue = 2;
            lim.maxValue = 10;
            lim.increment = 0.5;
            CHECK(near(lim.constrain(7.3), 7.5) && near(lim.constrain(50), 10) && near(lim.constrain(0.2), 2));
        }
        // DXF: o bloco dinâmico e os valores voltam; o AutoCAD vê um *U com a forma esticada.
        if (def && def->isDynamic()) {
            const BlockParameter* dist = def->parameter(QStringLiteral("Distance1"));
            auto ref = std::make_shared<BlockReference>(def, WorldPoint{100, 100});
            DynValue v = ref->value(*dist);
            v.a = 7.0;
            ref->setValue(*dist, v);
            auto plain = std::make_shared<BlockReference>(def, WorldPoint{0, 50});
            bd.addEntities({ref, plain}, QStringLiteral("refs"));
            const QByteArray data = writeDxfData(bd);
            CHECK(data.contains("APPROADS_DYN") && data.contains("*U1"));
            if (const QString dump = qEnvironmentVariable("APPROADS_DUMP_DYN"); !dump.isEmpty()) {
                QFile f(dump);
                if (f.open(QIODevice::WriteOnly))
                    f.write(data);
            }
            DxfDrawing back;
            QString error;
            CHECK(readDxfData(data, back, &error));
            CHECK(back.tables.blocks.count(QStringLiteral("PORTAO")) == 1 && back.tables.blocks.count(QStringLiteral("*U1")) == 0);
            int dynRefs = 0;
            for (const EntityPtr& e : back.entities)
                if (const auto* r = dynamic_cast<const BlockReference*>(e.get()); r && r->block) {
                    CHECK(r->block->name == QStringLiteral("PORTAO") && r->block->isDynamic());
                    const BlockParameter* d2 = r->block->parameter(QStringLiteral("Distance1"));
                    CHECK(d2 && r->block->actions.size() == 1);
                    if (d2 && r->isCustomized()) {
                        ++dynRefs;
                        CHECK(near(r->value(*d2).a, 7.0));
                        const auto* poly = dynamic_cast<const PolylineEntity*>(r->content()[0].get());
                        CHECK(poly && near(poly->points[1].x, 7.0));
                    }
                }
            CHECK(dynRefs == 1);
        }
        // Abrir de novo: parâmetros e ações voltam como objetos do editor.
        CHECK(bd.openBlockEditor(QStringLiteral("PORTAO"), 0.2));
        int params = 0, actions = 0;
        for (const auto& [id, e] : bd.entities()) {
            params += e->type() == EntityType::BlockParameter;
            actions += e->type() == EntityType::BlockAction;
        }
        CHECK(params == 2 && actions == 1);
        bd.closeBlockEditor();
    }

    // BREAK, JOIN, LENGTHEN, REVERSE, PEDIT, OVERKILL, DRAWORDER
    {
        const double E = 500000.0, N = 7400000.0;
        Document d;
        ToolManager t(&d);
        auto add = [&](std::shared_ptr<Entity> e) { return d.addEntities({e}, "add").front(); };
        auto count = [&](EntityType ty) { int n = 0; for (const auto& [id, e] : d.entities()) n += e->type() == ty; return n; };

        // BREAK numa linha: clica em E+3 e segundo ponto E+7 -> 2 linhas.
        const quint64 l1 = add(std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 10, N}));
        CHECK(t.start("BR"));
        t.pointPicked({E + 3, N});
        t.pointPicked({E + 7, N});
        CHECK(!t.isActive() && count(EntityType::Line) == 2);
        const auto* first = dynamic_cast<const LineEntity*>(d.entity(l1).get());
        CHECK(first && near(first->end.x, E + 3));
        // JOIN as duas de volta (mesma reta, com espaço): uma linha de 10.
        d.clearSelection();
        for (const auto& [id, e] : d.entities()) d.select({id});
        CHECK(t.start("J"));
        CHECK(count(EntityType::Line) == 1);
        const auto* joined = lastOf<LineEntity>(d);
        CHECK(joined && near(std::abs(joined->end.x - joined->start.x), 10.0));
        // BREAKATPOINT em círculo não vale (360); em arco divide.
        const quint64 arc = add(std::make_shared<ArcEntity>(WorldPoint{E + 100, N}, 10.0, 0.0, kPi));
        CHECK(t.start("BREAKATPOINT"));
        t.pointPicked({E + 100, N + 10});
        t.pointPicked({E + 100, N + 10});
        CHECK(count(EntityType::Arc) == 2);
        const auto* half = dynamic_cast<const ArcEntity*>(d.entity(arc).get());
        CHECK(half && near(half->sweep, kPi / 2, 1e-6));
        // JOIN de linha + arco que se tocam -> polilinha.
        d.clearSelection();
        const quint64 a = add(std::make_shared<LineEntity>(WorldPoint{E + 200, N}, WorldPoint{E + 210, N}));
        const quint64 b = add(std::make_shared<LineEntity>(WorldPoint{E + 210, N}, WorldPoint{E + 210, N + 10}));
        d.select({a, b});
        CHECK(t.start("JOIN"));
        const auto* pl = dynamic_cast<const PolylineEntity*>(d.entity(a).get());
        CHECK(pl && pl->points.size() == 3 && !d.entity(b));
        // REVERSE da polilinha.
        d.select({a});
        CHECK(t.start("REVERSE"));
        pl = dynamic_cast<const PolylineEntity*>(d.entity(a).get());
        CHECK(pl && near(pl->points.front().y, N + 10));
        // LENGTHEN Delta 5 na ponta perto de E+200 (agora o fim).
        CHECK(t.start("LEN"));
        t.input("DE");
        t.input("5");
        t.pointPicked({E + 201, N});
        pl = dynamic_cast<const PolylineEntity*>(d.entity(a).get());
        CHECK(pl && near(pl->points.back().x, E + 195));
        t.input("U");
        pl = dynamic_cast<const PolylineEntity*>(d.entity(a).get());
        CHECK(pl && near(pl->points.back().x, E + 200));
        t.enter();
        CHECK(!t.isActive());
        // LENGTHEN Total 50 numa linha.
        const quint64 l2 = add(std::make_shared<LineEntity>(WorldPoint{E + 300, N}, WorldPoint{E + 320, N}));
        t.start("LEN");
        t.input("T");
        t.input("50");
        t.pointPicked({E + 319, N});
        t.enter();
        const auto* l2p = dynamic_cast<const LineEntity*>(d.entity(l2).get());
        CHECK(l2p && near(l2p->end.x, E + 350));
        // PEDIT: linha vira polilinha, Fechar não (só 2 pontos), Ajustar, Desfazer curvas.
        t.start("PE");
        t.pointPicked({E + 330, N});
        t.enter(); // <Y>
        CHECK(d.entity(l2)->type() == EntityType::Polyline);
        t.enter();
        const quint64 sq = add(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{E + 400, N}, {E + 410, N}, {E + 410, N + 10}, {E + 400, N + 10}}, false));
        t.start("PE");
        t.pointPicked({E + 405, N});
        t.input("C");
        CHECK(static_cast<const PolylineEntity&>(*d.entity(sq)).closed);
        t.input("F");
        CHECK(static_cast<const PolylineEntity&>(*d.entity(sq)).hasArcs());
        t.input("D");
        CHECK(!static_cast<const PolylineEntity&>(*d.entity(sq)).hasArcs());
        t.input("U");
        CHECK(static_cast<const PolylineEntity&>(*d.entity(sq)).hasArcs());
        t.enter();
        // OVERKILL: círculo duplicado e linhas sobrepostas.
        Document o;
        ToolManager to(&o);
        const auto c1 = o.addEntities({std::make_shared<CircleEntity>(WorldPoint{E, N}, 5.0)}, "a").front();
        const auto c2 = o.addEntities({std::make_shared<CircleEntity>(WorldPoint{E, N}, 5.0)}, "a").front();
        o.addEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 10, N})}, "a");
        o.addEntities({std::make_shared<LineEntity>(WorldPoint{E + 5, N}, WorldPoint{E + 15, N})}, "a");
        for (const auto& [id, e] : o.entities()) o.select({id});
        CHECK(to.start("OVERKILL"));
        CHECK(o.entities().size() == 2 && o.entity(c1) && !o.entity(c2));
        // DRAWORDER: o primeiro círculo vai para frente (fica por último).
        o.clearSelection();
        o.select({c1});
        CHECK(to.start("DRAWORDER"));
        to.input("F");
        CHECK(!to.isActive() && o.drawOrdered().back()->first == c1 && o.entity(c1));
    }

    // REGION, HELIX, GRADIENT
    {
        const double E = 500000.0, N = 7400000.0;
        Document d;
        ToolManager t(&d);
        const auto l1 = d.addEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 10, N})}, "a").front();
        const auto l2 = d.addEntities({std::make_shared<LineEntity>(WorldPoint{E + 10, N}, WorldPoint{E + 10, N + 10})}, "a").front();
        const auto l3 = d.addEntities({std::make_shared<LineEntity>(WorldPoint{E + 10, N + 10}, WorldPoint{E, N})}, "a").front();
        d.select({l1, l2, l3});
        CHECK(t.start("REGION"));
        CHECK(d.entities().size() == 1);
        const auto* reg = dynamic_cast<const PolylineEntity*>(d.entities().begin()->second.get());
        CHECK(reg && reg->closed && near(reg->area(), 50.0, 1e-6));
        CHECK(t.start("HELIX"));
        t.pointPicked({E + 100, N});
        t.input("5");
        t.input("2");
        t.input("T");
        t.input("4");
        t.input("10");
        CHECK(!t.isActive() && lastOf<SplineEntity>(d) != nullptr);
        // Gradiente: valor 0 numa ponta e 1 na outra; DXF ida e volta.
        HatchEntity g({{{0, 0}, {10, 0}, {10, 5}, {0, 5}}}, QStringLiteral("GR_LINEAR"), 1.0, 0.0);
        g.gradColor2 = Color::fromIndex(3);
        CHECK(near(g.gradientValue({0, 2}), 0.0) && near(g.gradientValue({10, 2}), 1.0) && g.isSolid());
        Document gd;
        gd.addEntities({std::make_shared<HatchEntity>(g)}, "a");
        const QString file = QDir::temp().filePath(QStringLiteral("approads_gradient_test.dxf"));
        QString err;
        CHECK(writeDxfFile(file, gd, &err));
        DxfDrawing back;
        CHECK(readDxfFile(file, back, &err));
        const HatchEntity* gh = nullptr;
        for (const auto& e : back.entities)
            if (e->type() == EntityType::Hatch)
                gh = static_cast<const HatchEntity*>(e.get());
        CHECK(gh && gh->pattern == QLatin1String("GR_LINEAR") && gh->gradColor2 == Color::fromIndex(3));
        QFile::remove(file);
    }

    // Estados de layer (LAYERSTATE), LAYMRG
    {
        Document d;
        std::vector<Layer> layers = d.layers();
        Layer a; a.name = QStringLiteral("Pista");
        Layer b; b.name = QStringLiteral("Eixo"); b.color = Color::fromIndex(1);
        layers.push_back(a);
        layers.push_back(b);
        CHECK(d.setLayers(layers, QStringLiteral("0"), {}, "l"));
        auto line = std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0});
        line->props.layer = QStringLiteral("Eixo");
        const quint64 lineId = d.addEntities({line}, "a").front();
        // Guarda, muda, volta.
        d.setLayerStates({d.captureLayerState(QStringLiteral("Tudo ligado"), QStringLiteral("x"))}, "s");
        CHECK(d.matchingLayerState() == QLatin1String("Tudo ligado"));
        layers = d.layers();
        for (Layer& l : layers)
            if (l.name == QLatin1String("Pista")) { l.on = false; l.color = Color::fromIndex(3); }
        CHECK(d.setLayers(layers, QStringLiteral("0"), {}, "l"));
        CHECK(d.matchingLayerState().isEmpty());
        CHECK(d.restoreLayerState(QStringLiteral("Tudo ligado")));
        CHECK(d.layer(QStringLiteral("Pista"))->on && d.layer(QStringLiteral("Pista"))->color == Color::fromIndex(7));
        // Só "ligado" volta: a cor fica.
        layers = d.layers();
        for (Layer& l : layers)
            if (l.name == QLatin1String("Pista")) { l.on = false; l.color = Color::fromIndex(3); }
        d.setLayers(layers, QStringLiteral("0"), {}, "l");
        auto states = d.layerStates();
        states[0].restore = LayerState::On;
        d.setLayerStates(states, "s");
        d.restoreLayerState(QStringLiteral("Tudo ligado"));
        CHECK(d.layer(QStringLiteral("Pista"))->on && d.layer(QStringLiteral("Pista"))->color == Color::fromIndex(3));
        // No DXF.
        const QString file = QDir::temp().filePath(QStringLiteral("approads_laystate_test.dxf"));
        QString err;
        CHECK(writeDxfFile(file, d, &err));
        DxfDrawing back;
        CHECK(readDxfFile(file, back, &err));
        CHECK(back.tables.layerStates.size() == 1 && back.tables.layerStates[0].name == QLatin1String("Tudo ligado")
              && back.tables.layerStates[0].restore == LayerState::On && back.tables.layerStates[0].layers.size() == 3);
        QFile::remove(file);
        // LAYMRG pela linha de comando.
        ToolManager t(&d);
        CHECK(t.start("LAYMRG"));
        t.input("N");
        t.input("Eixo");
        t.enter();
        t.input("N");
        t.input("Pista");
        t.input("S");
        CHECK(!t.isActive() && d.layer(QStringLiteral("Eixo")) == nullptr);
        CHECK(d.entity(lineId) && d.entity(lineId)->props.layer == QLatin1String("Pista"));
        d.undoStack()->undo();
        CHECK(d.layer(QStringLiteral("Eixo")) != nullptr);
    }

    // BATTMAN (renomear tag, novo atributo), ATTSYNC, WBLOCK
    {
        Document d;
        BlockDefinition def;
        def.name = QStringLiteral("ESTACA");
        def.entities.push_back(std::make_shared<CircleEntity>(WorldPoint{0, 0}, 1.0));
        def.entities.push_back(std::make_shared<AttributeDefinition>(QStringLiteral("NUM"), QStringLiteral("Numero"), QStringLiteral("0"), WorldPoint{2, 0}, 1.0, 0.0));
        d.defineBlock(def, {}, false, "b");
        auto ref = std::make_shared<BlockReference>(d.block(QStringLiteral("ESTACA")), WorldPoint{100, 100});
        ref->attributes.push_back({QStringLiteral("NUM"), QStringLiteral("E-12")});
        const quint64 refId = d.addEntities({ref}, "i").front();
        CHECK(d.countReferences(QStringLiteral("ESTACA")).first == 1);
        // Renomeia NUM -> ESTACA_NUM e cria COTA: o valor fica, o novo vem com o padrão.
        BlockDefinition nd = *d.block(QStringLiteral("ESTACA"));
        nd.entities.clear();
        nd.entities.push_back(std::make_shared<CircleEntity>(WorldPoint{0, 0}, 1.0));
        nd.entities.push_back(std::make_shared<AttributeDefinition>(QStringLiteral("ESTACA_NUM"), QStringLiteral("Numero"), QStringLiteral("0"), WorldPoint{2, 0}, 1.0, 0.0));
        nd.entities.push_back(std::make_shared<AttributeDefinition>(QStringLiteral("COTA"), QStringLiteral("Cota"), QStringLiteral("100.00"), WorldPoint{2, -2}, 1.0, 0.0));
        CHECK(d.setBlockAttributes(nd, {{QStringLiteral("NUM"), QStringLiteral("ESTACA_NUM")}}, true, "battman"));
        const auto* r2 = static_cast<const BlockReference*>(d.entity(refId).get());
        CHECK(r2->attributes.size() == 2 && r2->attributes[0].tag == QLatin1String("ESTACA_NUM")
              && r2->attributes[0].value == QLatin1String("E-12") && r2->attributes[1].value == QLatin1String("100.00"));
        // Sem sincronizar, depois ATTSYNC pela linha de comando.
        BlockDefinition nd2 = *d.block(QStringLiteral("ESTACA"));
        nd2.entities.pop_back(); // tira COTA
        CHECK(d.setBlockAttributes(nd2, {}, false, "battman"));
        CHECK(static_cast<const BlockReference*>(d.entity(refId).get())->attributes.size() == 2);
        ToolManager t(&d);
        CHECK(t.start("ATTSYNC"));
        t.input("N");
        t.input("estaca");
        t.input("S");
        CHECK(!t.isActive());
        CHECK(static_cast<const BlockReference*>(d.entity(refId).get())->attributes.size() == 1);
        // WBLOCK de um objeto: só o layer usado vai junto, base em 0,0.
        std::vector<Layer> layers = d.layers();
        Layer extra; extra.name = QStringLiteral("Sobra");
        Layer used; used.name = QStringLiteral("Usado");
        layers.push_back(extra);
        layers.push_back(used);
        d.setLayers(layers, QStringLiteral("0"), {}, "l");
        auto line = std::make_shared<LineEntity>(WorldPoint{10, 10}, WorldPoint{20, 10});
        line->props.layer = QStringLiteral("Usado");
        std::shared_ptr<Entity> moved = line->clone();
        moved->move(-10, -10);
        const QString file = QDir::temp().filePath(QStringLiteral("approads_wblock_test.dxf"));
        QString err;
        CHECK(writeEntitiesDxfFile(file, d, {moved}, &err));
        DxfDrawing back;
        CHECK(readDxfFile(file, back, &err));
        bool hasUsed = false, hasExtra = false;
        for (const Layer& l : back.tables.layers) {
            hasUsed |= l.name == QLatin1String("Usado");
            hasExtra |= l.name == QLatin1String("Sobra");
        }
        CHECK(hasUsed && !hasExtra && back.entities.size() == 1 && back.tables.blocks.empty());
        if (!back.entities.empty()) {
            const auto* bl = dynamic_cast<const LineEntity*>(back.entities.front().get());
            CHECK(bl && near(bl->start.x, 0.0) && near(bl->end.x, 10.0));
        }
        QFile::remove(file);
    }

    // Estilos de texto (STYLE)
    {
        Document d;
        std::vector<TextStyle> styles = d.textStyles();
        TextStyle ts;
        ts.name = QStringLiteral("Cotas");
        ts.font = QStringLiteral("Times New Roman");
        ts.italic = true;
        ts.widthFactor = 0.8;
        styles.push_back(ts);
        CHECK(d.setTextStyles(styles, QStringLiteral("Cotas"), {}, "s"));
        CHECK(d.currentTextStyle() == QLatin1String("Cotas"));
        auto text = std::make_shared<TextEntity>(WorldPoint{0, 0}, 2.0, 0.0, QStringLiteral("km 12"));
        d.applyCurrentTextStyle(*text);
        CHECK(text->fontFamily == QLatin1String("Times New Roman") && text->italic && near(text->widthFactor, 0.8));
        const quint64 tid = d.addEntities({text}, "t").front();
        // Renomeia e muda a largura: o texto acompanha.
        styles = d.textStyles();
        styles[1].name = QStringLiteral("Estacas");
        styles[1].widthFactor = 1.2;
        CHECK(d.setTextStyles(styles, QStringLiteral("Estacas"), {{QStringLiteral("Cotas"), QStringLiteral("Estacas")}}, "s"));
        const auto* t2 = static_cast<const TextEntity*>(d.entity(tid).get());
        CHECK(t2->style == QLatin1String("Estacas") && near(t2->widthFactor, 1.2) && d.isTextStyleUsed(QStringLiteral("Estacas")));
        // DXF ida e volta.
        const QString file = QDir::temp().filePath(QStringLiteral("approads_style_test.dxf"));
        QString err;
        CHECK(writeDxfFile(file, d, &err));
        DxfDrawing back;
        CHECK(readDxfFile(file, back, &err));
        bool found = false;
        for (const TextStyle& st : back.tables.textStyles)
            if (st.name == QLatin1String("Estacas"))
                found = st.font == QLatin1String("Times New Roman") && st.italic && near(st.widthFactor, 1.2);
        CHECK(found && back.tables.currentTextStyle == QLatin1String("Estacas"));
        const TextEntity* bt = nullptr;
        for (const auto& e : back.entities)
            if (e->type() == EntityType::Text)
                bt = static_cast<const TextEntity*>(e.get());
        CHECK(bt && bt->style == QLatin1String("Estacas") && bt->fontFamily == QLatin1String("Times New Roman") && near(bt->widthFactor, 1.2));
        QFile::remove(file);
    }

    // Imagens: georreferência (world file), IMAGEATTACH, DXF ida e volta
    {
        const QString dir = QDir::temp().filePath(QStringLiteral("approads_img_test"));
        QDir(dir).removeRecursively();
        QDir().mkpath(dir);
        const QString png = QDir(dir).filePath(QStringLiteral("orto.png"));
        QImage img(200, 100, QImage::Format_RGB32);
        img.fill(Qt::green);
        CHECK(img.save(png));
        // Pixel de 0,5 m; canto de cima à esquerda (centro do pixel) em 500000,25 / 7400000,25 - 0,25.
        QFile wf(QDir(dir).filePath(QStringLiteral("orto.pgw")));
        CHECK(wf.open(QIODevice::WriteOnly | QIODevice::Text));
        wf.write("0.5\n0\n0\n-0.5\n500000.25\n7400049.75\n");
        wf.close();
        WorldPoint o, u, v;
        CHECK(ToolManager::readWorldFile(png, img.size(), o, u, v));
        CHECK(near(o.x, 500000.0) && near(o.y, 7400000.0) && near(u.x, 100.0) && near(v.y, 50.0));
        Document d;
        ToolManager t(&d);
        t.startImageAttach(png);
        t.input("S");
        CHECK(!t.isActive());
        const auto* ie = lastOf<ImageEntity>(d);
        CHECK(ie && near(ie->origin.x, 500000.0) && near(ie->u.x, 100.0));
        // Sem georreferência: ponto e escala.
        t.startImageAttach(png);
        t.input("N");
        t.pointPicked({10, 20});
        t.input("40");
        const auto* ie2 = lastOf<ImageEntity>(d);
        CHECK(ie2 && near(ie2->origin.x, 10.0) && near(ie2->u.x, 40.0) && near(ie2->v.y, 20.0));
        // Sem moldura, a imagem continua valendo para o zoom.
        if (ie2) {
            ImageEntity bare = *ie2;
            bare.showFrame = false;
            const Box box = bare.bounds(1.0);
            CHECK(box.valid() && near(box.minX, 10.0) && near(box.maxX, 50.0) && near(box.maxY, 40.0));
        }
        // DXF.
        const QString file = QDir(dir).filePath(QStringLiteral("desenho.dxf"));
        QString err;
        CHECK(writeDxfFile(file, d, &err));
        DxfDrawing back;
        CHECK(readDxfFile(file, back, &err));
        int images = 0;
        for (const auto& e : back.entities)
            if (e->type() == EntityType::Image) {
                const auto& bi = static_cast<const ImageEntity&>(*e);
                ++images;
                CHECK(bi.found() && QFileInfo(bi.path).fileName() == QLatin1String("orto.png"));
                if (near(bi.origin.x, 10.0))
                    CHECK(near(bi.u.x, 40.0) && near(bi.v.y, 20.0));
            }
        CHECK(images == 2);
        QDir(dir).removeRecursively();
    }

    // Filtros de layer: nome com curingas, estados, cor; gravados no DXF
    {
        Layer a; a.name = QStringLiteral("EIXO_PROJ"); a.color = Color::fromIndex(1);
        Layer b; b.name = QStringLiteral("BORDO"); b.frozen = true;
        Layer c; c.name = QStringLiteral("EIXO_AUX"); c.color = Color::fromIndex(3);
        LayerFilter f;
        f.name = QStringLiteral("Eixos");
        f.namePattern = QStringLiteral("EIXO*,~*AUX");
        CHECK(f.matches(a) && !f.matches(b));
        f.namePattern = QStringLiteral("eixo*");
        CHECK(f.matches(a) && f.matches(c));
        f.color = QStringLiteral("1");
        CHECK(f.matches(a) && !f.matches(c));
        LayerFilter g;
        g.name = QStringLiteral("Congelados");
        g.frozen = 1;
        CHECK(g.matches(b) && !g.matches(a));
        Document d;
        d.setLayerFilters({f, g}, QStringLiteral("t"));
        const QByteArray data = writeDxfData(d);
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(data, back, &err));
        CHECK(back.tables.layerFilters.size() == 2 && back.tables.layerFilters[0] == f && back.tables.layerFilters[1] == g);
    }

    // Cotas: linear, alinhada, angular, raio, diâmetro, ordenada, contínua, base; estilo
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager t(&d);
        t.setViewScale(10.0);
        t.start("LINE");
        t.pointPicked({0, 0});
        t.pointPicked({100, 0});
        t.pointPicked({100, 50});
        t.enter();
        t.start("CIRCLE");
        t.pointPicked({150, 25});
        t.input("20");
        // DIMLINEAR horizontal pelos pontos.
        t.start("DIMLINEAR");
        t.pointPicked({0, 0});
        t.pointPicked({100, 0});
        t.pointPicked({50, -15});
        auto* dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Linear && near(dl->measurement(), 100.0) && dl->displayText() == "100");
        CHECK(dl && dl->style.name == "ISO-25" && !t.isActive());
        // Vertical automática (cursor ao lado) e o texto digitado.
        t.start("DLI");
        t.pointPicked({100, 0});
        t.pointPicked({100, 50});
        t.input("T");
        t.input("Altura <>");
        t.pointPicked({120, 25});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && near(dl->rotation, kPi / 2) && dl->displayText() == "Altura 50");
        // <select object>: Enter e clicar na linha.
        t.start("DIMLINEAR");
        t.enter();
        t.pointPicked({50, 0});
        t.input("H");
        t.pointPicked({50, -30});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && near(dl->measurement(), 100.0) && near(dl->linePoint.y, -30));
        // DIMCONTINUE a partir da última.
        t.start("DIMCONTINUE");
        t.pointPicked({150, 5});
        t.enter();
        t.enter();
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && near(dl->measurement(), 50.0) && near(dl->p1.x, 100) && near(dl->linePoint.y, -30));
        // DIMBASELINE: mesma origem, linha afastada DIMDLI (3,75).
        t.start("DIMBASELINE");
        t.input("S");
        t.pointPicked({50, -30});
        t.pointPicked({170, 0});
        t.enter();
        t.enter();
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && near(dl->measurement(), 170.0) && near(dl->p1.x, 0) && near(dl->linePoint.y, -33.75));
        // DIMALIGNED.
        t.start("DIMALIGNED");
        t.pointPicked({0, 0});
        t.pointPicked({100, 50});
        t.pointPicked({40, 40});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Aligned && dl->displayText() == "111,8");
        // DIMRADIUS e DIMDIAMETER no círculo.
        t.start("DIMRADIUS");
        t.pointPicked({170, 25});
        t.pointPicked({190, 45});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Radius && dl->displayText() == "R20" && near(distance(dl->p1, dl->p2), 20));
        t.start("DIMDIAMETER");
        t.pointPicked({150, 45});
        t.pointPicked({140, 15});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Diameter && near(dl->measurement(), 40));
        // DIMANGULAR entre duas linhas: 90°.
        t.start("DIMANGULAR");
        t.pointPicked({50, 0});
        t.pointPicked({100, 25});
        t.pointPicked({80, 15});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Angular && near(dl->measurement(), kPi / 2) && dl->displayText() == QString::fromUtf8("90°"));
        // DIMANGULAR por 3 pontos (vértice).
        t.start("DIMANGULAR");
        t.enter();
        t.pointPicked({0, 0});
        t.pointPicked({100, 0});
        t.pointPicked({100, 50});
        t.pointPicked({60, 10});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Angular3Point && near(dl->measurement(), std::atan2(50.0, 100.0), 1e-9));
        // DIMORDINATE: mede E com a chamada vertical.
        t.start("DIMORDINATE");
        t.pointPicked({100, 50});
        t.pointPicked({110, 70});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->xOrdinate && dl->displayText() == "100");
        // DIM: clicar na linha cria a alinhada; no círculo, o diâmetro.
        t.start("DIM");
        t.pointPicked({100, 46});
        t.pointPicked({115, 25});
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Aligned && near(dl->measurement(), 50));
        t.pointPicked({130, 25});
        t.pointPicked({110, 50});
        t.enter();
        dl = lastOf<DimensionEntity>(d);
        CHECK(dl && dl->kind == DimensionEntity::Kind::Diameter && !t.isActive());
        // Partes: linhas, setas cheias e o texto.
        const auto* parts = dl->parts();
        CHECK(parts && !parts->empty());
        std::vector<TextPlacement> texts;
        dl->texts(texts);
        CHECK(texts.size() == 1 && texts[0].text == QString::fromUtf8("Ø40"));
        // EXPLODE: vira linhas, hachuras sólidas (setas) e texto, no layer da cota.
        const int before = int(d.entities().size());
        d.select({d.entities().rbegin()->first});
        t.start("EXPLODE");
        CHECK(int(d.entities().size()) > before);
        stack.undo();
        // Estilo: mudar o ISO-25 atualiza as cotas; texto maior e 3 casas.
        auto styles = d.dimStyles();
        CHECK(styles.size() == 2 && d.currentDimStyle() == "ISO-25");
        for (DimStyle& st : styles)
            if (st.name == "ISO-25") {
                st.decimals = 3;
                st.suppressTrailingZeros = false;
                st.textHeight = 5.0;
            }
        CHECK(d.setDimStyles(styles, "ISO-25", {}, "Dimension Style"));
        bool found = false;
        for (const auto& [id, e] : d.entities())
            if (e->type() == EntityType::Dimension) {
                const auto& x = static_cast<const DimensionEntity&>(*e);
                if (x.kind == DimensionEntity::Kind::Aligned && x.style.textHeight == 5.0 && x.displayText() == "111,803")
                    found = true;
            }
        CHECK(found);
        CHECK(d.isDimStyleUsed("ISO-25") && !d.isDimStyleUsed("Standard"));
        // Formatos.
        DimStyle f;
        CHECK(f.formatLinear(12.5) == "12,5" && f.formatLinear(12.0) == "12");
        f.angularFormat = 1;
        f.angularDecimals = 4;
        CHECK(f.formatAngle((45.5 + 15.0 / 3600.0) * kPi / 180.0) == QString::fromUtf8("45°30'15\""));
        // DXF: as cotas voltam iguais (tipo, pontos, medida, estilo e o que mudou só na cota).
        {
            std::map<quint64, EntityPtr> before;
            for (const auto& [id, e] : d.entities())
                if (e->type() == EntityType::Dimension)
                    before[id] = e;
            // Uma cota com seta tique e texto maior só nela (vai como DSTYLE).
            auto first = std::static_pointer_cast<DimensionEntity>(before.begin()->second->clone());
            first->style.arrow = "_ARCHTICK";
            first->style.textHeight = 7.0;
            d.replaceEntities({{before.begin()->first, first}}, "t");
            auto st2 = d.dimStyles();
            DimStyle road;
            road.name = "ESTRADA";
            road.arrow = "_OBLIQUE";
            road.prefix = "L=";
            road.suffix = " m";
            road.decimals = 3;
            road.suppressTrailingZeros = false;
            st2.push_back(road);
            CHECK(d.setDimStyles(st2, "ESTRADA", {}, "t"));
            const QByteArray data = writeDxfData(d);
            CHECK(data.contains("AcDbRotatedDimension") && data.contains("AcDb3PointAngularDimension") && data.contains("*D1")
                  && data.contains("_ARCHTICK") && data.contains("DSTYLE") && data.contains("ESTRADA"));
            DxfDrawing rd;
            QString err;
            CHECK(readDxfData(data, rd, &err));
            CHECK(rd.tables.dimStyles.size() == 3 && rd.tables.currentDimStyle == "ESTRADA");
            const DimStyle* rs = nullptr;
            for (const DimStyle& x : rd.tables.dimStyles)
                if (x.name == "ESTRADA")
                    rs = &x;
            CHECK(rs && rs->arrow == "_OBLIQUE" && rs->prefix == "L=" && rs->suffix == " m" && rs->decimals == 3);
            std::vector<const DimensionEntity*> got;
            for (const EntityPtr& e : rd.entities)
                if (e->type() == EntityType::Dimension)
                    got.push_back(static_cast<const DimensionEntity*>(e.get()));
            CHECK(got.size() == before.size());
            size_t k = 0;
            bool same = got.size() == before.size();
            for (const auto& [id, e] : before) {
                if (k >= got.size())
                    break;
                const auto& a0 = static_cast<const DimensionEntity&>(*d.entity(id));
                const DimensionEntity& b0 = *got[k++];
                if (a0.kind != b0.kind || !near(a0.measurement(), b0.measurement(), 1e-9) || a0.displayText() != b0.displayText()
                    || !(a0.style == b0.style) || distance(a0.textCenter(), b0.textCenter()) > 1e-3) {
                    same = false;
                    fprintf(stderr, "dim %d [%s] [%s] style=%d tc=%g\n", int(a0.kind), qPrintable(a0.displayText()), qPrintable(b0.displayText()),
                            int(a0.style == b0.style), distance(a0.textCenter(), b0.textCenter()));
                }
            }
            CHECK(same);
            // Os blocos *D não aparecem como blocos do desenho.
            bool anyD = false;
            for (const auto& [key, def] : rd.tables.blocks)
                anyD |= key.startsWith("*D");
            CHECK(!anyD);
        }
        // Mover, girar, esticar.
        DimensionEntity m(DimensionEntity::Kind::Aligned);
        m.p1 = {0, 0};
        m.p2 = {10, 0};
        m.linePoint = {5, 5};
        m.rotate({0, 0}, kPi / 2);
        CHECK(near(m.p2.y, 10) && near(m.measurement(), 10));
        m.scale({0, 0}, 2.0);
        CHECK(near(m.measurement(), 20));
    }

    // Multileader: MLEADER (seta primeiro, patamar primeiro, conteúdo primeiro, opções), editar, alinhar, estilos
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager t(&d);
        t.setViewScale(10.0);
        t.start("MLEADER");
        t.pointPicked({0, 0});
        t.pointPicked({20, 10});
        CHECK(t.expectsText());
        t.input("CAIXA\\PDN 600");
        auto* ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->leaders.size() == 1 && ml->leaders[0].size() == 1 && ml->direction == 1);
        CHECK(ml && ml->text == "CAIXA\nDN 600" && near(ml->contentPoint.x, 28.0) && near(ml->contentPoint.y, 10.0));
        CHECK(ml && ml->style.name == "Standard" && !t.isActive());
        // Partes: linha da chamada, patamar, seta (SOLID) e as duas linhas de texto.
        int lines = 0, solids = 0, texts = 0;
        for (const EntityPtr& e : *ml->parts()) {
            lines += e->type() == EntityType::Line;
            solids += e->type() == EntityType::Hatch;
            texts += e->type() == EntityType::Text;
        }
        CHECK(lines == 2 && solids == 1 && texts == 2);
        // Texto à direita do patamar, com a 1ª linha centrada no patamar (meio da linha de cima).
        CHECK(ml && near(ml->textTopLeft().x, 30.0) && near(ml->textTopLeft().y, 12.0));
        // Para a esquerda: o lado vira.
        t.start("MLD");
        t.pointPicked({0, 0});
        t.pointPicked({-20, 10});
        t.input("ESQ");
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->direction == -1 && near(ml->contentPoint.x, -28.0));
        CHECK(ml && near(ml->textTopLeft().x + ml->textWidth(), -30.0));
        // Opções: 3 pontos e sem patamar; Enter no 2º ponto vira o patamar.
        t.start("MLEADER");
        t.input("O");
        t.input("M");
        t.input("3");
        t.input("A");
        t.input("N");
        t.input("X");
        t.pointPicked({0, 0});
        t.pointPicked({10, 10});
        t.pointPicked({30, 10});
        t.input("TRES");
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->leaders[0].size() == 2 && !ml->style.landing && near(ml->contentPoint.x, 30.0));
        // Patamar primeiro (fica para o próximo).
        t.start("MLEADER");
        t.input("L");
        t.pointPicked({50, 50});
        t.pointPicked({30, 40});
        t.input("PAT");
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->direction == 1 && near(ml->leaders[0][0].x, 30.0) && near(ml->contentPoint.x, 58.0));
        // Conteúdo primeiro: canto, canto oposto, texto, seta.
        t.start("MLEADER");
        t.input("C");
        t.pointPicked({100, 100});
        t.pointPicked({140, 90});
        t.input("CONTEUDO");
        CHECK(t.isActive());
        t.pointPicked({80, 80});
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->direction == 1 && near(ml->textTopLeft().x, 100.0) && near(ml->textTopLeft().y, 100.0));
        t.start("MLEADER");
        t.input("H");
        CHECK(t.isActive());
        // pre enter Text: texto, seta, patamar.
        t.input("T");
        t.input("ANTES");
        t.pointPicked({300, 0});
        t.pointPicked({320, 10});
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->text == "ANTES" && near(ml->leaders[0][0].x, 300.0) && !t.isActive());
        d.removeEntities({d.entities().rbegin()->first}, "t");
        // MLEADEREDIT: acrescentar e remover linhas de chamada.
        const quint64 mlId = d.entities().rbegin()->first;
        d.select({mlId});
        t.start("MLEADEREDIT");
        t.pointPicked({90, 70});
        t.pointPicked({95, 60});
        t.enter();
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->leaders.size() == 3);
        d.select({mlId});
        t.start("MLE");
        t.input("R");
        t.pointPicked({90, 70});
        t.enter();
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && ml->leaders.size() == 2);
        // Estilo: mudar a altura do texto no estilo atualiza o multileader; o que só ele tem fica.
        auto styles = d.mleaderStyles();
        styles.front().textHeight = 2.5;
        styles.front().arrow = "_DOT";
        CHECK(d.setMLeaderStyles(styles, "Standard", "t"));
        ml = lastOf<MLeaderEntity>(d);
        CHECK(ml && near(ml->style.textHeight, 2.5) && ml->style.arrow == "_DOT");
        bool kept = false;
        for (const auto& [id, e] : d.entities())
            if (e->type() == EntityType::MLeader && !static_cast<const MLeaderEntity&>(*e).style.landing)
                kept = static_cast<const MLeaderEntity&>(*e).style.maxPoints == 2;
        CHECK(kept);
        // Esticar, girar, espelhar, escalar, explodir.
        MLeaderEntity m = *ml;
        m.rotate({0, 0}, kPi / 2);
        CHECK(near(m.angle, kPi / 2));
        m.mirror({0, 0}, {0, 1});
        CHECK(std::abs(std::sin(m.angle)) > 0.99);
        MLeaderEntity sc = *ml;
        sc.scale({0, 0}, 2.0);
        CHECK(near(sc.effectiveScale(), 2.0));
        CHECK(!ml->exploded().empty());
        // MLEADERALIGN: os conteúdos ficam numa linha.
        std::vector<quint64> all;
        quint64 first = 0;
        for (const auto& [id, e] : d.entities())
            if (e->type() == EntityType::MLeader) {
                all.push_back(id);
                if (distance(static_cast<const MLeaderEntity&>(*e).leaders[0][0], {30, 40}) < 1e-9)
                    first = id;
            }
        d.select(all);
        t.start("MLEADERALIGN");
        const WorldPoint ref = static_cast<const MLeaderEntity&>(*d.entity(first)).contentPoint;
        t.pointPicked(static_cast<const MLeaderEntity&>(*d.entity(first)).leaders[0][0]);
        t.pointPicked(ref + WorldPoint{0, 10});
        bool aligned = true;
        for (const auto& [id, e] : d.entities())
            if (e->type() == EntityType::MLeader)
                aligned &= near(static_cast<const MLeaderEntity&>(*e).contentPoint.x, ref.x);
        CHECK(aligned && !t.isActive());
        // DXF: os multileaders e os estilos voltam iguais.
        auto st2 = d.mleaderStyles();
        MLeaderStyle road;
        road.name = "ESTACAS";
        road.arrow = "_OPEN30";
        road.textHeight = 3.0;
        road.attachLeft = road.attachRight = 6;
        road.textFrame = true;
        road.maxPoints = 3;
        st2.push_back(road);
        CHECK(d.setMLeaderStyles(st2, "ESTACAS", "t"));
        t.start("MLEADER");
        t.pointPicked({200, 0});
        t.pointPicked({210, 10});
        t.pointPicked({180, 20});
        t.input("EST 10+5,00");
        const QByteArray data = writeDxfData(d);
        CHECK(data.contains("MULTILEADER") && data.contains("ACAD_MLEADERSTYLE") && data.contains("CMLEADERSTYLE"));
        DxfDrawing rd;
        CHECK(readDxfData(data, rd, nullptr));
        CHECK(rd.tables.mleaderStyles.size() == 2 && rd.tables.currentMLeaderStyle == "ESTACAS");
        std::vector<const MLeaderEntity*> mine, got;
        for (const auto& [id, e] : d.entities())
            if (e->type() == EntityType::MLeader)
                mine.push_back(static_cast<const MLeaderEntity*>(e.get()));
        for (const EntityPtr& e : rd.entities)
            if (e->type() == EntityType::MLeader)
                got.push_back(static_cast<const MLeaderEntity*>(e.get()));
        CHECK(mine.size() == got.size());
        bool same = mine.size() == got.size();
        for (size_t k = 0; same && k < mine.size(); ++k) {
            const MLeaderEntity& a0 = *mine[k];
            const MLeaderEntity& b0 = *got[k];
            const bool ok = a0.text == b0.text && a0.leaders == b0.leaders && distance(a0.contentPoint, b0.contentPoint) < 1e-9
                            && a0.direction == b0.direction && a0.style == b0.style;
            if (!ok) {
                same = false;
                fprintf(stderr, "ml %zu [%s] [%s] lead=%d style=%d dir=%d/%d\n", k, qPrintable(a0.text), qPrintable(b0.text),
                        int(a0.leaders == b0.leaders), int(a0.style == b0.style), a0.direction, b0.direction);
                fprintf(stderr, "  %s/%s %d/%d %g/%g %d/%d %s/%s\n", qPrintable(a0.style.name), qPrintable(b0.style.name), a0.style.maxPoints,
                        b0.style.maxPoints, a0.style.doglegLength, b0.style.doglegLength, int(a0.style.landing), int(b0.style.landing),
                        qPrintable(a0.style.arrow), qPrintable(b0.style.arrow));
            }
        }
        CHECK(same);
    }

    // Tabelas: -TABLE, células, linhas e colunas, mesclar, estilos, transformações
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager t(&d);
        t.setViewScale(10.0);
        quint64 cellId = 0;
        int cellRow = -1, cellCol = -1;
        t.setTableCellEditor([&](quint64 id, int r, int c) { cellId = id; cellRow = r; cellCol = c; });
        t.start("-TABLE");
        t.input("3");
        t.input("2");
        CHECK(t.isActive());
        t.pointPicked({100, 200});
        const TableEntity* tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->rows() == 4 && tb->cols() == 3 && !t.isActive());
        CHECK(tb && near(tb->width(), 3 * 63.5) && near(tb->rowHeight(2), 4.5 * 4.0 / 3.0 + 3.0) && near(tb->rowHeight(0), 6.0 * 4.0 / 3.0 + 3.0));
        CHECK(tb && tb->cell(0, 0).spanCols == 3 && tb->cell(0, 1).covered && tb->rowKind(0) == 2 && tb->rowKind(1) == 1 && tb->rowKind(2) == 0);
        CHECK(cellId == lastIdOf<TableEntity>(d) && cellRow == 0 && cellCol == 0);
        // Célula sob o ponto: no título qualquer coluna dá a (0,0); nos dados, a certa.
        int r = -1, c = -1;
        CHECK(tb && tb->cellAt({100 + 150, 199}, r, c) && r == 0 && c == 0);
        const double yData = 200 - tb->rowHeight(0) - tb->rowHeight(1) - 1;
        CHECK(tb && tb->cellAt({100 + 70, yData}, r, c) && r == 2 && c == 1);
        CHECK(tb && !tb->cellAt({90, 199}, r, c));
        // Texto comprido quebra em linhas e a linha cresce.
        {
            auto copy = std::static_pointer_cast<TableEntity>(tb->clone());
            copy->cell(2, 1).text = "TEXTO MUITO COMPRIDO QUE NAO CABE NA LARGURA DA COLUNA";
            CHECK(copy->rowHeight(2) > tb->rowHeight(2) + 4.0);
            std::vector<TextPlacement> texts;
            copy->texts(texts);
            CHECK(texts.size() >= 3);
            d.replaceEntities({{lastIdOf<TableEntity>(d), copy}}, "t");
        }
        // TABLEDIT: clicar na célula abre o editor nela.
        t.start("TABLEDIT");
        t.pointPicked({100 + 140, yData});
        CHECK(cellRow == 2 && cellCol == 2 && !t.isActive());
        // Inserir linha embaixo e coluna à esquerda; apagar; mesclar e desfazer a mescla.
        t.start("TABLEROWBELOW");
        t.pointPicked({100 + 10, yData});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->rows() == 5 && tb->cell(2, 1).text.startsWith("TEXTO") && tb->cell(3, 1).text.isEmpty());
        t.start("TABLECOLLEFT");
        t.pointPicked({100 + 10, yData});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->cols() == 4 && tb->cell(0, 0).spanCols == 4 && tb->cell(2, 2).text.startsWith("TEXTO"));
        t.start("TABLECOLDELETE");
        t.pointPicked({100 + 10, yData});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->cols() == 3 && tb->cell(0, 0).spanCols == 3 && tb->cell(2, 1).text.startsWith("TEXTO"));
        t.start("TABLEROWDELETE");
        t.pointPicked({100 + 10, 200 - tb->rowHeight(0) - tb->rowHeight(1) - tb->rowHeight(2) - 1});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->rows() == 4);
        const double yH = 200 - tb->rowHeight(0) - 1;
        t.start("TABLEMERGE");
        t.pointPicked({100 + 10, yH});
        t.pointPicked({100 + 70, yH});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->cell(1, 0).spanCols == 2 && tb->cell(1, 1).covered && !tb->cell(1, 2).covered);
        t.start("TABLEUNMERGE");
        t.pointPicked({100 + 70, yH});
        tb = lastOf<TableEntity>(d);
        CHECK(tb && tb->cell(1, 0).spanCols == 1 && !tb->cell(1, 1).covered);
        // Estilo: o que a tabela mudou à mão fica; o resto segue o estilo.
        {
            auto copy = std::static_pointer_cast<TableEntity>(tb->clone());
            copy->style.hMargin = 2.0;
            d.replaceEntities({{lastIdOf<TableEntity>(d), copy}}, "t");
            auto styles = d.tableStyles();
            styles[0].hMargin = 1.0;
            styles[0].data.textHeight = 3.5;
            TableStyle other;
            other.name = "VOLUMES";
            other.title.fill = true;
            styles.push_back(other);
            CHECK(d.setTableStyles(styles, "VOLUMES", "t"));
            tb = lastOf<TableEntity>(d);
            CHECK(tb && near(tb->style.hMargin, 2.0) && near(tb->style.data.textHeight, 3.5) && d.currentTableStyle() == "VOLUMES");
            CHECK(d.isTableStyleUsed("Standard") && !d.isTableStyleUsed("VOLUMES"));
        }
        // Girar, espelhar (o texto continua legível), escalar, explodir.
        {
            TableEntity x = *tb;
            x.rotate({100, 200}, kPi / 2);
            CHECK(near(x.angle, kPi / 2) && near(x.position.x, 100) && near(x.position.y, 200));
            TableEntity m = *tb;
            m.mirror({0, 0}, {0, 1});
            CHECK(near(m.position.x, -100 - tb->width()) && near(m.position.y, 200) && near(std::cos(m.angle), 1.0));
            TableEntity s = *tb;
            s.scale({100, 200}, 2.0);
            CHECK(near(s.width(), 2 * tb->width()) && near(s.style.data.textHeight, 2 * tb->style.data.textHeight));
            const auto pieces = tb->exploded();
            int lines = 0, txts = 0;
            for (const EntityPtr& e : pieces)
                (e->type() == EntityType::Line ? lines : txts) += e->type() == EntityType::Line || e->type() == EntityType::Text ? 1 : 0;
            CHECK(lines >= 4 * 3 && txts >= 1);
        }
        // Alças: coluna e canto.
        {
            TableEntity g = *tb;
            std::vector<WorldPoint> grips;
            g.grips(grips);
            CHECK(int(grips.size()) == g.cols() + 3);
            CHECK(g.moveGrip(1, {100 + 80, 200}) && near(g.colWidths[0], 80));
            const double h = g.height();
            CHECK(g.moveGrip(g.cols() + 1, {100, 200 - 2 * h}) && near(g.height(), 2 * h, 1e-6));
        }
        // DXF: tabelas e estilos voltam iguais.
        {
            auto copy = std::static_pointer_cast<TableEntity>(tb->clone());
            copy->cell(0, 0).text = "VOLUMES DE TERRAPLENAGEM";
            copy->cell(1, 0).text = "ESTACA";
            copy->cell(1, 1).text = "CORTE (m³)";
            copy->cell(2, 0).text = "10+5,00\nPI";
            copy->merge(3, 1, 3, 2);
            copy->cell(3, 1).text = "TOTAL";
            d.replaceEntities({{lastIdOf<TableEntity>(d), copy}}, "t");
            const QByteArray data = writeDxfData(d);
            CHECK(data.contains("ACAD_TABLE") && data.contains("ACAD_TABLESTYLE") && data.contains("CTABLESTYLE"));
            if (const QString dump = qEnvironmentVariable("APPROADS_TEST_DUMP"); !dump.isEmpty()) {
                QFile f(dump + "/tabela_teste.dxf");
                if (f.open(QIODevice::WriteOnly))
                    f.write(data);
            }
            DxfDrawing rd;
            CHECK(readDxfData(data, rd, nullptr));
            CHECK(rd.tables.tableStyles.size() == 2 && rd.tables.currentTableStyle == "VOLUMES");
            const TableEntity* got = nullptr;
            for (const EntityPtr& e : rd.entities)
                if (e->type() == EntityType::Table)
                    got = static_cast<const TableEntity*>(e.get());
            CHECK(got && got->cells == copy->cells && got->colWidths == copy->colWidths && got->style == copy->style);
            CHECK(got && distance(got->position, copy->position) < 1e-9 && near(got->angle, copy->angle));
            bool sameHeights = got && got->rows() == copy->rows();
            for (int k = 0; sameHeights && k < copy->rows(); ++k)
                sameHeights = near(got->rowHeight(k), copy->rowHeight(k), 1e-9);
            CHECK(sameHeights);
            if (got && !(got->style == copy->style))
                fprintf(stderr, "style %s/%s %g/%g\n", qPrintable(got->style.name), qPrintable(copy->style.name), got->style.hMargin, copy->style.hMargin);
        }
    }

    // As duas ordens: objeto selecionado antes do comando (PICKFIRST) e comando antes.
    {
        Document d;
        ToolManager t(&d);
        t.setViewScale(10.0);
        auto add = [&](std::shared_ptr<Entity> e) { return d.addEntities({e}, "add").front(); };
        auto count = [&](EntityType ty) { int n = 0; for (const auto& [id, e] : d.entities()) n += e->type() == ty; return n; };
        // DIVIDE com a linha já selecionada: vai direto ao número de segmentos.
        const quint64 l = add(std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0}));
        d.select({l});
        CHECK(t.start("DIVIDE"));
        t.input("5");
        CHECK(count(EntityType::Point) == 4 && !t.isActive());
        // BREAK com a linha selecionada: pede o primeiro e o segundo ponto.
        d.clearSelection();
        d.select({l});
        CHECK(t.start("BREAK"));
        t.pointPicked({2, 0});
        t.pointPicked({4, 0});
        CHECK(count(EntityType::Line) == 2 && !t.isActive());
        // PEDIT com a polilinha selecionada: vai direto às opções (Close).
        auto pl = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{0, 20}, {10, 20}, {10, 30}}, false);
        const quint64 plId = add(pl);
        d.clearSelection();
        d.select({plId});
        CHECK(t.start("PEDIT"));
        t.input("C");
        const auto* closed = dynamic_cast<const PolylineEntity*>(d.entity(plId).get());
        CHECK(closed && closed->closed);
        t.cancel();
        // MATCHPROP com a origem selecionada: o próximo clique já é destino.
        auto red = std::make_shared<LineEntity>(WorldPoint{0, 50}, WorldPoint{10, 50});
        red->props.layer = QStringLiteral("VERMELHO");
        const quint64 redId = add(red);
        const quint64 other = add(std::make_shared<LineEntity>(WorldPoint{0, 60}, WorldPoint{10, 60}));
        d.clearSelection();
        d.select({redId});
        CHECK(t.start("MATCHPROP"));
        d.select({other});
        t.enter();
        CHECK(d.entity(other)->props.layer == QStringLiteral("VERMELHO"));
        // Comando de janela sem seleção: pede objetos e roda no Enter.
        d.clearSelection();
        bool ran = false;
        t.startSelectObjects([&] { ran = !d.selection().empty(); });
        CHECK(t.isActive());
        d.select({other});
        t.enter();
        CHECK(ran && !t.isActive());
    }

    // Paramétrico: restrições geométricas e de cota, resolvedor, AUTOCONSTRAIN, DXF.
    {
        const double E = 700000.0, N = 7400000.0; // coordenadas grandes, como UTM
        Document d;
        ToolManager t(&d);
        t.setViewScale(10.0);
        auto add = [&](std::shared_ptr<Entity> e) { return d.addEntities({e}, "add").front(); };
        auto line = [&](quint64 id) { return dynamic_cast<const LineEntity*>(d.entity(id).get()); };
        const quint64 a = add(std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 10, N + 1}));
        const quint64 b = add(std::make_shared<LineEntity>(WorldPoint{E + 10, N + 1}, WorldPoint{E + 14, N + 8}));
        // Coincidente (ponta de a com início de b) e horizontal em a.
        CHECK(t.start("GCCOINCIDENT"));
        t.pointPicked({E + 9.9, N + 0.95});
        t.pointPicked({E + 10.1, N + 1.2});
        CHECK(d.constraints().size() == 1 && !t.isActive());
        CHECK(t.start("GCHORIZONTAL"));
        t.pointPicked({E + 5, N + 0.5});
        CHECK(d.constraints().size() == 2);
        CHECK(line(a) && std::abs(line(a)->start.y - line(a)->end.y) < 1e-7);
        CHECK(distance(line(a)->end, line(b)->start) < 1e-7);
        // Perpendicular: b fica vertical (a é horizontal).
        CHECK(t.start("GCPERPENDICULAR"));
        t.pointPicked({E + 5, line(a)->start.y});
        t.pointPicked(midpoint(line(b)->start, line(b)->end));
        CHECK(d.constraints().size() == 3);
        CHECK(std::abs(line(b)->start.x - line(b)->end.x) < 1e-6);
        CHECK(distance(line(a)->end, line(b)->start) < 1e-6);
        // Vertical em b de novo é demais (já é perpendicular a uma horizontal)? O CAD aceita
        // restrição redundante só se não conflita; GCHORIZONTAL em b conflita e é recusada.
        CHECK(t.start("GCHORIZONTAL"));
        t.pointPicked(midpoint(line(b)->start, line(b)->end));
        CHECK(d.constraints().size() == 3);
        // Cota alinhada em a: comprimento 20 pela linha de comando.
        CHECK(t.start("DCALIGNED"));
        t.pointPicked(line(a)->start + WorldPoint{0.05, 0});
        t.pointPicked(line(a)->end - WorldPoint{0.05, 0});
        t.pointPicked(midpoint(line(a)->start, line(a)->end) + WorldPoint{0, 3});
        CHECK(t.isActive());
        t.input("d1=20");
        CHECK(d.constraints().size() == 4 && d.constraints().back().name == "d1");
        CHECK(near(distance(line(a)->start, line(a)->end), 20.0, 1e-6));
        CHECK(distance(line(a)->end, line(b)->start) < 1e-6); // b acompanhou
        // Mover a (como MOVE): b vai junto pela coincidente.
        {
            auto moved = d.entity(a)->clone();
            moved->move(3, 2);
            d.replaceEntities({{a, moved}}, "Move");
            CHECK(distance(line(a)->end, line(b)->start) < 1e-6);
            CHECK(std::abs(line(b)->start.x - line(b)->end.x) < 1e-6);
            CHECK(near(distance(line(a)->start, line(a)->end), 20.0, 1e-6));
        }
        // Parâmetro do usuário e expressão: d1 = largura*2.
        {
            std::vector<gc::Constraint> list = d.constraints();
            list.back().expression = "largura*2";
            CHECK(d.setConstraints(list, {{"largura", "7.5", 0}}, "Parameters"));
            CHECK(near(distance(line(a)->start, line(a)->end), 15.0, 1e-6));
            list.back().expression = "naoexiste*2";
            QString err;
            CHECK(!d.setConstraints(list, d.userParams(), "Parameters", &err) && !err.isEmpty());
        }
        // Raio de um círculo tangente à linha a.
        const quint64 c = add(std::make_shared<CircleEntity>(WorldPoint{line(a)->start.x + 5, line(a)->start.y + 4}, 3.0));
        CHECK(t.start("GCTANGENT"));
        t.pointPicked(midpoint(line(a)->start, line(a)->end));
        t.pointPicked(WorldPoint{line(a)->start.x + 8, line(a)->start.y + 4});
        auto circ = [&] { return dynamic_cast<const CircleEntity*>(d.entity(c).get()); };
        CHECK(near(std::abs(circ()->center.y - line(a)->start.y), circ()->radius, 1e-6));
        const double radiusBefore = circ()->radius;
        CHECK(t.start("DCRADIUS"));
        t.pointPicked(circ()->center + WorldPoint{circ()->radius, 0});
        t.pointPicked(circ()->center + WorldPoint{5, 5});
        t.input("2");
        CHECK(near(circ()->radius, 2.0, 1e-6));
        CHECK(near(std::abs(circ()->center.y - line(a)->start.y), 2.0, 1e-6)); // continua tangente
        // Desfazer volta o raio e a restrição.
        const size_t before = d.constraints().size();
        d.undoStack()->undo();
        CHECK(d.constraints().size() == before - 1 && near(circ()->radius, radiusBefore, 1e-6));
        d.undoStack()->redo();
        CHECK(near(circ()->radius, 2.0, 1e-6));
        // DXF: as restrições voltam ligadas aos mesmos objetos.
        {
            DxfDrawing rd;
            QString err;
            if (const QString dump = qEnvironmentVariable("APPROADS_TEST_DUMP"); !dump.isEmpty()) {
                QFile f(dump + "/parametrico_teste.dxf");
                if (f.open(QIODevice::WriteOnly))
                    f.write(writeDxfData(d));
            }
            CHECK(readDxfData(writeDxfData(d), rd, &err));
            CHECK(rd.tables.constraints.size() == d.constraints().size());
            CHECK(rd.tables.userParams.size() == 1 && rd.tables.userParams[0].name == "largura");
            Document d2;
            d2.load(rd.tables, rd.entities, rd.ltscale);
            bool same = d2.constraints().size() == d.constraints().size();
            for (size_t k = 0; same && k < d.constraints().size(); ++k)
                same = d2.constraints()[k].kind == d.constraints()[k].kind && d2.constraints()[k].value == d.constraints()[k].value;
            CHECK(same);
            // No desenho lido, mexer continua respeitando: move a linha a.
            quint64 a2 = 0;
            for (const auto& [id, e] : d2.entities())
                if (auto* l = dynamic_cast<const LineEntity*>(e.get()); l && std::abs(l->start.y - l->end.y) < 1e-6)
                    a2 = id;
            CHECK(a2 != 0);
            if (a2) {
                auto moved = d2.entity(a2)->clone();
                moved->move(-1, 0);
                d2.replaceEntities({{a2, moved}}, "Move");
                const auto get = [&](quint64 id) { return d2.entity(id); };
                const gc::SolveResult r = gc::solve(d2.constraints(), get, {});
                CHECK(r.ok && r.changed.empty()); // já está tudo certo
            }
        }
        // Apagar o objeto tira as restrições dele.
        d.removeEntities({c}, "Erase");
        for (const gc::Constraint& k : d.constraints())
            CHECK(!gc::entityIds(k).count(c));
        // DELCONSTRAINT com a linha b selecionada.
        d.select({b});
        CHECK(t.start("DELCONSTRAINT"));
        for (const gc::Constraint& k : d.constraints())
            CHECK(!gc::entityIds(k).count(b));
    }
    // AUTOCONSTRAIN num retângulo de 4 linhas: 4 coincidentes, 2 horizontais, 2 verticais.
    {
        Document d;
        ToolManager t(&d);
        t.setViewScale(10.0);
        const WorldPoint p[] = {{0, 0}, {10, 0}, {10, 5}, {0, 5}};
        std::vector<quint64> ids;
        for (int k = 0; k < 4; ++k)
            ids.push_back(d.addEntities({std::make_shared<LineEntity>(p[k], p[(k + 1) % 4])}, "add").front());
        d.select(ids);
        CHECK(t.start("AUTOCONSTRAIN"));
        int co = 0, h = 0, v = 0, other = 0;
        for (const gc::Constraint& k : d.constraints())
            (k.kind == gc::Kind::Coincident ? co : k.kind == gc::Kind::Horizontal ? h : k.kind == gc::Kind::Vertical ? v : other)++;
        CHECK(co == 4 && h == 2 && v == 2 && other == 0);
        // Esticar um canto pela alça: o retângulo continua retângulo.
        auto moved = d.entity(ids[1])->clone();
        CHECK(moved->moveGrip(2, {12, 7}));
        d.replaceEntities({{ids[1], moved}}, "Grip");
        auto L = [&](int k) { return static_cast<const LineEntity*>(d.entity(ids[size_t(k)]).get()); };
        CHECK(near(L(0)->end.x, 12, 1e-6) && near(L(0)->end.y, 0, 1e-6)); // a de baixo continua horizontal
        CHECK(near(L(1)->end.x, 12, 1e-6) && near(L(1)->end.y, 7, 1e-6));
        CHECK(near(L(2)->start.y, 7, 1e-6) && near(L(2)->end.y, 7, 1e-6));
        CHECK(near(L(3)->start.x, L(3)->end.x, 1e-6));
    }

    // Cotas: propriedades do AutoCAD (2ª seta, tolerâncias, alternativas, unidades) no desenho e no DXF.
    {
        QUndoStack st;
        Document d(&st);
        auto dim = std::make_shared<DimensionEntity>(DimensionEntity::Kind::Linear);
        dim->p1 = {0, 0};
        dim->p2 = {1.12, 0};
        dim->linePoint = {0.5, 1};
        dim->style = DimStyle::defaults().front(); // Standard: 4 casas, ponto
        CHECK(dim->displayText() == "1.1200");
        dim->style.altEnabled = true;
        CHECK(dim->displayText() == "1.1200 [28.45]");
        dim->style.altEnabled = false;
        dim->style.tolDisplay = 1;
        dim->style.tolUpper = dim->style.tolLower = 0.05;
        dim->style.tolDecimals = 2;
        CHECK(dim->displayText() == QString("1.1200") + QChar(0x00B1) + "0.05");
        dim->style.unitFormat = 5; // fração
        dim->style.decimals = 3;   // 1/8
        dim->style.tolDisplay = 0;
        CHECK(dim->displayText() == "1 1/8");
        dim->style.unitFormat = 4; // arquitetura (polegadas)
        dim->p2 = {14.5, 0};
        dim->style.decimals = 1;
        CHECK(dim->displayText() == "1'-2 1/2\"");
        dim->style.unitFormat = 2;
        dim->p2 = {1.12, 0};
        // Desvio: textos empilhados a mais; segunda seta diferente; fundo do texto.
        dim->style.tolDisplay = 2;
        dim->style.tolUpper = 0.02;
        dim->style.tolLower = 0.01;
        dim->style.separateArrows = true;
        dim->style.arrow2 = "_OBLIQUE";
        dim->style.fillMode = 2;
        dim->style.fillColor = Color::fromIndex(2);
        int texts = 0, hatches = 0;
        for (const EntityPtr& e : *dim->parts()) {
            texts += e->type() == EntityType::Text;
            hatches += e->type() == EntityType::Hatch;
        }
        CHECK(texts == 3 && hatches == 2); // texto + 2 da tolerância; seta cheia + fundo
        dim->style.suppressDim2 = true;
        dim->style.extFixed = true;
        dim->style.dimLineWeight = 35;
        d.addEntities({dim}, "a");
        const QByteArray data = writeDxfData(d);
        if (const QString dump = qEnvironmentVariable("APPROADS_TEST_DUMP"); !dump.isEmpty()) {
            QFile f(dump + "/cota_props_teste.dxf");
            if (f.open(QIODevice::WriteOnly))
                f.write(data);
        }
        DxfDrawing rd;
        QString err;
        CHECK(readDxfData(data, rd, &err));
        const DimensionEntity* back = nullptr;
        for (const EntityPtr& e : rd.entities)
            if (e->type() == EntityType::Dimension)
                back = static_cast<const DimensionEntity*>(e.get());
        CHECK(back && back->style.tolDisplay == 2 && near(back->style.tolUpper, 0.02) && near(back->style.tolLower, 0.01)
              && back->style.separateArrows && back->style.arrow2 == "_OBLIQUE" && back->style.fillMode == 2
              && back->style.fillColor == Color::fromIndex(2) && back->style.suppressDim2 && back->style.extFixed
              && back->style.dimLineWeight == 35 && back->style.tolDecimals == 2);
    }

    // DIMARC e DIMJOGGED, como no AutoCAD (e gravados como ARC_DIMENSION / LARGE_RADIAL_DIMENSION).
    {
        QUndoStack st;
        Document d(&st);
        ToolManager t(&d);
        t.setViewScale(10.0);
        // Arco de raio 10, centro (0,0), de 0° a 90°.
        d.addEntities({std::make_shared<ArcEntity>(WorldPoint{0, 0}, 10.0, 0.0, kPi / 2)}, "a");
        CHECK(t.start("DIMARC"));
        t.pointPicked({10 * std::cos(0.7), 10 * std::sin(0.7)});
        t.pointPicked({12, 12});
        auto arc = lastOf<DimensionEntity>(d);
        CHECK(arc && arc->kind == DimensionEntity::Kind::ArcLength && near(arc->measurement(), 10 * kPi / 2, 1e-9)
              && arc->displayText().startsWith(QChar(0x2312)));
        // Parcial: de 0° a 45°.
        CHECK(t.start("DIMARC"));
        t.pointPicked({10 * std::cos(0.3), 10 * std::sin(0.3)});
        t.input("P");
        t.pointPicked({10 * std::cos(kPi / 4), 10 * std::sin(kPi / 4)});
        t.pointPicked({10, 0});
        t.pointPicked({13, 3});
        auto part = lastOf<DimensionEntity>(d);
        CHECK(part && part != arc && near(part->measurement(), 10 * kPi / 4, 1e-9));
        // DIMJOGGED num círculo grande.
        d.addEntities({std::make_shared<CircleEntity>(WorldPoint{100, 0}, 50.0)}, "c");
        CHECK(t.start("DIMJOGGED"));
        t.pointPicked({150, 0});
        t.pointPicked({130, 20});   // centro deslocado
        t.pointPicked({160, 0});    // linha de cota
        t.pointPicked({140, 5});    // quebra
        auto jog = lastOf<DimensionEntity>(d);
        CHECK(jog && jog->kind == DimensionEntity::Kind::Jogged && near(jog->measurement(), 50.0, 1e-9) && jog->displayText() == "R50"
              && near(jog->p4.y, 10.0, 1e-9) && near(jog->p4.x, 140.0, 1e-9));
        const QByteArray data = writeDxfData(d);
        CHECK(data.contains("ARC_DIMENSION") && data.contains("AcDbArcDimension") && data.contains("LARGE_RADIAL_DIMENSION"));
        if (const QString dump = qEnvironmentVariable("APPROADS_TEST_DUMP"); !dump.isEmpty()) {
            QFile f(dump + "/cota_arco_teste.dxf");
            if (f.open(QIODevice::WriteOnly))
                f.write(data);
        }
        DxfDrawing rd;
        CHECK(readDxfData(data, rd, nullptr));
        int arcs = 0, jogs = 0;
        for (const EntityPtr& e : rd.entities)
            if (e->type() == EntityType::Dimension) {
                const auto& x = static_cast<const DimensionEntity&>(*e);
                if (x.kind == DimensionEntity::Kind::ArcLength && (near(x.measurement(), 10 * kPi / 2, 1e-6) || near(x.measurement(), 10 * kPi / 4, 1e-6)))
                    ++arcs;
                if (x.kind == DimensionEntity::Kind::Jogged && near(x.measurement(), 50.0, 1e-6) && near(x.p3.x, 130.0, 1e-9))
                    ++jogs;
            }
        CHECK(arcs == 2 && jogs == 1);
    }

    // FIND: procurar e trocar em textos, atributos e tabelas.
    {
        QUndoStack st;
        Document d(&st);
        d.addEntities({std::make_shared<TextEntity>(WorldPoint{0, 0}, 2.5, 0.0, QStringLiteral("Rua das Flores - rua 2"))}, "a");
        d.addEntities({std::make_shared<TextEntity>(WorldPoint{0, 10}, 2.5, 0.0, QStringLiteral("Avenida Ruas"))}, "a");
        d.addEntities({std::make_shared<TextEntity>(WorldPoint{0, 20}, 2.5, 0.0, QStringLiteral("Estação 10"))}, "a");
        findtext::Options o;
        CHECK(findtext::findAll(d, QStringLiteral("rua"), o, {}).size() == 3); // Rua, rua, Ruas
        o.wholeWords = true;
        CHECK(findtext::findAll(d, QStringLiteral("rua"), o, {}).size() == 2);
        o.matchCase = true;
        CHECK(findtext::findAll(d, QStringLiteral("rua"), o, {}).size() == 1);
        o = {};
        CHECK(findtext::findAll(d, QStringLiteral("estacao"), o, {}).size() == 1); // sem acento
        o.matchDiacritics = true;
        CHECK(findtext::findAll(d, QStringLiteral("estacao"), o, {}).empty());
        o = {};
        o.wildcards = true;
        CHECK(findtext::findAll(d, QStringLiteral("Esta??o ##"), o, {}).size() == 1);
        o = {};
        o.wholeWords = true;
        int objs = 0;
        CHECK(findtext::replaceAll(d, QStringLiteral("rua"), QStringLiteral("Travessa"), o, {}, &objs) == 2 && objs == 1);
        bool ok = false;
        for (const auto& [id, e] : d.entities())
            if (auto t = dynamic_cast<const TextEntity*>(e.get()))
                ok |= t->text == QStringLiteral("Travessa das Flores - Travessa 2");
        CHECK(ok);
        d.undoStack()->undo();
        CHECK(findtext::findAll(d, QStringLiteral("Travessa"), o, {}).empty());
    }

    // Medições: DIST, ID, AREA (pontos, objeto, somar) e MEASUREGEOM.
    {
        QUndoStack st;
        Document d(&st);
        ToolManager t(&d);
        t.setViewScale(100.0);
        QStringList msgs;
        QObject::connect(&t, &ToolManager::message, [&](const QString& m) { msgs << m; });
        auto has = [&](const QString& part) {
            for (const QString& m : msgs)
                if (m.contains(part))
                    return true;
            return false;
        };
        CHECK(t.start("DIST"));
        t.pointPicked({0, 0});
        t.pointPicked({3, 4});
        CHECK(has("Distance = 5") && has("Delta X = 3") && !t.isActive());
        msgs.clear();
        CHECK(t.start("ID"));
        t.pointPicked({12.5, 7});
        CHECK(has("X = 12") && has("Y = 7") && !t.isActive());
        // AREA por pontos: quadrado 10x10.
        msgs.clear();
        CHECK(t.start("AREA"));
        t.pointPicked({0, 0});
        t.pointPicked({10, 0});
        t.pointPicked({10, 10});
        t.pointPicked({0, 10});
        t.enter();
        CHECK(has("Area = 100") && has("Perimeter = 40") && !t.isActive());
        // AREA de um círculo (Object) e Somar.
        d.addEntities({std::make_shared<CircleEntity>(WorldPoint{50, 50}, 1.0)}, "a");
        d.addEntities({std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{100, 0}, {102, 0}, {102, 3}, {100, 3}}, true)}, "a");
        msgs.clear();
        CHECK(t.start("AREA"));
        t.input("O");
        t.pointPicked({51, 50});
        CHECK(has("Area = 3") && !t.isActive());
        msgs.clear();
        CHECK(t.start("AREA"));
        t.input("A");
        t.input("O");
        t.pointPicked({101, 0});
        t.pointPicked({102, 1});
        CHECK(has("Total area = 6") || has("Total area = 12"));
        t.enter();
        t.enter();
        CHECK(!t.isActive());
        // MEASUREGEOM: Radius e Angle entre duas linhas.
        d.addEntities({std::make_shared<LineEntity>(WorldPoint{200, 0}, WorldPoint{210, 0})}, "a");
        d.addEntities({std::make_shared<LineEntity>(WorldPoint{200, 0}, WorldPoint{200, 10})}, "a");
        msgs.clear();
        CHECK(t.start("MEASUREGEOM"));
        t.input("R");
        t.pointPicked({50, 51});
        CHECK(has("Radius = 1") && has("Diameter = 2") && t.isActive());
        t.input("A");
        t.pointPicked({205, 0});
        t.pointPicked({200, 5});
        CHECK(has("Angle = 90"));
        t.enter(); // <eXit>
        CHECK(!t.isActive());
    }

    // TRIM como no AutoCAD: cerca (clique no vazio), Crossing, arestas pré-selecionadas, modo Standard.
    {
        QUndoStack st;
        Document d(&st);
        ToolManager t(&d);
        t.setViewScale(100.0); // 1 pixel = 1 cm: o clique só pega objetos bem perto
        auto add = [&](std::shared_ptr<Entity> e) { return d.addEntities({e}, "add").front(); };
        auto count = [&] { return int(d.entities().size()); };
        // Pente: 3 linhas verticais cruzando uma horizontal.
        add(std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{40, 0}));
        for (double x : {10.0, 20.0, 30.0})
            add(std::make_shared<LineEntity>(WorldPoint{x, -10}, WorldPoint{x, 10}));
        CHECK(t.start("TRIM"));
        t.pointPicked({5, 8});    // vazio: começa a cerca
        t.pointPicked({35, 3});   // cruza as três verticais acima da horizontal
        t.enter();                // aplica a cerca
        int shortened = 0;
        for (const auto& [id, e] : d.entities())
            if (auto l = dynamic_cast<const LineEntity*>(e.get()); l && near(l->start.x, l->end.x))
                shortened += std::max(l->start.y, l->end.y) <= 1e-6;
        CHECK(shortened == 3);
        t.input(QStringLiteral("U")); // Desfazer dentro do comando
        t.enter();
        d.undoStack()->undo(); // o TRIM inteiro sai de uma vez
        CHECK(count() == 4);
        // Crossing: janela em volta da parte de baixo corta as três verticais embaixo.
        CHECK(t.start("TRIM"));
        t.input(QStringLiteral("C"));
        t.pointPicked({5, -8});
        t.pointPicked({35, -2});
        t.enter();
        int cutBelow = 0;
        for (const auto& [id, e] : d.entities())
            if (auto l = dynamic_cast<const LineEntity*>(e.get()); l && near(l->start.x, l->end.x))
                cutBelow += std::min(l->start.y, l->end.y) >= -1e-6;
        CHECK(cutBelow == 3);
        // Arestas pré-selecionadas: só a vertical do meio corta a horizontal.
        Document d2(&st);
        ToolManager t2(&d2);
        t2.setViewScale(100.0);
        const quint64 h = d2.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{40, 0})}, "a").front();
        d2.addEntities({std::make_shared<LineEntity>(WorldPoint{10, -10}, WorldPoint{10, 10})}, "a");
        const quint64 mid = d2.addEntities({std::make_shared<LineEntity>(WorldPoint{20, -10}, WorldPoint{20, 10})}, "a").front();
        d2.select({mid});
        CHECK(t2.start("TRIM"));
        t2.pointPicked({5, 0}); // à esquerda: a linha x=10 não é aresta, corta até x=20
        t2.enter();
        auto hl = dynamic_cast<const LineEntity*>(d2.entity(h).get());
        CHECK(hl && near(std::min(hl->start.x, hl->end.x), 20.0));
    }

    // Geodésia: UTM/LTM, datums, conversão do desenho
    {
        using namespace geo;
        CoordSystem utm; // SIRGAS 2000 / UTM 23S
        // No meridiano central e no equador.
        WorldPoint p = fromGeographic(utm, 0.0, -45.0);
        CHECK(near(p.x, 500000.0, 1e-6) && near(p.y, 10000000.0, 1e-6));
        // No meridiano central: norte = falso norte - k0 * arco de meridiano (série independente).
        {
            const Ellipsoid el = ellipsoid(Datum::Sirgas2000);
            const double e2 = el.f * (2 - el.f), e4 = e2 * e2, e6 = e4 * e2;
            const double phi = -23.5 * kPi / 180.0;
            const double M = el.a * ((1 - e2 / 4 - 3 * e4 / 64 - 5 * e6 / 256) * phi
                                     - (3 * e2 / 8 + 3 * e4 / 32 + 45 * e6 / 1024) * std::sin(2 * phi)
                                     + (15 * e4 / 256 + 45 * e6 / 1024) * std::sin(4 * phi) - (35 * e6 / 3072) * std::sin(6 * phi));
            p = fromGeographic(utm, -23.5, -45.0);
            CHECK(near(p.x, 500000.0, 1e-6) && near(p.y, 10000000.0 + 0.9996 * M, 0.001));
        }
        // Fora do meridiano central: série de Snyder (precisa a poucos mm a 2-3°).
        {
            const Ellipsoid el = ellipsoid(Datum::Sirgas2000);
            const double e2 = el.f * (2 - el.f), ep2 = e2 / (1 - e2), k0 = 0.9996;
            const double phi = -23.55 * kPi / 180.0, dl = (-46.63 + 45.0) * kPi / 180.0;
            const double N = el.a / std::sqrt(1 - e2 * std::sin(phi) * std::sin(phi));
            const double T = std::tan(phi) * std::tan(phi), C = ep2 * std::cos(phi) * std::cos(phi), A = dl * std::cos(phi);
            const double e4 = e2 * e2, e6 = e4 * e2;
            const double M = el.a * ((1 - e2 / 4 - 3 * e4 / 64 - 5 * e6 / 256) * phi
                                     - (3 * e2 / 8 + 3 * e4 / 32 + 45 * e6 / 1024) * std::sin(2 * phi)
                                     + (15 * e4 / 256 + 45 * e6 / 1024) * std::sin(4 * phi) - (35 * e6 / 3072) * std::sin(6 * phi));
            const double x = k0 * N * (A + (1 - T + C) * A * A * A / 6 + (5 - 18 * T + T * T + 72 * C - 58 * ep2) * std::pow(A, 5) / 120);
            const double y = k0 * (M + N * std::tan(phi) * (A * A / 2 + (5 - T + 9 * C + 4 * C * C) * std::pow(A, 4) / 24
                                                           + (61 - 58 * T + T * T + 600 * C - 330 * ep2) * std::pow(A, 6) / 720));
            p = fromGeographic(utm, -23.55, -46.63);
            CHECK(near(p.x, 500000.0 + x, 0.005) && near(p.y, 10000000.0 + y, 0.005));
            double lat = 0, lon = 0;
            toGeographic(utm, p, lat, lon);
            CHECK(near(lat, -23.55, 1e-10) && near(lon, -46.63, 1e-10));
        }
        // Fusos: zona 23 tem meridiano central -45; LTM com fator 0,999995 e falso leste 200 km.
        CHECK(utmZoneFor(-46.6) == 23 && utmZoneFor(-40.0) == 24 && near(ltmCentralMeridianFor(-46.63), -46.5));
        CoordSystem ltm;
        ltm.projection = Projection::Ltm;
        ltm.centralMeridian = -46.5;
        p = fromGeographic(ltm, -23.55, -46.5);
        CHECK(near(p.x, 200000.0, 1e-6) && p.y > 5000000.0 - 2700000.0 && p.y < 5000000.0 - 2500000.0);
        // Datum: SAD 69 -> SIRGAS -> SAD 69 volta igual; o deslocamento tem dezenas de metros.
        CoordSystem sad = utm;
        sad.datum = Datum::Sad69;
        const WorldPoint a0{333000.0, 7395000.0};
        const WorldPoint s1 = transform(sad, utm, a0);
        const WorldPoint back = transform(utm, sad, s1);
        CHECK(near(back.x, a0.x, 1e-4) && near(back.y, a0.y, 1e-4));
        const double shift = std::hypot(s1.x - a0.x, s1.y - a0.y);
        CHECK(shift > 30.0 && shift < 90.0);
        // Troca de fuso: 23S -> 22S e de volta.
        CoordSystem z22 = utm;
        z22.zone = 22;
        const WorldPoint z = transform(utm, z22, a0);
        const WorldPoint zb = transform(z22, utm, z);
        CHECK(near(zb.x, a0.x, 1e-4) && near(zb.y, a0.y, 1e-4) && z.x > 900000.0);
        // Graus.
        double d = 0;
        CHECK(parseAngle(QStringLiteral("23°33'00\"S"), d) && near(d, -23.55));
        CHECK(parseAngle(QStringLiteral("-46,63"), d) && near(d, -46.63));
        CHECK(formatDms(-23.55, true, 1) == QStringLiteral("23°33'00,0\"S"));
        CoordSystem k;
        CHECK(CoordSystem::fromKey(ltm.key(), k) && k == ltm);
        // Desenho: o sistema fica no DXF; converter move os objetos.
        Document dd;
        dd.addEntities({std::make_shared<LineEntity>(a0, WorldPoint{a0.x + 100, a0.y}),
                        std::make_shared<CircleEntity>(a0, 5.0)}, QStringLiteral("t"));
        dd.setCoordSystem(sad.key(), QStringLiteral("t"));
        DxfDrawing rd;
        QString err;
        CHECK(readDxfData(writeDxfData(dd), rd, &err) && rd.tables.coordSystem == sad.key());
        dd.reproject([&](const WorldPoint& q) { return transform(sad, utm, q); }, utm.key(), QStringLiteral("t"));
        const auto* ln = lastOf<LineEntity>(dd);
        const auto* ci = lastOf<CircleEntity>(dd);
        CHECK(ln && near(ln->start.x, s1.x, 1e-6) && near(ln->start.y, s1.y, 1e-6));
        CHECK(ci && near(ci->center.x, s1.x, 1e-3) && near(ci->center.y, s1.y, 1e-3) && near(ci->radius, 5.0, 1e-4));
        CHECK(dd.coordSystem() == utm.key());
        dd.undoStack()->undo();
        CHECK(dd.coordSystem() == sad.key() && near(lastOf<LineEntity>(dd)->start.x, a0.x));
    }

    // DesignCenter: trazer blocos (com blocos de dentro e layers), layers e estilos
    {
        Document src;
        std::vector<Layer> sl = src.layers();
        Layer cerca; cerca.name = QStringLiteral("CERCA"); cerca.color = Color::fromIndex(30);
        Layer poste; poste.name = QStringLiteral("POSTE"); poste.color = Color::fromIndex(5);
        sl.push_back(cerca); sl.push_back(poste);
        src.setLayers(sl, QStringLiteral("0"), {}, QStringLiteral("t"));
        BlockDefinition inner;
        inner.name = QStringLiteral("PONTO");
        auto c = std::make_shared<CircleEntity>(WorldPoint{0, 0}, 0.5);
        c->props.layer = QStringLiteral("POSTE");
        inner.entities.push_back(c);
        src.defineBlock(inner, {}, false, QStringLiteral("t"));
        BlockDefinition outer;
        outer.name = QStringLiteral("CERCA_TIPO");
        auto l = std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{10, 0});
        l->props.layer = QStringLiteral("CERCA");
        outer.entities.push_back(l);
        outer.entities.push_back(std::make_shared<BlockReference>(src.block(QStringLiteral("PONTO")), WorldPoint{5, 0}));
        src.defineBlock(outer, {}, false, QStringLiteral("t"));
        TextStyle st; st.name = QStringLiteral("COTAS"); st.font = QStringLiteral("Arial");

        Document dst;
        const auto n = dst.importContent({src.block(QStringLiteral("CERCA_TIPO"))}, {}, {st}, src.layers(), QStringLiteral("t"));
        CHECK(n.blocks == 2 && n.layers == 2 && n.styles == 1);
        CHECK(dst.block(QStringLiteral("CERCA_TIPO")) && dst.block(QStringLiteral("PONTO")));
        CHECK(dst.layer(QStringLiteral("POSTE")) && dst.layer(QStringLiteral("POSTE"))->color.index == 5);
        CHECK(dst.textStyle(QStringLiteral("COTAS")) != nullptr);
        // De novo: nada muda (nomes já existem).
        const auto again = dst.importContent({src.block(QStringLiteral("CERCA_TIPO"))}, {cerca}, {st}, src.layers(), QStringLiteral("t"));
        CHECK(again.blocks == 0 && again.layers == 0 && again.styles == 0);
        dst.undoStack()->undo();
        CHECK(!dst.block(QStringLiteral("CERCA_TIPO")) && !dst.layer(QStringLiteral("POSTE")));
    }

    // DesignCenter: trazer um layout pronto de outro arquivo (com viewport, carimbo, bloco,
    // layers e estilos que ele usa), estilos de cota/multileader/tabela; nome repetido vira "(2)".
    {
        Document src;
        std::vector<Layer> sl = src.layers();
        Layer carimbo; carimbo.name = QStringLiteral("CARIMBO"); carimbo.color = Color::fromIndex(3);
        sl.push_back(carimbo);
        src.setLayers(sl, QStringLiteral("0"), {}, QStringLiteral("t"));
        TextStyle st; st.name = QStringLiteral("TITULO"); st.font = QStringLiteral("Arial");
        std::vector<TextStyle> sts = src.textStyles(); sts.push_back(st);
        src.setTextStyles(sts, QStringLiteral("Standard"), {}, QStringLiteral("t"));
        DimStyle ds = src.dimStyles().front(); ds.name = QStringLiteral("COTA-50");
        std::vector<DimStyle> dss = src.dimStyles(); dss.push_back(ds);
        src.setDimStyles(dss, src.currentDimStyle(), {}, QStringLiteral("t"));
        BlockDefinition logo;
        logo.name = QStringLiteral("LOGO");
        logo.entities.push_back(std::make_shared<CircleEntity>(WorldPoint{0, 0}, 5.0));
        src.defineBlock(logo, {}, false, QStringLiteral("t"));
        const int prancha = src.addLayout(QStringLiteral("PRANCHA-01"), QStringLiteral("t"));
        auto moldura = std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{10, 10}, {410, 10}, {410, 287}, {10, 287}}, true);
        moldura->props.layer = QStringLiteral("CARIMBO");
        moldura->space = prancha;
        auto titulo = std::make_shared<TextEntity>(WorldPoint{300, 20}, 5.0, 0.0, QStringLiteral("PLANTA GERAL"));
        titulo->style = QStringLiteral("TITULO");
        titulo->space = prancha;
        auto marca = std::make_shared<BlockReference>(src.block(QStringLiteral("LOGO")), WorldPoint{390, 30});
        marca->space = prancha;
        src.setCurrentSpace(prancha);
        src.addEntities({moldura, titulo, marca}, QStringLiteral("t"));
        src.setCurrentSpace(0);
        src.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{1, 1})}, QStringLiteral("t"));
        // Pelo arquivo, como o DesignCenter faz.
        const QString dumpDir = qEnvironmentVariable("APPROADS_TEST_DUMP");
        const QString file = dumpDir.isEmpty() ? QDir::temp().filePath(QStringLiteral("approads_dc_layout.dxf"))
                                               : dumpDir + QStringLiteral("/dc_origem.dxf");
        QString err;
        CHECK(writeDxfFile(file, src, &err));
        DxfDrawing dd;
        CHECK(readDxfFile(file, dd, &err));
        if (dumpDir.isEmpty())
            QFile::remove(file);
        const LayoutDef* srcLayout = nullptr;
        for (const LayoutDef& l : dd.tables.layouts)
            if (l.name == QStringLiteral("PRANCHA-01"))
                srcLayout = &l;
        CHECK(srcLayout != nullptr);
        if (srcLayout) {
            Document::ImportSet set;
            Document::ImportSet::LayoutCopy lc;
            lc.def = *srcLayout;
            for (const EntityPtr& e : dd.entities)
                if (e->space == srcLayout->id)
                    lc.entities.push_back(e);
            const size_t srcCount = lc.entities.size();
            CHECK(srcCount >= 3);
            set.layouts.push_back(lc);
            for (const DimStyle& d : dd.tables.dimStyles)
                if (d.name == QStringLiteral("COTA-50"))
                    set.dimStyles.push_back(d);
            Document dst;
            const size_t before = dst.entities().size();
            std::vector<QString> names;
            const auto n = dst.importContent(set, dd.tables, QStringLiteral("DesignCenter"), &names);
            CHECK(n.layouts == 1 && names.size() == 1 && names.front() == QStringLiteral("PRANCHA-01"));
            CHECK(n.dimStyles == 1 && dst.dimStyle(QStringLiteral("COTA-50")) != nullptr);
            CHECK(dst.layer(QStringLiteral("CARIMBO")) && dst.layer(QStringLiteral("CARIMBO"))->color.index == 3);
            CHECK(dst.textStyle(QStringLiteral("TITULO")) != nullptr);
            CHECK(dst.block(QStringLiteral("LOGO")) != nullptr);
            const LayoutDef* got = dst.layoutByName(QStringLiteral("PRANCHA-01"));
            CHECK(got != nullptr);
            int inLayout = 0, inModel = 0;
            for (const auto& [id, e] : dst.entities()) {
                inLayout += got && e->space == got->id;
                inModel += e->space == 0;
            }
            CHECK(inLayout == int(srcCount) && inModel == 0 && dst.entities().size() == before + srcCount);
            if (got)
                CHECK(near(got->paperWidth, srcLayout->paperWidth) && got->initialized);
            // O bloco da folha usa a definição que agora está neste desenho.
            for (const auto& [id, e] : dst.entities())
                if (e->type() == EntityType::BlockReference)
                    CHECK(static_cast<const BlockReference&>(*e).block == dst.block(QStringLiteral("LOGO")));
            // De novo: o layout vem com outro nome; layers e estilos não se repetem.
            const auto again = dst.importContent(set, dd.tables, QStringLiteral("DesignCenter"), &names);
            CHECK(again.layouts == 1 && again.layers == 0 && again.dimStyles == 0 && again.blocks == 0);
            CHECK(dst.layoutByName(QStringLiteral("PRANCHA-01 (2)")) != nullptr);
            // Um desfazer tira tudo o que entrou de uma vez.
            dst.undoStack()->undo();
            CHECK(!dst.layoutByName(QStringLiteral("PRANCHA-01 (2)")) && dst.layoutByName(QStringLiteral("PRANCHA-01")));
            dst.undoStack()->undo();
            CHECK(!dst.layoutByName(QStringLiteral("PRANCHA-01")) && !dst.layer(QStringLiteral("CARIMBO"))
                  && dst.entities().size() == before);
        }
    }

    // Referências externas (XREF): anexar, gravar, reabrir, desanexar, unir (BIND)
    {
        const QString dir = QDir::temp().filePath(QStringLiteral("approads_xref_test"));
        QDir(dir).removeRecursively();
        QDir().mkpath(dir);
        // O arquivo referenciado: uma linha no layer EIXO e um bloco MARCO.
        Document ext;
        {
            std::vector<Layer> layers = ext.layers();
            Layer eixo;
            eixo.name = QStringLiteral("EIXO");
            eixo.color = Color::fromIndex(1);
            layers.push_back(eixo);
            ext.setLayers(layers, QStringLiteral("0"), {}, QStringLiteral("t"));
            auto line = std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{100, 0});
            line->props.layer = QStringLiteral("EIXO");
            BlockDefinition marco;
            marco.name = QStringLiteral("MARCO");
            marco.entities.push_back(std::make_shared<CircleEntity>(WorldPoint{0, 0}, 1.0));
            ext.defineBlock(marco, {}, false, QStringLiteral("t"));
            ext.addEntities({line, std::make_shared<BlockReference>(ext.block(QStringLiteral("MARCO")), WorldPoint{50, 0})},
                            QStringLiteral("t"));
        }
        const QString extFile = QDir(dir).filePath(QStringLiteral("base.dxf"));
        QString err;
        CHECK(writeDxfFile(extFile, ext, &err));

        Document host;
        BlockDefinition def;
        def.name = QStringLiteral("base");
        def.xrefPath = xref::storedPath(extFile, dir, xref::PathType::Relative);
        CHECK(def.xrefPath == QLatin1String("base.dxf"));
        std::vector<Layer> layers = host.layers();
        CHECK(xref::load(def, dir, layers, &err));
        CHECK(def.xrefLoaded && def.entities.size() == 2);
        CHECK(std::any_of(layers.begin(), layers.end(), [](const Layer& l) { return l.name == QLatin1String("base|EIXO"); }));
        host.setXref(def, layers, QStringLiteral("t"));
        host.addEntities({std::make_shared<BlockReference>(host.block(QStringLiteral("base")), WorldPoint{1000, 2000})},
                         QStringLiteral("t"));
        const QString hostFile = QDir(dir).filePath(QStringLiteral("projeto.dxf"));
        CHECK(writeDxfFile(hostFile, host, &err));
        // Reabrir: o conteúdo vem do arquivo de novo.
        DxfDrawing back;
        CHECK(readDxfFile(hostFile, back, &err));
        const auto bdef = back.tables.blocks.find(QStringLiteral("BASE"));
        CHECK(bdef != back.tables.blocks.end() && bdef->second->isXref() && bdef->second->xrefLoaded
              && bdef->second->entities.size() == 2);
        CHECK(back.tables.blocks.count(QStringLiteral("BASE|MARCO")) == 0); // não vira bloco do desenho
        Document reopened;
        reopened.load(back.tables, back.entities, back.ltscale);
        CHECK(reopened.entities().size() == 1);
        const auto* refBack = lastOf<BlockReference>(reopened);
        CHECK(refBack && refBack->block && refBack->block->entities.size() == 2);
        // Mudança no arquivo referenciado aparece ao recarregar.
        ext.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 10}, WorldPoint{100, 10})}, QStringLiteral("t"));
        CHECK(writeDxfFile(extFile, ext, &err));
        BlockDefinition again = *reopened.block(QStringLiteral("base"));
        std::vector<Layer> l2 = reopened.layers();
        CHECK(xref::load(again, dir, l2, &err) && again.entities.size() == 3);
        reopened.setXref(again, l2, QStringLiteral("t"));
        CHECK(lastOf<BlockReference>(reopened)->block->entities.size() == 3);
        // BIND: bloco comum, layers base$0$EIXO, bloco base$0$MARCO.
        CHECK(reopened.bindXref(QStringLiteral("base"), false, QStringLiteral("t")));
        CHECK(!reopened.block(QStringLiteral("base"))->isXref());
        CHECK(reopened.layer(QStringLiteral("base$0$EIXO")) != nullptr);
        CHECK(reopened.block(QStringLiteral("base$0$MARCO")) != nullptr);
        reopened.undoStack()->undo();
        CHECK(reopened.block(QStringLiteral("base"))->isXref());
        // Desanexar: some com a inserção e os layers.
        CHECK(reopened.detachXref(QStringLiteral("base"), QStringLiteral("t")));
        CHECK(reopened.entities().empty() && !reopened.block(QStringLiteral("base")));
        CHECK(reopened.layer(QStringLiteral("base|EIXO")) == nullptr);
        QDir(dir).removeRecursively();
    }

    // UNITS: formatos de comprimento e ângulo, e o DXF guarda.
    {
        const QLocale previousLocale;
        QLocale::setDefault(QLocale::c());
        DrawingUnits u;
        CHECK(units::formatLength(15.5, u) == "15.5000");
        u.lunits = 1; u.luprec = 2;
        CHECK(units::formatLength(1550.0, u) == "1.55E+03");
        u.lunits = 3; u.luprec = 1;
        CHECK(units::formatLength(15.5, u) == "1'-3.5\"");
        u.lunits = 4; u.luprec = 4;
        CHECK(units::formatLength(15.5, u) == "1'-3 1/2\"");
        u.lunits = 5;
        CHECK(units::formatLength(2.75, u) == "2 3/4");
        u.aunits = 1; u.auprec = 4;
        CHECK(units::formatAngle(45.5 * kPi / 180.0, u) == "45d30'0\"");
        u.aunits = 2; u.auprec = 1;
        CHECK(units::formatAngle(kPi / 2, u) == "100.0g");
        u.aunits = 4; u.auprec = 2;
        CHECK(units::formatDirection(kPi / 4, u) == "N 45d0' E" && units::formatDirection(5 * kPi / 4, u) == "S 45d0' W");
        u.aunits = 0; u.auprec = 0; u.clockwise = true; u.angbase = kPi / 2;
        CHECK(units::formatDirection(0.0, u) == "90°"); // Leste, contando do Norte no sentido horário
        Document d;
        u.lunits = 4; u.insunits = 1;
        d.setUnits(u, "u");
        DxfDrawing back;
        QString error;
        CHECK(readDxfData(writeDxfData(d), back, &error) && back.tables.units == u);
        d.undoStack()->undo();
        CHECK(d.units() == DrawingUnits() && units::current() == DrawingUnits());
        // GEOMAP fica no DXF junto com o sistema de coordenadas.
        d.setCoordSystem(QStringLiteral("0;0;23;1;-45.5"), "c");
        d.setGeoMap(1, "m");
        DxfDrawing g;
        CHECK(readDxfData(writeDxfData(d), g, &error) && g.tables.geoMap == 1 && g.tables.coordSystem == d.coordSystem());
        double tx = 0, ty = 0, lat = 0, lon = 0;
        maptiles::latLonToTile(15, -23.55, -46.63, tx, ty);
        maptiles::tileToLatLon(15, tx, ty, lat, lon);
        CHECK(near(lat, -23.55, 1e-9) && near(lon, -46.63, 1e-9) && int(tx) == 12139);
        QLocale::setDefault(previousLocale);
    }

    // Sólidos 3D (Open CASCADE): BOX, CYLINDER, EXTRUDE, UNION, SUBTRACT, DXF (MESH + BRep).
    {
        QUndoStack stack;
        Document d(&stack);
        ToolManager tools(&d);
        auto solids = [&] {
            std::vector<const ModelerEntity*> v;
            for (const auto& [id, e] : d.entities())
                if (e->type() == EntityType::Modeler)
                    v.push_back(static_cast<const ModelerEntity*>(e.get()));
            return v;
        };
        CHECK(tools.start("BOX"));
        tools.pointPicked({0, 0});
        tools.pointPicked({10, 20});
        tools.input("5");
        CHECK(solids().size() == 1 && solids()[0]->isOwnSolid() && !tools.isActive());
        double vol = 0, area = 0;
        solid3d::V3 cg;
        CHECK(solid3d::massProps(*solids()[0], vol, area, cg) && near(vol, 1000.0, 1e-6) && near(cg.z, 2.5, 1e-9));
        CHECK(tools.start("CYLINDER"));
        tools.pointPicked({10, 20});
        tools.input("3");
        tools.input("8");
        CHECK(solids().size() == 2);
        // UNION das duas: um sólido, volume = caixa + cilindro - parte comum (1/4 do cilindro até z=5).
        auto selectAll = [&] {
            std::vector<quint64> all;
            for (const auto& [id, e] : d.entities())
                all.push_back(id);
            d.select(all);
        };
        selectAll();
        CHECK(tools.start("UNION"));
        CHECK(solids().size() == 1);
        CHECK(solid3d::massProps(*solids()[0], vol, area, cg));
        const double cyl = kPi * 9 * 8, common = kPi * 9 * 5 / 4;
        CHECK(near(vol, 1000.0 + cyl - common, 1e-3));
        d.undoStack()->undo();
        CHECK(solids().size() == 2);
        d.undoStack()->redo();
        // EXTRUDE de um círculo e SUBTRACT dele.
        const auto hole = d.addEntities({std::make_shared<CircleEntity>(WorldPoint{5, 5}, 1.0)}, "c");
        d.select(hole);
        CHECK(tools.start("EXTRUDE"));
        tools.input("10");
        CHECK(solids().size() == 2 && !d.entity(hole[0]));
        // MOVE de um sólido: a forma exata acompanha.
        quint64 big = 0, small = 0;
        for (const auto& [id, e] : d.entities()) {
            double v2 = 0, a2 = 0;
            solid3d::V3 c2;
            solid3d::massProps(static_cast<const ModelerEntity&>(*e), v2, a2, c2);
            (v2 > 100 ? big : small) = id;
        }
        d.select({big});
        CHECK(tools.start("SUBTRACT"));
        d.select({small});
        tools.enter();
        CHECK(solids().size() == 1);
        CHECK(solid3d::massProps(*solids()[0], vol, area, cg) && near(vol, 1000.0 + cyl - common - kPi * 5, 1e-3));
        // DXF: grava como MESH e volta como sólido (mesmo volume).
        QString error;
        DxfDrawing back;
        CHECK(readDxfData(writeDxfData(d), back, &error));
        int found = 0;
        for (const EntityPtr& e : back.entities)
            if (e->type() == EntityType::Modeler) {
                const auto& m = static_cast<const ModelerEntity&>(*e);
                double v2 = 0, a2 = 0;
                solid3d::V3 c2;
                CHECK(m.isOwnSolid() && solid3d::massProps(m, v2, a2, c2) && near(v2, vol, 1e-6));
                ++found;
            }
        CHECK(found == 1);
        CHECK(writeDxfData(d).contains("AcDbSubDMesh"));
        // .im3d: ZIP com o desenho, os sólidos e os dados de civil; o DXF não guarda civil.
        {
            CHECK(im3d::dxfLosses(d).isEmpty());
            d.setCivilData({{QStringLiteral("eixo.xml"), QByteArray("<LandXML/>")}}, "civil");
            CHECK(im3d::dxfLosses(d).size() == 1);
            const QString file = QDir::temp().filePath(QStringLiteral("approads_test.im3d"));
            CHECK(im3d::writeFile(file, d, QStringLiteral("C:/Projeto"), &error));
            DxfDrawing nat;
            QString folder;
            CHECK(im3d::readFile(file, nat, &folder, &error) && folder == QStringLiteral("C:/Projeto"));
            CHECK(nat.tables.civil.size() == 1 && nat.tables.civil.begin()->second == QByteArray("<LandXML/>"));
            int ns = 0;
            for (const EntityPtr& e : nat.entities)
                ns += e->type() == EntityType::Modeler && static_cast<const ModelerEntity&>(*e).isOwnSolid();
            CHECK(ns == 1);
            QFile::remove(file);
            d.undoStack()->undo();
            CHECK(d.civilData().empty());
        }
        if (const QString out = qEnvironmentVariable("APPROADS_BOX_DXF"); !out.isEmpty()) {
            QUndoStack st2;
            Document d2(&st2);
            d2.addEntities({solid3d::box({0, 0, 0}, 10, 20, 5)}, "b");
            QFile f(out);
            if (f.open(QIODevice::WriteOnly))
                f.write(writeDxfData(d2));
        }
        if (const QString out = qEnvironmentVariable("APPROADS_SOLID_DXF"); !out.isEmpty()) {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly))
                f.write(writeDxfData(d));
        }
        // MOVE muda a forma exata também.
        const auto s0 = solids()[0];
        auto moved = std::static_pointer_cast<ModelerEntity>(s0->clone());
        moved->move(100, 0);
        CHECK(solid3d::massProps(*moved, vol, area, cg) && near(cg.x, solid3d::V3{}.x + 100 + (cg.x - 100), 1e-9));
        double vol2 = 0;
        solid3d::V3 cg2;
        solid3d::massProps(*s0, vol2, area, cg2);
        CHECK(near(cg.x - cg2.x, 100.0, 1e-6) && near(vol, vol2, 1e-6));
        d.clearSelection();
    }

    // LandXML: separa por item, mostra (alinhamento com estacas, superfície com curvas de nível) e lista.
    {
        const QByteArray xml = R"(<?xml version="1.0"?>
<LandXML xmlns="http://www.landxml.org/schema/LandXML-1.2" version="1.2">
<Units><Metric linearUnit="meter"/></Units>
<CgPoints><CgPoint name="P1">100 200 10</CgPoint><CgPoint name="P2" desc="TN">150 200 12</CgPoint></CgPoints>
<Alignments><Alignment name="Eixo 1" length="257.0796" staStart="0"><CoordGeom>
<Line><Start pntRef="P1"/><End>100 300</End></Line>
<Curve rot="ccw" radius="100"><Start>100 300</Start><Center>200 300</Center><End>200 400</End></Curve>
</CoordGeom><Profile><ProfAlign name="Greide"><PVI>0 10</PVI><ParaCurve length="40">100 14</ParaCurve><PVI>257 11</PVI></ProfAlign></Profile></Alignment></Alignments>
<Surfaces><Surface name="TN"><Definition surfType="TIN"><Pnts><P id="1">0 0 10</P><P id="2">0 10 12</P><P id="3">10 10 15</P><P id="4">10 0 11</P></Pnts>
<Faces><F>1 2 3</F><F>1 3 4</F></Faces></Definition></Surface></Surfaces>
<Parcels><Parcel name="Lote 1"><CoordGeom><Line><Start>0 0</Start><End>0 20</End></Line><Line><Start>0 20</Start><End>10 20</End></Line><Line><Start>10 20</Start><End>10 0</End></Line><Line><Start>10 0</Start><End>0 0</End></Line></CoordGeom></Parcel></Parcels>
<PipeNetworks><PipeNetwork name="Rede"><Structs><Struct name="S1"><Center>0 0</Center><CircStruct diameter="1"/></Struct><Struct name="S2"><Center>0 30</Center><CircStruct diameter="1"/></Struct></Structs>
<Pipes><Pipe name="T1" refStart="S1" refEnd="S2"><CircPipe diameter="0.4"/></Pipe></Pipes></PipeNetwork></PipeNetworks>
</LandXML>)";
        std::vector<landxml::Item> items;
        QString error;
        CHECK(landxml::split(xml, items, &error) && items.size() == 5);
        std::map<QString, const landxml::Item*> byKind;
        for (const auto& it : items)
            byKind[it.kind] = &it;
        CHECK(byKind.count("Alignment") && byKind.count("Surface") && byKind.count("Points") && byKind.count("Parcels") && byKind.count("PipeNetwork"));
        const auto& al = *byKind["Alignment"];
        CHECK(al.file == QStringLiteral("Alignment - Eixo 1.xml") && landxml::kindOf(al.xml) == QStringLiteral("Alignment"));
        CHECK(al.xml.contains("100 200 10")); // pntRef resolvido (N E Z)
        // Cada item vira um objeto de civil só (como no Civil 3D), com as partes dentro.
        const auto ents = landxml::entities(al.file, al.xml);
        CHECK(ents.size() == 1 && ents[0]->type() == EntityType::Civil && landxml::fileOfTag(ents[0]->xinfo) == al.file);
        const auto& alObj = static_cast<const CivilEntity&>(*ents[0]);
        CHECK(alObj.kind == CivilEntity::Kind::Alignment && alObj.name == QStringLiteral("Eixo 1") && !alObj.info.empty());
        // Cada elemento é uma parte (reta, curva), e só elas dão OSNAP.
        CHECK(alObj.items[0]->type() == EntityType::Line && alObj.items[1]->type() == EntityType::Polyline && alObj.snapItems.size() == 2
              && alObj.model.size() == 1); // eixo 3D pelo greide
        const auto& axis3d = static_cast<const PolylineEntity&>(*alObj.model[0]);
        CHECK(axis3d.is3D() && near(axis3d.vertexZ(0), 10, 1e-6) && near(axis3d.vertexZ(axis3d.points.size() - 1), 11, 1e-6));
        const auto& l0 = static_cast<const LineEntity&>(*alObj.items[0]);
        const auto& pl = static_cast<const PolylineEntity&>(*alObj.items[1]);
        CHECK(near(l0.start.x, 200) && near(l0.start.y, 100) && near(std::hypot(l0.end.x - l0.start.x, l0.end.y - l0.start.y) + pl.length(), 100 + kPi * 50, 1e-6));
        const landxml::Node n = landxml::summary(al.file, al.xml);
        CHECK(n.text == QStringLiteral("Eixo 1") && n.children.size() >= 2 && n.children[1].children.size() == 1
              && n.children[1].children[0].children.size() == 3);
        const auto surfObjs = landxml::entities(byKind["Surface"]->file, byKind["Surface"]->xml);
        CHECK(surfObjs.size() == 1 && static_cast<const CivilEntity&>(*surfObjs[0]).kind == CivilEntity::Kind::Surface);
        // Estilo Standard: triângulos escondidos na planta, a malha fica no modelo 3D.
        const auto& surf = static_cast<const CivilEntity&>(*surfObjs[0]).items;
        int meshes = 0, contours = 0, border = 0;
        for (const EntityPtr& e : static_cast<const CivilEntity&>(*surfObjs[0]).model3d())
            meshes += e->type() == EntityType::Modeler;
        for (const EntityPtr& e : surf) {
            meshes += e->type() == EntityType::Modeler;
            contours += e->type() == EntityType::Polyline;
            border += e->type() == EntityType::Line;
        }
        CHECK(meshes == 1 && contours > 0 && border == 4);
        const auto parcels = landxml::entities(byKind["Parcels"]->file, byKind["Parcels"]->xml);
        CHECK(parcels.size() == 1 && parcels[0]->type() == EntityType::Civil
              && near(static_cast<const PolylineEntity&>(*static_cast<const CivilEntity&>(*parcels[0]).items[0]).area(), 200.0, 1e-9));
        // Rede: 1 tubo e 2 estruturas, cada um um objeto, com o modelo 3D (cilindro).
        const auto net = landxml::entities(byKind["PipeNetwork"]->file, byKind["PipeNetwork"]->xml);
        CHECK(net.size() == 3);
        int pipes = 0, structs = 0;
        for (const EntityPtr& e : net) {
            const auto& c = static_cast<const CivilEntity&>(*e);
            pipes += c.kind == CivilEntity::Kind::Pipe;
            structs += c.kind == CivilEntity::Kind::Structure;
            CHECK(c.model.size() == 1 && c.model[0]->type() == EntityType::Modeler);
        }
        CHECK(pipes == 1 && structs == 2);
        // Pontos: cada ponto COGO é um objeto.
        CHECK(landxml::entities(byKind["Points"]->file, byKind["Points"]->xml).size() == 2);
        {
            // DXF: o objeto vai em partes com a marca e volta a ser um só ao abrir; com o LandXML, refeito dele.
            QUndoStack us;
            Document cd(&us);
            std::vector<EntityPtr> all;
            for (const auto& it : items)
                for (EntityPtr& e : landxml::entities(it.file, it.xml))
                    all.push_back(e);
            const size_t nObjs = all.size();
            cd.addEntities(all, "civil");
            const QString path = QDir::temp().filePath(QStringLiteral("approads_civil.dxf"));
            CHECK(writeDxfFile(path, cd, &error));
            DxfDrawing back;
            CHECK(readDxfFile(path, back, &error));
            size_t civilBack = 0;
            for (const EntityPtr& e : back.entities)
                civilBack += e->type() == EntityType::Civil;
            CHECK(civilBack == nObjs && back.entities.size() == nObjs);
            std::map<QString, QByteArray> data;
            for (const auto& it : items)
                data[it.file] = it.xml;
            landxml::regroup(back.entities, data);
            CHECK(back.entities.size() == nObjs && static_cast<const CivilEntity&>(*back.entities[0]).info.size() > 0);
            // EXPLODE: vira partes soltas.
            cd.select({cd.entities().begin()->first});
            ToolManager tm(&cd);
            const size_t before = cd.entities().size();
            tm.start(QStringLiteral("EXPLODE"));
            CHECK(cd.entities().size() > before);
            // Mover leva as partes junto (a cópia do desfazer fica como estava).
            const auto obj = std::static_pointer_cast<CivilEntity>(net[0]->clone());
            obj->move(5, 0);
            CHECK(!static_cast<const CivilEntity&>(*net[0]).items.empty() && obj->items[0] != static_cast<const CivilEntity&>(*net[0]).items[0]);
        }
        // Juntar de novo (Exportar para o Civil 3D).
        std::vector<QByteArray> all;
        for (const auto& it : items)
            all.push_back(it.xml);
        std::vector<landxml::Item> again;
        CHECK(landxml::split(landxml::merge(all), again, &error) && again.size() == 5);
        // STL e IFC de um sólido.
        QUndoStack st;
        Document d(&st);
        d.addEntities({solid3d::box({0, 0, 0}, 1, 1, 1)}, "b");
        const QString stl = QDir::temp().filePath(QStringLiteral("approads_test.stl"));
        CHECK(export3d::writeStl(stl, d, &error) == 12 && QFileInfo(stl).size() == 84 + 12 * 50);
        const QString ifc = QDir::temp().filePath(QStringLiteral("approads_test.ifc"));
        CHECK(export3d::writeIfc(ifc, d, QStringLiteral("t"), &error) == 1);
        QFile::remove(stl);
        QFile::remove(ifc);
    }

    // DRAWORDER: só a ordem muda (os ids ficam), com desfazer, e vai para o DXF.
    {
        QUndoStack stack;
        Document d(&stack);
        const auto ids = d.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 0}, WorldPoint{1, 0}),
                                        std::make_shared<LineEntity>(WorldPoint{0, 1}, WorldPoint{1, 1}),
                                        std::make_shared<LineEntity>(WorldPoint{0, 2}, WorldPoint{1, 2}),
                                        std::make_shared<LineEntity>(WorldPoint{0, 3}, WorldPoint{1, 3})}, "a");
        auto order = [&] {
            std::vector<quint64> v;
            for (const auto& [id, e] : d.inDrawOrder())
                v.push_back(id);
            return v;
        };
        const quint64 a1 = ids[0], b = ids[1], c = ids[2], dd = ids[3];
        CHECK(order() == std::vector<quint64>({a1, b, c, dd}));
        d.setDrawOrder(2, {a1}, 0, "front");
        CHECK(order() == std::vector<quint64>({b, c, dd, a1}) && d.entity(a1));
        d.setDrawOrder(3, {dd}, 0, "back");
        CHECK(order() == std::vector<quint64>({dd, b, c, a1}));
        d.setDrawOrder(0, {dd}, c, "above");
        CHECK(order() == std::vector<quint64>({b, c, dd, a1}));
        d.setDrawOrder(1, {a1}, b, "under");
        CHECK(order() == std::vector<quint64>({a1, b, c, dd}));
        d.undoStack()->undo();
        CHECK(order() == std::vector<quint64>({b, c, dd, a1}));
        // Objeto novo fica por cima de tudo.
        d.setDrawOrder(2, {b}, 0, "front");
        const auto n = d.addEntities({std::make_shared<LineEntity>(WorldPoint{0, 9}, WorldPoint{1, 9})}, "a");
        CHECK(order().back() == n[0]);
        // Muitas vezes no mesmo lugar (renumera sem perder a ordem).
        for (int k = 0; k < 80; ++k)
            d.setDrawOrder(k % 2 ? 1 : 0, {k % 2 ? c : dd}, k % 2 ? dd : c, "x");
        const auto o2 = order();
        CHECK(o2.size() == 5);
        // DXF: o arquivo sai na ordem de desenho.
        DxfDrawing back;
        QString error;
        CHECK(readDxfData(writeDxfData(d), back, &error) && back.entities.size() == 5);
        if (back.entities.size() == 5)
            for (size_t k = 0; k < 5; ++k)
                CHECK(near(static_cast<const LineEntity&>(*back.entities[k]).start.y,
                           static_cast<const LineEntity&>(*d.entity(o2[k])).start.y));
        // SORTENTSTABLE do AutoCAD: a linha de handle A0 vai para trás da de A1.
        const QByteArray acad =
            "0\nSECTION\n2\nENTITIES\n"
            "0\nLINE\n5\nA0\n8\n0\n10\n0\n20\n0\n11\n1\n21\n0\n"
            "0\nLINE\n5\nA1\n8\n0\n10\n0\n20\n5\n11\n1\n21\n5\n"
            "0\nENDSEC\n0\nSECTION\n2\nOBJECTS\n"
            "0\nSORTENTSTABLE\n5\nB0\n100\nAcDbSortentsTable\n330\n1F\n331\nA0\n5\nC0\n331\nA1\n5\n9F\n"
            "0\nENDSEC\n0\nEOF\n";
        DxfDrawing s2;
        CHECK(readDxfData(acad, s2, &error) && s2.entities.size() == 2);
        if (s2.entities.size() == 2)
            CHECK(near(static_cast<const LineEntity&>(*s2.entities[0]).start.y, 5.0));
    }

    // BUFFER (como no QGIS).
    {
        auto areaOf = [](const std::vector<WorldPoint>& r) {
            double a = 0;
            for (size_t i = 0; i < r.size(); ++i) {
                const WorldPoint& u = r[i];
                const WorldPoint& v = r[(i + 1) % r.size()];
                a += u.x * v.y - v.x * u.y;
            }
            return std::abs(a) / 2.0;
        };
        const double pi = 3.14159265358979323846;
        // Linha de 100 m, 5 m, pontas redondas: retângulo 100x10 + círculo de raio 5.
        LineEntity line({E, N}, {E + 100, N});
        buffer::Options o;
        o.distance = 5;
        o.segments = 16;
        auto rings = buffer::compute({&line}, o);
        CHECK(rings.size() == 1);
        CHECK(!rings.empty() && std::abs(areaOf(rings[0]) - (1000 + pi * 25)) < 1.0);
        // Pontas retas: exatamente o retângulo.
        o.cap = buffer::Cap::Flat;
        rings = buffer::compute({&line}, o);
        CHECK(rings.size() == 1 && std::abs(areaOf(rings[0]) - 1000) < 1e-3 && rings[0].size() == 4);
        // Quadrado 20x20 com cantos vivos (Miter): vira um quadrado 30x30.
        PolylineEntity sq({{E, N}, {E + 20, N}, {E + 20, N + 20}, {E, N + 20}}, true);
        o.join = buffer::Join::Miter;
        rings = buffer::compute({&sq}, o);
        CHECK(rings.size() == 1 && std::abs(areaOf(rings[0]) - 900) < 1e-3);
        // Distância negativa: encolhe para 10x10.
        o.distance = -5;
        rings = buffer::compute({&sq}, o);
        CHECK(rings.size() == 1 && std::abs(areaOf(rings[0]) - 100) < 1e-3);
        // Ponto: círculo. Dois pontos perto: separados ou dissolvidos.
        PointEntity p1({E, N}), p2({E + 6, N});
        o = buffer::Options();
        o.distance = 5;
        o.segments = 32;
        rings = buffer::compute({&p1, &p2}, o);
        CHECK(rings.size() == 2);
        CHECK(!rings.empty() && std::abs(areaOf(rings[0]) - pi * 25) < 0.2);
        o.dissolve = true;
        rings = buffer::compute({&p1, &p2}, o);
        CHECK(rings.size() == 1);
        // Pelo comando.
        Document bd;
        ToolManager bt(&bd);
        const auto ids = bd.addEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 100, N})}, QStringLiteral("t"));
        bd.select(ids);
        bt.start(QStringLiteral("BUFFER"));
        bt.input(QStringLiteral("E"));
        bt.input(QStringLiteral("F"));
        bt.input(QStringLiteral("2.5"));
        int polys = 0;
        for (const auto& [id, e] : bd.entities())
            if (e->type() == EntityType::Polyline) {
                ++polys;
                CHECK(std::abs(static_cast<const PolylineEntity&>(*e).area() - 500) < 1e-3);
            }
        CHECK(polys == 1);
        // Pontas redondas viram arcos de verdade: 2 retas + 2 meias-voltas.
        Document rd;
        ToolManager rt(&rd);
        rd.select(rd.addEntities({std::make_shared<LineEntity>(WorldPoint{E, N}, WorldPoint{E + 100, N})}, QStringLiteral("t")));
        rt.start(QStringLiteral("BUFFER"));
        rt.input(QStringLiteral("5"));
        for (const auto& [id, e] : rd.entities())
            if (e->type() == EntityType::Polyline) {
                const auto& pl = static_cast<const PolylineEntity&>(*e);
                CHECK(pl.points.size() == 4 && pl.hasArcs());
                CHECK(std::abs(pl.area() - (1000 + pi * 25)) < 1e-3);
            }
        // Ponto: um círculo em dois arcos.
        Document pd;
        ToolManager pt(&pd);
        pd.select(pd.addEntities({std::make_shared<PointEntity>(WorldPoint{E, N})}, QStringLiteral("t")));
        pt.start(QStringLiteral("BUFFER"));
        pt.input(QStringLiteral("5"));
        for (const auto& [id, e] : pd.entities())
            if (e->type() == EntityType::Polyline) {
                const auto& pl = static_cast<const PolylineEntity&>(*e);
                CHECK(pl.points.size() == 3 && std::abs(pl.area() - pi * 25) < 1e-3);
            }
    }

    {
        // Largura global da polilinha: PLINE Width, PEDIT Width e o DXF.
        Document wd;
        ToolManager wt(&wd);
        wt.start(QStringLiteral("PLINE"));
        wt.pointPicked({E, N});
        wt.input(QStringLiteral("W"));
        wt.input(QStringLiteral("2.5"));
        wt.pointPicked({E + 10, N});
        wt.pointPicked({E + 10, N + 10});
        wt.enter();
        quint64 pid = 0;
        for (const auto& [id, e] : wd.entities())
            if (e->type() == EntityType::Polyline)
                pid = id;
        CHECK(pid && std::abs(static_cast<const PolylineEntity&>(*wd.entity(pid)).width - 2.5) < 1e-9);
        DxfDrawing back;
        QString err;
        CHECK(readDxfData(writeDxfData(wd), back, &err));
        CHECK(back.entities.size() == 1 && back.entities[0]->type() == EntityType::Polyline
              && std::abs(static_cast<const PolylineEntity&>(*back.entities[0]).width - 2.5) < 1e-9);
        wt.start(QStringLiteral("PEDIT"));
        wt.pointPicked({E + 5, N});
        wt.input(QStringLiteral("W"));
        wt.input(QStringLiteral("0.75"));
        wt.enter();
        CHECK(std::abs(static_cast<const PolylineEntity&>(*wd.entity(pid)).width - 0.75) < 1e-9);
    }

    // Drenagem superficial: objeto linear (caminho 3D, malha fechada, alças, superfície) e pontual.
    {
        const auto keep = surfdrain::catalog();
        surfdrain::registerStyles();
        // Dispositivos só do teste (não são do álbum): canal em U de 60 x 40 cm, paredes de 10 cm.
        surfdrain::setCatalog(surfdrain::parseCatalog(R"J({"familias":[
          {"codigo":"TL","nome":"Test channel","grupo":"Test","tipo":"linear","desenho":"0","dispositivos":[{"codigo":"TL 01","medidas":[["a",60]],
            "consumos":[["Concreto (m³)",0.12]],"fundo":[0,-30],
            "pecas":[{"material":"concrete","secao":[[-30,0],[-30,-40],[30,-40],[30,0],[20,0],[20,-30],[-20,-30],[-20,0]]}]}]},
          {"codigo":"TP","nome":"Test box","grupo":"Test","tipo":"ponto","desenho":"0","dispositivos":[{"codigo":"TP 01","consumos":[["Concreto (m³)",0.5]],
            "pecas":[{"planta":[[-50,-50],[50,-50],[50,50],[-50,50]],"furos":[[[-40,-40],[40,-40],[40,40],[-40,40]]],"z":[-100,0]}]}]}]})J"));
        CHECK(surfdrain::catalog().size() == 2 && surfdrain::device("tl 01") && !surfdrain::device("TP 01")->linear);
        // Volume de uma malha fechada (positivo = normais para fora).
        auto volume = [](const ModelerEntity& m) {
            double v = 0;
            for (const auto& t : m.tris) {
                const auto &a = m.fverts[size_t(t[0])], &b = m.fverts[size_t(t[1])], &c = m.fverts[size_t(t[2])];
                v += (a.x * (b.y * c.z - b.z * c.y) - a.y * (b.x * c.z - b.z * c.x) + a.z * (b.x * c.y - b.y * c.x)) / 6;
            }
            return v;
        };
        auto closedMesh = [](const ModelerEntity& m) {
            std::map<std::pair<int, int>, int> use;
            for (const auto& t : m.tris)
                for (int k = 0; k < 3; ++k)
                    ++use[{t[size_t(k)], t[size_t((k + 1) % 3)]}];
            return std::all_of(use.begin(), use.end(), [&](const auto& u) { return u.second == 1 && use.count({u.first.second, u.first.first}); });
        };
        surfdrain::Drain d;
        d.name = "TL 01 - 1";
        d.code = "TL 01";
        d.points = {{{0, 0}, 10, false}, {{10, 0}, 9.9, false}, {{10, 10}, 9.8, false}};
        const QByteArray xml = surfdrain::toXml(d);
        const QString file = surfdrain::fileName(d);
        surfdrain::Drain back;
        CHECK(surfdrain::fromXml(xml, back) && back.points.size() == 3 && near(back.points[1].z, 9.9) && back.code == d.code);
        QString name;
        CHECK(landxml::kindOf(xml, &name) == "SurfaceDrain" && name == d.name && civilstyle::kindOfItem(xml) == "SurfaceDrain");
        CHECK(!landxml::merge({xml}).contains("InfoModelSurfaceDrainage"));
        const std::map<QString, QByteArray> none;
        auto ents = landxml::entities(file, xml, &none);
        CHECK(ents.size() == 1);
        const auto& obj = static_cast<const CivilEntity&>(*ents.at(0));
        CHECK(obj.kind == CivilEntity::Kind::SurfaceDrain && obj.model.size() == 1 && !obj.items.empty());
        const auto& mesh = static_cast<const ModelerEntity&>(*obj.model.at(0));
        CHECK(closedMesh(mesh));
        CHECK(near(volume(mesh), 0.12 * 20, 0.01)); // com rampa, a mitra torce as faces um pouco
        double lo = 1e9, hi = -1e9;
        for (const auto& v : mesh.fverts) {
            lo = std::min(lo, v.z);
            hi = std::max(hi, v.z);
        }
        CHECK(near(lo, 9.4) && near(hi, 10)); // cota real
        const surfdrain::Measure m = surfdrain::measure(d, nullptr);
        CHECK(near(m.planLength, 20) && near(m.grade, 1.0) && near(m.startInvert, 9.7) && m.lowPoints == 0);
        std::vector<TextPlacement> texts;
        obj.texts(texts);
        CHECK(!texts.empty());
        // Espelhado: a mesma malha fechada, com as normais para fora.
        surfdrain::Drain fl = d;
        fl.flip = true;
        const auto fe = landxml::entities(file, surfdrain::toXml(fl), &none);
        CHECK(near(volume(static_cast<const ModelerEntity&>(*static_cast<const CivilEntity&>(*fe.at(0)).model.at(0))), 2.4, 0.01));
        // Alças: 3 vértices + 2 meios; arrastar o meio cria um vértice.
        std::vector<WorldPoint> gr;
        obj.grips(gr);
        CHECK(gr.size() == 5);
        CivilEntity moved = obj;
        CHECK(moved.moveGrip(1, {12, 0}) && surfdrain::fromXml(moved.source, back) && near(back.points[1].p.x, 12));
        moved = obj;
        CHECK(moved.moveGrip(3, {5, 2}) && surfdrain::fromXml(moved.source, back) && back.points.size() == 4 && near(back.points[1].p.y, 2));
        // Com superfície (plano z = 100 + x/100): a cota acompanha, 0,20 m abaixo; a digitada não.
        const QByteArray plane = R"(<?xml version="1.0"?><LandXML xmlns="http://www.landxml.org/schema/LandXML-1.2" version="1.2"><Units><Metric linearUnit="meter"/></Units>
<Surfaces><Surface name="TN"><Definition surfType="TIN"><Pnts><P id="1">-50 -50 99.5</P><P id="2">-50 50 100.5</P><P id="3">50 50 100.5</P><P id="4">50 -50 99.5</P></Pnts>
<Faces><F>1 2 3</F><F>1 3 4</F></Faces></Definition></Surface></Surfaces></LandXML>)";
        surfdrain::Drain g = d;
        g.surfaceFile = "Surface - TN.xml";
        g.depth = 0.2;
        g.points[2].fixedZ = true;
        const landxml::Tin* tin = drainage::tinOf(g.surfaceFile, plane);
        const auto path = surfdrain::path3d(g, tin);
        CHECK(tin && path.size() == 5 && near(path[0].z, 99.8) && near(path[1].z, 99.85) && near(path[2].z, 99.9) && near(path.back().z, 9.8));
        // Pontual: sólido com furo.
        surfdrain::Drain p;
        p.name = "TP 01 - 1";
        p.code = "TP 01";
        p.points = {{{5, 5}, 50, false}};
        const auto pe = landxml::entities(surfdrain::fileName(p), surfdrain::toXml(p), &none);
        double vol = 0, area = 0;
        ModelerEntity::V3 cg;
        CHECK(pe.size() == 1 && static_cast<const CivilEntity&>(*pe[0]).model.size() == 1
              && solid3d::massProps(static_cast<const ModelerEntity&>(*static_cast<const CivilEntity&>(*pe[0]).model[0]), vol, area, cg) && near(vol, 0.36, 1e-6)
              && near(cg.z, 49.5, 1e-6));
        surfdrain::setCatalog(keep);
        // A biblioteca do álbum: todo dispositivo vira um objeto com corpo 3D e tem consumos.
        for (const surfdrain::Device& dev : surfdrain::catalog()) {
            surfdrain::Drain a;
            a.name = a.code = dev.code;
            a.points = {{{0, 0}, 10, false}};
            // Linear em rampa; as descidas, no talude do álbum (1:1 no corte, 2V:3H no aterro).
            const double drop = dev.family == "DCD" ? 4 : dev.family == "DAD" ? 4 : dev.family == "DAR" ? 4 : 0.1;
            const double run = dev.family == "DCD" ? 4 : dev.family == "DAD" || dev.family == "DAR" ? 6 : 10;
            if (dev.linear)
                a.points.push_back({{run, 0}, 10 - drop, false});
            const auto ae = landxml::entities(surfdrain::fileName(a), surfdrain::toXml(a), &none);
            const bool ok = ae.size() == 1 && static_cast<const CivilEntity&>(*ae[0]).model.size() == dev.parts.size() && !dev.quantities.empty();
            if (!ok)
                qWarning("device %s", qPrintable(dev.code));
            CHECK(ok);
            if (!ok)
                continue;
            // Rótulo: nenhum campo sem valor aparece cru (ex.: extensão numa caixa).
            for (const EntityPtr& it : static_cast<const CivilEntity&>(*ae[0]).items)
                CHECK(it->type() != EntityType::Text || !static_cast<const TextEntity&>(*it).text.contains('{'));
            double concrete3d = 0;
            size_t part = 0;
            for (const EntityPtr& b : static_cast<const CivilEntity&>(*ae[0]).model) {
                const auto& mesh3d = static_cast<const ModelerEntity&>(*b);
                const double v = volume(mesh3d);
                // Peça com furo vem do Open CASCADE, com vértices repetidos por face: só o volume.
                const bool good = (!dev.parts[part++].holes.empty() || closedMesh(mesh3d)) && v > 0;
                if (!good)
                    qWarning("device %s: open mesh or volume %f", qPrintable(dev.code), v);
                CHECK(good);
                concrete3d += v;
            }
            // Descidas: o concreto do corpo 3D confere com o consumo do álbum por metro (até 6 %).
            if (drop > 1)
                for (const auto& [name3d, q] : dev.quantities)
                    if (name3d.startsWith("Concreto")) {
                        const double canal = dev.code == "DAR 40-20" ? 3.14159265 * (0.26 * 0.26 - 0.2 * 0.2) / 2 : 0.0; // a canaleta é medida à parte
                        const double each = concrete3d / std::hypot(run, drop) - canal;
                        if (std::abs(each / q - 1) > 0.06)
                            qWarning("device %s: %f m3/m in 3D, album %f", qPrintable(dev.code), each, q);
                        CHECK(std::abs(each / q - 1) <= 0.06);
                    }
        }
        CHECK(surfdrain::catalog().size() == 206);
        // Hidráulica: seção triangular de concreto conferida à mão (Manning, n = 0,015).
        {
            const surfdrain::Device& stc = *surfdrain::device("STC 150-30");
            const auto full = surfdrain::sectionAt(stc, surfdrain::channelOf(stc).full);
            const double A = 1.5 * 0.3 / 2, P = std::hypot(1.2, 0.3) + std::hypot(0.3, 0.3);
            CHECK(std::abs(full.area / A - 1) < 0.02 && std::abs(full.perimeter / P - 1) < 0.02);
            const double q = A * std::pow(A / P, 2.0 / 3) * std::sqrt(0.01) / 0.015;
            CHECK(std::abs(surfdrain::capacity(stc, 0.01) / q - 1) < 0.03);
            const double h = surfdrain::normalDepth(stc, 0.01, q / 2);
            CHECK(h > 0.2 && h < 0.3 && surfdrain::normalDepth(stc, 0.01, q * 1.1) < 0);
            CHECK(std::abs(surfdrain::velocity(stc, 0.01, q / 2) * surfdrain::sectionAt(stc, h).area - q / 2) < 1e-6);
            // Descida: Q = 2,07 L^0,9 H^1,6.
            CHECK(std::abs(surfdrain::capacity(*surfdrain::device("DAD 60-36"), 0.6) - 2.07 * std::pow(0.6, 0.9) * std::pow(0.36, 1.6)) < 1e-9);
            for (const surfdrain::Device& dev : surfdrain::catalog())
                // MFC 05 a 08 são só o meio-fio (a água corre no pavimento); a TSS é uma laje.
                CHECK(!dev.linear || dev.family == "TSS" || (dev.family == "MFC" && dev.code >= "MFC 05") || surfdrain::capacity(dev, 0.02) > 0);
        }
        // Rede: sarjeta -> entrada -> descida -> dissipador, encaixados.
        {
            std::map<QString, QByteArray> civil;
            auto put = [&](const surfdrain::Drain& x) { civil[surfdrain::fileName(x)] = surfdrain::toXml(x); };
            surfdrain::Drain s;
            s.name = s.code = "STC 100-20";
            s.points = {{{0, 0}, 11, false}, {{100, 0}, 10, false}};
            s.catchWidth = 10;
            s.runoff = 0.9;
            s.rainfall = 150;
            put(s);
            const double own = 0.9 * 150 * 10 * 100 / 3.6e6;
            surfdrain::Flow f = surfdrain::flowOf(surfdrain::fileName(s), s, &civil);
            CHECK(std::abs(f.own - own) < 1e-9 && f.downstream.empty() && f.criticalLength > 0);
            CHECK(f.overflow == (f.criticalLength < 100));
            surfdrain::Drain e;
            e.name = e.code = "EDA 10 A";
            const auto end = surfdrain::nearestPort({100.1, 0}, 0.25, civil, true);
            CHECK(end && end->name == s.name && near(end->port.direction, 0));
            surfdrain::attach(e, end->port);
            put(e);
            CHECK(e.points[0].p.x > 100.5 && !e.flip);
            // Desenhada ao contrário, a seção fica do outro lado da água: a entrada espelha.
            surfdrain::Drain r = s, m;
            std::reverse(r.points.begin(), r.points.end());
            m.code = e.code;
            surfdrain::attach(m, surfdrain::ports(r, nullptr).front());
            CHECK(m.flip && near(m.points[0].p.x, e.points[0].p.x) && surfdrain::ports(m, nullptr).back().p.y > 1);
            const auto out = surfdrain::ports(e, nullptr).back();
            CHECK(out.out && out.invert && out.z < 9.5 && out.p.y < -1);
            surfdrain::Drain c;
            c.name = c.code = "DAD 60-36";
            c.points = {{out.p, out.z, true}, {{out.p.x, out.p.y - 6}, out.z - 4, true}};
            put(c);
            surfdrain::Drain b;
            b.name = b.code = "DED 03 A";
            surfdrain::attach(b, surfdrain::nearestPort(c.points[1].p, 0.25, civil, true)->port);
            put(b);
            CHECK(near(b.points[0].p.y, c.points[1].p.y) && near(b.direction, -std::acos(0.0)));
            f = surfdrain::flowOf(surfdrain::fileName(c), c, &civil);
            CHECK(std::abs(f.in - own) < 1e-9 && f.upstream.size() == 1 && f.downstream.size() == 1);
            CHECK(std::abs(surfdrain::flowOf(surfdrain::fileName(b), b, &civil).out - own) < 1e-9);
            CHECK(surfdrain::connected({surfdrain::fileName(s)}, civil).size() == 4);
            // A sarjeta muda de ponta: a entrada, a descida (só o começo) e nada mais vão junto.
            surfdrain::Drain longer = s;
            longer.points[1].p.x = 103;
            const auto moved = surfdrain::follow(surfdrain::fileName(s), s, longer, civil);
            CHECK(moved.size() == 2 && near(moved.at(surfdrain::fileName(e)).points[0].p.x, e.points[0].p.x + 3));
            CHECK(near(moved.at(surfdrain::fileName(c)).points[0].p.x, out.p.x + 3) && near(moved.at(surfdrain::fileName(c)).points[1].p.x, out.p.x));
            // Chuva forte: transborda, e a sugestão atende.
            s.rainfall = 1000;
            f = surfdrain::flowOf(surfdrain::fileName(s), s, &civil);
            CHECK(f.overflow && !f.suggestion.isEmpty());
            surfdrain::Drain bigger = s;
            bigger.code = f.suggestion;
            f = surfdrain::flowOf(surfdrain::fileName(s), bigger, &civil);
            CHECK(!f.overflow && !f.erosion);
            surfdrain::Drain back;
            CHECK(surfdrain::fromXml(surfdrain::toXml(s), back) && near(back.catchWidth, 10) && near(back.rainfall, 1000) && near(back.runoff, 0.9));
        }
    }

    // Drenagem: bueiro tubular DNIT (BSTC) numa estaca, sólidos, verificação do recobrimento e classe.
    {
        const QByteArray axisXml = R"(<?xml version="1.0"?>
<LandXML xmlns="http://www.landxml.org/schema/LandXML-1.2" version="1.2"><Units><Metric linearUnit="meter"/></Units>
<Alignments><Alignment name="Eixo D" length="200" staStart="0"><CoordGeom><Line><Start>0 0</Start><End>200 0</End></Line></CoordGeom>
<Profile><ProfAlign name="Greide"><PVI>0 105</PVI><PVI>200 105</PVI></ProfAlign></Profile></Alignment></Alignments></LandXML>)";
        landxml::Path path;
        CHECK(landxml::path(axisXml, path) && near(path.length, 200) && path.hasGrade() && near(path.grade(80), 105));
        WorldPoint p;
        double dir = 0;
        CHECK(path.at(100, p, dir) && near(p.x, 0) && near(p.y, 100) && near(dir, 3.14159265358979 / 2, 1e-9));
        double st = 0, off = 0;
        CHECK(path.stationOf({5, 50}, st, off) && near(st, 50) && near(off, 5)); // à direita (leste) do eixo para o norte
        CHECK(landxml::estaca(245) == QStringLiteral("12 + 5.00"));
        CHECK(!drainage::catalog().isEmpty());
        CHECK(near(drainage::outerDiameter(100), 1.25) && near(drainage::wallThickness(100), 0.125));

        drainage::Culvert c;
        c.name = QStringLiteral("BSTC-1");
        c.dn = 100;
        c.station = 100;
        c.lengthLeft = c.lengthRight = 12;
        c.invertLeft = 102.5;
        c.invertRight = 102.3;
        c.alignmentFile = QStringLiteral("Alignment - Eixo D.xml");
        CHECK(drainage::locate(c, path));
        CHECK(near(c.gradeZ, 105) && near(c.leftEnd().x, -12) && near(c.leftEnd().y, 100) && near(c.rightEnd().x, 12));
        CHECK(c.leftIsInlet() && near(c.slope(), 0.2 / 24) && near(c.invertAtAxis(), 102.4));
        drainage::Check k = drainage::check(c);
        CHECK(k.hasGrade && near(k.fill, 105 - (102.4 + 1.0 + 0.125)) && k.ok && k.pipeClass == QStringLiteral("PA1"));
        CHECK(drainage::headFor(c, QStringLiteral("BNAR")).code == QStringLiteral("BNAR 03"));
        CHECK(drainage::headFor(c, QStringLiteral("BNAA")).code == QStringLiteral("BNAA 03"));
        drainage::Culvert skewed = c;
        skewed.skew = 30;
        CHECK(drainage::headFor(skewed, QStringLiteral("BEAA")).code == QStringLiteral("BEAA 14"));

        // Recobrimento insuficiente: diz quanto o greide precisa subir.
        drainage::Culvert low = c;
        low.gradeZ = 103.9;
        k = drainage::check(low);
        CHECK(k.hasGrade && !k.ok && near(k.raise, 1.0 - (103.9 - 103.525), 1e-9));
        // Aterro alto em vala com solo de 21 kN/m3 e berço granular: classe pela tabela do desenho 6.2.
        drainage::Culvert deep = c;
        deep.gradeZ = 102.4 + 1.125 + 6.2; // h = 6,20 m -> coluna 6,50
        deep.install = QStringLiteral("trench");
        deep.soil = 21;
        deep.bedding = QStringLiteral("granular");
        k = drainage::check(deep);
        CHECK(k.ok && k.pipeClass == QStringLiteral("PA4"));

        // Item no desenho: LandXML próprio, objeto inteligente com planta, sólidos e propriedades.
        const QByteArray xml = drainage::toXml(c);
        const QString file = drainage::fileName(c);
        CHECK(file == QStringLiteral("Culvert - BSTC-1.xml") && drainage::isDrainage(xml));
        QString kname;
        CHECK(landxml::kindOf(xml, &kname) == QStringLiteral("Culvert") && kname == QStringLiteral("BSTC-1"));
        drainage::Culvert back;
        CHECK(drainage::fromXml(xml, back) && back.dn == 100 && near(back.station, 100) && near(back.gradeZ, 105) && back.inletHead == QStringLiteral("BNAR"));
        const auto ents = landxml::entities(file, xml);
        CHECK(ents.size() == 1 && ents[0]->type() == EntityType::Civil);
        if (ents.size() == 1) {
            const auto& cv = static_cast<const CivilEntity&>(*ents[0]);
            CHECK(cv.kind == CivilEntity::Kind::Culvert && cv.name == QStringLiteral("BSTC-1") && landxml::fileOfTag(cv.xinfo) == file);
            // 1 tubo + berço + 2 bocas BNAR (testa, 2 alas, soleira, dente).
            CHECK(cv.model.size() == 12);
            double vol = 0, area = 0;
            ModelerEntity::V3 cg;
            CHECK(!cv.model.empty() && solid3d::massProps(static_cast<const ModelerEntity&>(*cv.model[0]), vol, area, cg)
                  && near(vol, 3.14159265358979 * (0.625 * 0.625 - 0.5 * 0.5) * 24, 0.05));
            bool status = false;
            for (const CivilEntity::Info& i : cv.info)
                status = status || (i.value == QStringLiteral("Meets"));
            CHECK(status);
            std::vector<SnapPoint> snaps;
            cv.snapPoints(snaps);
            CHECK(!snaps.empty());
        }
        const landxml::Node n = landxml::summary(file, xml);
        CHECK(n.text == QStringLiteral("BSTC-1") && n.detail.contains(QStringLiteral("BSTC 100")));
        // Exportar para o Civil 3D: o bueiro fica de fora do LandXML juntado.
        // ... e entra como rede de tubulação (uma tubulação com as duas estruturas nas pontas, cotas de fundo).
        {
            const QByteArray merged = landxml::merge({axisXml, xml});
            CHECK(!merged.contains("InfoModelDrainage") && merged.contains("<PipeNetwork ") && merged.contains("<CircPipe"));
            QDomDocument md;
            CHECK(md.setContent(merged));
            const QDomElement pipe = md.documentElement().firstChildElement("PipeNetworks").firstChildElement("PipeNetwork")
                                         .firstChildElement("Pipes").firstChildElement("Pipe");
            const QString du = md.documentElement().firstChildElement("Units").firstChildElement("Metric").attribute("diameterUnit");
            const double dia = pipe.firstChildElement("CircPipe").attribute("diameter").toDouble();
            CHECK(!pipe.isNull() && ((du == "millimeter" && near(dia, 1000)) || (du == "centimeter" && near(dia, 100)) || (du == "meter" && near(dia, 1))));
            // Só a rede (o merge tem o alinhamento antes): lida pelo próprio leitor de redes do InfoModel.
            const QDomElement nets = md.documentElement().firstChildElement("PipeNetworks");
            QDomDocument only;
            QDomElement lx = only.createElement("LandXML");
            only.appendChild(lx);
            lx.appendChild(only.importNode(md.documentElement().firstChildElement("Units"), true));
            lx.appendChild(only.importNode(nets, true));
            const auto net = landxml::entities(QStringLiteral("merged.xml"), only.toByteArray());
            bool hasNet = false;
            for (const auto& e : net)
                hasNet = hasNet || (e->type() == EntityType::Civil && static_cast<const CivilEntity&>(*e).kind == CivilEntity::Kind::Pipe);
            CHECK(hasNet && nets.firstChildElement("PipeNetwork").firstChildElement("Structs").elementsByTagName("Struct").size() == 2);
        }
        // Ao abrir o desenho, o bueiro é refeito do item guardado.
        std::vector<EntityPtr> loaded;
        landxml::regroup(loaded, {{file, xml}});
        CHECK(loaded.size() == 1 && static_cast<const CivilEntity&>(*loaded[0]).kind == CivilEntity::Kind::Culvert);
        CHECK(drainage::reportHtml(c).contains(QStringLiteral("PA1")));
        // Duplo e triplo: tubos lado a lado.
        drainage::Culvert triple = c;
        triple.lines = 3;
        const auto t3 = drainage::entities(file, drainage::toXml(triple));
        CHECK(t3.size() == 1 && static_cast<const CivilEntity&>(*t3[0]).model.size() == 14);
        CHECK(drainage::headFor(triple, QStringLiteral("BNAR")).code == QStringLiteral("BNAR 10"));
        // Esconso (qualquer ângulo, para os dois lados) com BEAA: cada tubo e o berço terminam no plano da
        // testa, paralelo à rodovia, e não no corte reto.
        for (double sk : {-45.0, -30.0, -15.0, 15.0, 30.0, 45.0}) {
            drainage::Culvert sk3 = triple;
            sk3.skew = sk;
            sk3.inletHead = sk3.outletHead = QStringLiteral("BEAA");
            const auto se = drainage::entities(file, drainage::toXml(sk3));
            CHECK(se.size() == 1);
            if (se.size() != 1)
                continue;
            const auto& cv = static_cast<const CivilEntity&>(*se[0]);
            const WorldPoint Lp = sk3.leftEnd(), Rp = sk3.rightEnd();
            const double rx = std::cos(sk3.axisDirection), ry = std::sin(sk3.axisDirection);
            auto onFace = [&](const WorldPoint& p) {
                return std::abs(rx * (p.y - Lp.y) - ry * (p.x - Lp.x)) < 1e-6 || std::abs(rx * (p.y - Rp.y) - ry * (p.x - Rp.x)) < 1e-6;
            };
            int pipeLines = 0;
            bool allOnFace = true;
            for (const auto& it : cv.items)
                if (it->type() == EntityType::Line && it->props.layer == drainage::kLayer) {
                    const auto& ln = static_cast<const LineEntity&>(*it);
                    ++pipeLines;
                    allOnFace = allOnFace && onFace(ln.start) && onFace(ln.end);
                }
            CHECK(pipeLines == 1 + 6 && allOnFace);
            // Os tubos cortados nas duas testas paralelas: mesmo volume (só deslizam), mas os de fora andam
            // ao longo do bueiro em sentidos opostos.
            std::vector<double> vols, along;
            const double ux = std::cos(sk3.direction()), uy = std::sin(sk3.direction());
            for (size_t m = 0; m < 3 && m < cv.model.size(); ++m) {
                double vol = 0, area = 0;
                ModelerEntity::V3 cg;
                if (solid3d::massProps(static_cast<const ModelerEntity&>(*cv.model[m]), vol, area, cg)) {
                    vols.push_back(vol);
                    along.push_back((cg.x - sk3.axis.x) * ux + (cg.y - sk3.axis.y) * uy);
                }
            }
            const double full = 3.14159265358979 * (0.625 * 0.625 - 0.5 * 0.5) * 24;
            CHECK(vols.size() == 3 && near(vols[0], full, 0.05) && near(vols[1], full, 0.05) && near(vols[2], full, 0.05)
                  && std::abs(along[1]) < 0.05 && along[0] * along[2] < 0 && std::abs(along[0]) > 0.3);
        }

        // Bocas BNAA e BEAA (todas as esconsidades, simples a triplo, DN 60 a 150): as alas ficam dentro do piso
        // (soleira) e o piso tem a largura L do álbum. Com dissipador, o DEB encaixa no fim da soleira de jusante.
        {
            auto inPoly = [](const std::vector<WorldPoint>& poly, const WorldPoint& p, double tol) {
                bool in = false;
                for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
                    if ((poly[i].y > p.y) != (poly[j].y > p.y) && p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
                        in = !in;
                if (in)
                    return true;
                for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
                    const double dx = poly[i].x - poly[j].x, dy = poly[i].y - poly[j].y, l2 = dx * dx + dy * dy;
                    const double u = l2 > 0 ? std::clamp(((p.x - poly[j].x) * dx + (p.y - poly[j].y) * dy) / l2, 0.0, 1.0) : 0.0;
                    if (std::hypot(p.x - poly[j].x - u * dx, p.y - poly[j].y - u * dy) < tol)
                        return true;
                }
                return false;
            };
            auto area = [](const std::vector<WorldPoint>& p) {
                double a = 0;
                for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
                    a += p[j].x * p[i].y - p[i].x * p[j].y;
                return std::abs(a) / 2;
            };
            bool wingsIn = true, debOk = true;
            for (int lines : {1, 3})
                for (int dn : {60, 100, 150})
                    for (double sk : {0.0, 15.0, -30.0, 45.0}) {
                        drainage::Culvert hc = c;
                        hc.lines = lines;
                        hc.dn = dn;
                        hc.skew = sk;
                        hc.inletHead = hc.outletHead = sk == 0 ? QStringLiteral("BNAA") : QStringLiteral("BEAA");
                        if (drainage::headFor(hc, hc.outletHead).code.isEmpty())
                            continue; // o álbum não tem essa boca (BTTC 60)
                        const auto he = drainage::entities(file, drainage::toXml(hc), false);
                        if (he.size() != 1) {
                            wingsIn = false;
                            continue;
                        }
                        std::vector<std::vector<WorldPoint>> polys;
                        for (const auto& it : static_cast<const CivilEntity&>(*he[0]).items)
                            if (it->props.layer == drainage::kLayerHead && it->props.linetype != QStringLiteral("HIDDEN")) // sem o berço
                                if (const auto* pl = dynamic_cast<const PolylineEntity*>(it.get()))
                                    polys.push_back(pl->points);
                        std::sort(polys.begin(), polys.end(), [&](const auto& a, const auto& b) { return area(a) > area(b); });
                        if (polys.size() < 4) {
                            wingsIn = false;
                            continue;
                        }
                        for (size_t q = 2; q < polys.size(); ++q)
                            for (const WorldPoint& p : polys[q])
                                if (!inPoly(polys[0], p, 0.011) && !inPoly(polys[1], p, 0.011)) {
                                    wingsIn = false;
                                }
                        // Dissipador: mais um contorno, com a largura do DEB.
                        hc.dissipator = true;
                        const auto de = drainage::entities(file, drainage::toXml(hc), false);
                        const surfdrain::Device* deb = drainage::dissipatorFor(hc);
                        size_t n2 = 0;
                        if (de.size() == 1)
                            for (const auto& it : static_cast<const CivilEntity&>(*de[0]).items)
                                n2 += it->props.layer == drainage::kLayerHead && dynamic_cast<const PolylineEntity*>(it.get());
                        if (!deb || n2 <= polys.size())
                            debOk = false;
                    }
            CHECK(wingsIn);
            CHECK(debOk);
            drainage::Culvert rt;
            CHECK(drainage::fromXml(drainage::toXml([&] { drainage::Culvert x = c; x.dissipator = true; return x; }()), rt) && rt.dissipator);
        }

        // Celular (Emenda 4): tipo de aterro pela altura, espessura da tabela e boca BNAA 12..41.
        drainage::Culvert box = c;
        box.shape = QStringLiteral("box");
        box.width = box.height = 200;
        box.inletHead = box.outletHead = QStringLiteral("BNAA");
        CHECK(box.code() == QStringLiteral("BSCC 200x200"));
        CHECK(drainage::boxFillType(0.4) == 0 && drainage::boxFillType(0.8) == 1 && drainage::boxFillType(3.0) == 3 && drainage::boxFillType(16) == 8);
        box.gradeZ = 102.4 + 2.0 + 0.15 + 3.0; // aterro ~3 m -> tipo 3
        k = drainage::check(box);
        CHECK(k.hasGrade && k.ok && k.fillType == 3 && k.slab > 0.1 && near(k.fill, box.gradeZ - (102.4 + 2.0 + k.slab)));
        CHECK(drainage::headFor(box, QStringLiteral("BNAA")).code == QStringLiteral("BNAA 14"));
        drainage::Culvert boxLow = box;
        boxLow.gradeZ = 102.4 + 2.0 + 0.15 + 0.3;
        k = drainage::check(boxLow);
        CHECK(!k.ok && k.raise > 0.15);
        const QByteArray bxml = drainage::toXml(box);
        drainage::Culvert bback;
        CHECK(drainage::fromXml(bxml, bback) && bback.isBox() && bback.width == 200 && bback.build == QStringLiteral("precast"));
        const auto be = drainage::entities(QStringLiteral("Culvert - BSCC.xml"), bxml);
        // 1 aduela + 2 bocas (viga, 2 alas, laje, 2 vigas de fundação).
        CHECK(be.size() == 1 && static_cast<const CivilEntity&>(*be[0]).model.size() == 13);
        if (be.size() == 1) {
            double vol = 0, area = 0;
            ModelerEntity::V3 cg;
            const auto& bm = static_cast<const CivilEntity&>(*be[0]).model;
            // Seção: (2+2e)^2 - 4 - mísulas, ao longo de 24 m.
            const double e = k.slab > 0 ? drainage::check(box).slab : 0.2;
            CHECK(!bm.empty() && solid3d::massProps(static_cast<const ModelerEntity&>(*bm[0]), vol, area, cg)
                  && vol > ((2 + 2 * e) * (2 + 2 * e) - 4) * 24 && vol < ((2 + 2 * e) * (2 + 2 * e) - 4 + 0.1) * 24 + 0.5);
        }
        drainage::Culvert cast3 = box;
        cast3.lines = 3;
        cast3.build = QStringLiteral("cast");
        CHECK(cast3.code() == QStringLiteral("BTCC 200x200"));
        const auto ce = drainage::entities(QStringLiteral("Culvert - BTCC.xml"), drainage::toXml(cast3));
        CHECK(ce.size() == 1 && static_cast<const CivilEntity&>(*ce[0]).model.size() == 13);

        // Hidráulica (IPR-724): valores das tabelas 1, 2, 23 e 25.
        drainage::Culvert h1 = c; // BSTC 100, i = 0,83% (> crítica 0,74%)
        h1.flowDesign = 1.0;
        drainage::Hydraulic hy = drainage::hydraulics(h1);
        CHECK(near(hy.qc, 1.538, 0.005) && near(hy.ic, 0.0074, 0.0001) && hy.supercritical && near(hy.capacity, 1.538, 0.005));
        CHECK(hy.designOk && hy.velocity > 2.0 && hy.velocity < 4.5 && hy.depth > 0.3 && hy.depth < 0.8);
        h1.flowDesign = 1.7; // acima da crítica
        CHECK(!drainage::hydraulics(h1).designOk);
        drainage::Culvert hb = box;
        hb.flowDesign = 5;
        hy = drainage::hydraulics(hb);
        CHECK(near(hy.qc, 9.64, 0.02) && near(hy.ic, 0.0062, 0.0001));
        // Subcrítico: declividade 0,3% < crítica: capacidade pela lâmina de 80%.
        drainage::Culvert flat = c;
        flat.invertRight = flat.invertLeft - 0.003 * 24;
        flat.flowDesign = 1.0;
        hy = drainage::hydraulics(flat);
        CHECK(!hy.supercritical && hy.capacity < hy.qc && hy.capacity > 0.7);
        // Verificação como orifício: BSTC 100 com 2,40 m³/s -> carga 1,2 D (tabela 23), HW = 1,2 + 0,5.
        drainage::Culvert orif = c;
        orif.flowDesign = 1.0;
        orif.flowCheck = 2.40;
        hy = drainage::hydraulics(orif);
        CHECK(hy.orifice && near(hy.headwater, 1.7, 0.02) && near(hy.freeboard, 105 - (102.5 + hy.headwater), 1e-9) && !hy.checkOk); // borda livre 0,80 < 1 m
        orif.flowCheck = 1.8;
        hy = drainage::hydraulics(orif);
        CHECK(hy.orifice && hy.checkOk && hy.freeboard > 1.0);

        // IN 08/2026: pesos e TR.
        drainage::ReturnPeriod rp = drainage::returnPeriod(0, 2.5, 0);
        CHECK(rp.sum() == 0 && rp.design == 25 && rp.check == 50);
        rp = drainage::returnPeriod(1, 5, 2);
        CHECK(rp.sum() == 4 && rp.cls == 2 && rp.design == 50 && rp.check == 100);
        rp = drainage::returnPeriod(3, 12, 1);
        CHECK(rp.sum() == 6 && rp.cls == 3 && rp.design == 100 && rp.check == 200);

        // Escolha pelo menor bueiro para o greide: 4 m³/s -> o primeiro que atende tem a menor altura.
        drainage::Culvert site = c;
        site.flowDesign = 4.0;
        site.flowCheck = 5.0;
        const auto opts = drainage::sizeOptions(site);
        CHECK(!opts.empty() && opts.front().ok);
        if (!opts.empty() && opts.front().ok) {
            const double best = opts.front().culvert.outerRise();
            for (const auto& o : opts)
                if (o.ok)
                    CHECK(o.culvert.outerRise() >= best - 1e-9);
            CHECK(opts.front().hydraulic.capacity >= 4.0);
        }
        // XML guarda as vazões e a ocupação.
        drainage::Culvert fx = site;
        fx.occupation = 2;
        fx.roadClassWeight = 3;
        drainage::Culvert fb;
        CHECK(drainage::fromXml(drainage::toXml(fx), fb) && near(fb.flowDesign, 4.0) && near(fb.flowCheck, 5.0) && fb.occupation == 2 && fb.roadClassWeight == 3);

        // Dispositivo digitado na tabela e o estudo em XML.
        drainage::Culvert dv = c;
        CHECK(drainage::applyDevice(QStringLiteral("BDCC 200x250"), dv) && dv.isBox() && dv.lines == 2 && dv.width == 200 && dv.height == 250);
        CHECK(drainage::applyDevice(QStringLiteral("btTC 120"), dv) && !dv.isBox() && dv.lines == 3 && dv.dn == 120);
        CHECK(!drainage::applyDevice(QStringLiteral("XYZ"), dv));
        drainage::Study study;
        study.roadClassWeight = 1;
        drainage::StudyRow row;
        row.alignmentFile = c.alignmentFile;
        row.station = 100;
        row.upstream = QStringLiteral("right");
        row.flows = {3.2, 4.1, 5.0, 6.3};
        row.occupation = 2; // classe II (1) + aterro 1,6 m (0) + urbana (2) = 3 -> TR 25/50
        row.lengthLeft = row.lengthRight = 12;
        row.inletInvert = 102.5;
        row.outletInvert = 102.3;
        row.device = QStringLiteral("BSCC 200x200");
        study.rows.push_back(row);
        drainage::Study sb;
        CHECK(drainage::studyFromXml(drainage::studyToXml(study), sb) && sb.rows.size() == 1 && sb.roadClassWeight == 1
              && sb.rows[0].upstream == QStringLiteral("right") && near(drainage::studyFlow(sb.rows[0], 100), 5.0) && sb.rows[0].occupation == 2
              && sb.rows[0].device == QStringLiteral("BSCC 200x200") && near(sb.rows[0].inletInvert, 102.5));
        // Soma 3 pede TR 25 (canal) e 50 (verificação); com ocupação urbana e classe 0 (3 + 0 + 2 = 5): 50 e 100.
        {
            std::map<QString, QByteArray> sc{{c.alignmentFile, axisXml}};
            drainage::Culvert sx;
            CHECK(drainage::siteOf(study, study.rows[0], sc, sx, nullptr) && near(sx.flowDesign, 3.2) && near(sx.flowCheck, 4.1) && !sx.leftIsInlet()
                  && near(sx.invertRight, 102.5) && near(sx.invertLeft, 102.3));
            drainage::Study s3 = study;
            s3.roadClassWeight = 3;
            CHECK(drainage::siteOf(s3, s3.rows[0], sc, sx, nullptr) && near(sx.flowDesign, 4.1) && near(sx.flowCheck, 5.0));
        }

        // Alças: girar encaixa na esconsidade do álbum e troca as bocas; o meio muda a estaca.
        std::map<QString, QByteArray> civil{{c.alignmentFile, axisXml}};
        drainage::setCivilProvider([&civil]() { return &civil; });
        drainage::Culvert gc = c;
        gc.name = drainage::autoName(gc);
        const auto gents = drainage::entities(drainage::fileName(gc), drainage::toXml(gc));
        CHECK(!gents.empty());
        if (!gents.empty()) {
            auto ce = std::make_shared<CivilEntity>(static_cast<const CivilEntity&>(*gents.front()));
            std::vector<WorldPoint> gp;
            drainage::grips(*ce, gp);
            CHECK(gp.size() == 4);
            if (gp.size() == 4) {
                // Giro de ~28° em torno do eixo: encaixa em 30°.
                const double a = 28.0 * 3.14159265358979 / 180.0;
                const WorldPoint rot{gp[2].x + 12 * std::cos(a), gp[2].y + 12 * std::sin(a)};
                CHECK(drainage::moveGrip(*ce, 3, rot));
                drainage::Culvert after;
                CHECK(drainage::fromXml(ce->source, after) && near(std::abs(after.skew), 30) && after.inletHead == QStringLiteral("BEAA"));
                // Arrasta o meio 10 m ao longo do eixo: estaca 110 e o nome segue.
                CHECK(drainage::moveGrip(*ce, 2, {gp[2].x, gp[2].y + 10}));
                CHECK(drainage::fromXml(ce->source, after) && near(after.station, 110, 1e-6) && after.name.contains(QStringLiteral("5 + 10.00")));
            }
        }
        drainage::setCivilProvider({});

        // Sample lines e seções: uma por bueiro, na direção do bueiro, e as vistas no ponto escolhido.
        {
            QByteArray surf = "<?xml version=\"1.0\"?><LandXML xmlns=\"http://www.landxml.org/schema/LandXML-1.2\" version=\"1.2\"><Surfaces>"
                              "<Surface name=\"TN\"><Definition surfType=\"TIN\"><Pnts>";
            const int nx = 13, ny = 9; // x -60..60, y 60..140 (de 10 em 10)
            auto zOf = [](double x) { return std::min(104.8, 102.2 + 0.0025 * (x - 12) * (x - 12)); };
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const double x = -60 + 10 * i, y = 60 + 10 * j;
                    surf += QStringLiteral("<P id=\"%1\">%2 %3 %4</P>").arg(j * nx + i + 1).arg(y).arg(x).arg(zOf(x), 0, 'f', 3).toUtf8();
                }
            surf += "</Pnts><Faces>";
            for (int j = 0; j + 1 < ny; ++j)
                for (int i = 0; i + 1 < nx; ++i) {
                    const int a = j * nx + i + 1, b = a + 1, cc = a + nx, d = cc + 1;
                    surf += QStringLiteral("<F>%1 %2 %3</F><F>%2 %4 %3</F>").arg(a).arg(b).arg(cc).arg(d).toUtf8();
                }
            surf += "</Faces></Definition></Surface></Surfaces></LandXML>";
            landxml::Tin tn;
            CHECK(landxml::tin(surf, tn) && tn.t.size() == size_t(2 * (nx - 1) * (ny - 1)));
            drainage::Culvert s1 = c, s2 = c;
            s1.name = QStringLiteral("S1");
            s2.name = QStringLiteral("S2");
            s2.station = 130;
            s2.skew = 30;
            s2.inletHead = s2.outletHead = QStringLiteral("BEAA");
            CHECK(drainage::locate(s2, path));
            std::map<QString, QByteArray> sc{{c.alignmentFile, axisXml}, {QStringLiteral("Surface - TN.xml"), surf},
                                            {drainage::fileName(s1), drainage::toXml(s1)}, {drainage::fileName(s2), drainage::toXml(s2)}};
            drainage::SectionSet set;
            set.name = QStringLiteral("Eixo D - Bueiros");
            set.alignmentFile = c.alignmentFile;
            set.surfaceFile = QStringLiteral("Surface - TN.xml");
            const QString sfile = drainage::sectionsFile(set);
            drainage::SectionSet back2;
            CHECK(drainage::sectionsFromXml(drainage::sectionsToXml(set), back2) && back2.name == set.name && !back2.placed && near(back2.scale, 200));
            auto se = drainage::sectionEntities(sfile, drainage::sectionsToXml(set), &sc);
            CHECK(se.size() == 1); // só o grupo (vistas ainda sem ponto)
            WorldPoint a, b;
            CHECK(drainage::sampleLine(s2, set.extra, a, b));
            const double dd = std::atan2(b.y - a.y, b.x - a.x);
            CHECK(near(std::abs(std::remainder(dd - s2.direction(), 2 * 3.14159265358979)), 0, 1e-9)); // segue a esconsidade
            set.placed = true;
            set.origin = {500, 500};
            sc[sfile] = drainage::sectionsToXml(set);
            se = drainage::sectionEntities(sfile, sc[sfile], &sc);
            CHECK(se.size() == 3); // grupo + 2 vistas
            if (se.size() == 3) {
                const Box vb = se[1]->bounds(1.0);
                CHECK(vb.minX >= 500 - 1e-6 && vb.maxY <= 500 + 1e-6 && vb.maxX - vb.minX > 24 + 2 * set.extra - 1);
                // Rótulo com tipo, L, i, CM e CJ.
                bool hasCm = false;
                for (const EntityPtr& it : static_cast<const CivilEntity&>(*se[1]).items)
                    if (it->type() == EntityType::Text && static_cast<const TextEntity&>(*it).text.startsWith(QStringLiteral("CM= 102.500")))
                        hasCm = true;
                CHECK(hasCm);
                // Escavação do canal: o greide desenhado na vista vira hachura entre o terreno e ele, com a área.
                std::vector<drainage::SectionFrame> frames;
                drainage::sectionEntities(sfile, sc[sfile], &sc, &frames);
                CHECK(frames.size() == 2);
                if (frames.size() == 2) {
                    const drainage::SectionFrame& fr = frames[0];
                    const WorldPoint w = fr.toWorld(3.0, 101.0);
                    CHECK(fr.contains(w) && near(fr.uOf(w), 3.0) && near(fr.zOf(w), 101.0));
                    drainage::SectionSet withCh = set;
                    withCh.channels[fr.culvert] = {{12, 100.0}, {20, 99.0}};
                    drainage::SectionSet back;
                    CHECK(drainage::sectionsFromXml(drainage::sectionsToXml(withCh), back) && back.channels.count(fr.culvert)
                          && back.channels[fr.culvert].size() == 2 && near(back.channels[fr.culvert][1].second, 99.0));
                    sc[sfile] = drainage::sectionsToXml(withCh);
                    const auto ex = drainage::sectionEntities(sfile, sc[sfile], &sc);
                    bool hatch = false, areaInfo = false;
                    if (ex.size() == 3) {
                        const auto& v = static_cast<const CivilEntity&>(*ex[1]);
                        for (const EntityPtr& it : v.items)
                            hatch = hatch || (it->type() == EntityType::Hatch && it->props.layer == drainage::kLayerSectionExc);
                        for (const CivilEntity::Info& i : v.info)
                            areaInfo = areaInfo || i.value.toDouble() > 0.5;
                    }
                    CHECK(hatch && areaInfo);
                }
            }
        }
        // Bacias: quadrado de 1 km (1 km²), talvegue de 1 km de 150 a 100 m (desnível 50 m) -> Kirpich.
        {
            drainage::Catchment b;
            b.name = QStringLiteral("B-01");
            b.boundary = {{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}};
            std::vector<std::vector<WorldPoint>> lines = {{{500, 950}, {500, 50}}, {{5000, 5000}, {5100, 5000}}};
            std::vector<std::vector<double>> zs = {{100, 150}, {}};
            std::vector<drainage::Catchment> basins{b};
            drainage::assignTalwegs(basins, lines, zs);
            CHECK(basins[0].talweg.size() == 2 && near(basins[0].talwegZ.back(), 100) && near(basins[0].talweg.back().y, 950)); // termina no exutório
            const drainage::CatchmentData d = drainage::catchmentData(basins[0], nullptr);
            CHECK(near(d.area, 1e6) && near(d.perimeter, 4000) && near(d.talwegLength, 900) && d.hasDrop && near(d.drop(), 50));
            CHECK(near(d.tcKirpich(), 57.0 * std::pow(0.9 * 0.9 * 0.9 / 50.0, 0.385), 1e-6) && near(d.compactness(), 0.28 * 4000 / 1000));
            drainage::CatchmentSet cs;
            cs.name = QStringLiteral("Bacias");
            cs.basins = basins;
            cs.basins[0].attributes[QStringLiteral("NOME")] = QStringLiteral("Bacia 1");
            const QByteArray cx = drainage::catchmentsToXml(cs);
            drainage::CatchmentSet back;
            CHECK(drainage::isCatchments(cx) && drainage::catchmentsFromXml(cx, back) && back.basins.size() == 1 && back.basins[0].talwegZ.size() == 2
                  && back.basins[0].attributes[QStringLiteral("NOME")] == QStringLiteral("Bacia 1"));
            const auto ce = landxml::entities(drainage::catchmentsFile(cs), cx);
            CHECK(ce.size() == 1 && static_cast<const CivilEntity&>(*ce[0]).name == QStringLiteral("B-01"));
            CHECK(!landxml::merge({cx}).contains("InfoModelCatchments"));
            // Talvegue sem cotas desenhado do exutório (no contorno) para a cabeceira: a setinha fica no exutório.
            drainage::CatchmentSet cs2;
            cs2.name = QStringLiteral("SemZ");
            drainage::Catchment b2 = b;
            b2.talweg = {{500, 0}, {500, 900}};
            cs2.basins = {b2};
            const auto ce2 = drainage::catchmentEntities(drainage::catchmentsFile(cs2), drainage::catchmentsToXml(cs2), nullptr);
            bool arrowAtOutlet = false;
            for (const auto& e : ce2)
                if (const auto* c = dynamic_cast<const CivilEntity*>(e.get()))
                    for (const auto& it : c->items)
                        if (const auto* p = dynamic_cast<const PolylineEntity*>(it.get()); p && p->points.size() == 3 && !p->closed)
                            arrowAtOutlet = near(p->points[1].x, 500) && near(p->points[1].y, 0);
            CHECK(arrowAtOutlet);
        }
        // Área entre o terreno (cota 102) e um canal de 100 a 101 em 10 m: 1,5 m de média -> 15 m².
        {
            std::vector<std::vector<std::pair<double, double>>> loops;
            const double a = drainage::excavationArea({{-50, 102}, {50, 102}}, {{0, 100}, {10, 101}}, &loops);
            CHECK(near(a, 15.0, 0.2) && loops.size() == 1);
            CHECK(near(drainage::excavationArea({{-50, 102}, {50, 102}}, {{0, 103}, {10, 103}}), 0.0)); // canal acima do terreno: nada
        }
    }

    // InfoModel 3D: pontos COGO, TIN (Delaunay), alinhamentos, perfis e vista de perfil.
    {
        using namespace civildesign;
        // Estacas no padrão brasileiro (20 m).
        CHECK(stationText(4000) == QStringLiteral("200+0.00") && stationText(1234.5) == QStringLiteral("61+14.50") && stationText(39.999) == QStringLiteral("2+0.00"));
        double es = 0;
        CHECK(parseStation(QStringLiteral("200+10.00"), es) && near(es, 4010) && parseStation(QStringLiteral("4010"), es) && near(es, 4010));
        // Pontos: arquivo PNEZD com vírgula, espaço e ponto e vírgula (vírgula decimal).
        const auto p = parsePoints(QStringLiteral("1,7500000.123,500000.5,100.2,BORDO\n2 7500010 500010 101 EIXO PISTA\nN E Z\n3;7500020,5;500020,25;102,1;CERCA\n"),
                                   QStringLiteral("PNEZD"));
        CHECK(p.size() == 3 && p[1].desc == QStringLiteral("EIXO PISTA") && near(p[2].n, 7500020.5));
        CHECK(guessPointFormat(QStringLiteral("1,7500000,500000,100,A\n2,7500010,500010,101,B\n")) == QStringLiteral("PNEZD"));
        CHECK(guessPointFormat(QStringLiteral("500000 7500000 100\n500010 7500010 101\n")) == QStringLiteral("ENZ"));
        QString g;
        const QByteArray px = pointsXml(QStringLiteral("Lev"), p);
        CHECK(pointsOf(px, &g).size() == 3 && g == QStringLiteral("Lev") && landxml::kindOf(px) == QStringLiteral("Points"));
        CHECK(landxml::entities(QStringLiteral("Points - Lev.xml"), px).size() == 3);
        CHECK(nextPointNumber({{QStringLiteral("Points - Lev.xml"), px}}) == 4);
        // Delaunay: grade 30x30 em UTM (pontos alinhados e concíclicos) e pontos ao acaso.
        std::vector<P3> grid;
        for (int i = 0; i < 30; ++i)
            for (int j = 0; j < 30; ++j)
                grid.push_back({500000.0 + i * 5, 7500000.0 + j * 5, double(i + j)});
        const auto gt = delaunay(grid);
        double area = 0;
        for (const auto& t : gt)
            area += ((grid[t[1]].x - grid[t[0]].x) * (grid[t[2]].y - grid[t[0]].y) - (grid[t[1]].y - grid[t[0]].y) * (grid[t[2]].x - grid[t[0]].x)) / 2;
        CHECK(gt.size() == 29 * 29 * 2 && near(area, 145.0 * 145.0, 1e-3));
        std::vector<P3> rnd;
        unsigned seed = 7;
        auto rand01 = [&] { seed = seed * 1103515245u + 12345u; return double((seed >> 8) & 0xffff) / 65535.0; };
        for (int i = 0; i < 500; ++i)
            rnd.push_back({600000 + rand01() * 100, 8000000 + rand01() * 100, rand01()});
        const auto rt = delaunay(rnd);
        int bad = 0;
        for (const auto& t : rt)
            for (size_t d = 0; d < rnd.size(); d += 7) {
                if (int(d) == t[0] || int(d) == t[1] || int(d) == t[2])
                    continue;
                const double ax = rnd[t[0]].x - rnd[d].x, ay = rnd[t[0]].y - rnd[d].y, bx = rnd[t[1]].x - rnd[d].x, by = rnd[t[1]].y - rnd[d].y,
                             cx = rnd[t[2]].x - rnd[d].x, cy = rnd[t[2]].y - rnd[d].y;
                if ((ax * ax + ay * ay) * (bx * cy - cx * by) - (bx * bx + by * by) * (ax * cy - cx * ay) + (cx * cx + cy * cy) * (ax * by - bx * ay) > 1e-6)
                    ++bad;
            }
        CHECK(bad == 0 && rt.size() > 900);
        // Superfície: LandXML de ida e volta, cota no meio e objeto no desenho.
        std::vector<P3> sp;
        for (int i = 0; i < 10; ++i)
            for (int j = 0; j < 10; ++j)
                sp.push_back({i * 10.0, j * 10.0, i * 1.0});
        Mesh m = buildSurface(QStringLiteral("EG"), sp, 0);
        m.minorInterval = 0.5;
        Mesh m2;
        const QByteArray sx = surfaceXml(m);
        CHECK(surfaceOf(sx, m2) && m2.tris.size() == m.tris.size() && near(m2.minorInterval, 0.5));
        double z = 0;
        CHECK(m2.elevation(45, 45, z) && near(z, 4.5));
        const auto sobj = landxml::entities(QStringLiteral("Surface - EG.xml"), sx);
        CHECK(sobj.size() == 1 && static_cast<const CivilEntity&>(*sobj[0]).kind == CivilEntity::Kind::Surface);
        {
            // Análise: faixas gravadas na superfície; declividade do plano z = x/10 (10 %); gota d'água desce em -x.
            surfanalysis::Analysis an;
            an.elevations = surfanalysis::equalRanges(0, 9, 3, false);
            an.slopes = surfanalysis::defaultSlopeRanges();
            const QByteArray sxa = surfanalysis::withAnalysis(sx, an);
            const auto back = surfanalysis::read(sxa);
            CHECK(back.elevations.size() == 3 && near(back.elevations[1].from, 3) && back.slopes.size() == 8);
            WorldPoint dn;
            CHECK(near(surfanalysis::slopePercent({0, 0, 0}, {10, 0, 1}, {0, 10, 0}, &dn), 10) && near(dn.x, -1) && near(dn.y, 0));
            landxml::Tin tn;
            CHECK(landxml::tin(sxa, tn));
            std::vector<WorldPoint> wp;
            std::vector<double> wz;
            surfanalysis::waterDrop(tn, {55, 45}, wp, wz);
            CHECK(wp.size() >= 2 && wp.back().x < 2 && std::abs(wp.back().y - 45) < 1 && wz.back() < wz.front());
            // Estilo com as faixas de cota e as setas ligadas: 3 hachuras (uma por faixa) e setas.
            std::vector<civilstyle::Style> sts = civilstyle::load(static_cast<const std::map<QString, QByteArray>*>(nullptr));
            for (auto& s : sts)
                if (s.kind == QLatin1String("Surface"))
                    for (const char* k : {"elevations", "slopeArrows"})
                        if (civilstyle::Component* cp = s.component(QString::fromLatin1(k)))
                            cp->visible = true;
            const std::map<QString, QByteArray> sciv = {{QStringLiteral("Surface - EG.xml"), sxa}, {civilstyle::kFile, civilstyle::save(sts)}};
            const auto sent = landxml::entities(QStringLiteral("Surface - EG.xml"), sxa, &sciv);
            int hatches = 0, arrowsN = 0;
            for (const auto& it : static_cast<const CivilEntity&>(*sent[0]).items) {
                hatches += it->props.layer == QLatin1String("IM-TOPO-ELEV") && dynamic_cast<const HatchEntity*>(it.get());
                arrowsN += it->props.layer == QLatin1String("IM-TOPO-ARRW");
            }
            CHECK(hatches == 3 && arrowsN > 0);
        }
        // Limite de lado: tira os triângulos compridos.
        std::vector<P3> far = sp;
        far.push_back({500, 500, 0});
        CHECK(buildSurface(QStringLiteral("x"), far, 20).tris.size() == m.tris.size());
        // Alinhamento por PIs com curva de 30 m; estaca, afastamento e paralelo.
        QStringList w;
        const auto el = fromPIs({{0, 0}, {100, 0}, {100, 100}}, {0, 30, 0}, &w);
        CHECK(el.size() == 3 && el[1].curve && !el[1].cw && near(el[1].r, 30) && near(el[1].sweep(), kPi / 2) && w.isEmpty());
        Alignment a;
        a.name = QStringLiteral("Eixo 1");
        a.elems = el;
        const double L = a.length();
        CHECK(near(L, 70 + 70 + 30 * kPi / 2, 1e-6));
        Alignment a2;
        const QByteArray ax = alignmentXml(a);
        CHECK(alignmentOf(ax, a2) && near(a2.length(), L, 1e-3) && landxml::kindOf(ax) == QStringLiteral("Alignment"));
        {
            // Sample lines: estacas de 20 m com as pontas; ida e volta; seção do terreno; vistas.
            const auto lines = sections::stationLines(0, 50, 20, 5, 5, true);
            CHECK(lines.size() == 4 && near(lines[3].station, 50) && lines[1].name == QStringLiteral("1+0.00"));
            sections::Group sgp;
            sgp.name = QStringLiteral("SL");
            sgp.alignmentFile = QStringLiteral("Alignment - Eixo 1.xml");
            sgp.surfaceFiles = {QStringLiteral("Surface - EG.xml")};
            sgp.lines = lines;
            sgp.placed = true;
            sgp.origin = {0, -200};
            sections::Group sgp2;
            CHECK(sections::fromXml(sections::toXml(sgp), sgp2) && sgp2.lines.size() == 4 && sgp2.placed && sgp2.surfaceFiles.size() == 1
                  && sections::isGroup(sections::toXml(sgp)) && civilstyle::kindOfItem(sections::toXml(sgp)) == QStringLiteral("SampleLine"));
            const auto sec = sections::sample({40, 5}, {40, -5}, -5, {{QStringLiteral("EG"), sx}});
            CHECK(sec.size() == 1 && !sec[0].pts.empty() && near(sec[0].pts.front().first, -5) && near(sec[0].pts.front().second, 4.0, 1e-6));
            const std::map<QString, QByteArray> civ = {{sgp.alignmentFile, ax}, {QStringLiteral("Surface - EG.xml"), sx}, {sections::groupFile(sgp.name), sections::toXml(sgp)}};
            const auto se = landxml::entities(sections::groupFile(sgp.name), sections::toXml(sgp), &civ);
            CHECK(se.size() == 5); // as linhas + 4 vistas
            QString kind;
            CHECK(landxml::kindOf(sections::toXml(sgp), &kind) == QStringLiteral("SampleLines") && kind == QStringLiteral("SL"));
            // Lotes: ida e volta com arco; área do retângulo com meio círculo.
            landxml::ParcelDef pd;
            pd.name = QStringLiteral("Lote 1");
            pd.pts = {{0, 0}, {20, 0}, {20, 10}, {0, 10}};
            pd.bulges = {0, 1, 0, 0}; // lado direito vira meio círculo de raio 5
            QString site;
            const auto back = landxml::parcelsOf(landxml::parcelsXml(QStringLiteral("Site 1"), {pd}), &site);
            CHECK(back.size() == 1 && site == QStringLiteral("Site 1") && back[0].pts.size() == 4 && near(back[0].area(), 200 + kPi * 25 / 2, 1e-3)
                  && near(pd.area(), back[0].area(), 1e-6));
            {
                const auto pe = landxml::entities(QStringLiteral("Parcels - Site 1.xml"), landxml::parcelsXml(QStringLiteral("Site 1"), {pd}));
                CHECK(pe.size() == 1);
            }
            {
                // Rótulos avulsos e tabelas: ida e volta, refeitos pelo objeto, conteúdo das tabelas.
                namespace an = annotations;
                const std::map<QString, QByteArray> civ = {{QStringLiteral("Surface - EG.xml"), sx},
                                                           {QStringLiteral("Alignment - Eixo 1.xml"), ax},
                                                           {QStringLiteral("Parcels - Site 1.xml"), landxml::parcelsXml(QStringLiteral("Site 1"), {pd})}};
                std::vector<an::Label> ls = {{QStringLiteral("SurfaceSpot"), QStringLiteral("Surface - EG.xml"), QString(), {55, 45}},
                                             {QStringLiteral("SurfaceSlope"), QStringLiteral("Surface - EG.xml"), QString(), {55, 45}},
                                             {QStringLiteral("StationOffset"), QStringLiteral("Alignment - Eixo 1.xml"), QString(), {50, 5}},
                                             {QStringLiteral("AlignmentSegment"), QStringLiteral("Alignment - Eixo 1.xml"), QString(), {50, -3}},
                                             {QStringLiteral("SurfaceSpot"), QStringLiteral("Surface - EG.xml"), QString(), {9999, 9999}}};
                const QByteArray lx = an::labelsXml(ls);
                CHECK(an::isLabels(lx) && an::labelsOf(lx).size() == 5 && near(an::labelsOf(lx)[2].at.x, 50));
                CHECK(landxml::kindOf(lx) == QStringLiteral("Labels") && an::dependsOn(lx, {QStringLiteral("Surface - EG.xml")}));
                const auto le = an::entities(an::kLabelsFile, lx, &civ);
                CHECK(le.size() == 4); // o de fora da superfície não aparece
                bool spot = false, so = false, seg = false;
                for (const auto& e : le)
                    for (const auto& inf : static_cast<const CivilEntity&>(*e).info) {
                        spot = spot || inf.value == QStringLiteral("5.500");
                        so = so || inf.value.contains(QStringLiteral("2 + 10.00")) || inf.value.contains(QStringLiteral("2+10.00"));
                        seg = seg || inf.value.contains(QStringLiteral("L = 70.00"));
                    }
                CHECK(spot && so && seg);
                CHECK(an::azimuthText(1, 0) == QStringLiteral("90°00'00\"") && an::azimuthText(-1, -1) == QStringLiteral("225°00'00\""));
                an::Table tb{QStringLiteral("Lotes"), QStringLiteral("Parcels"), QStringLiteral("Parcels - Site 1.xml"), QString(), {0, 0}};
                an::Table tb2;
                CHECK(an::tableOf(an::tableXml(tb), tb2) && tb2.type == tb.type && tb2.ref == tb.ref && an::isTable(an::tableXml(tb)));
                const auto td = an::tableData(tb, civ);
                CHECK(td.rows.size() == 2 && td.rows[0][0] == QStringLiteral("Lote 1") && td.header.size() == 4);
                const auto ts = an::tableData({QStringLiteral("S"), QStringLiteral("AlignmentSegments"), QStringLiteral("Alignment - Eixo 1.xml"), QString(), {0, 0}}, civ);
                CHECK(ts.rows.size() == 3 && ts.rows[1][5] == QStringLiteral("30.000") && ts.rows[0][6] == QStringLiteral("90°00'00\""));
                const auto te = an::tableData({QStringLiteral("E"), QStringLiteral("SurfaceElevations"), QStringLiteral("Surface - EG.xml"), QString(), {0, 0}}, civ);
                double pct = 0;
                for (const auto& r : te.rows)
                    pct += r[4].toDouble();
                CHECK(te.rows.size() == 8 && te.colors.size() == 8 && std::abs(pct - 100) < 0.1);
                const auto tent = an::entities(an::tableFile(QStringLiteral("E")), an::tableXml({QStringLiteral("E"), QStringLiteral("SurfaceElevations"), QStringLiteral("Surface - EG.xml"), QString(), {0, 0}}), &civ);
                CHECK(tent.size() == 1 && static_cast<const CivilEntity&>(*tent[0]).items.size() == 9); // tabela + 8 cores
            }
            {
                // Feature line e grading: base em z = 2 ao longo de x = 50 no plano z = x/10 (terreno 5 m acima):
                // corte 1:1 dos dois lados; encontro a 3/0.9 m (direita, +x) e 3/1.1 m (esquerda).
                grading::FeatureLine fl;
                fl.name = QStringLiteral("FL1");
                fl.pts = {{50, 20}, {50, 80}};
                fl.zs = {2, 2};
                const QByteArray fx = grading::featureLinesXml(QStringLiteral("Site 1"), {fl});
                QString fsite;
                const auto fb = grading::featureLinesOf(fx, &fsite);
                CHECK(fb.size() == 1 && fsite == QStringLiteral("Site 1") && near(fb[0].zs[1], 2) && near(fb[0].pts[1].y, 80) && grading::isFeatureLines(fx));
                CHECK(landxml::kindOf(fx) == QStringLiteral("FeatureLines") && civilstyle::kindOfItem(fx) == QStringLiteral("FeatureLine"));
                grading::FeatureLine fd = fb[0];
                grading::densify(fd, 10);
                CHECK(fd.pts.size() == 7);
                fd.zs[3] = 10;
                grading::gradeBetween(fd, 0, 6);
                CHECK(near(fd.zs[3], 2));
                landxml::Tin gt;
                CHECK(landxml::tin(sx, gt) && grading::elevationsFromSurface(fd, gt) == 7 && near(fd.zs[0], 5));
                grading::Grading gg;
                gg.name = QStringLiteral("G1");
                gg.featureFile = grading::featureFile(QStringLiteral("Site 1"));
                gg.featureName = QStringLiteral("FL1");
                gg.side = grading::Side::Both;
                gg.surfaceFile = QStringLiteral("Surface - EG.xml");
                gg.cutSlope = 1;
                gg.step = 5;
                grading::Grading gb;
                CHECK(grading::gradingOf(grading::gradingXml(gg), gb) && gb.side == grading::Side::Both && gb.featureName == QStringLiteral("FL1"));
                const grading::Result gr = grading::compute(gg, fl, &gt);
                CHECK(gr.base.size() == 26 && gr.missed == 0);
                bool leftOk = false, rightOk = false;
                for (size_t i = 0; i < gr.base.size(); ++i) {
                    const double d = gr.target[i].x - gr.base[i].x;
                    rightOk = rightOk || (gr.side[i] == 1 && near(d, 3 / 0.9, 1e-3) && gr.kind[i] == 1);
                    leftOk = leftOk || (gr.side[i] == 0 && near(d, -3 / 1.1, 1e-3) && gr.kind[i] == 1);
                }
                CHECK(leftOk && rightOk);
                CHECK(std::abs(gr.cut - 60 * (5 + 3 * 3 / 1.1 - 0.55 * (3 / 1.1) * (3 / 1.1))) < 6 && gr.fill < 1);
                // Objetos: a feature line e o grading (linhas de projeção e do encontro).
                std::map<QString, QByteArray> gciv = {{QStringLiteral("Surface - EG.xml"), sx}, {gg.featureFile, fx}};
                CHECK(grading::entities(gg.featureFile, fx, &gciv).size() == 1);
                gciv[grading::gradingFile(gg.name)] = grading::gradingXml(gg);
                const auto ge = grading::entities(grading::gradingFile(gg.name), gciv[grading::gradingFile(gg.name)], &gciv);
                CHECK(ge.size() == 1 && static_cast<const CivilEntity&>(*ge[0]).items.size() == 2 + 26);
                CHECK(grading::dependsOn(gciv[grading::gradingFile(gg.name)], {gg.featureFile}));
                Mesh gm;
                CHECK(surfaceOf(grading::resultSurfaceXml(gg, gr), gm) && gm.tris.size() == 2 * 2 * 12);
            }
            {
                // Poligonal fechada (quadrado de 100 m, sentido anti-horário, ângulos de 90°) e uma irradiação.
                double deg = 0;
                CHECK(survey::parseAngle(QStringLiteral("123°45'30\""), deg) && near(deg, 123.758333, 1e-6));
                CHECK(survey::parseAngle(QStringLiteral("10 30 00"), deg) && near(deg, 10.5) && survey::parseAngle(QStringLiteral("45.25"), deg) && near(deg, 45.25));
                CHECK(survey::dms(123.758333333, 0) == QStringLiteral("123°45'30\""));
                survey::Survey sv;
                sv.name = QStringLiteral("P1");
                sv.startE = 1000;
                sv.startN = 1000;
                sv.startZ = 50;
                sv.startAzimuth = QStringLiteral("90");
                for (int i = 1; i <= 4; ++i)
                    sv.stations.push_back({QStringLiteral("E%1").arg(i), {}, {}, QStringLiteral("90°00'00\""), 100, {}, 0, 0, {}});
                sv.shots.push_back({QStringLiteral("100"), QStringLiteral("E1"), {}, QStringLiteral("90"), 50, QStringLiteral("80"), 1.5, 1.5, QStringLiteral("CERCA")});
                survey::Result sr = survey::compute(sv);
                CHECK(sr.ok && sr.points.size() == 5 && near(sr.points[2].e, 1100, 1e-6) && near(sr.points[2].n, 1100, 1e-6) && near(sr.linearError, 0, 1e-6)
                      && near(sr.angularError, 0, 1e-9));
                // Irradiação: ré em E4 (norte), 90° -> leste; zenital 80°: horizontal 50 sen 80, cota + 50 cos 80.
                CHECK(near(sr.points[4].e, 1000 + 50 * std::sin(80 * kPi / 180), 1e-6) && near(sr.points[4].n, 1000, 1e-6) && sr.points[4].hasZ && near(sr.points[4].z, 50 + 50 * std::cos(80 * kPi / 180), 1e-6));
                // Erro de 20" num ângulo e 0.10 m numa distância: distribuídos; o fechamento fica exato.
                sv.stations[1].angle = QStringLiteral("90°00'20\"");
                sv.stations[2].distance = 100.1;
                sr = survey::compute(sv);
                CHECK(sr.ok && near(sr.angularError * 3600, 20, 1e-6) && sr.linearError > 0.09 && sr.linearError < 0.12);
                CHECK(near(sr.points[0].e, 1000) && std::abs(sr.points[3].e - 1000) < 0.05 && std::abs(sr.points[3].n - 1100) < 0.05);
                survey::Survey sb;
                CHECK(survey::surveyOf(survey::surveyXml(sv), sb) && sb.stations.size() == 4 && sb.shots.size() == 1 && sb.stations[1].angle == sv.stations[1].angle
                      && near(sb.stations[2].distance, 100.1) && sb.closedLoop);
                const auto sve = survey::entities(survey::surveyFile(QStringLiteral("P1")), survey::surveyXml(sv), nullptr);
                CHECK(sve.size() == 1 && static_cast<const CivilEntity&>(*sve[0]).items.size() == 5 && landxml::kindOf(survey::surveyXml(sv)) == QStringLiteral("Survey"));
            }
            {
                // Seção-tipo padrão (faixa 3.6 m -2 %, acostamento 2.5 m -5 %, pavimento 0.5 m, aterro 1.5:1)
                // na estaca 20 (x = 20, terreno em 2) com greide em 3: aterro de 1 m.
                namespace co = corridor;
                const co::Assembly asy = co::defaultAssembly();
                co::Assembly asb;
                CHECK(co::assemblyOf(co::assemblyXml(asy), asb) && asb.right.size() == 3 && asb.symmetric && near(asb.right[1].slope, -5));
                landxml::Tin ct;
                CHECK(landxml::tin(sx, ct));
                const double nan = std::numeric_limits<double>::quiet_NaN();
                Alignment ta;
                ta.elems = fromPIs({{0, 45}, {90, 45}}, {0, 0});
                const co::Section cs = co::section(ta, 20, 3, asy, nan, nan, &ct);
                CHECK(cs.pts.size() == 7 && near(cs.pts[3].offset, 0) && near(cs.pts[4].z, 2.928, 1e-9) && near(cs.pts[5].z, 2.803, 1e-9));
                CHECK(near(cs.pts[6].offset, 6.1 + 0.803 * 1.5, 1e-3) && near(cs.pts[0].offset, -(6.1 + 0.803 * 1.5), 1e-3) && near(cs.pts[6].z, 2, 1e-3));
                CHECK(near(cs.pavement, 6.1, 1e-9) && near(cs.fill, 2 * (1.6704 + 0.91375 + 0.803 * 0.803 * 1.5 / 2), 1e-2) && cs.cut < 1e-9);
                // Superelevação DNIT: R = 30 m a 80 km/h -> e max (8 %); curva à esquerda: lado esquerdo interno.
                CHECK(near(co::fmax(80), 0.14) && near(co::minRadius(80, 8), 6400 / (127 * 0.22), 1e-6) && near(co::superFor(1000, 80, 8), 8 * (2 * 229.05 / 1000 - 229.05 * 229.05 / 1e6), 0.01));
                const co::Superelevation su = co::computeSuper(a, 80, 8, 2, 3.6);
                CHECK(su.curves.size() == 1 && near(su.curves[0].e, 8) && !su.curves[0].right && near(su.curves[0].runoff, 60) && near(su.curves[0].runout, 15));
                double sl = 0, srr = 0;
                co::slopesAt(su, (su.curves[0].pc + su.curves[0].pt) / 2, sl, srr);
                CHECK(near(sl, -8) && near(srr, 8));
                co::slopesAt(su, 0, sl, srr);
                CHECK(near(sl, -2) && near(srr, -2));
                co::Superelevation sub;
                CHECK(co::superOf(co::superXml(su), sub) && sub.curves.size() == 1 && near(sub.curves[0].runoff, 60));
                // Corredor no alinhamento todo, greide plano em 3.
                const QByteArray axp = withDesignProfile(ax, QStringLiteral("FG"), {{0, 3, 0}, {200, 3, 0}});
                std::map<QString, QByteArray> cciv = {{QStringLiteral("Alignment - Eixo 1.xml"), axp},
                                                      {co::assemblyFile(QStringLiteral("Assembly")), co::assemblyXml(asy)},
                                                      {QStringLiteral("Surface - EG.xml"), sx}};
                co::Corridor cr;
                cr.name = QStringLiteral("C1");
                cr.alignmentFile = QStringLiteral("Alignment - Eixo 1.xml");
                cr.profile = QStringLiteral("FG");
                cr.assemblyFile = co::assemblyFile(QStringLiteral("Assembly"));
                co::Corridor crb;
                CHECK(co::corridorOf(co::corridorXml(cr), crb) && crb.profile == QStringLiteral("FG") && crb.useSuper);
                const co::Result cres = co::compute(cr, cciv);
                CHECK(cres.ok && cres.sections.size() >= 10 && near(cres.pavement, 6.1 * L, 1));
                const auto cent = co::entities(co::corridorFile(QStringLiteral("C1")), co::corridorXml(cr), &cciv);
                CHECK(cent.size() == 1 && static_cast<const CivilEntity&>(*cent[0]).items.size() == 5 && !static_cast<const CivilEntity&>(*cent[0]).model.empty());
                cr.surfaceFile = QStringLiteral("Surface - EG.xml");
                CHECK(co::compute(cr, cciv).fill > 0);
                CHECK(co::dependsOn(co::corridorXml(cr), {cr.assemblyFile}, cciv) && !co::dependsOn(co::corridorXml(cr), {QStringLiteral("x")}, cciv));
                // Superelevação no corredor: na curva, a pista esquerda desce 8 %.
                cciv[co::superFile(QStringLiteral("Eixo 1"))] = [&] {
                    co::Superelevation s2 = su;
                    s2.alignmentFile = cr.alignmentFile;
                    return co::superXml(s2);
                }();
                const co::Result cres2 = co::compute(cr, cciv);
                bool tilted = false;
                for (const auto& s : cres2.sections)
                    for (size_t k = 1; k < s.pts.size(); ++k)
                        if (s.pts[k].code == QStringLiteral("CL"))
                            tilted = tilted || (s.pts[k - 1].z - s.zAxis) / 3.6 * 100 < -4;
                CHECK(tilted);
                CHECK(!co::resultSurfaceXml(cr, cres).isEmpty());
                // Interseção com uma rua em x = 50: quatro curvas de concordância de raio 10.
                Alignment b2;
                b2.name = QStringLiteral("Rua");
                b2.elems = fromPIs({{50, -50}, {50, 50}}, {0, 0});
                WorldPoint ip;
                double ia = 0, ib = 0;
                CHECK(co::intersectionPoint(a, b2, ip, ia, ib) && near(ip.x, 50, 1e-6) && near(ip.y, 0, 1e-6) && near(ia, 50, 1e-3) && near(ib, 50, 1e-3));
                co::Intersection in;
                in.name = QStringLiteral("I1");
                in.primary = cr.alignmentFile;
                in.secondary = QStringLiteral("Alignment - Rua.xml");
                in.radius = 10;
                cciv[in.secondary] = alignmentXml(b2);
                const auto crs = co::curbReturns(in, cciv);
                bool radii = crs.size() == 4;
                for (const auto& [f, x] : crs) {
                    Alignment ca;
                    radii = radii && alignmentOf(x, ca) && ca.elems.size() == 3 && ca.elems[1].curve && near(ca.elems[1].r, 10, 1e-6)
                            && civilstyle::objectStyle(x).type == QStringLiteral("Curb Return");
                }
                CHECK(radii);
                {
                    std::map<QString, QByteArray> chk;
                    for (const auto& [f, x] : crs)
                        chk[f] = x;
                    CHECK(quantities::designChecks(chk, quantities::Criteria()).empty()); // concordâncias: sem raio mínimo
                }
                co::Intersection inb;
                CHECK(co::intersectionOf(co::intersectionXml(in), inb) && near(inb.radius, 10));
                // Rede de tubulação no plano z = x/10: tampas pela superfície, cotas pelas regras.
                pipes::Network pn;
                pn.name = QStringLiteral("R1");
                pn.surface = QStringLiteral("Surface - EG.xml");
                for (int k = 0; k < 3; ++k)
                    pn.structs.push_back({pn.nextStructureName(), {10.0 + 30 * k, 50}, 0, 0, 1.2});
                pn.pipes.push_back({pn.nextPipeName(), QStringLiteral("MH 1"), QStringLiteral("MH 2")});
                pn.pipes.push_back({pn.nextPipeName(), QStringLiteral("MH 2"), QStringLiteral("MH 3")});
                CHECK(pn.structs[2].name == QStringLiteral("MH 3") && pn.pipes[1].name == QStringLiteral("P 2"));
                CHECK(pipes::design(pn, &ct) == 3 && near(pn.structs[1].rim, 4, 1e-6));
                CHECK(near(pn.pipes[0].inv0, -0.4, 1e-6) && near(pn.pipes[0].inv1, -0.55, 1e-6) && near(pn.pipes[1].inv0, -0.58, 1e-6)
                      && near(pn.pipes[1].inv1, -0.73, 1e-6) && near(pn.structs[2].sump, -0.73, 1e-6));
                CHECK(pipes::check(pn).size() == 1); // MH 3 com 7.73 m de profundidade
                const QByteArray px = pipes::networkXml(pn);
                pipes::Network pb;
                CHECK(pipes::isNetwork(px) && pipes::networkOf(px, pb) && pb.autoDesign && pb.surface == pn.surface && pb.pipes.size() == 2
                      && near(pb.pipes[1].inv1, -0.73, 1e-6) && near(pb.pipes[0].dia, 0.4, 1e-9) && near(pb.structs[0].c.x, 10, 1e-6));
                CHECK(landxml::kindOf(px) == QStringLiteral("PipeNetwork") && landxml::entities(pipes::networkFile(pn.name), px).size() == 5);
                pb.autoDesign = false;
                pb.pipes[0].inv1 = 2; // digitada: fica, e o tubo passa a subir
                pipes::design(pb, nullptr);
                CHECK(near(pb.pipes[0].inv1, 2) && pipes::check(pb).size() == 2); // subindo + profundidade
                // Quantitativos: dois planos (z = 0 e z = 2) sobre 100 x 100 m.
                landxml::Tin q0, q2;
                for (landxml::Tin* t : {&q0, &q2}) {
                    const double z = t == &q0 ? 0 : 2;
                    t->v = {{0, 0, z}, {100, 0, z}, {100, 100, z}, {0, 100, z}};
                    t->t = {{0, 1, 2}, {0, 2, 3}};
                }
                const quantities::Volume qv = quantities::surfaceVolume(q0, q2, 1, 1.25);
                CHECK(near(qv.fill, 25000, 1) && near(qv.cut, 0) && near(qv.area, 10000, 1));
                CHECK(near(quantities::surfaceVolume(q2, q0).cut, 20000, 1));
                corridor::Result qr;
                qr.sections.resize(2);
                qr.sections[1].sta = 20;
                qr.sections[0].cut = 10;
                qr.sections[1].cut = 30;
                qr.sections[1].fill = 10;
                const auto mat = quantities::materials(qr, 1.5);
                CHECK(mat.size() == 2 && near(mat[1].cutVol, 400) && near(mat[1].fillVol, 100) && near(mat[1].mass, 250));
                CHECK(near(quantities::stoppingSight(80), 139.66, 0.01) && near(quantities::minKCrest(80), 47.34, 0.01));
                const auto qt = quantities::takeoff({{pipes::networkFile(pn.name), px}});
                CHECK(qt.size() == 3 && qt[0].category == QStringLiteral("Pipes") && near(qt[0].quantity, 60, 1e-6));
                quantities::Criteria qc;
                CHECK(quantities::designChecks({{pipes::networkFile(pn.name), px}}, qc).size() == 1);
            }
        }
        std::vector<WorldPoint> pis;
        std::vector<double> radii;
        alignmentPIs(a2, pis, radii);
        CHECK(pis.size() == 3 && near(pis[1].x, 100, 1e-3) && near(pis[1].y, 0, 1e-3) && near(radii[1], 30, 1e-6));
        WorldPoint q;
        double sta = 0, off = 0;
        CHECK(a.pointAt(L, q) && near(q.x, 100) && near(q.y, 100));
        CHECK(a.stationOffset({50, -5}, sta, off) && near(sta, 50) && near(off, 5));
        std::vector<Element> o;
        CHECK(offsetElements(el, 5, o) && near(o[1].r, 35) && near(o[0].s.y, -5));
        CHECK(!offsetElements(el, -40, o)); // raio ficaria negativo
        fromPIs({{0, 0}, {50, 0}, {50, 50}, {100, 50}}, {0, 100, 100, 0}, &w);
        CHECK(!w.isEmpty()); // raios reduzidos para caber
        const auto arc = fromPolyline({{0, 0}, {10, 10}}, {std::tan(kPi / 8)});
        CHECK(arc.size() == 1 && arc[0].curve && !arc[0].cw && near(arc[0].c.x, 0) && near(arc[0].c.y, 10));
        // Perfil do terreno e greide no LandXML do alinhamento; a vista de perfil acha os dois.
        Alignment ax2;
        ax2.name = QStringLiteral("A");
        ax2.elems = fromPIs({{5, 5}, {85, 5}}, {});
        const auto prof = sampleSurface(ax2, m, 1.0);
        CHECK(prof.size() == 81 && near(prof.front().second, 0.5) && near(prof.back().second, 8.5));
        QByteArray axx = withSurfaceProfile(alignmentXml(ax2), QStringLiteral("A - EG"), QStringLiteral("EG"), prof);
        axx = withDesignProfile(axx, QStringLiteral("Greide"), {{0, 1, 0}, {40, 5, 20}, {80, 2, 0}});
        axx = withDesignProfile(axx, QStringLiteral("Greide"), {{0, 1, 0}, {40, 5, 20}, {80, 2, 0}}); // troca, não duplica
        const Profiles pr = profilesOf(axx);
        CHECK(pr.surface.size() == 1 && pr.design.size() == 1 && pr.design.at(QStringLiteral("Greide")).size() == 3);
        CHECK(near(gradeElevation(pr.design.at(QStringLiteral("Greide")), 0), 1) && near(gradeElevation(pr.design.at(QStringLiteral("Greide")), 80), 2));
        CHECK(alignmentOf(alignmentXml(ax2, axx), a2) && profilesOf(alignmentXml(ax2, axx)).design.size() == 1); // geometria nova mantém os perfis
        ProfileView v;
        v.name = QStringLiteral("PV1");
        v.alignmentFile = QStringLiteral("Alignment - A.xml");
        v.origin = {1000, 1000};
        v.staEnd = 80;
        v.zTop = 10;
        const QByteArray vx = profileViewXml(v);
        ProfileView v2;
        CHECK(isProfileView(vx) && profileViewOf(vx, v2) && near(v2.staEnd, 80) && v2.alignmentFile == v.alignmentFile);
        const std::map<QString, QByteArray> civ = {{v.alignmentFile, axx}, {QStringLiteral("Profile View - PV1.xml"), vx}};
        const auto pv = landxml::entities(QStringLiteral("Profile View - PV1.xml"), vx, &civ);
        CHECK(pv.size() == 1 && static_cast<const CivilEntity&>(*pv[0]).items.size() > 20);
        CHECK(near(viewElevation(v, viewPoint(v, 40, 5)), 5) && near(viewStation(v, viewPoint(v, 40, 5)), 40));
        // Estilos: Standard de cada tipo sempre existe; gravar e ler; estilo no objeto; partes escondidas.
        {
            namespace cs = civilstyle;
            const auto defs = cs::load(nullptr);
            CHECK(defs.size() == cs::kinds().size() && cs::find(nullptr, QStringLiteral("Alignment"), QStringLiteral("x")).name == cs::kStandard);
            cs::Style red = cs::standard(QStringLiteral("Alignment"));
            red.name = QStringLiteral("Eixo vermelho");
            red.component(QStringLiteral("curve"))->props.color = Color::fromIndex(1);
            red.component(QStringLiteral("curve"))->props.lineweight = 50;
            red.labels[QStringLiteral("minorStation")] = cs::kNoLabel; // sem label nas estacas intermediárias
            red.component(QStringLiteral("minorTick"))->visible = false;
            red.params[QStringLiteral("majorEvery")] = 10;
            std::vector<cs::Style> all = defs;
            all.push_back(red);
            const QByteArray sx = cs::save(all);
            const auto back = cs::load(sx);
            const cs::Style* r2 = nullptr;
            for (const cs::Style& st : back)
                if (st.name == red.name)
                    r2 = &st;
            CHECK(r2 && r2->component(QStringLiteral("curve"))->props.color == Color::fromIndex(1) && r2->labels.at(QStringLiteral("minorStation")) == cs::kNoLabel
                  && r2->component(QStringLiteral("curve"))->props.lineweight == 50 && near(r2->param(QStringLiteral("majorEvery")), 10));
            CHECK(landxml::kindOf(sx) == QStringLiteral("Styles") && cs::kindOfItem(sx).isEmpty());
            // Alinhamento com curva (arquivo ax): estilo e tipo no LandXML, mantidos ao refazer a geometria.
            const QByteArray styled = cs::withObjectStyle(ax, {red.name, QStringLiteral("Offset")});
            CHECK(cs::objectStyle(styled).style == red.name && cs::objectStyle(styled).type == QStringLiteral("Offset"));
            CHECK(cs::kindOfItem(styled) == QStringLiteral("Alignment") && cs::kindOfItem(px) == QStringLiteral("Point")
                  && cs::kindOfItem(vx) == QStringLiteral("ProfileView"));
            CHECK(cs::objectStyle(cs::carry(styled, alignmentXml(a))).style == red.name);
            Alignment a3;
            CHECK(alignmentOf(styled, a3) && near(a3.length(), L, 1e-3));
            const std::map<QString, QByteArray> sc = {{cs::kFile, sx}, {QStringLiteral("Alignment - Eixo 1.xml"), styled}};
            CHECK(cs::usage(sc, QStringLiteral("Alignment"), red.name) == 1 && cs::usage(sc, QStringLiteral("Alignment"), cs::kStandard) == 0);
            const auto plain = landxml::entities(QStringLiteral("Alignment - Eixo 1.xml"), ax, &sc);
            const auto withStyle = landxml::entities(QStringLiteral("Alignment - Eixo 1.xml"), styled, &sc);
            CHECK(plain.size() == 1 && withStyle.size() == 1);
            const auto& ca = static_cast<const CivilEntity&>(*withStyle[0]);
            const auto& cp = static_cast<const CivilEntity&>(*plain[0]);
            // Sem os traços e números das estacas menores: bem menos partes.
            CHECK(ca.items.size() < cp.items.size() && ca.snapItems.size() == 3 && cp.snapItems.size() == 3);
            bool redCurve = false;
            for (size_t i : ca.snapItems)
                redCurve = redCurve || (ca.items[i]->props.color == Color::fromIndex(1) && ca.items[i]->props.lineweight == 50);
            CHECK(redCurve);
            std::vector<SnapPoint> sp;
            ca.snapPoints(sp);
            CHECK(sp.size() >= 6); // pontas e meios das 3 partes (e o centro da curva)
            // Reta escondida: OSNAP só na curva.
            cs::Style noLine = red;
            noLine.component(QStringLiteral("line"))->visible = false;
            all.back() = noLine;
            const std::map<QString, QByteArray> sc2 = {{cs::kFile, cs::save(all)}, {QStringLiteral("Alignment - Eixo 1.xml"), styled}};
            const auto nl = landxml::entities(QStringLiteral("Alignment - Eixo 1.xml"), styled, &sc2);
            CHECK(static_cast<const CivilEntity&>(*nl[0]).snapItems.size() == 1);
            // Superfície: triângulos escondidos no Standard (ficam no modelo 3D); mostrados por um estilo.
            const QByteArray sfx = surfaceXml(m);
            const auto se = landxml::entities(QStringLiteral("Surface - S.xml"), sfx);
            const auto& cse = static_cast<const CivilEntity&>(*se[0]);
            bool meshShown = false, meshInModel = false;
            for (const EntityPtr& e : cse.items)
                meshShown = meshShown || e->type() == EntityType::Modeler;
            for (const EntityPtr& e : cse.model3d())
                meshInModel = meshInModel || e->type() == EntityType::Modeler;
            CHECK(!meshShown && meshInModel);
            cs::Style tri = cs::standard(QStringLiteral("Surface"));
            tri.name = QStringLiteral("Triângulos");
            tri.component(QStringLiteral("triangles"))->visible = true;
            tri.component(QStringLiteral("minorContour"))->visible = false;
            tri.component(QStringLiteral("majorContour"))->visible = false;
            const std::map<QString, QByteArray> sc3 = {{cs::kFile, cs::save({tri})}};
            const auto se2 = landxml::entities(QStringLiteral("Surface - S.xml"), cs::withObjectStyle(sfx, {tri.name, {}}), &sc3);
            const auto& cse2 = static_cast<const CivilEntity&>(*se2[0]);
            meshShown = false;
            for (const EntityPtr& e : cse2.items)
                meshShown = meshShown || e->type() == EntityType::Modeler;
            CHECK(meshShown && cse2.items.size() < cse.items.size() + 1);
            // Direção Model: com os triângulos e as curvas de nível no 3D (estilo), e sem nada.
            cs::Style m3 = cs::standard(QStringLiteral("Surface"));
            m3.name = QStringLiteral("3D");
            m3.component(QStringLiteral("model.majorContour"))->visible = true;
            m3.component(QStringLiteral("model.triangles"))->props.color = Color::fromIndex(3);
            cs::Style none = cs::standard(QStringLiteral("Surface"));
            none.name = QStringLiteral("Sem 3D");
            for (const char* k : {"model.triangles", "model.border", "model.majorContour", "model.minorContour"})
                none.component(QString::fromLatin1(k))->visible = false;
            const std::map<QString, QByteArray> sc6 = {{cs::kFile, cs::save({m3, none})}};
            const auto s3 = landxml::entities(QStringLiteral("Surface - S.xml"), cs::withObjectStyle(sfx, {m3.name, {}}), &sc6);
            const auto& c3 = static_cast<const CivilEntity&>(*s3[0]);
            int m3mesh = 0, m3cont = 0;
            for (const EntityPtr& e : c3.model3d()) {
                m3mesh += e->type() == EntityType::Modeler && e->props.color == Color::fromIndex(3);
                m3cont += e->type() == EntityType::Polyline;
            }
            CHECK(m3mesh == 1 && m3cont > 0);
            const auto s0 = landxml::entities(QStringLiteral("Surface - S.xml"), cs::withObjectStyle(sfx, {none.name, {}}), &sc6);
            CHECK(static_cast<const CivilEntity&>(*s0[0]).model3d().empty() && !static_cast<const CivilEntity&>(*s0[0]).items.empty());
            CHECK(cs::viewsOf(QStringLiteral("Surface")).size() == 4 && cs::viewsOf(QStringLiteral("ProfileView")).size() == 1);
            // Leitura rápida do estilo (só o trecho do Feature).
            CHECK(cs::objectStyle(cs::withObjectStyle(sfx, {m3.name, {}})).style == m3.name && cs::objectStyle(sfx).style.isEmpty());
            // Pontos: marca em círculo, só o número no rótulo.
            cs::Style pst = cs::standard(QStringLiteral("Point"));
            pst.name = QStringLiteral("Círculo");
            pst.params[QStringLiteral("markerType")] = 2;
            // Estilo de label "Só número", 2 m de altura, vermelho, deslocado.
            cs::Style onlyNumber = cs::standard(QStringLiteral("Label.Point"));
            onlyNumber.name = QStringLiteral("Só número");
            onlyNumber.content = QStringLiteral("{Number}");
            onlyNumber.params[QStringLiteral("textHeight")] = 2;
            onlyNumber.params[QStringLiteral("offsetX")] = 10;
            onlyNumber.component(QStringLiteral("text"))->props.color = Color::fromIndex(1);
            pst.labels[QStringLiteral("label")] = onlyNumber.name;
            const std::map<QString, QByteArray> sc4 = {{cs::kFile, cs::save({pst, onlyNumber})}};
            CHECK(cs::usage(sc4, QStringLiteral("Label.Point"), onlyNumber.name) == 1);
            const auto pe = landxml::entities(QStringLiteral("Points - Lev.xml"), cs::withObjectStyle(px, {pst.name, {}}), &sc4);
            CHECK(pe.size() == 3);
            const auto& cpt = static_cast<const CivilEntity&>(*pe[0]);
            bool circle = false, numberOnly = false;
            for (const EntityPtr& e : cpt.items) {
                circle = circle || e->type() == EntityType::Circle;
                if (e->type() == EntityType::Text) {
                    const auto& t = static_cast<const TextEntity&>(*e);
                    numberOnly = t.text == cpt.name && near(t.height, 2) && t.props.color == Color::fromIndex(1);
                }
            }
            CHECK(circle && numberOnly);
            // Texto do label: campos, precisão, linha com campo vazio sai.
            cs::Style pl = cs::standard(QStringLiteral("Label.ProfilePvi"));
            pl.content = QStringLiteral("PVI {Number}\n{Station}  {Elevation}\nL = {CurveLength}");
            CHECK(cs::labelText(pl, {{QStringLiteral("Number"), QStringLiteral("2")}, {QStringLiteral("Station"), QStringLiteral("6+0.00")},
                                     {QStringLiteral("Elevation"), QVariant(105.12345)}, {QStringLiteral("CurveLength"), QVariant(QString())}})
                  == QStringLiteral("PVI 2\n6+0.00  105.123"));
            CHECK(cs::labelText(cs::Style(), {}).isEmpty());
            // Formatos dos campos: rampa em %, m/m, 1:x, sinal; comprimento em cm; sim/não.
            cs::Style gl = cs::standard(QStringLiteral("Label.ProfileGrade"));
            gl.content = QStringLiteral("{Grade} {Grade:m/m.4} {Grade:1:x.1} {Grade:+%.1} {Length:cm.0}");
            CHECK(cs::labelText(gl, {{QStringLiteral("Grade"), QVariant(-2.5)}, {QStringLiteral("Length"), QVariant(1.234)}})
                  == QStringLiteral("-2.500 -0.0250 -1:40.0 -2.5 123"));
            gl.content = QStringLiteral("{Grade:+.2}");
            CHECK(cs::labelText(gl, {{QStringLiteral("Grade"), QVariant(1.0)}}) == QStringLiteral("+1.00"));
            cs::registerField({QStringLiteral("TestBedding"), "Bedding", cs::FieldType::Bool});
            gl.content = QStringLiteral("{TestBedding:Com berço/Sem berço}");
            CHECK(cs::labelText(gl, {{QStringLiteral("TestBedding"), QVariant(false)}}) == QStringLiteral("Sem berço"));
            // Label só deste objeto: troca o do estilo do objeto.
            cs::ObjectStyle own{pst.name, {}, {{QStringLiteral("label"), cs::kNoLabel}}};
            const QByteArray pxOwn = cs::withObjectStyle(px, own);
            CHECK(cs::objectStyle(pxOwn).labels.at(QStringLiteral("label")) == cs::kNoLabel);
            CHECK(cs::styleFor(&sc4, QStringLiteral("Point"), cs::objectStyle(pxOwn)).labels.at(QStringLiteral("label")) == cs::kNoLabel);
            {
                const auto pe2 = landxml::entities(QStringLiteral("Points - Lev.xml"), pxOwn, &sc4);
                bool anyText = false;
                for (const EntityPtr& e : static_cast<const CivilEntity&>(*pe2[0]).items)
                    anyText = anyText || e->type() == EntityType::Text;
                CHECK(!anyText);
            }
            // Vista de perfil sem grade: menos partes.
            cs::Style pvs = cs::standard(QStringLiteral("ProfileView"));
            pvs.name = QStringLiteral("Sem grade");
            pvs.component(QStringLiteral("grid"))->visible = false;
            std::map<QString, QByteArray> sc5 = civ;
            sc5[cs::kFile] = cs::save({pvs});
            const auto pv2 = landxml::entities(QStringLiteral("Profile View - PV1.xml"), cs::withObjectStyle(vx, {pvs.name, {}}), &sc5);
            ProfileView v3;
            CHECK(profileViewOf(cs::withObjectStyle(vx, {pvs.name, {}}), v3) && v3.name == v.name);
            CHECK(pv2.size() == 1 && static_cast<const CivilEntity&>(*pv2[0]).items.size() < static_cast<const CivilEntity&>(*pv[0]).items.size());
            // Exportar LandXML: estilos e vistas de perfil ficam de fora.
            const QByteArray merged = landxml::merge({sx, vx, styled});
            CHECK(merged.contains("<LandXML") && !merged.contains("<InfoModelStyles") && !merged.contains("<InfoModelProfileViews")
                  && merged.contains("Eixo 1"));
        }
        // Ferramenta de pontos dos comandos civis: clique, texto e Enter.
        Document cdoc;
        ToolManager ct(&cdoc);
        std::vector<WorldPoint> got;
        int enters = 0;
        ToolManager::CivilPick pk;
        pk.prompt = [] { return QStringLiteral("?"); };
        pk.point = [&](const WorldPoint& pp, double) { got.push_back(pp); };
        pk.text = [](const QString& t) { return t == QStringLiteral("R"); };
        pk.enter = [&] { ++enters; ct.endCivilPick(); };
        ct.startCivilPick(pk);
        ct.pointPicked({1, 2});
        CHECK(ct.input(QStringLiteral("3,4")) && ct.input(QStringLiteral("R")));
        ct.enter();
        CHECK(got.size() == 2 && near(got[1].x, 3) && enters == 1 && !ct.civilPickActive());
    }

    // GIS: sistemas de coordenadas, ida e volta em todos os formatos, atributos e GeoTIFF
    {
        using namespace gis;
        for (int epsg : {31965, 31977, 31983, 31985, 32723, 32601, 29193, 22523, 4674, 4326, 4618, 4225}) {
            const Crs c = crsFromEpsg(epsg);
            CHECK(c.known() && epsgOf(c.cs) == epsg);
            const Crs back = crsFromWkt(wktOf(c.cs));
            CHECK(back.known() && back.cs.name() == c.cs.name());
        }
        geo::CoordSystem ltm;
        ltm.projection = geo::Projection::Ltm;
        ltm.centralMeridian = -44.5;
        CHECK(crsFromWkt(wktOf(ltm)).cs.name() == ltm.name());
        CHECK(!crsFromWkt(QStringLiteral("PROJCS[\"SIRGAS 2000 / Brazil Polyconic\",GEOGCS[\"SIRGAS 2000\"],PROJECTION[\"Polyconic\"]]")).known());
        CHECK(crsFromName(QStringLiteral("SIRGAS 2000 / UTM zone 22S")).cs.name() == QLatin1String("SIRGAS 2000 / UTM 22S"));

        const QString dir = QDir::temp().filePath(QStringLiteral("infomodel_gis_test"));
        QDir(dir).removeRecursively();
        QDir().mkpath(dir);
        Document d;
        geo::CoordSystem utm; // SIRGAS 2000 / UTM 23S
        d.setCoordSystem(utm.key(), QStringLiteral("t"));
        FeatureSet src;
        src.name = QStringLiteral("Lotes");
        src.crs = Crs::of(utm);
        src.fields = {{QStringLiteral("NOME"), Field::Type::Text}, {QStringLiteral("COD"), Field::Type::Integer}, {QStringLiteral("COTA"), Field::Type::Real}};
        const double x = 500000, y = 7500000;
        Feature poly;
        poly.geometry = Geometry::Polygon;
        poly.parts = {Part{{{x, y, 0}, {x + 100, y, 0}, {x + 100, y + 100, 0}, {x, y + 100, 0}}},
                      Part{{{x + 20, y + 20, 0}, {x + 40, y + 20, 0}, {x + 40, y + 40, 0}}, true},
                      Part{{{x + 200, y, 0}, {x + 250, y, 0}, {x + 250, y + 50, 0}}}};
        poly.values = {QStringLiteral("São João"), QStringLiteral("3106200"), QStringLiteral("701.5")};
        Feature line;
        line.geometry = Geometry::Line;
        line.parts = {Part{{{x, y, 0}, {x + 10, y + 5, 0}, {x + 20, y, 0}}}};
        line.values = {QStringLiteral("eixo;1"), QString(), QStringLiteral("702")};
        Feature point;
        point.geometry = Geometry::Point;
        point.parts = {Part{{{x + 1, y + 2, 0}}}};
        point.values = {QStringLiteral("PV-1"), QStringLiteral("7"), QStringLiteral("88.25")};
        src.features = {poly, line, point};
        CHECK(guessElevationField(src) == 2);
        ImportOptions io;
        io.target = utm;
        io.layer = QStringLiteral("GIS");
        io.elevationField = 2;
        const ImportResult imported = toEntities(src, io);
        CHECK(imported.features == 3 && imported.entities.size() == 5 && imported.layers == QStringList{QStringLiteral("GIS")});
        d.addEntities(imported.entities, QStringLiteral("t"));
        const auto* pt = lastOf<PointEntity>(d);
        CHECK(pt && near(pt->elevation, 88.25));
        const auto od = pt ? objectData(*pt) : std::nullopt;
        CHECK(od && od->table == QLatin1String("Lotes") && od->values.size() == 3 && od->values[0].second == QLatin1String("PV-1"));
        // Os atributos vão e voltam no DXF.
        DxfDrawing dx;
        QString err;
        CHECK(readDxfData(writeDxfData(d), dx, &err));
        int withData = 0;
        for (const auto& e : dx.entities)
            if (const auto o = objectData(*e); o && !o->values.empty())
                ++withData;
        CHECK(withData == 5);
        // Exporta e lê de novo cada formato.
        for (const char* ext : {"shp", "gpkg", "geojson", "kml", "kmz"}) {
            const bool degrees = ext[0] == 'k' || QByteArray(ext) == "geojson";
            ExportOptions eo;
            eo.source = utm;
            eo.target = degrees ? Crs::wgs84().cs : utm;
            FeatureSet out = fromDrawing(d, eo);
            out.name = QStringLiteral("saida");
            CHECK(out.features.size() == 3 && out.count(Geometry::Polygon) == 1);
            QStringList files;
            CHECK(writeVector(dir + QStringLiteral("/saida.") + QLatin1String(ext), out, &files, &err));
            std::vector<FeatureSet> back;
            for (const QString& f : files)
                CHECK(readVector(f, back, &err));
            int points = 0, lines = 0, polygons = 0;
            for (const FeatureSet& s : back) {
                CHECK(s.crs.known() && s.crs.cs.projection == (degrees ? geo::Projection::Geographic : geo::Projection::Utm));
                points += s.count(Geometry::Point);
                lines += s.count(Geometry::Line);
                polygons += s.count(Geometry::Polygon);
                for (const Feature& f : s.features) {
                    const WorldPoint p = toDrawing(s.crs, utm, {f.parts[0].points[0].x, f.parts[0].points[0].y});
                    CHECK(p.x > x - 0.01 && p.x < x + 101 && p.y > y - 0.01 && p.y < y + 101);
                    if (f.geometry == Geometry::Point)
                        CHECK(std::hypot(p.x - x - 1, p.y - y - 2) < 0.001 && std::abs(f.parts[0].points[0].z - 88.25) < 1e-6);
                    if (f.geometry == Geometry::Polygon) {
                        CHECK(f.parts.size() == 3 && !f.parts[0].hole && f.parts[1].hole && !f.parts[2].hole);
                        const int name = s.fieldIndex(QStringLiteral("NOME")) >= 0 ? s.fieldIndex(QStringLiteral("NOME")) : s.fieldIndex(QStringLiteral("Name"));
                        CHECK(name >= 0 && f.values[size_t(name)] == QStringLiteral("São João"));
                        const int code = s.fieldIndex(QStringLiteral("COD"));
                        CHECK(code >= 0 && f.values[size_t(code)] == QLatin1String("3106200"));
                    }
                }
            }
            CHECK(points == 1 && lines == 1 && polygons == 1);
        }
        // Só linhas: o polígono sai como linha fechada. Por layer: nada fora do filtro.
        ExportOptions onlyLines;
        onlyLines.points = onlyLines.polygons = false;
        CHECK(fromDrawing(d, onlyLines).count(Geometry::Line) == 2);
        onlyLines.layers = QStringLiteral("OUTRO*");
        CHECK(fromDrawing(d, onlyLines).features.empty());
        // Texto enorme não passa do limite de dados do AutoCAD, e a marca de matriz fica.
        PointEntity big({0, 0});
        big.xinfo = QStringLiteral("PK=5");
        QString noise;
        for (int i = 0; i < 60000; ++i)
            noise += QChar(ushort(33 + (i * 7919 + i / 7) % 90));
        setObjectData(big, {QStringLiteral("T"), {{{QStringLiteral("D"), Field::Type::Text}, noise}}});
        CHECK(big.xinfo.size() < 16000 && big.xinfo.endsWith(QLatin1String(";PK=5")) && objectData(big));

        // GeoTIFF mínimo (4 x 2, sem compressão, SIRGAS 2000 / UTM 23S, pixel de 0,5 m).
        QByteArray tif("II\x2a\0\x08\0\0\0", 8);
        auto u16 = [&](int v) { tif += char(v & 255); tif += char(v >> 8); };
        auto u32 = [&](quint32 v) { u16(int(v & 0xFFFF)); u16(int(v >> 16)); };
        const int tags = 13, extra = 8 + 2 + tags * 12 + 4;
        u16(tags);
        auto tag = [&](int id, int type, quint32 count, quint32 value) { u16(id); u16(type); u32(count); u32(value); };
        tag(256, 3, 1, 4);
        tag(257, 3, 1, 2);
        tag(258, 3, 3, quint32(extra));
        tag(259, 3, 1, 1);
        tag(262, 3, 1, 2);
        tag(273, 4, 1, quint32(extra + 6 + 24 + 48 + 32));
        tag(277, 3, 1, 3);
        tag(278, 3, 1, 2);
        tag(279, 4, 1, 24);
        tag(284, 3, 1, 1);
        tag(33550, 12, 3, quint32(extra + 6));
        tag(33922, 12, 6, quint32(extra + 30));
        tag(34735, 3, 16, quint32(extra + 78));
        u32(0);
        for (int i = 0; i < 3; ++i)
            u16(8);
        for (double v : {0.5, 0.5, 0.0, 0.0, 0.0, 0.0, x, y + 1, 0.0})
            tif.append(reinterpret_cast<const char*>(&v), 8);
        for (int v : {1, 1, 0, 3, 1024, 0, 1, 1, 1025, 0, 1, 1, 3072, 0, 1, 31983})
            u16(v);
        for (int i = 0; i < 8; ++i) {
            tif += char(i * 10);
            tif += char(200);
            tif += char(7);
        }
        const QString tiff = dir + QStringLiteral("/orto.tif");
        QFile tf(tiff);
        CHECK(tf.open(QIODevice::WriteOnly) && tf.write(tif) == tif.size());
        tf.close();
        RasterInfo ri;
        CHECK(readRasterInfo(tiff, ri, &err) && ri.georeferenced && ri.crs.name() == utm.name() && ri.size == QSize(4, 2));
        const Placement pl = place(ri, utm);
        CHECK(near(pl.origin.x, x) && near(pl.origin.y, y) && near(pl.u.x, 2) && near(pl.v.y, 1) && pl.error < 1e-6);
        const QImage pix = readTiff(tiff, 8192, nullptr, &err);
        CHECK(pix.size() == QSize(4, 2) && pix.pixel(2, 1) == qRgb(60, 200, 7));
        // Um pedaço da imagem, com todos os pixels.
        QRectF part(0.5, 0.5, 0.5, 0.5);
        const QImage piece = readImagePart(tiff, part, 4);
        CHECK(piece.size() == QSize(2, 1) && piece.pixel(0, 0) == pix.pixel(2, 1) && piece.pixel(1, 0) == pix.pixel(3, 1));
        CHECK(part == QRectF(0.5, 0.5, 0.5, 0.5));
        // Imagem maior que a da memória (8192): a impressão usa o detalhe do arquivo.
        QImage wide(20000, 100, QImage::Format_RGB32);
        wide.fill(Qt::white);
        for (int py = 0; py < 100; ++py)
            wide.setPixel(10003, py, qRgb(255, 0, 0));
        const QString widePath = dir + QStringLiteral("/larga.png");
        CHECK(wide.save(widePath));
        Document wd;
        auto we = std::make_shared<ImageEntity>(widePath, WorldPoint{0, 0}, WorldPoint{20000, 0}, WorldPoint{0, 100});
        we->showFrame = false;
        wd.addEntities({we}, QStringLiteral("x"));
        PlotJob job;
        job.pageWidth = 20;
        job.pageHeight = 10;
        job.toPage.tx = -9994; // 1 pixel = 1 mm: na folha, de 9994 a 10014
        const QImage printed = plotPreview(wd, job, 200);
        const QColor redLine = printed.pixelColor(95, 50), beside = printed.pixelColor(115, 50);
        CHECK(redLine.red() > 240 && redLine.green() < 40);
        CHECK(beside.green() > 240);
        QDir(dir).removeRecursively();
    }

    // ---- Padrão de layers (IM-...)
    {
        namespace ls = layerstd;
        std::set<QString> unique;
        for (const Layer& l : ls::layers()) {
            CHECK(l.name.startsWith(ls::kPrefix) && !l.description.isEmpty() && l.color.kind == Color::Kind::Index);
            const std::vector<int>& lw = standardLineweights();
            CHECK(std::find(lw.begin(), lw.end(), l.lineweight) != lw.end());
            unique.insert(l.name.toUpper());
        }
        CHECK(unique.size() == ls::layers().size());
        // Todo layer que os estilos Standard usam está no padrão.
        for (const civilstyle::KindDef& k : civilstyle::kinds())
            for (const civilstyle::ComponentDef& c : k.components)
                CHECK(ls::find(c.layer));
        civildesign::Alignment a;
        a.name = QStringLiteral("Eixo L");
        a.elems = civildesign::fromPIs({{0, 0}, {100, 0}, {200, 80}}, {0, 50, 0});
        const QString file = QStringLiteral("Alignment - Eixo L.xml");
        const QByteArray ax = civildesign::alignmentXml(a);
        auto uses = [](const std::vector<EntityPtr>& list, const QString& name) {
            bool found = false;
            for (const EntityPtr& e : list)
                ls::forEachLayer(*e, [&](const QString& n) { found = found || n == name; });
            return found;
        };
        auto all = [](const Document& d) {
            std::vector<EntityPtr> v;
            for (const auto& [id, e] : d.entities())
                v.push_back(e);
            return v;
        };
        QUndoStack us;
        Document d(&us);
        DocTables t = d.tables();
        CHECK(ls::addAll(t.layers) == int(ls::layers().size()) && ls::addAll(t.layers) == 0);
        t.civil[file] = ax;
        d.load(t, landxml::entities(file, ax, &t.civil), 1.0);
        CHECK(uses(all(d), QStringLiteral("IM-ROAD")) && uses(all(d), QStringLiteral("IM-ROAD-TEXT")));
        // Em uso (mesmo só por uma parte do objeto): não é apagado. Livre: pode apagar, e não volta à toa.
        CHECK(d.isLayerUsed(QStringLiteral("IM-ROAD-TEXT")) && !d.isLayerUsed(QStringLiteral("IM-SIGN-VERT")));
        d.purge();
        CHECK(d.layer(QStringLiteral("IM-ROAD")) && d.layer(QStringLiteral("IM-ROAD-TEXT")) && !d.layer(QStringLiteral("IM-SIGN-VERT")));
        std::vector<Layer> left = d.layers();
        CHECK(ls::addMissing(left, landxml::entities(file, ax, &d.civilData()), &d.civilData()) == 0);
        std::vector<Layer> none = {Layer{}};
        none[0].name = QStringLiteral("0");
        const int added = ls::addMissing(none, landxml::entities(file, ax));
        CHECK(added > 0 && added < 5);
        // Renomear: o objeto e o que for refeito depois seguem o nome novo; desfazer volta.
        QString error;
        CHECK(d.renameNamed(Document::NamedKind::Layer, QStringLiteral("IM-ROAD"), QStringLiteral("EIXO"), QStringLiteral("x"), &error));
        CHECK(uses(all(d), QStringLiteral("EIXO")) && !uses(all(d), QStringLiteral("IM-ROAD")));
        CHECK(!uses(landxml::entities(file, ax, &d.civilData()), QStringLiteral("IM-ROAD")));
        CHECK(civilstyle::find(&d.civilData(), QStringLiteral("Alignment"), civilstyle::kStandard).component(QStringLiteral("line"))->props.layer == QStringLiteral("EIXO"));
        CHECK(d.renameNamed(Document::NamedKind::Layer, QStringLiteral("EIXO"), QStringLiteral("Eixo 2"), QStringLiteral("x"), &error));
        CHECK(uses(landxml::entities(file, ax, &d.civilData()), QStringLiteral("Eixo 2")));
        // Salvar e abrir mantém o nome escolhido.
        const QString path = QDir::temp().filePath(QStringLiteral("infomodel_layers.im3d"));
        CHECK(im3d::writeFile(path, d, QString(), &error));
        DxfDrawing back;
        CHECK(im3d::readFile(path, back, nullptr, &error) && uses(back.entities, QStringLiteral("Eixo 2")) && !uses(back.entities, QStringLiteral("IM-ROAD")));
        CHECK(back.tables.layers.size() == d.layers().size());
        d.undoStack()->undo();
        d.undoStack()->undo();
        CHECK(!d.civilData().count(ls::kFile) && uses(landxml::entities(file, ax, &d.civilData()), QStringLiteral("IM-ROAD")) && uses(all(d), QStringLiteral("IM-ROAD")));
        // Desenho de antes do padrão: continua nos layers C- dele, sem ganhar os novos.
        std::vector<Layer> old = {none[0]};
        for (const char* n : {"C-ROAD", "C-ROAD-TEXT"}) {
            Layer l;
            l.name = QString::fromLatin1(n);
            old.push_back(l);
        }
        std::map<QString, QByteArray> civil = {{file, ax}};
        ls::keepOldNames(old, civil);
        const auto oldEnts = landxml::entities(file, ax, &civil);
        CHECK(uses(oldEnts, QStringLiteral("C-ROAD")) && uses(oldEnts, QStringLiteral("C-ROAD-TEXT")) && !uses(oldEnts, QStringLiteral("IM-ROAD")));
        CHECK(ls::addMissing(old, oldEnts, &civil) == 0);
        // Sem dados de civil, a tabela de nomes não conta como civil.
        CHECK(ls::hasCivil(civil) && !ls::hasCivil({{ls::kFile, QByteArray()}}));
        CHECK(!landxml::merge({ax, civil[ls::kFile]}).contains("InfoModelLayers"));
    }

    // ---- Linked Data: publicar, referenciar, proteger e sincronizar pela pasta do projeto.
    {
        using namespace linkeddata;
        const QString dir = QDir::tempPath() + QStringLiteral("/linkeddata_teste");
        QDir(dir).removeRecursively();
        QDir().mkpath(dir + QStringLiteral("/desenhos"));
        QString err;
        CHECK(!isProject(dir));
        CHECK(createProject(dir, &err) && isProject(dir));
        CHECK(QFileInfo(dir + QStringLiteral("/_LinkedData/Pressure Networks")).isDir() && QFileInfo(dir + QStringLiteral("/_LinkedData/View Frame Groups")).isDir());
        CHECK(projectRoot(dir + QStringLiteral("/_LinkedData/")) == dir);
        CHECK(!createProject(dir + QStringLiteral("/nada"), &err));

        // Ana faz a superfície e o alinhamento com o greide.
        const QString surfFile = QStringLiteral("Surface - TN.xml"), alFile = QStringLiteral("Alignment - Eixo.xml");
        auto surface = [](double z) {
            return civildesign::surfaceXml(civildesign::buildSurface(QStringLiteral("TN"), {{0, 0, z}, {100, 0, z}, {100, 100, z + 5}, {0, 100, z}}, 0));
        };
        civildesign::Alignment axis;
        axis.name = QStringLiteral("Eixo");
        axis.elems = civildesign::fromPIs({{0, 0}, {100, 50}}, {0, 0});
        const QByteArray plain = civildesign::alignmentXml(axis);
        const QByteArray graded = civildesign::withDesignProfile(plain, QStringLiteral("Greide"), {{0, 10, 0}, {100, 12, 0}});
        Civil ana{{surfFile, surface(10)}, {alFile, graded}};
        for (auto& [f, x] : ana)
            CHECK(!landxml::entities(f, x).empty());
        Index ia = load(ana);
        ia.project = dir;
        ia.publications = {{QStringLiteral("id-s"), surfFile}, {QStringLiteral("id-a"), alFile}};
        ana[kFile] = save(ia);
        CHECK(landxml::entities(kFile, ana[kFile], &ana).empty());
        CHECK(load(ana).drawingId == ia.drawingId && load(ana).publications.size() == 2 && load(ana).project == dir);
        const QString anaPath = dir + QStringLiteral("/desenhos/ana.im3d");
        QFile af(anaPath);
        CHECK(af.open(QIODevice::WriteOnly));
        af.close();
        PublishContext ctx{dir, anaPath, QStringLiteral("Ana > QA?>"), QString(), {}, {}};
        CHECK(publish(ana, ia, ctx).created.isEmpty()); // só cria com Create Linked Data
        ctx.create = {QStringLiteral("id-s"), QStringLiteral("id-a")};
        CHECK(publish(ana, ia, ctx).created.size() == 2);
        ctx.create.clear();
        const PublishReport idle = publish(ana, ia, ctx); // salvou sem mudar
        CHECK(idle.updated.isEmpty() && idle.created.isEmpty() && idle.errors.isEmpty());
        std::vector<Shortcut> list = scan(dir);
        CHECK(list.size() == 2 && find(list, QStringLiteral("id-s"))->rev == 1 && find(list, QStringLiteral("id-s"))->user == QStringLiteral("Ana > QA?>"));
        CHECK(isSource(list[0], dir, anaPath) && !isSource(list[0], dir, dir + QStringLiteral("/desenhos/bia.im3d")));

        // Bia referencia os dois, troca o estilo e faz um greide dela.
        Shortcut sc;
        QByteArray xml;
        CHECK(read(find(list, QStringLiteral("id-a"))->path, sc, &xml, &err) && sc.name == QStringLiteral("Eixo"));
        CHECK(fingerprint(xml) == fingerprint(graded) && fingerprint(xml) == sc.hash);
        Index ib = load({});
        ib.references = {{sc.id, sc.item, sc.rev, sc.hash, profileNames(xml)}};
        Civil bia{{sc.item, xml}, {kFile, save(ib)}};
        CHECK(load(bia).references[0].profiles == QStringList{QStringLiteral("Greide")});
        civilstyle::ObjectStyle os;
        os.style = QStringLiteral("Meu estilo");
        Civil ch{{alFile, civilstyle::withObjectStyle(xml, os)}};
        CHECK(guard(bia, ch).isEmpty());
        ch = {{alFile, civildesign::withDesignProfile(ch[alFile], QStringLiteral("Greide Bia"), {{0, 11, 0}, {100, 11, 0}})}};
        CHECK(guard(bia, ch).isEmpty());
        bia[alFile] = ch[alFile];
        ch = {{alFile, civildesign::withDesignProfile(bia[alFile], QStringLiteral("Greide"), {{0, 99, 0}, {100, 99, 0}})}};
        CHECK(guard(bia, ch) == QStringList{QStringLiteral("Eixo")}); // o greide da Ana não
        civildesign::Alignment other = axis;
        other.staStart = 500;
        ch = {{alFile, civildesign::alignmentXml(other, bia[alFile])}};
        CHECK(guard(bia, ch).size() == 1);
        other.name = QStringLiteral("Outro");
        ch = {{alFile, QByteArray()}, {QStringLiteral("Alignment - Outro.xml"), civildesign::alignmentXml(other)}};
        CHECK(guard(bia, ch).size() == 1); // nem mudar o nome
        ch = {{alFile, QByteArray()}};
        CHECK(guard(bia, ch).isEmpty() && load(ch).references.empty()); // tirar do desenho pode

        // Ana muda o eixo e o greide e salva; Bia sincroniza e fica com o estilo e o greide dela.
        axis.elems = civildesign::fromPIs({{0, 0}, {200, 50}}, {0, 0});
        ana[alFile] = civildesign::withDesignProfile(civildesign::alignmentXml(axis), QStringLiteral("Greide"), {{0, 20, 0}, {200, 22, 0}});
        CHECK(publish(ana, ia, ctx).updated == QStringList{QStringLiteral("Eixo")});
        list = scan(dir, list);
        const Shortcut* a2 = find(list, QStringLiteral("id-a"));
        CHECK(a2 && a2->rev == 2 && a2->hash != ib.references[0].hash);
        CHECK(read(a2->path, sc, &xml, &err));
        const QByteArray synced = merged(bia[alFile], xml, ib.references[0]);
        civildesign::Alignment got;
        CHECK(civildesign::alignmentOf(synced, got) && near(got.length(), axis.length(), 1e-3));
        const civildesign::Profiles pr = civildesign::profilesOf(synced);
        CHECK(pr.design.size() == 2 && near(pr.design.at(QStringLiteral("Greide"))[0].z, 20) && near(pr.design.at(QStringLiteral("Greide Bia"))[0].z, 11));
        CHECK(civilstyle::objectStyle(synced).style == QStringLiteral("Meu estilo"));
        // Perfil com o mesmo nome nos dois lados: o da Bia ganha outro nome.
        Reference bare = ib.references[0];
        bare.profiles.clear();
        QStringList renamed;
        CHECK(civildesign::profilesOf(merged(graded, xml, bare, &renamed)).design.size() == 2 && renamed.size() == 1);

        // Uma cópia do desenho não publica por cima do original; se o original sumiu, assume.
        ana[surfFile] = surface(30);
        PublishContext copy = ctx;
        copy.drawingPath = dir + QStringLiteral("/desenhos/ana rev02.im3d");
        CHECK(publish(ana, ia, copy).foreign.size() == 2);
        CHECK(find(scan(dir), QStringLiteral("id-s"))->rev == 1);
        QFile::rename(anaPath, dir + QStringLiteral("/desenhos/mudou.im3d"));
        CHECK(publish(ana, ia, copy).updated.size() == 2);
        CHECK(isSource(*find(scan(dir), QStringLiteral("id-s")), dir, copy.drawingPath));

        // Mudou de nome no desenho: continua o mesmo objeto, com o arquivo novo.
        const QString newFile = QStringLiteral("Surface - Terreno.xml");
        ch = {{surfFile, QByteArray()}, {newFile, surface(30).replace("\"TN\"", "\"Terreno\"")}};
        CHECK(guard(ana, ch).isEmpty() && ch.count(kFile));
        ana.erase(surfFile);
        for (const auto& [f, x] : ch)
            if (!x.isEmpty())
                ana[f] = x;
        CHECK(publish(ana, load(ana), copy).updated == QStringList{QStringLiteral("Terreno")});
        list = scan(dir);
        CHECK(list.size() == 2 && find(list, QStringLiteral("id-s"))->item == newFile);
        // Outro desenho com um objeto de mesmo nome não passa por cima.
        CHECK(conflict(list, QStringLiteral("Surface"), newFile, QStringLiteral("x")) != nullptr);
        Index ic = load({});
        ic.publications = {{QStringLiteral("id-c"), newFile}};
        PublishContext cc{dir, dir + QStringLiteral("/desenhos/c.im3d"), QStringLiteral("C"), QString(), {QStringLiteral("id-c")}, {}};
        CHECK(publish({{newFile, surface(1)}}, ic, cc).errors.size() == 1);
        // Apagado no original: marcado, mas o arquivo continua para quem usa.
        ana.erase(newFile);
        CHECK(publish(ana, load(ana), copy).missing.size() == 1);
        CHECK(find(scan(dir), QStringLiteral("id-s"))->missing && read(find(scan(dir), QStringLiteral("id-s"))->path, sc, &xml, &err));
        QDir(dir).removeRecursively();
    }

    std::printf(g_failures ? "%d FALHA(S)\n" : "Todos os testes passaram.\n", g_failures);
    return g_failures ? 1 : 0;
}
