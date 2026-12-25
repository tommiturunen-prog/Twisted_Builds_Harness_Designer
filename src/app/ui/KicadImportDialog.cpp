// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/KicadImportDialog.h"

#include "ui/properties/PanelWidgets.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace tbh::app {

KicadImportDialog::KicadImportDialog(const io::KicadNetlist &netlist, const Gauge &defaultGauge, QWidget *parent)
    : QDialog(parent), m_defaultGauge(defaultGauge)
{
    setWindowTitle(tr("Import KiCad Netlist"));
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(tr("Checked symbols are added as connectors on the current sheet, with a wire for "
                                "each net between them. Check everything a wire ends on, such as ECUs, sensors, relays "
                                "and fuses."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_components = new QTreeWidget;
    m_components->setRootIsDecorated(false);
    m_components->setHeaderLabels({tr("Symbol"), tr("Value"), tr("Pins")});
    m_components->setAccessibleName(tr("Symbols in the netlist"));
    for (const io::KicadComponent &c : netlist.components) {
        auto *item = new QTreeWidgetItem(m_components, {c.reference, c.value, QString::number(c.pins.size())});
        item->setCheckState(0, io::looksLikeConnector(c.reference) ? Qt::Checked : Qt::Unchecked);
    }
    m_components->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(m_components);

    auto *form = new QFormLayout;
    m_gauge = new GaugeEditor;
    m_gauge->setValue(defaultGauge);
    form->addRow(tr("Gauge when the net name gives none:"), m_gauge);
    layout->addLayout(form);

    auto *hint = new QLabel(tr("A netlist has no wire colors. End a net name in KiCad with a color and a size "
                               "to set them, for example TPS_BLK_0.75 or CLT_GRN-YEL_20AWG."));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Import"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_components, &QTreeWidget::itemChanged, this, &KicadImportDialog::updateButtons);
    updateButtons();
    resize(480, 460);
}

io::KicadImportOptions KicadImportDialog::options() const
{
    io::KicadImportOptions options;
    for (int i = 0; i < m_components->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *item = m_components->topLevelItem(i);
        if (item->checkState(0) == Qt::Checked)
            options.connectorReferences.insert(item->text(0));
    }
    options.defaultGauge = m_gauge->value().value_or(m_defaultGauge);
    return options;
}

void KicadImportDialog::setChecked(const QString &reference, bool checked)
{
    for (QTreeWidgetItem *item : m_components->findItems(reference, Qt::MatchExactly))
        item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
}

void KicadImportDialog::updateButtons()
{
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!options().connectorReferences.isEmpty());
}

} // namespace tbh::app
