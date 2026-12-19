# AppRoads: comandos 2D do AutoCAD (feito / próximo)

Lista de trabalho para chegar a tudo o que o AutoCAD faz em 2D. Vamos em lotes,
do mais usado no dia a dia de projeto de rodovias para o menos usado.

Legenda: ✅ feito · 🔜 próximo lote · ⏳ depois


## Feito em 19/12/2026

- XCLIP: recorte de blocos e referências (retângulo, polígono, polilinha, recorte invertido, ON/OFF/Delete/gerar Polilinha, XCLIPFRAME); o AutoCAD abre o DXF com AUDIT limpo ✅
- PASTESPEC (Colar Especial) e Ctrl+V de imagem copiada no Explorer ✅
- MLEADERCOLLECT (juntar blocos de vários multileaders) e aba Annotate com Markup (Revision Cloud, Wipeout) ✅
- Janela Select Color (Index Color, True Color, Color Books), cor pelo número (1-255), COLOR e -COLOR ✅
- Abas Layout e Layout Tools na folha: viewports, VPCLIP, travar, Plot, Exportar PDF, norte (NORTHARROW), barra de escala (SCALEBAR) e legenda (LEGEND) ✅
- Paleta Blocks do INSERT (igual ao AutoCAD 2023): abas Desenho atual, Recentes, Favoritos e Bibliotecas, filtro, opções de ponto, escala, rotação, Repetir a colocação e Explodir; -INSERT continua na linha de comando ✅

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
| ELLIPSE | EL | ✅ |
| SPLINE | SPL | ✅ |
| XLINE / RAY | XL | ✅ |
| DONUT | DO | ✅ |
| REVCLOUD | | ✅ |
| WIPEOUT | | ✅ |
| BOUNDARY | BO | ✅ |
| REGION | REG | ✅ |
| TABLE / -TABLE / TABLEDIT / TABLESTYLE / TABLEEXPORT | TB, TS | ✅ |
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
| BREAK | BR | ✅ |
| JOIN | J | ✅ |
| LENGTHEN | LEN | ✅ |
| PEDIT | PE | ✅ |
| ALIGN | AL | ⏳ |
| DIVIDE / MEASURE | DIV, ME | ✅ |
| Grips (alças: vértices, pontas, meios, raio, cantos da viewport) | | ✅ |

## Anotação

| Comando | Situação |
|---|---|
| Atributos de bloco (ATTDEF, editar com dois cliques) | ✅ |
| Cotas: DIM, DIMLINEAR, DIMALIGNED, DIMANGULAR, DIMRADIUS, DIMDIAMETER, DIMORDINATE, DIMCONTINUE, DIMBASELINE (abrem iguais no AutoCAD) | ✅ |
| Estilos de cota (DIMSTYLE): linhas, setas, texto, ajuste, unidades, com prévia | ✅ |
| Estilos de texto (STYLE) | ✅ |
| MLEADER (seta, patamar ou conteúdo primeiro, texto antes, opções), MLEADEREDIT, MLEADERALIGN, MLEADERSTYLE; abre como multileader no AutoCAD (DXF 2013) | ✅ |
| Tabelas: inserir (caixa ou linha de comando), escrever nas células com Tab, linhas, colunas, mesclar, estilos de tabela, exportar CSV; abre como tabela no AutoCAD (DXF 2013) | ✅ |

## Camadas, propriedades e blocos

| Comando | Situação |
|---|---|
| LAYER (gerenciador), -LAYER | ✅ |
| Cor, tipo de linha, espessura, LTSCALE | ✅ |
| PROPERTIES (PR) | ✅ |
| BLOCK, INSERT, EXPLODE | ✅ |
| Editor de blocos (BEDIT, BSAVE, BSAVEAS, BCLOSE, BASE) | ✅ |
| Blocos dinâmicos | ✅ |
| XREF (XATTACH, gerenciador, -XREF, BIND) | ✅ |
| PURGE | ✅ |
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
| Hachura: selecionar objetos, aba Hachura (padrão, escala, ângulo, origem), associativa | ✅ (padrões novos ⏳; associação ainda não fica salva no DXF) |
| Exportar PDF no menu Arquivo (layout atual / todos) | ✅ |
| 3D: orbitar, vistas Top/Front/Left/Right/Back/Bottom e isométricas, elevação da polilinha, Z da linha | 🔜 |
| COPYCLIP, CUTCLIP, COPYBASE, PASTECLIP, PASTEORIG, PASTEBLOCK (entre desenhos) | ✅ |
| Menu do botão direito, SELECTSIMILAR, QSELECT, COUNT, ISOLATE/HIDE OBJECTS, DRAWORDER | ✅ |
| MVIEW Poligonal e Objeto, alças na viewport | ✅ |
| Imagens (colar, IMAGEATTACH, georreferência .jgw/.pgw/.tfw) | ✅ |
| Sistema de coordenadas: UTM zonas 1 a 60 N/S, LTM, datums (SIRGAS 2000, SAD69, WGS84, Córrego Alegre), conversão entre zonas e sistemas (COORDSYS/SISCOORD, CONVCOORD; lat/long na barra de status) | ✅ |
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
| AREA | ✅ |
| ID | ✅ |
| LIST | ✅ |

