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
    "Endpoint": "Extremidade", "Midpoint": "Ponto médio", "Center": "Centro", "Quadrant": "Quadrante",
    "Intersection": "Interseção", "Perpendicular": "Perpendicular", "Node": "Nó",
}


# Entrega 3: layers, propriedades, blocos e faixa de ferramentas
PT.update({
    # Tipos de objeto e cores
    "Point": "Ponto", "Line": "Linha", "Polyline": "Polilinha", "Circle": "Círculo", "Arc": "Arco", "Text": "Texto",
    "Attribute Definition": "Definição de atributo", "Block Reference": "Inserção de bloco",
    "Red": "Vermelho", "Yellow": "Amarelo", "Green": "Verde", "Cyan": "Ciano", "Blue": "Azul",
    "Magenta": "Magenta", "White": "Branco", "Color %1": "Cor %1", "Default": "Padrão",
    "Select Color": "Selecionar cor", "AutoCAD Color Index (ACI):": "Índice de cores do AutoCAD (ACI):",
    "True Color...": "Cor verdadeira...", "True Color": "Cor verdadeira", "Purge": "Limpar",
    "N": "N", "E": "L", "S": "S", "W": "O", "Insertion": "Inserção",
    # Gerenciador de layers
    "Layer Properties Manager": "Gerenciador de propriedades de layers", "New Layer": "Novo layer",
    "Delete Layer": "Apagar layer", "Set Current": "Tornar atual", "Status": "Status", "Name": "Nome",
    "On": "Ligado", "Freeze": "Congelar", "Lock": "Travar", "Plot": "Plotar", "Color": "Cor",
    "Linetype": "Tipo de linha", "Lineweight": "Espessura", "Description": "Descrição",
    "Double click to make this layer current": "Clique duas vezes para tornar este layer o atual",
    "Click to choose the color": "Clique para escolher a cor",
    "Current layer: %1     %n layer(s)": ("Layer atual: %1     %n layer", "Layer atual: %1     %n layers"),
    "There is already a layer named \"%1\".": "Já existe um layer chamado \"%1\".",
    "Invalid layer name.": "Nome de layer inválido.",
    "The current layer cannot be frozen.": "O layer atual não pode ser congelado.",
    "Layer 0 cannot be deleted.": "O layer 0 não pode ser apagado.",
    "The current layer cannot be deleted.": "O layer atual não pode ser apagado.",
    "The layer has objects (or is used inside blocks).": "O layer tem objetos (ou é usado dentro de blocos).",
    "A frozen layer cannot be made current.": "Um layer congelado não pode ser o atual.",
    "Layer changes": "Alterações de layers",
    "Could not apply: check the layer names.": "Não foi possível aplicar: confira os nomes dos layers.",
    # Janela principal
    "Properties": "Propriedades", "Command Line": "Linha de comando", "&Insert": "&Inserir",
    "Block... (I)": "Bloco... (I)", "Create Block (B)": "Criar bloco (B)",
    "Define Attributes (ATT)": "Definir atributos (ATT)", "F&ormat": "F&ormatar", "Layer... (LA)": "Layer... (LA)",
    "Linetype scale (LTS)...": "Escala do tipo de linha (LTS)...", "Linetype scale": "Escala do tipo de linha",
    "Global linetype scale (LTSCALE):": "Escala global do tipo de linha (LTSCALE):",
    "Explode (X)": "Explodir (X)", "Match Properties (MA)": "Copiar propriedades (MA)",
    "Purge unused blocks and layers (PU)": "Limpar blocos e layers sem uso (PU)",
    "Model": "Model", "Layout1": "Layout1",
    "Layouts (paper sheets for printing) come in a later version.":
        "Os layouts (folhas para impressão) chegam numa próxima versão.",
    "MODIFY:  MOVE (M)  COPY (CO)  ROTATE (RO)  MIRROR (MI)  SCALE (SC)  ERASE (E or Delete)  EXPLODE (X)":
        "MODIFICAR:  MOVER (M)  COPIAR (CO)  GIRAR (RO)  ESPELHAR (MI)  ESCALA (SC)  APAGAR (E ou Delete)  EXPLODIR (X)",
    "BLOCKS:  BLOCK (B)  INSERT (I)  ATTDEF (ATT)      PROPERTIES:  LAYER (LA)  PROPERTIES (PR or Ctrl+1)  MATCHPROP (MA)  LTSCALE (LTS)  PURGE (PU)":
        "BLOCOS:  BLOCO (B)  INSERIR (I)  ATRIBUTO (ATT)      PROPRIEDADES:  LAYER (LA)  PROPRIEDADES (PR ou Ctrl+1)  MA  LTSCALE (LTS)  LIMPAR (PU)",
    "LTSCALE = %1": "LTSCALE = %1", "LTSCALE = %1   (usage: LTSCALE 0.5)": "LTSCALE = %1   (uso: LTSCALE 0.5)",
    "Purged: %1 block(s), %2 layer(s).": "Limpos: %1 bloco(s), %2 layer(s).",
    "Home": "Início", "Draw": "Desenho", "Modify": "Modificar", "Explode": "Explodir", "Undo": "Desfazer",
    "Undo (Ctrl+Z)": "Desfazer (Ctrl+Z)", "Redo": "Refazer", "Redo (Ctrl+Y)": "Refazer (Ctrl+Y)",
    "Annotation": "Anotação", "Distance": "Distância", "Layers": "Layers", "Layer Properties": "Propriedades de layers",
    "Layer Properties Manager (LA)": "Gerenciador de layers (LA)",
    "Current layer. With objects selected, moves them to the chosen layer.":
        "Layer atual. Com objetos selecionados, passa os objetos para o layer escolhido.",
    "Make Current": "Tornar atual", "Make the layer of the selected object current": "Torna atual o layer do objeto selecionado",
    "Current layer: %1": "Layer atual: %1", "Select one object to make its layer current.": "Selecione um objeto para tornar o layer dele o atual.",
    "Opens the Layer Properties Manager": "Abre o gerenciador de layers", "Layer": "Layer", "Block": "Bloco",
    "Insert": "Inserir", "Insert a block (I)": "Inserir um bloco (I)", "Create": "Criar",
    "Create a block from objects (B)": "Criar um bloco com objetos (B)", "Define Attributes": "Definir atributos",
    "Attribute definition (ATT)": "Definição de atributo (ATT)", "Match Properties": "Copiar propriedades",
    "Create Block": "Criar bloco", "Annotate": "Anotar", "Single Line": "Linha única", "View": "Vista",
    "Navigate": "Navegar", "Extents": "Tudo", "Pan": "Pan", "Zoom In": "Aproximar", "Zoom Out": "Afastar",
    "Initial View": "Vista inicial", "Palettes": "Paletas", "Properties (Ctrl+1)": "Propriedades (Ctrl+1)",
    "Display": "Exibir", "Manage": "Gerenciar", "Cleanup": "Limpeza",
    "Remove unused blocks and layers (PU)": "Remove blocos e layers sem uso (PU)", "Settings": "Configurações",
    "Language": "Idioma", "  (off)": "  (desligado)", "  (frozen)": "  (congelado)", "  (locked)": "  (travado)",
    "More Colors...": "Mais cores...", "No blocks defined yet. Use BLOCK to create one.":
        "Ainda não há blocos. Use BLOCO (B) para criar um.", "Block name:": "Nome do bloco:",
    # Painel de propriedades
    "No selection": "Nada selecionado", "All (%1)": "Todos (%1)", "General": "Geral", "Select Color...": "Selecionar cor...",
    "Geometry": "Geometria", "Position X (E)": "Posição X (E)", "Position Y (N)": "Posição Y (N)",
    "Start X (E)": "Início X (E)", "Start Y (N)": "Início Y (N)", "End X (E)": "Fim X (E)", "End Y (N)": "Fim Y (N)",
    "Delta X": "Delta X", "Delta Y": "Delta Y", "Length": "Comprimento", "Angle": "Ângulo", "Vertex": "Vértice",
    "Vertex X (E)": "Vértice X (E)", "Vertex Y (N)": "Vértice Y (N)", "Area": "Área", "Misc": "Outros",
    "Closed": "Fechada", "No": "Não", "Yes": "Sim", "Center X (E)": "Centro X (E)", "Center Y (N)": "Centro Y (N)",
    "Radius": "Raio", "Diameter": "Diâmetro", "Circumference": "Circunferência", "Start angle": "Ângulo inicial",
    "End angle": "Ângulo final", "Total angle": "Ângulo total", "Arc length": "Comprimento do arco",
    "Contents": "Conteúdo", "Height": "Altura", "Rotation": "Rotação", "Attribute": "Atributo", "Tag": "Etiqueta",
    "Prompt": "Pergunta", "Default value": "Valor padrão", "Invisible": "Invisível", "Constant": "Constante",
    "Scale X": "Escala X", "Scale Y": "Escala Y", "Attributes": "Atributos", "Edit attribute": "Editar atributo",
    # Comandos de bloco
    "Enter block name:": "Digite o nome do bloco:",
    "Block \"%1\" already exists. Redefine it? [Yes/No] <N>:": "O bloco \"%1\" já existe. Redefinir? [Sim/Não] <N>:",
    "Specify insertion base point:": "Indique o ponto base de inserção:",
    "Enter block name or [?]:": "Digite o nome do bloco ou [?]:", "Specify insertion point:": "Indique o ponto de inserção:",
    "Enter X scale factor <%1>:": "Fator de escala X <%1>:",
    "Enter Y scale factor <use X scale factor>:": "Fator de escala Y <igual ao X>:", "%1 <%2>:": "%1 <%2>:",
    "Enter attribute tag name (no spaces):": "Digite a etiqueta do atributo (sem espaços):",
    "Enter attribute prompt <%1>:": "Digite a pergunta do atributo <%1>:",
    "Enter default attribute value (Enter = none):": "Digite o valor padrão (Enter = nenhum):",
    "Select destination object(s) (Enter = finish):": "Selecione os objetos de destino (Enter = terminar):",
    "Select source object:": "Selecione o objeto de origem:", "No object found there.": "Nenhum objeto ali.",
    "Source: %1 (layer %2, color %3, linetype %4).": "Origem: %1 (layer %2, cor %3, tipo de linha %4).",
    "%n found": ("%n encontrado", "%n encontrados"),
    "Hatch": "Hachura",
    "Hatch (H)": "Hachura (H)",
    "Enter an option [Extents/Initial/+/-] <Extents>:": "Digite uma opção [E = Extensão/I = Inicial/+/-] <Extensão>:",
    "Specify snap spacing or [ON/OFF] <toggle>:": "Digite o espaçamento do snap ou Enter para ligar/desligar:",
    "Enter the point to center the view (E,N):": "Digite o ponto para centralizar a vista (E,N):",
    "Enter new linetype scale factor <%1>:": "Digite a nova escala dos tipos de linha <%1>:",
    "Enter an option: NEW name [color] [linetype]  or  SET name:": "Digite uma opção: NEW nome [cor] [tipo de linha]  ou  SET nome:",
    "Pattern": "Padrão",
    "Pattern name": "Nome do padrão",
    "Boundaries": "Contornos",
    "Select closed objects (polylines, circles) and press Enter:": "Selecione objetos fechados (polilinhas, círculos) e tecle Enter:",
    "Pick internal point or [Select objects/Pattern/sCale/Angle] <%1, scale %2, angle %3> (Enter = finish):":
        "Clique dentro da área ou [S = Selecionar objetos/P = Padrão/C = esCala/A = Ângulo] <%1, escala %2, ângulo %3> (Enter = terminar):",
    "Enter a pattern name (%1) <%2>:": "Digite o nome do padrão (%1) <%2>:",
    "Specify a scale for the pattern <%1>:": "Digite a escala do padrão <%1>:",
    "Specify an angle for the pattern in degrees <%1>:": "Digite o ângulo do padrão em graus <%1>:",
    "The corners must differ in E and N (a rectangle cannot have zero width or height).":
        "Os cantos precisam ser diferentes em E e em N (o retângulo não pode ter largura ou altura zero).",
    "No closed boundary found around this point. Close the area or use Select objects.":
        "Nenhuma área fechada em volta deste ponto. Feche a área ou use S (Selecionar objetos).",
    "Boundary found (%n island(s)).": ("Contorno encontrado (%n ilha).", "Contorno encontrado (%n ilhas)."),
    "No closed objects selected (use closed polylines, rectangles, polygons or circles).":
        "Nenhum objeto fechado selecionado (use polilinhas fechadas, retângulos, polígonos ou círculos).",
    "Unknown pattern: %1": "Padrão desconhecido: %1",
    "Edit Text": "Editar texto",
    "Double-click a text or a block with attributes to edit it (or select one object and run ED).":
        "Dê dois cliques num texto ou num bloco com atributos para editar (ou selecione um objeto e use ED).",
    "Type the text in the box. Enter = new line, Ctrl+Enter or click outside = finish, Esc = cancel.":
        "Digite o texto na caixa. Enter = nova linha, Ctrl+Enter ou clicar fora = terminar, Esc = cancelar.",
    "Edit Attributes - %1": "Editar atributos - %1",
    "Edit Attributes": "Editar atributos",
    "Font": "Fonte",
    "Bold": "Negrito",
    "Italic": "Itálico",
    "Text height (m)": "Altura do texto (m)",
    "OK": "OK",
    "Finish (Ctrl+Enter or click outside)": "Terminar (Ctrl+Enter ou clicar fora)",
    "Cancel": "Cancelar",
    "Height:": "Altura:",
    "Rotate view (compass)": "Girar a vista (bússola)",
    "North up": "Norte para cima",
    "East up": "Leste para cima",
    "South up": "Sul para cima",
    "West up": "Oeste para cima",
    "Rotate to angle...": "Girar para um ângulo...",
    "Direction to put at the top of the screen [N/S/E/W] or angle in degrees (0 = North, 90 = East) <%1>:":
        "Direção para deixar no alto da tela [N/S/L/O] ou ângulo em graus (0 = Norte, 90 = Leste) <%1>:",
    "Invalid direction. Use N, S, E, W or an angle in degrees.": "Direção inválida. Use N, S, L, O ou um ângulo em graus.",
    "View rotated: %1° at the top of the screen.": "Vista girada: %1° no alto da tela.",
    "Rotate View": "Girar a vista",
    "Direction at the top of the screen (degrees, 0 = North, 90 = East):": "Direção no alto da tela (graus, 0 = Norte, 90 = Leste):",
    "Tip: click a letter or drag the ring to rotate": "Dica: clique numa letra ou arraste o anel para girar",
    "Trim (TR)": "Aparar (TR)",
    "Extend (EX)": "Estender (EX)",
    "Offset (O)": "Deslocar paralela (O)",
    "Fillet (F)": "Concordância (F)",
    "Chamfer (CHA)": "Chanfro (CHA)",
    "Rectangular array (AR)": "Matriz retangular (AR)",
    "Polar array": "Matriz polar",
    "Stretch (S)": "Esticar (S)",
    "Trim": "Aparar",
    "Trim (TR): click the part to remove": "Aparar (TR): clique na parte que vai sair",
    "Extend": "Estender",
    "Extend (EX): click near the end": "Estender (EX): clique perto da ponta",
    "Offset": "Paralela",
    "Fillet": "Concordância",
    "Chamfer": "Chanfro",
    "Array": "Matriz",
    "Array (AR)": "Matriz (AR)",
    "Stretch": "Esticar",
    "Select object to trim (click the part to remove; Enter = finish):": "Clique na parte do objeto que vai sair (Enter = terminar):",
    "Select object to extend (click near the end to extend; Enter = finish):": "Clique perto da ponta do objeto que vai estender (Enter = terminar):",
    "Specify offset distance or [Through] <%1>:": "Distância da paralela ou [Através] <%1>:",
    "Through": "Através",
    "Select object to offset (Enter = finish):": "Selecione o objeto para a paralela (Enter = terminar):",
    "Specify through point:": "Clique no ponto por onde a paralela passa:",
    "Specify point on side to offset:": "Clique do lado em que vai a paralela:",
    "Select first object or [Radius] <radius = %1>:": "Selecione o primeiro objeto ou [Raio] <raio = %1>:",
    "Select second object:": "Selecione o segundo objeto:",
    "Specify fillet radius <%1>:": "Raio da concordância <%1>:",
    "Select first line or [Distance] <distances = %1, %2>:": "Selecione a primeira linha ou [Distância] <distâncias = %1, %2>:",
    "Select second line:": "Selecione a segunda linha:",
    "Specify first chamfer distance <%1>:": "Primeira distância do chanfro <%1>:",
    "Specify second chamfer distance <%1>:": "Segunda distância do chanfro <%1>:",
    "Enter array type [Rectangular/Polar] <%1>:": "Tipo de matriz [Retangular/Polar] <%1>:",
    "Enter the number of rows (---) <%1>:": "Número de linhas (---) <%1>:",
    "Enter the number of columns (|||) <%1>:": "Número de colunas (|||) <%1>:",
    "Enter the distance between rows (negative = down) <%1>:": "Distância entre as linhas (negativo = para baixo) <%1>:",
    "Specify the distance between columns (negative = left) <%1>:": "Distância entre as colunas (negativo = para a esquerda) <%1>:",
    "Specify center point of array:": "Centro da matriz:",
    "Enter the number of items in the array <%1>:": "Número de itens da matriz <%1>:",
    "Specify the angle to fill (+ = counterclockwise, - = clockwise) <%1>:": "Ângulo a preencher (+ = anti-horário, - = horário) <%1>:",
    "Rotate arrayed objects? [Yes/No] <Y>:": "Girar os objetos da matriz? [Sim/Não] <S>:",
    "Select objects to stretch by crossing window. Specify first corner:": "Janela cruzada dos objetos a esticar. Primeiro canto:",
    "Specify opposite corner:": "Canto oposto:",
    "Cannot offset that object (use lines, polylines, circles or arcs).": "Não dá para fazer paralela desse objeto (use linhas, polilinhas, círculos ou arcos).",
    "Cannot offset to that side (distance too large or point on the object).": "Não dá para fazer a paralela desse lado (distância grande demais ou ponto em cima do objeto).",
    "No boundary found in that direction.": "Nenhum limite encontrado nessa direção.",
    "No cutting edge crosses it: object erased.": "Nada corta esse objeto: ele foi apagado.",
    "Select two different objects.": "Selecione dois objetos diferentes.",
    "The distance must be greater than zero.": "A distância tem que ser maior que zero.",
    "The radius cannot be negative.": "O raio não pode ser negativo.",
    "Enter a number.": "Digite um número.",
    "The distance cannot be negative.": "A distância não pode ser negativa.",
    "Type R (rectangular) or P (polar).": "Digite R (retangular) ou P (polar).",
    "Type Y (yes) or N (no).": "Digite S (sim) ou N (não).",
    "Use 1 to 10000.": "Use de 1 a 10000.",
    "Use 2 to 10000.": "Use de 2 a 10000.",
    "Use an angle between -360 and 360 (not 0).": "Use um ângulo entre -360 e 360 (sem ser 0).",
    "%n copies created.": ("%n cópia criada.", "%n cópias criadas."),
    "%n object(s) stretched.": ("%n objeto esticado.", "%n objetos esticados."),
    "Only an end segment of an open polyline can be changed. Use EXPLODE (X) first.": "Só dá para mudar o segmento da ponta de uma polilinha aberta. Use EXPLODIR (X) antes.",
    "The lines are parallel.": "As linhas são paralelas.",
    "Select lines or polyline segments.": "Selecione linhas ou segmentos de polilinha.",
    "Select two different segments.": "Selecione dois segmentos diferentes.",
    "Radius too large for these lines.": "Raio grande demais para essas linhas.",
    "Distance too large for these lines.": "Distância grande demais para essas linhas.",
    "The two segments must be next to each other.": "Os dois segmentos têm que ser vizinhos.",
    "Rounded corners inside a polyline are not supported yet. Use EXPLODE (X) first.": "Canto arredondado dentro de polilinha ainda não. Use EXPLODIR (X) antes.",
    "A circle needs two cutting edges to be trimmed.": "Para aparar um círculo, ele precisa ser cortado em dois pontos.",
    "A closed polyline needs two cutting edges to be trimmed.": "Para aparar uma polilinha fechada, ela precisa ser cortada em dois pontos.",
    "This object cannot be trimmed (use lines, polylines, circles or arcs).": "Esse objeto não pode ser aparado (use linhas, polilinhas, círculos ou arcos).",
    "Geometric Center": "Centro geométrico",
    "Extension": "Extensão",
    "Tangent": "Tangente",
    "Nearest": "Mais próximo",
    "Apparent Intersection": "Interseção aparente",
    "Parallel": "Paralelo",
    "Object Snap Settings...": "Configurações de snap ao objeto...",
    "None": "Nenhum",
    "Snap for the next point: %1": "Snap para o próximo ponto: %1",
    "No snap for the next point.": "Sem snap para o próximo ponto.",
    "Object Snap Settings": "Configurações de snap ao objeto",
    "Object Snap On (F3)": "Snap ao objeto ligado (F3)",
    "Object Snap modes": "Modos de snap ao objeto",
    "Select All": "Marcar todos",
    "Clear All": "Desmarcar todos",
    "Tip: type END, MID, CEN, INT, PER, TAN, NEA... while picking a point, or use Shift + right-click, to snap only that point.":
        "Dica: digite END, MID, CEN, INT, PER, TAN, NEA... na hora de clicar um ponto, ou use Shift + botão direito, para usar o snap só naquele ponto.",
    "&New": "&Novo",
    "&Open...": "&Abrir...",
    "&Save": "&Salvar",
    "Save &As...": "Salvar &como...",
    "Drawing1.dxf": "Desenho1.dxf",
    "Save changes to %1?": "Salvar as alterações em %1?",
    "New drawing.": "Novo desenho.",
    "Open Drawing": "Abrir desenho",
    "DXF drawing (*.dxf)": "Desenho DXF (*.dxf)",
    "Could not open %1: %2": "Não foi possível abrir %1: %2",
    "Could not open %1:\n%2": "Não foi possível abrir %1:\n%2",
    "Opened %1: %n object(s).": ("Aberto %1: %n objeto.", "Aberto %1: %n objetos."),
    "Save Drawing As": "Salvar desenho como",
    "Could not save %1:\n%2": "Não foi possível salvar %1:\n%2",
    "Saved %1.": "Salvo em %1.",
    "The file is empty or is not a DXF file.": "O arquivo está vazio ou não é um DXF.",
    "%1 object(s) of type %2 not imported yet.": "%1 objeto(s) do tipo %2 ainda não importado(s).",
    "Binary DXF is not supported yet. Save it as ASCII DXF in AutoCAD.": "DXF binário ainda não é suportado. Salve como DXF ASCII no AutoCAD.",
    "This is not a valid DXF file (line %1).": "Este não é um arquivo DXF válido (linha %1).",
    "Invalid name. Do not use < > / \\ \" : ; ? * | , = `": "Nome inválido. Não use < > / \\ \" : ; ? * | , = `",
    "Blocks: %1": "Blocos: %1", "Block \"%1\" not found.": "Bloco \"%1\" não encontrado.",
    "Enter a nonzero number (negative = mirrored).": "Digite um número diferente de zero (negativo = espelhado).",
    "The tag cannot have spaces or special characters.": "A etiqueta não pode ter espaços nem caracteres especiais.",
    "A block cannot contain itself.": "Um bloco não pode conter ele mesmo.", "Redefine block": "Redefinir bloco",
    "Block \"%1\" redefined (%n object(s)).": ("Bloco \"%1\" redefinido (%n objeto).", "Bloco \"%1\" redefinido (%n objetos)."),
    "Block \"%1\" created (%n object(s)).": ("Bloco \"%1\" criado (%n objeto).", "Bloco \"%1\" criado (%n objetos)."),
    "Insert block": "Inserir bloco",
    "Usage: -LAYER NEW name [color] [linetype]   or   -LAYER SET name":
        "Uso: -LAYER NEW nome [cor] [tipo de linha]   ou   -LAYER SET nome",
    "%n object(s) exploded.": ("%n objeto explodido.", "%n objetos explodidos."),
    "%n object(s) could not be exploded.": ("%n objeto não pôde ser explodido.", "%n objetos não puderam ser explodidos."),
    "Rename Layout": "Renomear layout", "Delete Layout": "Apagar layout", "Page Setup": "Configurar página",
    "Layout": "Layout", "Viewport": "Viewport", "New Layout": "Novo layout",
    "Viewport scale (double-click inside a viewport or select one)": "Escala da viewport (dê dois cliques dentro de uma viewport ou selecione uma)",
    "X: %1   Y: %2 mm (sheet)": "X: %1   Y: %2 mm (folha)", "1 pixel = %1 mm": "1 pixel = %1 mm",
    "%1 - paper %2 (%3 x %4 mm). Right-click for options.": "%1 - papel %2 (%3 x %4 mm). Botão direito para opções.",
    "New layout": "Novo layout",
    "Layout %1. Double-click inside a viewport to work in the model through it; double-click outside to return to the sheet.":
        "Layout %1. Dê dois cliques dentro de uma viewport para mexer no Model por ela; dois cliques fora para voltar à folha.",
    "Rename...": "Renomear...", "New name:": "Novo nome:", "Invalid or repeated layout name.": "Nome de layout inválido ou repetido.",
    "Delete": "Apagar", "Delete layout %1 and everything drawn on it?": "Apagar o layout %1 e tudo que está desenhado nele?",
    "Page Setup...": "Configurar página...", "Page Setup - %1": "Configurar página - %1",
    "Landscape": "Paisagem (deitada)", "Portrait": "Retrato (em pé)", "Paper:": "Papel:", "Orientation:": "Orientação:",
    "(no viewport)": "(sem viewport)", "Type the scale as 1:N (example 1:1000).": "Digite a escala como 1:N (exemplo 1:1000).",
    "Double-click inside a viewport (or select its border) to set its scale.":
        "Dê dois cliques dentro de uma viewport (ou selecione a borda dela) para mudar a escala.",
    "Viewport Scale": "Escala da viewport", "Viewport scale: 1:%1": "Escala da viewport: 1:%1",
    "Already in the Model.": "Já está no Model.",
    "This layout has no viewport. Use MVIEW to create one.": "Este layout não tem viewport. Use MVIEW para criar uma.",
    "Open a layout tab first.": "Abra primeiro uma aba de layout.",
    "Usage: VPSCALE 1:1000 (with a viewport active or selected)": "Uso: VPSCALE 1:1000 (com uma viewport ativa ou selecionada)",
    "Layout not found: %1": "Layout não encontrado: %1", "Usage: LAYOUT R old_name new_name": "Uso: LAYOUT R nome_antigo nome_novo",
    "Cannot delete that layout (it must exist and one layout always remains).":
        "Não dá para apagar esse layout (ele precisa existir e sempre fica pelo menos um).",
    "Layouts: %1": "Layouts: %1", "Usage: LAYOUT N [name] | S name | R old new | D name": "Uso: LAYOUT N [nome] | S nome | R antigo novo | D nome",
    "Custom (1:%1)": "Personalizada (1:%1)", "Standard scale": "Escala padrão", "Custom scale 1:": "Escala personalizada 1:",
    "Display locked": "Vista travada", "View center E": "Centro da vista E", "View center N": "Centro da vista N",
    "Center X (mm)": "Centro X (mm)", "Center Y (mm)": "Centro Y (mm)", "Width (mm)": "Largura (mm)", "Height (mm)": "Altura (mm)",
    "Viewports are created on a layout. Click a layout tab (Layout1) first.":
        "Viewports são criadas num layout. Clique primeiro numa aba de layout (Layout1).",
    "Double-click outside the viewport to return to the sheet first.": "Dê primeiro dois cliques fora da viewport para voltar à folha.",
    "Specify first corner of viewport:": "Primeiro canto da viewport:",
    "The viewport needs a width and a height.": "A viewport precisa ter largura e altura.",
    "Viewport created at 1:%1. Double-click inside it to adjust the view.":
        "Viewport criada em 1:%1. Dê dois cliques dentro dela para ajustar a vista.",
    "LWT": "LWT", "Show lineweights on screen (LWT)": "Mostrar espessura das linhas na tela (LWT)",
    "Page Set&up...": "Config&urar página...", "&Plot...": "Im&primir...",
    "Pu&blish (several sheets in one PDF)...": "Pu&blicar (várias pranchas num PDF)...",
    "Output": "Saída", "Plot to PDF or printer (Ctrl+P)": "Imprimir em PDF ou impressora (Ctrl+P)",
    "Page setup of this sheet (PAGESETUP)": "Configuração de página desta folha (PAGESETUP)",
    "Publish": "Publicar", "Several sheets in one PDF (PUBLISH)": "Várias pranchas num PDF (PUBLISH)",
    "Export": "Exportar", "Export PDF": "Exportar PDF",
    "PDF of this sheet with its page setup (EXPORTPDF)": "PDF desta folha com a configuração dela (EXPORTPDF)",
    "Pick the area to plot (two corners).": "Escolha a área a imprimir (dois cantos).",
    "Sent to the printer %1.": "Enviado para a impressora %1.", "Save PDF": "Salvar PDF", "PDF file (*.pdf)": "Arquivo PDF (*.pdf)",
    "PDF saved: %1": "PDF salvo: %1", "%1 skipped: %2": "%1 ficou de fora: %2", "Nothing to plot.": "Nada para imprimir.",
    "PDF saved with %n sheet(s): %1": ("PDF salvo com %n folha: %1", "PDF salvo com %n folhas: %1"),
    "Publish to PDF": "Publicar em PDF", "sheets": "pranchas",
    "Plot Style Table Editor - %1": "Editor da tabela de penas - %1",
    "Each object color (ACI 1-255) is plotted with this pen. \"Object\" means: keep what the drawing has.":
        "Cada cor de objeto (ACI 1-255) sai com esta pena. \"Objeto\" quer dizer: manter o que está no desenho.",
    "All black": "Tudo preto", "All object color": "Tudo com a cor do objeto", "Object color": "Cor do objeto",
    "Plot color": "Cor na impressão", "Screening %": "Intensidade %", "Save as...": "Salvar como...", "Object": "Objeto",
    "Black": "Preto", "Gray (grayscale)": "Cinza (tons de cinza)", "Other...": "Outra...",
    "Save plot style table": "Salvar tabela de penas", "Name (.ctb):": "Nome (.ctb):", "Save": "Salvar",
    "Plot - %1": "Imprimir - %1", "Printer / plotter and paper": "Impressora / plotter e papel",
    "PDF file (AppRoads PDF)": "Arquivo PDF (AppRoads PDF)", "Name:": "Nome:", "Plot area": "Área de impressão",
    "Window": "Janela", "Window <": "Janela <", "Pick the two corners of the area in the drawing": "Escolha os dois cantos da área no desenho",
    "Plot scale and offset": "Escala e deslocamento", "Fit to paper": "Ajustar ao papel",
    "Scale (mm on paper : mm on sheet):": "Escala (mm no papel : mm na folha):",
    "Scale (1 mm on paper = N/1000 m):": "Escala (1 mm no papel = N/1000 m):", "Center the plot": "Centralizar",
    "Offset:": "Deslocamento:", "Plot style table (pen assignments)": "Tabela de penas (CTB)", "Edit...": "Editar...",
    "Import...": "Importar...", "Change the color and lineweight of each pen and save it as a .ctb":
        "Mudar a cor e a espessura de cada pena e salvar como .ctb",
    "Copy a .ctb file (for example the office standard) into AppRoads": "Copiar um arquivo .ctb (por exemplo, o padrão do escritório) para o AppRoads",
    "Plot with plot styles": "Imprimir com a tabela de penas", "Plot object lineweights": "Imprimir espessuras de linha",
    "Import plot style table": "Importar tabela de penas", "Plot style tables (*.ctb)": "Tabelas de penas (*.ctb)",
    "Import": "Importar", "Could not copy the file.": "Não foi possível copiar o arquivo.",
    "Save these settings in the layout (page setup)": "Guardar esta configuração no layout",
    "Preview:": "Prévia:", "Plot...": "Imprimir...", "%1 (not found)": "%1 (não encontrada)",
    "Paper %1 x %2 mm. Scale used: %3.": "Papel %1 x %2 mm. Escala usada: %3.",
    "Publish - several sheets in one PDF": "Publicar - várias pranchas num PDF",
    "Tick the sheets to put in the PDF. Each one uses its own page setup (paper, scale and plot style table).":
        "Marque as folhas que vão para o PDF. Cada uma usa a configuração de página dela (papel, escala e tabela de penas).",
    "%1  -  %2 (%3 x %4 mm), %5": "%1  -  %2 (%3 x %4 mm), %5", "no plot styles": "sem tabela de penas",
    "Publish...": "Publicar...", "Specify first corner of the plot window:": "Primeiro canto da janela de impressão:",
    "Use object lineweight": "Usar a espessura do objeto",
    "This is not a color-dependent plot style table (.ctb).": "Este arquivo não é uma tabela de penas por cor (.ctb).",
    "Could not read the plot style table.": "Não foi possível ler a tabela de penas.", "Layout not found.": "Layout não encontrado.",
    "Invalid paper size.": "Tamanho de papel inválido.", "Pick the window to plot first.": "Escolha antes a janela a imprimir.",
    "There is nothing to plot.": "Não há nada para imprimir.", "Could not start the plot.": "Não foi possível começar a impressão.",
    "Could not add a page.": "Não foi possível adicionar uma página.",
    "Could not write the PDF file (is it open in another program?).": "Não foi possível gravar o PDF (está aberto em outro programa?).",
    "Printer not found: %1": "Impressora não encontrada: %1",
})


def main():
    qt_bin = pathlib.Path(sys.argv[1])
    sources = [str(p) for p in sorted((ROOT / "src").glob("*.cpp")) + sorted((ROOT / "src").glob("*.h"))]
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
