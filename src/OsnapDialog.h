#pragma once

#include <QDialog>

#include <array>

class QCheckBox;

// Janela "Object Snap Settings" (como a aba Object Snap do Drafting
// Settings do AutoCAD): liga/desliga o OSNAP e escolhe os modos.
class OsnapDialog : public QDialog
{
    Q_OBJECT

public:
    OsnapDialog(bool enabled, quint32 modes, QWidget* parent = nullptr);

    bool osnapEnabled() const;
    quint32 modes() const;

private:
    QCheckBox* m_enabled = nullptr;
    std::array<QCheckBox*, 14> m_boxes{};
};
