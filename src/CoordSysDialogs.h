#pragma once

#include "Geodesy.h"

#include <QDialog>
#include <QWidget>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QSpinBox;

// Escolha de um sistema: datum, projeção (UTM / LTM / Lat-Long), fuso, hemisfério.
class CoordSystemEditor : public QWidget
{
    Q_OBJECT

public:
    explicit CoordSystemEditor(bool allowGeographic, QWidget* parent = nullptr);
    void setSystem(const geo::CoordSystem& cs);
    geo::CoordSystem system() const;
    void suggestFromLongitude(double lonDeg);

signals:
    void changed();

private:
    void updateEnabled();
    QComboBox* m_datum = nullptr;
    QComboBox* m_projection = nullptr;
    QSpinBox* m_zone = nullptr;
    QComboBox* m_hemisphere = nullptr;
    QDoubleSpinBox* m_cm = nullptr;
    QLabel* m_info = nullptr;
    bool m_allowGeographic;
};

// COORDSYS: sistema de coordenadas do desenho (e converter o desenho para outro).
class CoordSysDialog : public QDialog
{
    Q_OBJECT

public:
    CoordSysDialog(const QString& currentKey, const WorldPoint& sample, QWidget* parent = nullptr);
    geo::CoordSystem system() const;
    bool convertDrawing() const;

private:
    CoordSystemEditor* m_editor = nullptr;
    QRadioButton* m_keep = nullptr;
    QRadioButton* m_convert = nullptr;
    QLabel* m_preview = nullptr;
    bool m_hadSystem = false;
    geo::CoordSystem m_old;
    WorldPoint m_sample;
};

// CONVCOORD: converter um ponto entre sistemas.
class CoordConvertDialog : public QDialog
{
    Q_OBJECT

public:
    struct Actions
    {
        std::function<void()> pick;                     // fecha, pede o ponto e reabre
        std::function<void(const WorldPoint&)> addPoint; // ponto no sistema do desenho
    };
    CoordConvertDialog(const geo::CoordSystem* drawing, Actions actions, QWidget* parent = nullptr);
    void setInput(const geo::CoordSystem& cs, const WorldPoint& p);

private:
    void convert();
    bool readInput(WorldPoint& out) const;
    const geo::CoordSystem* m_drawing;
    Actions m_actions;
    CoordSystemEditor* m_from = nullptr;
    CoordSystemEditor* m_to = nullptr;
    QLineEdit* m_a = nullptr;
    QLineEdit* m_b = nullptr;
    QLabel* m_aLabel = nullptr;
    QLabel* m_bLabel = nullptr;
    QLabel* m_result = nullptr;
    WorldPoint m_resultPoint;
    bool m_valid = false;
};