## Mapa das abas (prints do AutoCAD que o Elizio mandou, 19/12/2026)

A estrutura das abas e painéis segue a do AutoCAD, com nomes, ícones e
visual próprios. ✅ já tem · 🔜 fazer · ❌ não vale a pena (explicado).

**Início (Home)**
- Desenho: Linha, Polilinha, Círculo, Arco, Retângulo, Polígono ✅; Elipse, Spline, Hachura avançada 🔜
- Modificar: Mover, Girar, Aparar, Copiar, Espelhar, Concordância, Esticar, Escala, Matriz, Explodir, Paralela ✅; Quebrar, Unir, Alongar, Alinhar, Dividir 🔜
- Camadas: gerenciador, combo, tornar atual ✅; Isolar camada, Desligar, Congelar, Travar, Igualar camada, Estados de camada 🔜
- Anotação: Texto ✅; Cota ✅; Chamada (multileader) ✅; Tabela ✅
- Bloco: Inserir, Criar, Editar, Atributos ✅
- Propriedades: Igualar propriedades, cor, tipo e espessura de linha ✅
- Grupos: GROUP / UNGROUP 🔜
- Utilitários: Medir (DIST, AREA, ID, LIST, MEASUREGEOM ✅), Calculadora ✅, Selecionar tudo ✅
- Área de transferência: Colar, Copiar, Recortar, Copiar com ponto base ✅

**Inserir**
- Bloco, Definição de bloco, Editor de blocos ✅
- Referência: XREF (anexar, recarregar, desanexar, unir) ✅, DesignCenter ✅ (todas as categorias do AutoCAD: Blocos, Estilos de cota, Layers, Layouts, Tipos de linha, Estilos de multileader, de tabela e de texto, Xrefs; trazer com botão, clique direito, dois cliques ou arrastando para o desenho; o layout vem com tudo o que está nele e os layers, blocos e estilos que usa), filtros de layer ✅, VPORTS com janela ✅; recorte de XREF e bloco (XCLIP, com recorte invertido e XCLIPFRAME) ✅; PDF/DWF underlay ❌ por enquanto (depois, se precisar)
- Importar PDF ❌ (muito complexo para o ganho); imagens ✅ (IMAGEATTACH, Ctrl+V de imagem, Colar Especial)
- Dados: Campo (FIELD) e Hiperlink 🔜; Objeto OLE ❌ (tecnologia antiga do Windows)
- Vínculo e extração de dados: extrair dados para planilha 🔜 (já temos a planilha de layers); Data Link ❌

**Anotar**
- Texto e estilos de texto 🔜 (estilos)
- Cotas e estilos de cota ✅
- Chamadas (MLEADER) ✅, Tabelas ✅
- Linha de centro / marca de centro 🔜
- Markup ❌ (é do serviço de nuvem da Autodesk)

**Seleção nas duas ordens (PICKFIRST)**
- Selecionar antes ou depois do comando ✅: MOVE, COPY, ROTATE, SCALE, MIRROR, ERASE, ARRAY, EXPLODE, LIST, JOIN, REVERSE, OVERKILL, OFFSET, BLOCK, MATCHPROP (selecionado = origem), DIVIDE, MEASURE, BREAK, BREAKATPOINT, PEDIT, LAYMRG, ATTEDIT, ATTSYNC, TEXTEDIT, HATCHEDIT, COPYCLIP/CUTCLIP/COPYBASE, ISOLATEOBJECTS/HIDEOBJECTS, SELECTSIMILAR, DRAWORDER, LAYISO/LAYOFF/LAYFRZ/LAYLCK/LAYULK, MLEADEREDIT, MLEADERALIGN
- Como no CAD, TRIM/EXTEND, FILLET/CHAMFER, LENGTHEN, cotas e STRETCH (janela cruzada) pedem os objetos dentro do comando

**Paramétrico**
- Restrições geométricas ✅: GEOMCONSTRAINT, GCCOINCIDENT (ponto com ponto ou ponto num objeto), GCCOLLINEAR, GCCONCENTRIC, GCFIX, GCPARALLEL, GCPERPENDICULAR, GCHORIZONTAL, GCVERTICAL, GCTANGENT, GCSYMMETRIC, GCEQUAL; em linhas, trechos retos de polilinha, círculos e arcos
- Restrições de cota ✅: DIMCONSTRAINT, DCLINEAR, DCHORIZONTAL, DCVERTICAL, DCALIGNED, DCANGULAR, DCRADIUS, DCDIAMETER, com nome e expressão (d1=d2*2), clique duplo muda o valor; PARAMETERS (gerenciador com parâmetros do usuário); DCDISPLAY
- AUTOCONSTRAIN (com Settings de tolerância), DELCONSTRAINT, CONSTRAINTBAR (Show/Hide/Reset, Mostrar/Esconder todas), clicar no ícone e Delete apaga a restrição ✅
- Mover, alças, esticar e desfazer respeitam as restrições; salvas no DXF (o AutoCAD abre sem erros e mantém os dados, mas não mostra as restrições) ✅
- Falta: SMOOTH (G2) e restrições em trechos curvos de polilinha, elipse e spline; restrições dentro de blocos (Editor de blocos paramétrico); converter cota comum em restrição (DCCONVERT)

