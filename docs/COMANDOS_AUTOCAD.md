# AppRoads: comandos 2D do AutoCAD (feito / próximo)

Lista de trabalho para chegar a tudo o que o AutoCAD faz em 2D. Vamos em lotes,
do mais usado no dia a dia de projeto de rodovias para o menos usado.

Legenda: ✅ feito · 🔜 próximo lote · ⏳ depois

## Desenho

| Comando | Atalho | Situação |
|---|---|---|
| LINE | L | ✅ |
| PLINE | PL | ✅ (segmentos retos; arcos na polilinha ⏳) |
| CIRCLE | C | ✅ |
| ARC | A | ✅ |
| RECTANG | REC | ✅ |
| POLYGON | POL | ✅ |
| POINT | PO | ✅ |
| HATCH | H | ✅ |
| TEXT / MTEXT | T, MT | ✅ caixa no desenho com fontes do Windows |
| ELLIPSE | EL | ⏳ |
| SPLINE | SPL | ⏳ |
| XLINE / RAY | XL | ⏳ |
| DONUT | DO | ⏳ |
| REVCLOUD | | ⏳ |
| WIPEOUT | | ⏳ |
| BOUNDARY | BO | ⏳ |
| REGION | REG | ⏳ |
| TABLE | TB | ⏳ |
| MLINE | ML | ⏳ |

## Modificar

| Comando | Atalho | Situação |
|---|---|---|
| MOVE | M | ✅ |
| COPY | CO | ✅ |
| ROTATE | RO | ✅ |
| MIRROR | MI | ✅ |
| SCALE | SC | ✅ |
| ERASE | E | ✅ |
| EXPLODE | X | ✅ |
| MATCHPROP | MA | ✅ |
| TRIM | TR | ✅ (modo rápido: todos os objetos cortam) |
| EXTEND | EX | ✅ |
| OFFSET | O | ✅ (distância ou Através) |
| FILLET | F | ✅ (linhas; arco dentro de polilinha ⏳) |
| CHAMFER | CHA | ✅ |
| ARRAY | AR | ✅ (retangular e polar, sem associação) |
| STRETCH | S | ✅ |
| BREAK | BR | ⏳ |
| JOIN | J | ⏳ |
| LENGTHEN | LEN | ⏳ |
| PEDIT | PE | ⏳ |
| ALIGN | AL | ⏳ |
| DIVIDE / MEASURE | DIV, ME | ⏳ |
| Grips (alças) | | ⏳ |

## Anotação

| Comando | Situação |
|---|---|
| Atributos de bloco (ATTDEF, editar com dois cliques) | ✅ |
| Cotas: DIMLINEAR, DIMALIGNED, DIMANGULAR, DIMRADIUS, DIMDIAMETER | ⏳ |
| Estilos de cota (DIMSTYLE) | ⏳ |
| Estilos de texto (STYLE) | ⏳ |
| LEADER / MLEADER | ⏳ |
| Tabelas | ⏳ |

## Camadas, propriedades e blocos

| Comando | Situação |
|---|---|
| LAYER (gerenciador), -LAYER | ✅ |
| Cor, tipo de linha, espessura, LTSCALE | ✅ |
| PROPERTIES (PR) | ✅ |
| BLOCK, INSERT, EXPLODE | ✅ |
| Editor de blocos (BEDIT, BSAVE, BSAVEAS, BCLOSE, BASE) | ✅ |
| Blocos dinâmicos | ⏳ |
| XREF | ⏳ |
| PURGE | ⏳ |
| GROUP | ⏳ |

## Vista e precisão

| Recurso | Situação |
|---|---|
| ZOOM, PAN, grade com coordenadas N/E | ✅ |
| ORTHO, SNAP, GRID | ✅ |
| OSNAP (14 modos, menu, janela, END/MID/...) | ✅ |
| Bússola: girar a vista (N/S/L/O, arrastar, ângulo) | ✅ |
| Polar tracking | ⏳ |
| Object snap tracking | ⏳ |
| Entrada dinâmica (caixa perto do cursor) | ⏳ |
| UCS | ⏳ |
| Vistas salvas (VIEW) | ⏳ |

## Arquivos, layouts e impressão

| Recurso | Situação |
|---|---|
| DXF abrir e salvar (conferido no AutoCAD 2023) | ✅ |
| Layouts e viewports (abas, LAYOUT, MVIEW, MSPACE/PSPACE, PAGESETUP, VPSCALE, escala da viewport) | ✅ |
| PLOT / PDF (PLOT, PAGESETUP, PUBLISH, EXPORTPDF, -PLOT, -PUBLISH, tabelas CTB, LWT, impressoras do Windows) | ✅ |
| VPLOCK (cadeado da viewport) e aviso de viewport aberta | ✅ |
| Planilha Excel de layers (baixar modelo com listas e importar .xlsx/.csv) | ✅ |
| Blocos dinâmicos: BPARAMETER (ponto, linear, polar, XY, rotação, espelhar, visibilidade), BACTION (mover, esticar, escala, girar, espelhar, matriz), BVHIDE/BVSHOW/BVSTATE, alças nas inserções, valores em Propriedades > Personalizado, DXF (o AutoCAD vê a forma certa num *U) | ✅ |
| Distância direta (ponto + número digitado na direção do cursor) | ✅ |
| Hachura: selecionar objetos, aba Hatch Editor, padrões novos | 🔜 |
| 3D: orbitar, vistas Top/Front/Left/Right/Back/Bottom e isométricas, elevação da polilinha, Z da linha | 🔜 |
| Imagens (colar, IMAGEATTACH, Paste Special), COPYBASE/PASTEORIG | 🔜 |
| Abas de arquivo (vários projetos abertos) e página inicial com recentes e miniaturas | 🔜 |
| Conector MCP local (Claude do usuário desenha no AppRoads; desligado por padrão) | 🔜 |
| Instalador | ⏳ |

## Consulta

| Comando | Situação |
|---|---|
| CAL e 'CAL (calculadora na linha de comando, também dentro de outro comando) | ✅ |
| QUICKCALC / QC (Ctrl+8: teclado, científica, conversão de unidades, variáveis, pegar pontos) | ✅ |
| Desfazer por comando inteiro e histórico do Desfazer/Refazer (lista lá em cima) | ✅ |
| Seleção: janela com dois cliques e laço ao arrastar (azul janela, verde cruzado) | ✅ |
| DIST | ✅ |
| AREA | ⏳ |
| ID | ⏳ |
| LIST | ⏳ |

## Rodovias (depois do 2D)

Terreno (pontos, superfície TIN, curvas de nível), alinhamento horizontal,
perfil, greide, seções, volumes e LandXML.
