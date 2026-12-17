"""Gera/atualiza translations/approads_pt_BR.ts.

Os textos do programa são escritos em inglês (idioma padrão). Este script
roda o lupdate do Qt para coletar os textos e preenche a tradução em
português a partir da tabela PT abaixo.

Uso: python translations/make_translations.py C:/Qt/6.8.3/msvc2022_64/bin
"""
import pathlib
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
TS = ROOT / "translations" / "approads_pt_BR.ts"

# Inglês -> português
PT = {
    # Barra de status e modos
    "GRID": "GRADE", "SNAP": "SNAP", "ORTHO": "ORTO", "OSNAP": "OSNAP",
    "Grid": "Grade", "Grid snap": "Snap na grade", "Ortho": "Orto", "Object snap": "Snap de objeto",
    "<%1 on>": "<%1 ligado>", "<%1 off>": "<%1 desligado>",
    "N/E coordinates on grid": "Coordenadas N/E na grade",
    "E: %1   N: %2": "E: %1   N: %2",
    "1 pixel = %1 m": "1 pixel = %1 m",
    "%n object(s) selected": ("%n objeto selecionado", "%n objetos selecionados"),
    "Snap spacing: %1 m": "Espaçamento do snap: %1 m",
    # Menus
    "&File": "&Arquivo", "E&xit": "&Sair", "&Edit": "&Editar",
    "Undo\tCtrl+Z": "Desfazer\tCtrl+Z", "Redo\tCtrl+Y": "Refazer\tCtrl+Y",
    "Clear selection\tEsc": "Limpar seleção\tEsc",
    "&View": "E&xibir", "Zoom in": "Aproximar", "Zoom out": "Afastar",
    "Zoom extents (Z E)": "Zoom em tudo (Z E)", "Initial view": "Vista inicial", "Pan (P)": "Mover a vista (P)",
    "&Draw": "&Desenho", "Point (PO)": "Ponto (PO)", "Line (L)": "Linha (L)", "Polyline (PL)": "Polilinha (PL)",
    "Rectangle (REC)": "Retângulo (REC)", "Polygon (POL)": "Polígono (POL)", "Arc, 3 points (A)": "Arco por 3 pontos (A)",
    "Circle (C)": "Círculo (C)", "Text (T)": "Texto (T)",
    "&Modify": "&Modificar", "Move (M)": "Mover (M)", "Copy (CO)": "Copiar (CO)", "Rotate (RO)": "Girar (RO)",
    "Mirror (MI)": "Espelhar (MI)", "Scale (SC)": "Escala (SC)", "Erase (E / Delete)": "Apagar (E / Delete)",
    "&Tools": "&Ferramentas", "Distance (DI)": "Distância (DI)",
    "Language / Idioma": "Idioma / Language",
    "&Help": "A&juda", "Commands": "Comandos", "About AppRoads": "Sobre o AppRoads",
    "AppRoads %1\nDesign of highways, streets and infrastructure.":
        "AppRoads %1\nProjeto de rodovias, ruas e infraestrutura.",
    "The new language will be used after AppRoads restarts.\nRestart now?\n\n"
    "O novo idioma será usado depois de reiniciar o AppRoads.\nReiniciar agora?":
        "O novo idioma será usado depois de reiniciar o AppRoads.\nReiniciar agora?\n\n"
        "The new language will be used after AppRoads restarts.\nRestart now?",
    # Linha de comando
    "AppRoads %1 — type HELP to list the commands.": "AppRoads %1 — digite AJUDA para ver os comandos.",
    "Command:": "Comando:", "Command: %1": "Comando: %1",
    "Type a command (HELP for the list)": "Digite um comando (AJUDA para ver a lista)",
    "Unknown command: %1. Type HELP.": "Comando desconhecido: %1. Digite AJUDA.",
    "Unknown ZOOM option. Use ZOOM E, ZOOM I, ZOOM + or ZOOM -.":
        "Opção de ZOOM não reconhecida. Use ZOOM E, ZOOM I, ZOOM + ou ZOOM -.",
    "View centered at E %1, N %2.": "Vista centralizada em E %1, N %2.",
    "Usage: GOTO E,N   (example: GOTO 712345.5,7456789.25)": "Use: IR E,N   (exemplo: IR 712345.5,7456789.25)",
    "Nothing to undo.": "Nada para desfazer.", "Nothing to redo.": "Nada para refazer.",
    "Undo: %1": "Desfeito: %1", "Redo: %1": "Refeito: %1",
    "Could not open the script: %1": "Não foi possível abrir o script: %1",
    # Ajuda
    "DRAW:  POINT (PO)  LINE (L)  PLINE (PL)  RECTANG (REC)  POLYGON (POL)  ARC (A)  CIRCLE (C)  TEXT (T)":
        "DESENHO:  PONTO (PO)  LINHA (L)  POLILINHA (PL)  RETANGULO (REC)  POLIGONO (POL)  ARCO (A)  CIRCULO (C)  TEXTO (T)",
    "MODIFY:  MOVE (M)  COPY (CO)  ROTATE (RO)  MIRROR (MI)  SCALE (SC)  ERASE (E or Delete)":
        "MODIFICAR:  MOVER (M)  COPIAR (CO)  GIRAR (RO)  ESPELHAR (MI)  ESCALA (SC)  APAGAR (E ou Delete)",
    "INQUIRY:  DIST (DI)      EDIT:  UNDO (U or Ctrl+Z)  REDO (Ctrl+Y)   Esc = cancel / clear selection":
        "CONSULTA:  DIST (DI)      EDITAR:  DESFAZER (U ou Ctrl+Z)  REFAZER (Ctrl+Y)   Esc = cancelar / limpar seleção",
    "VIEW:  ZOOM E (extents)  ZOOM +  ZOOM -  ZOOM I (initial)  PAN (P)  GOTO E,N":
        "VISTA:  ZOOM E (tudo)  ZOOM +  ZOOM -  ZOOM I (inicial)  PAN (P)  IR E,N",
    "MODES:  GRID (F7)  ORTHO (F8)  SNAP [spacing] (F9)  OSNAP (F3)":
        "MODOS:  GRADE (F7)  ORTO (F8)  SNAP [espaçamento] (F9)  OSNAP (F3)",
    "Points: click on screen or type E,N  (absolute)   @dE,dN  (relative)   @distance<angle  (polar).":
        "Pontos: clique na tela ou digite E,N  (absoluto)   @dE,dN  (relativo)   @distância<ângulo  (polar).",
    "Enter or right click = finish. Mouse wheel = zoom; drag with middle button = pan;"
    " double click middle button = zoom extents.":
        "Enter ou botão direito = terminar. Roda do mouse = zoom; arrastar com o botão do meio = mover a vista;"
        " duplo clique no botão do meio = zoom em tudo.",
    "Selection: click an object, or drag a window (left to right: only what is fully inside;"
    " right to left: everything it touches). Shift + click removes from the selection.":
        "Seleção: clique no objeto, ou arraste uma janela (esquerda→direita: só o que estiver dentro;"
        " direita→esquerda: tudo que tocar). Shift + clique tira da seleção.",
    "Portuguese command names also work (LINHA, CIRCULO, MOVER...).":
        "Os nomes em inglês também funcionam (LINE, CIRCLE, MOVE...).",
    # Comandos (prompts)
    "*Cancel*": "*Cancelado*",
    "Select objects (click or window) and press Enter:": "Selecione os objetos (clique ou janela) e tecle Enter:",
    "Select with the mouse and press Enter to continue.": "Selecione com o mouse e tecle Enter para continuar.",
    "Nothing selected.": "Nada selecionado.",
    "Specify point or type E,N (Enter = finish):": "Clique o ponto ou digite E,N (Enter = terminar):",
    "Specify first point:": "Primeiro ponto:",
    "Specify next point or [Close] (Enter = finish):": "Próximo ponto ou [F = fechar] (Enter = terminar):",
    "Specify next point or [Close/Undo] (Enter = finish):":
        "Próximo ponto ou [F = fechar / D = desfazer ponto] (Enter = terminar):",
    "Specify center point for circle:": "Centro do círculo:",
    "Specify radius (number or click a point):": "Raio (número ou clique um ponto):",
    "Specify start point of arc:": "Ponto inicial do arco:",
    "Specify second point of arc (it passes through it):": "Segundo ponto (por onde o arco passa):",
    "Specify end point of arc:": "Ponto final do arco:",
    "The three points are aligned. Choose another end point.": "Os três pontos estão alinhados. Escolha outro ponto final.",
    "Specify start point of text:": "Ponto de inserção do texto:",
    "Specify height <%1> (number, click or Enter):": "Altura do texto <%1> (número, clique ou Enter):",
    "Specify rotation angle in degrees <%1> (number, click or Enter):":
        "Ângulo em graus <%1> (número, clique ou Enter):",
    "Enter text:": "Digite o texto:",
    "Specify first corner point:": "Primeiro canto:",
    "Specify other corner point (or @width,height):": "Canto oposto (ou @largura,altura):",
    "Enter number of sides <%1>:": "Número de lados <%1>:",
    "Specify center of polygon:": "Centro do polígono:",
    "Enter an option [Inscribed in circle/Circumscribed about circle] <%1>:":
        "[I]nscrito no círculo ou [C]ircunscrito <%1>:",
    "Specify radius of circle (number or click a point):": "Raio do círculo (número ou clique um ponto):",
    "Use 3 to 1024 sides.": "Use de 3 a 1024 lados.",
    "Specify base point:": "Ponto base:",
    "Specify second point:": "Ponto de destino:",
    "Specify second point (Enter = finish):": "Ponto de destino (Enter = terminar):",
    "Specify base point (center of rotation):": "Ponto base (centro do giro):",
    "Specify rotation angle in degrees, counterclockwise (or click a point):":
        "Ângulo em graus, anti-horário (ou clique um ponto):",
    "Specify first point of mirror line:": "Primeiro ponto da linha de espelho:",
    "Specify second point of mirror line:": "Segundo ponto da linha de espelho:",
    "Erase source objects? [Yes/No] <N>:": "Apagar os objetos originais? [S/N] <N>:",
    "Specify scale factor (e.g. 2 or 0.5):": "Fator de escala (ex.: 2 ou 0.5):",
    "Specify first point (DIST):": "Primeiro ponto:",
    "Specify second point (DIST):": "Segundo ponto:",
    "Drag with the left button to pan. Esc or Enter to exit.":
        "Arraste com o botão esquerdo para mover a vista. Esc ou Enter para sair.",
    "The radius must be greater than zero.": "O raio precisa ser maior que zero.",
    "The height must be greater than zero.": "A altura precisa ser maior que zero.",
    "The factor must be greater than zero.": "O fator precisa ser maior que zero.",
    "Invalid input: %1": "Entrada não reconhecida: %1",
    "%n object(s) erased.": ("%n objeto apagado.", "%n objetos apagados."),
    "Rotated %1°.": "Girado %1°.",
    "Scale factor applied: %1.": "Escala aplicada: fator %1.",
    "Distance = %1 m   Angle = %2°   Azimuth = %3°": "Distância = %1 m   Ângulo = %2°   Azimute = %3°",
    "ΔE = %1 m   ΔN = %2 m": "ΔE = %1 m   ΔN = %2 m",
    # Nomes de desfazer
    "Point": "Ponto", "Line": "Linha", "Polyline": "Polilinha", "Circle": "Círculo", "Arc": "Arco",
    "Text": "Texto", "Rectangle": "Retângulo", "Polygon": "Polígono", "Move": "Mover", "Copy": "Copiar",
    "Rotate": "Girar", "Erase": "Apagar", "Mirror": "Espelhar", "Scale": "Escala",
    # Snaps
    "Endpoint": "Extremidade", "Midpoint": "Meio", "Center": "Centro", "Quadrant": "Quadrante",
    "Intersection": "Interseção", "Perpendicular": "Perpendicular", "Node": "Ponto",
}


def main():
    qt_bin = pathlib.Path(sys.argv[1])
    sources = [str(p) for p in (ROOT / "src").glob("*.cpp")]
    subprocess.run([str(qt_bin / "lupdate.exe"), "-no-obsolete", "-locations", "none",
                    *sources, "-ts", str(TS)], check=True)

    tree = ET.parse(TS)
    root = tree.getroot()
    root.set("language", "pt_BR")
    missing = []
    for msg in root.iter("message"):
        source = msg.findtext("source")
        tr = msg.find("translation")
        value = PT.get(source)
        if value is None:
            missing.append(source)
            continue
        tr.attrib.pop("type", None)
        for child in list(tr):
            tr.remove(child)
        if msg.get("numerus") == "yes":
            forms = value if isinstance(value, tuple) else (value, value)
            tr.text = None
            for form in forms:
                ET.SubElement(tr, "numerusform").text = form
        else:
            tr.text = value
    tree.write(TS, encoding="utf-8", xml_declaration=True)
    if missing:
        print("SEM TRADUÇÃO:")
        for m in missing:
            print("  ", repr(m))
        sys.exit(1)
    print("Traduções OK:", TS)


if __name__ == "__main__":
    main()
