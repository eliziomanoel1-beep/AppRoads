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

Fase 1, entrega 1 (esqueleto): janela principal, área de desenho com grade,
zoom e pan, linha de comando e coordenada do cursor na barra de status.
