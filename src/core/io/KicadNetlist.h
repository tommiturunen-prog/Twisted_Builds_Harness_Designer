// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Reads a KiCad netlist (File > Export > Netlist, KiCad format) and builds connectors,
// splices and wires from the symbols chosen as connectors. The netlist carries no wire
// data, so color and gauge come from net name endings (parseNetName) or the given defaults.

#include "model/Harness.h"

#include <QByteArray>
#include <QSet>
#include <QStringList>

#include <optional>
#include <vector>

namespace tbh::io {

struct KicadPin
{
    QString number;
    QString name; // the symbol's pin name
};

struct KicadComponent
{
    QString reference;
    QString value;
    QString manufacturer; // symbol field "Manufacturer"
    QString partNumber;   // symbol field "MPN", "Part Number" or "PartNumber"
    std::vector<KicadPin> pins; // natural order of pin numbers (A2 before A10)
};

struct KicadNode
{
    QString reference;
    QString pin;
};

struct KicadNet
{
    QString name; // as in the file
    std::vector<KicadNode> nodes;
};

struct KicadNetlist
{
    std::vector<KicadComponent> components; // natural order of references
    std::vector<KicadNet> nets;
};

// nullopt, with `error` set, when `data` is not a KiCad netlist or has no components.
std::optional<KicadNetlist> parseKicadNetlist(const QByteArray &data, QString *error = nullptr);

// True unless the reference is a resistor, capacitor, inductor or diode (R, C, L, D and a
// number): in a harness schematic ECUs, sensors, relays and fuses are where wires end.
bool looksLikeConnector(const QString &reference);

// What a net name says. The sheet path is dropped, then endings separated by "_" are read:
// a wire color code ("BLK", or "GRN-YEL" for base and stripe) and a gauge ("20AWG",
// "AWG20", "0.75mm2", or a standard mm² size with a decimal point such as "0.75").
// Names KiCad made up ("Net-(...)", "unconnected-(...)") give empty text.
struct NetNameInfo
{
    QString text;
    QString baseColor;
    QString stripeColor;
    std::optional<Gauge> gauge;
};
NetNameInfo parseNetName(const QString &name);

struct KicadImportOptions
{
    QSet<QString> connectorReferences; // the components that become connectors
    Gauge defaultGauge{18, GaugeSystem::Awg};
    QSet<QString> usedSpliceLabels; // already in the harness: new splices skip them
};

struct KicadImport
{
    Harness fragment;   // connectors, splices, wires and schematic placements
    QStringList notes;  // what the user should check, one line each
};

// Two chosen pins on a net give a wire; three or more give a splice with a wire to each.
// Parts that were not chosen are left out (and named in the notes).
KicadImport buildFromKicadNetlist(const KicadNetlist &netlist, const KicadImportOptions &options);

} // namespace tbh::io
