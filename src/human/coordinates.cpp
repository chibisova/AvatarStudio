#include "human/coordinates.h"

namespace human {

namespace {

int baseAxis(Axis axis)
{
    return int(axis) / 2; // X=0, Y=1, Z=2
}

float axisSign(Axis axis)
{
    return int(axis) % 2 == 0 ? 1.0f : -1.0f;
}

QVector3D axisVector(Axis axis)
{
    QVector3D v;
    v[baseAxis(axis)] = axisSign(axis);
    return v;
}

} // namespace

double unitToCentimetres(LengthUnit unit)
{
    switch (unit) {
    case LengthUnit::Millimetre: return 0.1;
    case LengthUnit::Centimetre: return 1.0;
    case LengthUnit::Metre:      return 100.0;
    }
    return 1.0;
}

QString unitName(LengthUnit unit)
{
    switch (unit) {
    case LengthUnit::Millimetre: return QStringLiteral("mm");
    case LengthUnit::Centimetre: return QStringLiteral("cm");
    case LengthUnit::Metre:      return QStringLiteral("m");
    }
    return QString();
}

QString axisName(Axis axis)
{
    static const char* names[] = { "+X", "-X", "+Y", "-Y", "+Z", "-Z" };
    return QString::fromLatin1(names[int(axis)]);
}

bool CoordinateSystem::isValid(QString* error) const
{
    const int a = baseAxis(left), b = baseAxis(up), c = baseAxis(forward);
    if (a == b || b == c || a == c) {
        if (error)
            *error = QStringLiteral("Coordinate system (%1) uses an axis twice.").arg(toString());
        return false;
    }
    return true;
}

Handedness CoordinateSystem::handedness() const
{
    const QVector3D cross = QVector3D::crossProduct(axisVector(left), axisVector(up));
    return QVector3D::dotProduct(cross, axisVector(forward)) > 0 ? Handedness::Right
                                                                  : Handedness::Left;
}

QString CoordinateSystem::toString() const
{
    return QStringLiteral("%1, left %2, up %3, forward %4")
        .arg(unitName(unit), axisName(left), axisName(up), axisName(forward));
}

bool CoordinateSystem::operator==(const CoordinateSystem& other) const
{
    return unit == other.unit && left == other.left && up == other.up && forward == other.forward;
}

CoordinateTransform::CoordinateTransform()
    : m_column{ 0, 1, 2 }
    , m_sign{ 1.0f, 1.0f, 1.0f }
    , m_scale(1.0f)
    , m_determinant(1)
{
}

CoordinateTransform CoordinateTransform::between(const CoordinateSystem& from,
                                                 const CoordinateSystem& to)
{
    Q_ASSERT(from.isValid() && to.isValid());
    CoordinateTransform t;

    // For each body direction d: the source component along from.d becomes
    // the target component along to.d.
    const Axis fromAxes[3] = { from.left, from.up, from.forward };
    const Axis toAxes[3] = { to.left, to.up, to.forward };
    for (int d = 0; d < 3; ++d) {
        const int row = baseAxis(toAxes[d]);
        t.m_column[row] = baseAxis(fromAxes[d]);
        t.m_sign[row] = axisSign(toAxes[d]) * axisSign(fromAxes[d]);
    }

    // Determinant of a signed permutation matrix: permutation parity x signs.
    int inversions = 0;
    for (int i = 0; i < 3; ++i) {
        for (int j = i + 1; j < 3; ++j) {
            if (t.m_column[i] > t.m_column[j])
                ++inversions;
        }
    }
    const float signProduct = t.m_sign[0] * t.m_sign[1] * t.m_sign[2];
    t.m_determinant = (inversions % 2 == 0 ? 1 : -1) * (signProduct > 0 ? 1 : -1);
    t.m_scale = float(unitToCentimetres(from.unit) / unitToCentimetres(to.unit));
    return t;
}

QVector3D CoordinateTransform::mapNormal(const QVector3D& n) const
{
    // Orthogonal matrix: its inverse transpose is itself.
    return QVector3D(m_sign[0] * n[m_column[0]], m_sign[1] * n[m_column[1]],
                     m_sign[2] * n[m_column[2]]);
}

QVector3D CoordinateTransform::mapPosition(const QVector3D& p) const
{
    const QVector3D mapped = mapNormal(p);
    return m_scale == 1.0f ? mapped : mapped * m_scale;
}

bool CoordinateTransform::isIdentity() const
{
    return m_scale == 1.0f && m_column[0] == 0 && m_column[1] == 1 && m_column[2] == 2
        && m_sign[0] > 0 && m_sign[1] > 0 && m_sign[2] > 0;
}

} // namespace human
