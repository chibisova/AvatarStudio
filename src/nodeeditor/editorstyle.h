#pragma once

#include "nodegraph/node.h"

#include <QColor>
#include <QString>

// Colours and metrics shared by the node editor items.
namespace EditorStyle {

QColor pinColor(ng::DataType type);
QColor statusColor(ng::NodeStatus status);
QColor categoryColor(const QString& category);

inline const QColor kCanvasBackground(30, 30, 33);
inline const QColor kGridMinor(40, 40, 44);
inline const QColor kGridMajor(52, 52, 58);
inline const QColor kNodeBody(42, 42, 47, 245);
inline const QColor kNodeBorder(14, 14, 16);
inline const QColor kSelection(255, 170, 40);
inline const QColor kText(230, 230, 230);
inline const QColor kTextDim(150, 150, 155);

} // namespace EditorStyle
