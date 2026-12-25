// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "io/KicadNetlist.h"

#include <QDialog>

class QDialogButtonBox;
class QTreeWidget;

namespace tbh::app {

class GaugeEditor;

// File > Import KiCad Netlist: which symbols are connectors (all but R, C, L and D are preselected)
// and the gauge of wires whose net name gives none.
class KicadImportDialog : public QDialog
{
    Q_OBJECT

public:
    KicadImportDialog(const io::KicadNetlist &netlist, const Gauge &defaultGauge, QWidget *parent = nullptr);

    io::KicadImportOptions options() const;
    void setChecked(const QString &reference, bool checked);

private:
    void updateButtons();

    QTreeWidget *m_components;
    GaugeEditor *m_gauge;
    QDialogButtonBox *m_buttons;
    Gauge m_defaultGauge;
};

} // namespace tbh::app
