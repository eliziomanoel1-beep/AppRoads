cmake_minimum_required(VERSION 3.21)

project(AppRoads VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets PrintSupport Svg Network Xml Sql LinguistTools)
qt_standard_project_setup()

qt_add_executable(AppRoads WIN32
    src/main.cpp
    src/Calc.h
    src/Calc.cpp
    src/QuickCalc.h
    src/QuickCalc.cpp
    src/LayerSheet.h
    src/LayerSheet.cpp
    src/Geometry.h
    src/Properties.h
    src/Properties.cpp
    src/Entity.h
    src/Entity.cpp
    src/Modeler.cpp
    src/Solid3D.h
    src/Solid3D.cpp
    src/Im3d.h
    src/Im3d.cpp
    src/LandXml.h
    src/LandXml.cpp
    src/Drainage.h
    src/Drainage.cpp
    src/DrainageHydraulics.cpp
    src/DrainageStudy.cpp
    src/DrainageSections.cpp
    src/DrainageCatchment.h
    src/DrainageCatchment.cpp
    src/SurfaceDrainage.h
    src/SurfaceDrainage.cpp src/SurfaceFlow.cpp
    src/Spreadsheet.h
    src/Spreadsheet.cpp
    src/CivilEntity.h
    src/CivilEntity.cpp
    src/CivilDesign.h
    src/CivilDesign.cpp
    src/LayerStandard.h
    src/LayerStandard.cpp
    src/CivilStyles.h
    src/CivilStyles.cpp
    src/CivilStyleDialog.h
    src/CivilStyleDialog.cpp
    src/CivilViews.cpp
    src/LinkedData.h
    src/LinkedData.cpp
    src/CivilSections.h
    src/CivilSections.cpp
    src/SurfaceAnalysis.h
    src/SurfaceAnalysis.cpp
    src/CivilAnnotations.cpp
    src/CivilGrading.cpp
    src/CivilSurvey.cpp
    src/CivilCorridor.cpp
    src/CivilPipes.cpp
    src/CivilQuantities.cpp
    src/Export3D.h
    src/Export3D.cpp
    src/StepExport.cpp
    src/ToolManagerSolid.cpp
    src/Boundary.h
    src/Boundary.cpp
    src/Dxf.h
    src/Dxf.cpp
    src/DxfR12.cpp
    src/OsnapDialog.h
    src/OsnapDialog.cpp
    src/OptionsDialog.cpp
    src/Theme.cpp
    src/AppOptions.cpp
    src/TextEditor.h
    src/TextEditor.cpp
    src/Modify.h
    src/Modify.cpp
    src/ModifyCorner.cpp
    src/Buffer.cpp
    src/ToolManagerModify.cpp
    src/ToolManagerDraw.cpp
    src/ToolManagerDim.cpp
    src/Dimension.cpp
    src/MLeader.cpp
    src/Table.cpp
    src/ToolManagerMLeader.cpp
    src/ToolManagerTable.cpp
    src/Constraint.cpp
    src/ToolManagerConstraint.cpp
    src/ToolManagerMeasureGeom.cpp
    src/ToolManagerXClip.cpp
    src/ToolManagerAlign.cpp
    src/ToolManagerArrayPath.cpp
    src/ToolManager3DPoly.cpp
    src/ToolManagerCivil.cpp
    src/PathArray.cpp
    src/Xref.cpp
    src/Geodesy.cpp
    src/Gis.h
    src/GisCrs.cpp
    src/GisVector.cpp
    src/GisGeoPackage.cpp
    src/GisDrawing.cpp
    src/GisRaster.cpp
    src/Units.h
    src/Units.cpp
    src/ToolManagerEdit.cpp
    src/ModifyEdit.cpp
    src/ToolManagerXform.cpp
    src/StartPage.cpp
    src/ToolManagerDraw2.cpp
    src/CommandCatalog.cpp
    src/ToolManagerBlock.cpp
    src/ClipboardData.cpp
    src/DynamicBlock.cpp
    src/BlockParams.h
    src/Plot.h
    src/Plot.cpp
    src/PlotDialog.h
    src/PlotDialog.cpp
    src/Icons.h
    src/Icons.cpp
    src/Icons3D.cpp
    src/IconsCivil.cpp
    src/Document.h
    src/Document.cpp
    src/ToolManager.h
    src/ToolManager.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/MainWindowEdit.cpp
    src/MainWindow3D.cpp
    src/MainWindowCivil.cpp
    src/MainWindowGis.cpp
    src/MainWindowDrainage.cpp
    src/MainWindowSurfaceDrainage.cpp
    src/MainWindowCivilTools.cpp
    src/MainWindowCivilStyles.cpp
    src/MainWindowStationTracker.cpp
    src/MainWindowLinkedData.cpp
    src/MainWindowSections.cpp
    src/MainWindowParcels.cpp
    src/MainWindowSurfaceAnalysis.cpp
    src/MainWindowAnnotations.cpp
    src/MainWindowGrading.cpp
    src/MainWindowSurvey.cpp
    src/MainWindowCorridor.cpp
    src/MainWindowPipes.cpp
    src/MainWindowQuantities.cpp
    src/ObjectViewer.h
    src/ObjectViewer.cpp
    src/MainWindowRefEdit.cpp
    src/MainWindowLayoutTools.cpp
    src/MainWindowRename.cpp
    src/MainWindowAudit.cpp
    src/MainWindowArray.cpp
    src/DrawingView.h
    src/DrawingView.cpp
    src/DrawingView3D.cpp
    src/ImageDetail.h
    src/ImageDetail.cpp
    src/CommandLine.h
    src/CommandLine.cpp
    src/ColorDialog.h
    src/ColorDialog.cpp
    src/LayerDialog.h
    src/LayerDialog.cpp
    src/XrefDialogs.cpp
    src/FindReplaceDialog.cpp
    src/FindText.cpp
    src/DesignCenter.cpp
    src/BlocksPalette.h
    src/BlocksPalette.cpp
    src/CoordSysDialogs.cpp
    src/UnitsDialog.h
    src/UnitsDialog.cpp
    src/MapTiles.h
    src/MapTiles.cpp
    src/DimStyleDialog.cpp
    src/StyleManagerDialog.cpp
    src/MLeaderStyleDialog.cpp
    src/TableStyleDialog.cpp
    src/LayerStatesDialog.h
    src/LayerStatesDialog.cpp
    src/BlockDialogs.h
    src/BlockDialogs.cpp
    src/TextStyleDialog.h
    src/TextStyleDialog.cpp
    src/PropertiesPanel.h
    src/PropertiesPanel.cpp
    src/Ribbon.h
    src/Ribbon.cpp
)