**Vista**
- Navegar: Pan, Zoom ✅; Vista anterior/próxima 🔜
- Vistas: Superior, Inferior, Esquerda, Direita, Frente, Trás e isométricas; orbitar; ViewCube 🔜
- Estilos visuais (aramado 2D, sombreado) 🔜 junto com o 3D
- Viewports do Model: dividir a tela em 2, 3 e 4 ✅ (VPORTS)
- Paletas: Propriedades ✅, QuickCalc ✅, Blocos ✅ (INSERT: Desenho atual, Recentes, Favoritos, Bibliotecas; Repetir a colocação, Explodir), Contagem ✅
- Interface: abas de arquivo (Start + desenhos) ✅, abas de layout ✅, ícone UCS ✅
- Vistas salvas (VIEW) 🔜
- DWG Compare / DWG History ❌ (o nosso formato é DXF; dá para fazer um "comparar DXF" no futuro)

**Gerenciar**
- Limpeza: Purge ✅, Overkill ✅; Audit 🔜
- Rodar script ✅ (--script); Gravador de ações ❌ por enquanto
- CUI, apelidos de comando (atalhos editáveis) 🔜
- Padrões CAD (verificar layers e nomes) 🔜 mais tarde
- Visual Basic, Visual LISP, VBA ❌ (o conector MCP faz o papel da automação, com segurança)

**Saída**
- Plotar, Plotagem em lote (PUBLISH), Visualizar, Gerenciador de configuração de página ✅
- Exportar PDF (todos os layouts / layout atual) ✅ (EXPORTPDF, também na aba Layout); DWF ❌

**Também fica de fora:** Colaborar (nuvem da Autodesk), Add-ins e Featured Apps (loja da Autodesk), Express Tools só os úteis entram aos poucos.

## Painéis expandidos (prints de 19/12/2026, fazer tudo como no CAD)

- **Desenho:** Círculo (Centro-Raio, Centro-Diâmetro, 2P, 3P, TTR, TTT), Arco (3P e as variantes Início/Centro/Fim, Continuar), Elipse (Centro, Eixo-Fim, Arco elíptico), Retângulo/Polígono, Hachura/Gradiente/Contorno; expandido: Spline, Linha de construção (XLINE), Raio (RAY), Vários pontos, Dividir/Medir, Região, Wipeout, Revcloud, Hélice, Rosca (DONUT), Contorno (BOUNDARY)
- **Modificar:** Ordem de desenho, Texto para frente, Alongar, Editar polilinha, Editar spline, Editar hachura, Editar matriz, Explodir, Quebrar no ponto, Quebrar, Unir, Inverter, Mudar para ByLayer, Apagar duplicados (OVERKILL), Copiar aninhado
- **Layers:** Estados de layer (salvar/restaurar), Tornar atual, Igualar layer, Anterior, Isolar/Desisolar, Congelar/Desligar, Travar/Destravar, Mesclar, Apagar, Mudar para o atual, Copiar objetos para novo layer, Percorrer (Walk), Congelar na viewport, esmaecer layer travado (%)
- **Bloco:** Definir atributos, Gerenciar atributos (BATTMAN), Sincronizar (ATTSYNC), Editar atributo (um / vários), Editor de blocos, Gravar bloco (WBLOCK)
- **Anotação:** listas de estilo atual de Texto, Cota, Multileader e Tabela, com o gerenciador de cada um

## Lotes na ordem

1. Exportar PDF no Arquivo, Hatch Editor e "Selecionar objetos" na hachura
2. Visual moderno do ribbon e painéis no lugar certo (Grupos, Utilitários, Área de transferência)
3. Vista: dividir a tela, vistas prontas e orbitar 3D, elevação e Z
3b. Painéis expandidos: Desenho, Modificar, Layers e estilos de Anotação (lista acima)
4. ✅ Sistema de coordenadas (UTM 1-60 N/S, LTM, datums, conversão). Falta: emendar fusos LTM (rodovia que cruza vários fusos aparece contínua, cada trecho com as coordenadas originais do seu fuso no cursor e na exportação)
5. Abas de arquivo com página inicial, imagens, XREF, DesignCenter (Ctrl+2: pastas, desenhos abertos, histórico; trazer blocos, layers, layouts, estilos de outro DXF); filtros no gerenciador de layers (Todos, Layers usados, um filtro por XREF) ✅
6. Modificar que falta (Quebrar, Unir, Alongar, Alinhar, Dividir), camadas (isolar, congelar...), grupos
7. Cotas, estilos de texto e de cota, chamadas, tabelas, linha de centro
8. Consulta (AREA, ID, LIST), Overkill, Audit, atalhos editáveis
9. ✅ Paramétrico (restrições)
10. Conector MCP

## Rodovias (depois do 2D)

Terreno (pontos, superfície TIN, curvas de nível), alinhamento horizontal,
perfil, greide, seções, volumes e LandXML.
