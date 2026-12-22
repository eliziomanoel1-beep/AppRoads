#!/bin/sh
# Compila o plugin para todas as versões, testa a leitura/gravação e monta o instalador (precisa de dotnet 10 e nsis).
set -e
cd "$(dirname "$0")"
dotnet build -c Release -v q InfoModel3D.Civil3D.csproj
dotnet run -c Release --project tests/CoreTests.csproj -- "$@"
B=out/InfoModel3D.bundle
rm -rf out
mkdir -p $B/Contents/net48 $B/Contents/net8 $B/Contents/net10
cp bundle/PackageContents.xml $B/
cp bin/Release/net48/InfoModel3D.Civil3D.dll $B/Contents/net48/
cp bin/Release/net8.0-windows/InfoModel3D.Civil3D.dll $B/Contents/net8/
cp bin/Release/net10.0-windows/InfoModel3D.Civil3D.dll $B/Contents/net10/
makensis -V2 -DBUNDLE="$PWD/$B" -DSAIDA="$PWD/out/InfoModel3D-Civil3D-Setup.exe" installer/instalador.nsi
ls -l out
