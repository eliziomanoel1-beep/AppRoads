// Teste automÃ¡tico dos comandos de desenho e ediÃ§Ã£o (sem janela).
// Rode: build\tools_test.exe  (sai com cÃ³digo 0 se tudo passar)

#include "../src/Document.h"
#include "../src/ToolManager.h"

#include <QGuiApplication>
#include <QUndoStack>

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

    std::printf(g_failures ? "%d FALHA(S)\n" : "Todos os testes passaram.\n", g_failures);
    return g_failures ? 1 : 0;
}
