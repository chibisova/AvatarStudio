#pragma once

#include <QString>
#include <QVector3D>

namespace human {

enum class LengthUnit { Millimetre, Centimetre, Metre };
enum class Axis { PosX, NegX, PosY, NegY, PosZ, NegZ };
enum class Handedness { Right, Left };

double unitToCentimetres(LengthUnit unit);
QString unitName(LengthUnit unit); // "mm", "cm", "m"
QString axisName(Axis axis);       // "+X", "-Z", ...

// How body directions map onto mesh axes, plus the length unit.
// MHR: cm, subject's left +X, up +Y, forward (facing) +Z - right-handed.
struct CoordinateSystem
{
    LengthUnit unit = LengthUnit::Centimetre;
    Axis left = Axis::PosX;    // subject's anatomical left
    Axis up = Axis::PosY;
    Axis forward = Axis::PosZ; // direction the subject faces

    // Valid when left, up and forward use three different base axes.
    bool isValid(QString* error = nullptr) const;
    // Right-handed when (left, up, forward) form a right-handed basis,
    // i.e. left x up = forward.
    Handedness handedness() const;
    QString toString() const; // e.g. "cm, left +X, up +Y, forward +Z"

    bool operator==(const CoordinateSystem& other) const;
    bool operator!=(const CoordinateSystem& other) const { return !(*this == other); }
};

// Exact change of basis between two valid coordinate systems: a signed axis
// permutation (rotation or mirror) and a unit scale. Not a model conversion.
class CoordinateTransform
{
public:
    // Identity.
    CoordinateTransform();
    // `from` and `to` must be valid.
    static CoordinateTransform between(const CoordinateSystem& from, const CoordinateSystem& to);

    QVector3D mapPosition(const QVector3D& p) const; // rotate/mirror, then scale
    QVector3D mapNormal(const QVector3D& n) const;   // rotate/mirror only

    // True when the transform mirrors (determinant -1): triangle winding
    // must be reversed for faces to keep pointing outward.
    bool reversesHandedness() const { return m_determinant < 0; }
    bool isIdentity() const;
    double scale() const { return m_scale; }

private:
    // Row r of the 3x3 matrix has a single non-zero entry m_sign[r] at
    // column m_column[r].
    int m_column[3];
    float m_sign[3];
    float m_scale;
    int m_determinant;
};

} // namespace human
