# AppRoads

Aplicativo desktop para Windows para projetar rodovias, ruas e infraestrutura.

- Linguagem: C++20
- Interface: Qt 6
- Gráficos: OpenGL 3.3
- Formatos: DXF (desenhos) e LandXML (dados de engenharia)
- Coordenadas: UTM, todos os fusos (1 a 60, Norte e Sul); LTM numa fase futura

## Como compilar

Pré-requisitos: Visual Studio (com "Desenvolvimento para desktop com C++") e Qt 6 em `C:\Qt`.

No PowerShell, dentro desta pasta:

```powershell
.\build.ps1
```

O programa fica em `build\AppRoads.exe`.

## Estado atual

Versão 0.3 (fase 1, entregas 1 a 3):

- Interface no estilo do AutoCAD: tema escuro, faixa de ferramentas com abas
  (Home, Insert, Annotate, View, Manage), linha de comando flutuante,
  bússola N/S/L/O, ícone dos eixos X/Y, abas Model/Layout. Inglês por padrão,
  português em Tools › Language.
- Desenho: PO, L, PL, REC, POL, A, C, T. Edição: M, CO, RO, MI, SC, E, X, MA,
  desfazer/refazer. Precisão: OSNAP (F3), ORTHO (F8), GRID (F7), SNAP (F9),
  coordenadas absolutas, @relativas e @polares. DI mede distância e azimute.
- Layers (LA, -LAYER): cor, tipo de linha, espessura, ligar, congelar, travar.
- Painel de propriedades (PR / Ctrl+1): layer, cor, tipo de linha e geometria.
- Blocos: BLOCK, INSERT (escala, rotação), ATTDEF (atributos), blocos dentro
  de blocos, redefinição que atualiza todas as inserções, EXPLODE, PURGE.

Próximo passo: abrir e salvar em DXF.

Testes: `build\tools_test.exe` e `build\AppRoads.exe --script tests\demo.txt`.
