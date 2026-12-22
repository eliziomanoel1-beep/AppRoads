# InfoModel 3D para Civil 3D

Plugin que roda dentro do Civil 3D (2022 a 2027) e lê e grava o arquivo nativo do InfoModel 3D (`.im3d`).

| Comando | O que faz |
|---|---|
| `IM3DIMPORT` | Traz um `.im3d` para o desenho aberto (aba InfoModel 3D › Importar) |
| `IM3DEXPORT` | Grava o desenho aberto como `.im3d` (aba InfoModel 3D › Exportar) |
| `-IM3DIMPORT`, `-IM3DEXPORT` | O mesmo sem janelas, para scripts e para o `accoreconsole` |

## O que passa

| Item | Importar | Exportar |
|---|---|---|
| Superfície TIN | objeto do Civil 3D, com os mesmos triângulos | sim |
| Alinhamento (retas, curvas, espirais, igualdades de estaca) | objeto, conferido contra o arquivo | sim |
| Greide e perfil do terreno | objeto; o do terreno fica ligado à superfície | sim |
| Pontos COGO e grupos | objeto | sim |
| Feature lines | objeto | sim |
| Vista de perfil | objeto (a aparência vem do estilo do Civil 3D) | sim |
| Redes de tubulação | só desenho, dados guardados no DWG | sim |
| Bueiros | um objeto por bueiro: bloco com os sólidos (tubos ou células, berço, bocas) e os dados num Property Set | voltam os guardados (mudanças feitas no Civil 3D ainda não) |
| Lotes, seções de bueiro, estilos do InfoModel | só desenho, dados guardados no DWG | voltam os guardados |
| Corredores, seções transversais, superelevação, etiquetas | não | não |
| Desenho 2D | espaço do modelo | tudo, com os layouts |

O que fica de fora aparece sempre no relatório do fim.

## Partes

- `src/Core`: o arquivo `.im3d`, o LandXML e a limpeza do DXF. Não depende da Autodesk; testado em `tests/`.
- `src/Plugin`: comandos, janelas e a conversa com a API do Civil 3D.
- `dados/deb.json`: as peças do dissipador DEB, tiradas da família DEB de `resources/drainage/dnit_ipr736_superficial.json`
  (branch drenagem-celular, f3a9da6), sem as pedras. A forma dos bueiros em `src/Core/Culvert.cs` repete a de `src/Drainage.cpp` (62fdcf2).
- `bundle/` e `installer/`: pacote do Autoloader da Autodesk e o instalador (NSIS, sem senha de administrador).

## Compilar

`./build.sh [arquivo.im3d saida.im3d]` com o SDK do .NET 10 e o NSIS (Linux ou WSL). As DLLs da API vêm do NuGet só
como referência, não é preciso ter o Civil 3D. O teste com o Civil 3D de verdade é à parte.
