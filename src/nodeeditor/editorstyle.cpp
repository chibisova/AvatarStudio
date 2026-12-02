#include "nodeeditor/editorstyle.h"

namespace EditorStyle {

QColor pinColor(ng::DataType type)
{
    switch (type) {
    case ng::DataType::Number:  return QColor(140, 220, 80);
    case ng::DataType::Integer: return QColor(40, 220, 180);
    case ng::DataType::Boolean: return QColor(200, 50, 50);
    case ng::DataType::String:  return QColor(230, 60, 230);
    case ng::DataType::MHRParameters: return QColor(90, 160, 255);
    case ng::DataType::Mesh:    return QColor(255, 200, 60);
    case ng::DataType::Measurements: return QColor(255, 130, 70);
    case ng::DataType::MeasurementComparison: return QColor(180, 180, 255);
    }
    return QColor(200, 200, 200);
}

QColor statusColor(ng::NodeStatus status)
{
    switch (status) {
    case ng::NodeStatus::Idle:    return QColor(120, 120, 125);
    case ng::NodeStatus::Ready:   return QColor(90, 150, 230);
    case ng::NodeStatus::Running: return QColor(240, 200, 60);
    case ng::NodeStatus::Success: return QColor(80, 200, 110);
    case ng::NodeStatus::Failed:  return QColor(235, 70, 70);
    case ng::NodeStatus::Skipped: return QColor(230, 140, 50);
    }
    return QColor(120, 120, 125);
}

QColor categoryColor(const QString& category)
{
    if (category == QLatin1String("Inputs"))
        return QColor(55, 95, 150);
    if (category == QLatin1String("Math"))
        return QColor(60, 120, 80);
    if (category == QLatin1String("Outputs"))
        return QColor(150, 85, 45);
    if (category == QLatin1String("MHR"))
        return QColor(110, 70, 150);
    if (category == QLatin1String("Mesh"))
        return QColor(60, 130, 140);
    if (category == QLatin1String("Measurement"))
        return QColor(150, 110, 40);
    return QColor(85, 85, 95);
}

} // namespace EditorStyle