target_link_libraries(AppRoads PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::PrintSupport
    Qt6::GuiPrivate
    Qt6::Svg
    Qt6::Xml
    Qt6::Sql
)

# Identidade visual: Ã­cone do programa (.exe e atalho), logo, tela de abertura,
# fontes (licenÃ§a OFL) e Ã­cones da faixa de ferramentas.
file(GLOB BRAND_ICONS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} resources/brand/icons/*.svg)
qt_add_resources(AppRoads "brand"
    PREFIX "/brand"
    BASE resources/brand
    FILES
        resources/brand/logotipo-escuro-1200.png
        resources/brand/simbolo-escuro-512.png
        resources/brand/icone-256.png
        resources/brand/splash-720x420.png
        resources/brand/splash-1440x840.png
        resources/brand/arrow-up.png
        resources/brand/arrow-down.png
        resources/brand/arrow-up-off.png
        resources/brand/arrow-down-off.png
        resources/brand/ifc.png
        resources/brand/fonts/Inter-opsz-wght.ttf
        resources/brand/fonts/SpaceGrotesk-wght.ttf
        resources/brand/fonts/JetBrainsMono-wght.ttf
        ${BRAND_ICONS}
)
if(WIN32)
    target_sources(AppRoads PRIVATE src/app.rc)
    target_link_libraries(AppRoads PRIVATE shell32)
endif()

# TraduÃ§Ã£o para portuguÃªs (o inglÃªs Ã© o idioma do cÃ³digo-fonte)
# Nome do programa para o usuÃ¡rio: InfoModel 3D.exe
set_target_properties(AppRoads PROPERTIES OUTPUT_NAME "InfoModel 3D")
qt_add_translations(AppRoads TS_FILES translations/approads_pt_BR.ts)
# Textos das janelas do prÃ³prio Qt (escolher cor, arquivo...) em portuguÃªs, dentro do programa.
set(QTBASE_PT_QM "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_pt_BR.qm")
if(EXISTS "${QTBASE_PT_QM}")
    qt_add_resources(AppRoads "qtbase_translations" PREFIX "/i18n" BASE "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}"
        FILES "${QTBASE_PT_QM}")
endif()

if(MSVC)
    # /utf-8: textos em portuguÃªs com acentos no cÃ³digo-fonte
    target_compile_options(AppRoads PRIVATE /W4 /utf-8 /permissive-)
endif()

# Teste automÃ¡tico dos comandos (sem janela)
qt_add_executable(tools_test
    tests/tools_test.cpp
    src/Calc.cpp
    src/LayerSheet.cpp
    src/Properties.cpp
    src/Boundary.cpp
    src/Dxf.cpp
    src/DxfR12.cpp
    src/Entity.cpp
    src/Modeler.cpp
    src/Solid3D.h
    src/Solid3D.cpp
    src/Im3d.h
    src/Im3d.cpp
    src/LandXml.h
    src/LandXml.cpp
    src/Drainage.h
    src/Drainage.cpp
    src/DrainageHydraulics.cpp
    src/DrainageStudy.cpp
    src/DrainageSections.cpp
    src/DrainageCatchment.h
    src/DrainageCatchment.cpp
    src/SurfaceDrainage.h
    src/SurfaceDrainage.cpp src/SurfaceFlow.cpp
    src/Spreadsheet.h
    src/Spreadsheet.cpp
    src/CivilEntity.h
    src/CivilEntity.cpp
    src/CivilDesign.cpp
    src/LayerStandard.cpp
    src/CivilStyles.cpp
    src/CivilViews.cpp
    src/LinkedData.h
    src/LinkedData.cpp
    src/CivilSections.h
    src/CivilSections.cpp
    src/SurfaceAnalysis.h
    src/SurfaceAnalysis.cpp
    src/CivilAnnotations.cpp
    src/CivilGrading.cpp
    src/CivilSurvey.cpp
    src/CivilCorridor.cpp
    src/CivilPipes.cpp
    src/CivilQuantities.cpp
    src/Export3D.h
    src/Export3D.cpp
    src/StepExport.cpp
    src/ToolManagerSolid.cpp
    src/Document.cpp
    src/ToolManager.cpp
    src/ToolManagerModify.cpp
    src/ToolManagerDraw.cpp
    src/ToolManagerDim.cpp
    src/Dimension.cpp
    src/MLeader.cpp
    src/Table.cpp
    src/ToolManagerMLeader.cpp
    src/ToolManagerTable.cpp
    src/Constraint.cpp
    src/ToolManagerConstraint.cpp
    src/FindText.cpp
    src/ToolManagerMeasureGeom.cpp
    src/ToolManagerXClip.cpp
    src/ToolManagerAlign.cpp
    src/ToolManagerArrayPath.cpp
    src/ToolManager3DPoly.cpp
    src/ToolManagerCivil.cpp
    src/PathArray.cpp
    src/Xref.cpp
    src/Geodesy.cpp
    src/Gis.h
    src/GisCrs.cpp
    src/GisVector.cpp
    src/GisGeoPackage.cpp
    src/GisDrawing.cpp
    src/GisRaster.cpp
    src/Units.h
    src/Units.cpp
    src/MapTiles.h
    src/MapTiles.cpp
    src/ToolManagerEdit.cpp
    src/ModifyEdit.cpp
    src/ToolManagerXform.cpp
    src/ToolManagerDraw2.cpp
    src/CommandCatalog.cpp
    src/ToolManagerBlock.cpp
    src/ClipboardData.cpp
    src/DynamicBlock.cpp
    src/BlockParams.h
    src/Modify.cpp
    src/ModifyCorner.cpp
    src/Buffer.cpp
    src/Plot.cpp
    src/Document.h
    src/ToolManager.h
)
# Drenagem: catálogo DNIT IPR-736 (bueiros), lido pelo Drainage.cpp em :/drainage/
foreach(target AppRoads tools_test)
    qt_add_resources(${target} "drainage_${target}"
        PREFIX "/drainage"
        BASE resources/drainage
        FILES resources/drainage/dnit_ipr736_oac.json resources/drainage/dnit_ipr736_superficial.json)
endforeach()
target_link_libraries(tools_test PRIVATE Qt6::Gui Qt6::GuiPrivate Qt6::PrintSupport Qt6::Network Qt6::Xml Qt6::Sql)
if(MSVC)
    target_compile_options(tools_test PRIVATE /utf-8 /permissive-)
endif()

# SÃ³lidos 3D: Open CASCADE (gratuito, LGPL com exceÃ§Ã£o), instalado em C:\OCCT.
set(OCCT_ROOT "C:/OCCT/opencascade-8.0.2-vc14-64" CACHE PATH "Pasta do Open CASCADE")
set(OCCT_3RDPARTY "C:/OCCT/3rdparty-vc14-64" CACHE PATH "Bibliotecas que o Open CASCADE usa (TBB, jemalloc)")
set(OCCT_LIBS TKernel TKMath TKG2d TKG3d TKGeomBase TKGeomAlgo TKBRep TKTopAlgo TKPrim TKBO TKBool TKFillet TKOffset TKMesh TKShHealing)
set(OCCT_DLLS)
foreach(lib ${OCCT_LIBS})
    list(APPEND OCCT_DLLS "${OCCT_ROOT}/win64/vc14/bin/${lib}.dll")
endforeach()
list(APPEND OCCT_DLLS "${OCCT_3RDPARTY}/tbb-2021.13.0-x64/bin/tbb12.dll" "${OCCT_3RDPARTY}/tbb-2021.13.0-x64/bin/tbbmalloc.dll" "${OCCT_3RDPARTY}/jemalloc-vc14-64/bin/jemalloc.dll")
# STEP: carregado só quando se exporta (delay load). As bibliotecas de visualização que ele puxa
# (TKService: FreeImage, freetype, ffmpeg) só são necessárias nessa hora.
set(OCCT_STEP_LIBS TKDESTEP TKXSBase TKDE)
foreach(lib ${OCCT_STEP_LIBS} TKXCAF TKVCAF TKV3d TKService TKCAF TKLCAF TKCDF TKHLR)
    if(EXISTS "${OCCT_ROOT}/win64/vc14/bin/${lib}.dll")
        list(APPEND OCCT_DLLS "${OCCT_ROOT}/win64/vc14/bin/${lib}.dll")
    endif()
endforeach()
foreach(dll FreeImage.dll freetype.dll openvr_api.dll avcodec-57.dll avformat-57.dll swscale-4.dll avutil-55.dll)
    file(GLOB_RECURSE found "${OCCT_3RDPARTY}/*/${dll}")
    if(found)
        list(GET found 0 one)
        list(APPEND OCCT_DLLS "${one}")
    endif()
endforeach()
foreach(target AppRoads tools_test)
    target_include_directories(${target} SYSTEM PRIVATE "${OCCT_ROOT}/inc")
    target_link_directories(${target} PRIVATE "${OCCT_ROOT}/win64/vc14/lib")
    target_link_libraries(${target} PRIVATE ${OCCT_LIBS} ${OCCT_STEP_LIBS} delayimp)
    # Open CASCADE só é carregado no primeiro uso (comando de sólido, desenho com sólidos): o programa abre mais rápido.
    foreach(lib ${OCCT_LIBS} ${OCCT_STEP_LIBS})
        target_link_options(${target} PRIVATE /DELAYLOAD:${lib}.dll)
    endforeach()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OCCT_DLLS} "$<TARGET_FILE_DIR:${target}>")
endforeach()
