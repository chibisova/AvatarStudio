#pragma once

#include "human/humanmesh.h"

#include <QObject>

namespace ng {
class Graph;
}

namespace human {

class MeshDisplay;

// Application-level glue between graph execution and the 3D viewer.
//
// Graph execution has no side effects; this bridge observes the graph and,
// whenever a "3D Viewport" node finishes with Success (freshly executed or
// reusing its cache), shows the mesh on its input in the MeshDisplay.
// Representation-independent: what the manual controls do with a displayed
// mesh is decided by whoever listens to meshDisplayed().
class ViewportBridge : public QObject
{
    Q_OBJECT

public:
    ViewportBridge(ng::Graph* graph, MeshDisplay* display, QObject* parent = nullptr);

signals:
    void message(const QString& text, bool isError);
    void meshDisplayed(const human::HumanMeshPtr& mesh);

private:
    void onNodeStateChanged(const QString& nodeId);

    ng::Graph* m_graph;
    MeshDisplay* m_display;
};

} // namespace human
