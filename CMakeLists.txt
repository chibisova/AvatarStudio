cmake_minimum_required(VERSION 3.21)

project(AvatarStudio
    VERSION 0.1
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGLWidgets)

# Node graph core: data model, execution and serialization. Depends on
# QtCore only so it can be tested and reused without any UI.
add_library(NodeGraphCore STATIC
    src/nodegraph/datatype.h src/nodegraph/datatype.cpp
    src/nodegraph/node.h src/nodegraph/node.cpp
    src/nodegraph/graph.h src/nodegraph/graph.cpp
    src/nodegraph/noderegistry.h src/nodegraph/noderegistry.cpp
    src/nodegraph/basicnodes.h src/nodegraph/basicnodes.cpp
    src/nodegraph/graphexecutor.h src/nodegraph/graphexecutor.cpp
    src/nodegraph/graphserializer.h src/nodegraph/graphserializer.cpp
)
target_include_directories(NodeGraphCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(NodeGraphCore PUBLIC Qt6::Core)

# Representation-independent human model types (mesh, topology, coordinates,
# representation + capability interfaces). Qt Core + Gui only; no node graph,
# no measurement, no widgets, no OpenGL.
add_library(HumanModelCore STATIC
    src/human/coordinates.h src/human/coordinates.cpp
    src/human/humanmesh.h src/human/humanmesh.cpp
    src/human/representation.h src/human/representation.cpp
    src/human/meshdisplay.h
)
target_include_directories(HumanModelCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(HumanModelCore PUBLIC Qt6::Core Qt6::Gui)

# Viewport-side geometry preparation (coordinate conversion). No OpenGL, so
# it can be tested headless.
add_library(ViewerCore STATIC
    src/viewer/displaygeometry.h src/viewer/displaygeometry.cpp
)
target_link_libraries(ViewerCore PUBLIC HumanModelCore)

# Measurement data types, units, comparison and their nodes. Qt Core only.
add_library(MeasurementNodes STATIC
    src/measure/measurements.h src/measure/measurements.cpp
    src/measure/measurementnodes.h src/measure/measurementnodes.cpp
)
target_include_directories(MeasurementNodes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(MeasurementNodes PUBLIC NodeGraphCore)

# MHR identity model and its graph nodes. Qt Core + Gui (QVector3D) only:
# no widgets, no OpenGL, so execution stays independent of rendering.
# Generic graph integration of human meshes: Mesh wire payload, 3D Viewport
# node, viewport bridge. Representation-independent.
add_library(HumanNodes STATIC
    src/humannodes/humannodes.h src/humannodes/humannodes.cpp
    src/humannodes/viewportbridge.h src/humannodes/viewportbridge.cpp
)
target_include_directories(HumanNodes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(HumanNodes PUBLIC NodeGraphCore HumanModelCore)

# Measurement of human meshes: provider interface + registry, generic
# Anthropometric Measurement node. Depends on HumanModelCore (never the
# other way round).
add_library(MeshMeasurement STATIC
    src/meshmeasure/measurementprovider.h src/meshmeasure/measurementprovider.cpp
    src/meshmeasure/measurenode.h src/meshmeasure/measurenode.cpp
)
target_include_directories(MeshMeasurement PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(MeshMeasurement PUBLIC MeasurementNodes HumanModelCore NodeGraphCore)

# MHR: model data, representation adapter, MHR nodes, measurement provider,
# viewer controller (no widgets).
add_library(MHRNodes STATIC
    src/mhridentitydata.h src/mhridentitydata.cpp
    src/mhr/mhrmodel.h src/mhr/mhrmodel.cpp
    src/mhr/mhrtypes.h
    src/mhr/mhrrepresentation.h src/mhr/mhrrepresentation.cpp
    src/mhr/mhrnodes.h src/mhr/mhrnodes.cpp
    src/mhr/measurementbackend.h src/mhr/measurementbackend.cpp
    src/mhr/mhrviewercontroller.h src/mhr/mhrviewercontroller.cpp
)
target_include_directories(MHRNodes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(MHRNodes PUBLIC HumanNodes MeshMeasurement Qt6::Gui)

# Visual node editor (Qt Graphics View) built on top of the core.
add_library(NodeGraphEditor STATIC
    src/nodeeditor/editorstyle.h src/nodeeditor/editorstyle.cpp
    src/nodeeditor/pinitem.h src/nodeeditor/pinitem.cpp
    src/nodeeditor/nodeitem.h src/nodeeditor/nodeitem.cpp
    src/nodeeditor/connectionitem.h src/nodeeditor/connectionitem.cpp
    src/nodeeditor/nodescene.h src/nodeeditor/nodescene.cpp
    src/nodeeditor/nodeview.h src/nodeeditor/nodeview.cpp
    src/nodeeditor/nodepropertiespanel.h src/nodeeditor/nodepropertiespanel.cpp
    src/nodeeditor/nodeeditorwidget.h src/nodeeditor/nodeeditorwidget.cpp
)
target_link_libraries(NodeGraphEditor PUBLIC NodeGraphCore Qt6::Widgets)

# Experiment results panel (Widgets) for Measurement Comparison nodes.
add_library(ExperimentUI STATIC
    src/measureui/experimentresultspanel.h src/measureui/experimentresultspanel.cpp
)
target_link_libraries(ExperimentUI PUBLIC MeasurementNodes Qt6::Widgets)

add_executable(AvatarStudio
    src/main.cpp
    src/openglwidget.h src/openglwidget.cpp
    src/objloader.h src/objloader.cpp
    src/camera.h src/camera.cpp
    src/hoverable_slider.h src/hoverable_slider.cpp
)

target_link_libraries(AvatarStudio
    PRIVATE
        NodeGraphEditor
        MHRNodes
        ViewerCore
        ExperimentUI
        Qt6::Widgets
        Qt6::OpenGLWidgets
)

option(AVATARSTUDIO_BUILD_TESTS "Build unit tests" ON)
if(AVATARSTUDIO_BUILD_TESTS)
    find_package(Qt6 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        enable_testing()
        add_executable(tst_nodegraph tests/tst_nodegraph.cpp)
        target_link_libraries(tst_nodegraph PRIVATE NodeGraphCore Qt6::Test)
        add_test(NAME tst_nodegraph COMMAND tst_nodegraph)

        add_executable(tst_nodeeditor tests/tst_nodeeditor.cpp)
        target_link_libraries(tst_nodeeditor PRIVATE NodeGraphEditor Qt6::Test)
        add_test(NAME tst_nodeeditor COMMAND tst_nodeeditor)
        add_executable(tst_mhrnodes tests/tst_mhrnodes.cpp)
        target_link_libraries(tst_mhrnodes PRIVATE MHRNodes Qt6::Test)
        target_compile_definitions(tst_mhrnodes PRIVATE
            AVATARSTUDIO_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")
        add_test(NAME tst_mhrnodes COMMAND tst_mhrnodes)

        add_executable(tst_humanmodel tests/tst_humanmodel.cpp)
        target_link_libraries(tst_humanmodel PRIVATE ViewerCore Qt6::Test)
        add_test(NAME tst_humanmodel COMMAND tst_humanmodel)

        add_executable(tst_measurements tests/tst_measurements.cpp)
        target_link_libraries(tst_measurements PRIVATE MeasurementNodes Qt6::Test)
        add_test(NAME tst_measurements COMMAND tst_measurements)

        add_executable(tst_mhrmeasure tests/tst_mhrmeasure.cpp)
        target_link_libraries(tst_mhrmeasure PRIVATE MHRNodes Qt6::Test)
        target_compile_definitions(tst_mhrmeasure PRIVATE
            AVATARSTUDIO_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME tst_mhrmeasure COMMAND tst_mhrmeasure)

        add_executable(tst_experimentui tests/tst_experimentui.cpp)
        target_link_libraries(tst_experimentui PRIVATE ExperimentUI Qt6::Test)
        add_test(NAME tst_experimentui COMMAND tst_experimentui)
        set_tests_properties(tst_experimentui PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

        # Editor + MHR nodes + the real viewer widget (displayMesh needs no GL).
        add_executable(tst_mhrviewer tests/tst_mhrviewer.cpp
            src/openglwidget.h src/openglwidget.cpp
            src/objloader.h src/objloader.cpp
            src/camera.h src/camera.cpp)
        target_include_directories(tst_mhrviewer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(tst_mhrviewer PRIVATE
            NodeGraphEditor MHRNodes ViewerCore Qt6::OpenGLWidgets Qt6::Test)
        target_compile_definitions(tst_mhrviewer PRIVATE
            AVATARSTUDIO_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models")
        add_test(NAME tst_mhrviewer COMMAND tst_mhrviewer)
        set_tests_properties(tst_mhrviewer PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

        # Runs without a display (CI, ssh).
        set_tests_properties(tst_nodeeditor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "Qt6::Test not found, unit tests disabled")
    endif()
endif()
