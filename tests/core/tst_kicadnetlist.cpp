// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/HarnessJson.h"
#include "io/KicadNetlist.h"

#include <QFile>
#include <QTest>

using namespace tbh;

// data/kicad_harness.net was exported by KiCad 7 (kicad-cli) from a small schematic:
// J1 (ECU, pins A1 TPS, A2 CLT, A3 5V_OUT, B1 VR+, B2 SPARE), J2/J3/J4 (3-pin sensors), R1.
class TestKicadNetlist : public QObject
{
    Q_OBJECT

private slots:
    void netNames();
    void parsesKicadExport();
    void pinsSortByNumber();
    void buildsConnectorsWiresAndSplices();
    void leavesUnchosenPartsOut();
    void rejectsOtherFiles();

private:
    static io::KicadNetlist sample()
    {
        QFile file(QStringLiteral(TBH_DATA_DIR "/kicad_harness.net"));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return io::parseKicadNetlist(file.readAll()).value_or(io::KicadNetlist{});
    }
};

void TestKicadNetlist::netNames()
{
    auto info = io::parseNetName(QStringLiteral("/Engine/TPS_BLK_0.75"));
    QCOMPARE(info.text, QStringLiteral("TPS"));
    QCOMPARE(info.baseColor, QStringLiteral("BLK"));
    QVERIFY(info.stripeColor.isEmpty());
    QVERIFY((info.gauge == Gauge{0.75, GaugeSystem::Mm2}));

    info = io::parseNetName(QStringLiteral("/CLT_20AWG_GRN{slash}YEL"));
    QCOMPARE(info.text, QStringLiteral("CLT"));
    QCOMPARE(info.baseColor, QStringLiteral("GRN"));
    QCOMPARE(info.stripeColor, QStringLiteral("YEL"));
    QVERIFY((info.gauge == Gauge{20, GaugeSystem::Awg}));

    // Not endings: a voltage, a signal number, and a name that is only a color.
    for (const char *name : {"V_3.3", "INJ_1", "RED", "SENSOR_GND"}) {
        info = io::parseNetName(QString::fromLatin1(name));
        QCOMPARE(info.text, QString::fromLatin1(name));
        QVERIFY(info.baseColor.isEmpty());
        QVERIFY(!info.gauge);
    }
    QVERIFY(io::parseNetName(QStringLiteral("Net-(J4-Pin_2)")).text.isEmpty());
    QVERIFY(io::parseNetName(QStringLiteral("unconnected-(J1-SPARE-PadB2)")).text.isEmpty());
}

void TestKicadNetlist::parsesKicadExport()
{
    const io::KicadNetlist netlist = sample();
    QCOMPARE(netlist.components.size(), 5u);
    QCOMPARE(netlist.components[0].reference, QStringLiteral("J1"));
    QCOMPARE(netlist.components[0].value, QStringLiteral("MaxxECU MINI"));
    QCOMPARE(netlist.components[0].pins.size(), 5u);
    QCOMPARE(netlist.components[0].pins[0].number, QStringLiteral("A1"));
    QCOMPARE(netlist.components[0].pins[4].number, QStringLiteral("B2"));
    QCOMPARE(netlist.nets.size(), 9u);
    QVERIFY(io::looksLikeConnector(QStringLiteral("J1")));
    QVERIFY(!io::looksLikeConnector(QStringLiteral("R1")));
    for (const char *reference : {"U1", "K1", "F2", "WBO1", "CN3"})
        QVERIFY(io::looksLikeConnector(QString::fromLatin1(reference)));
}

void TestKicadNetlist::pinsSortByNumber()
{
    const auto netlist = io::parseKicadNetlist(
        "(export (components (comp (ref \"J10\")) (comp (ref \"J2\") (libsource (lib \"a\") (part \"b\"))))"
        " (libparts (libpart (lib \"a\") (part \"b\") (pins (pin (num \"10\")) (pin (num \"2\"))"
        " (pin (num \"A10\")) (pin (num \"1\")) (pin (num \"A2\"))))))");
    QVERIFY(netlist);
    QCOMPARE(netlist->components[0].reference, QStringLiteral("J2"));
    QStringList numbers;
    for (const io::KicadPin &pin : netlist->components[0].pins)
        numbers << pin.number;
    QCOMPARE(numbers.join(u' '), QStringLiteral("1 2 10 A2 A10"));
}

void TestKicadNetlist::buildsConnectorsWiresAndSplices()
{
    io::KicadImportOptions options;
    options.connectorReferences = {QStringLiteral("J1"), QStringLiteral("J2"), QStringLiteral("J3"),
                                   QStringLiteral("J4")};
    options.defaultGauge = {0.5, GaugeSystem::Mm2};
    const io::KicadImport result = io::buildFromKicadNetlist(sample(), options);
    const Harness &h = result.fragment;

    QCOMPARE(h.connectors.size(), 4u); // 5 + 3 + 3 + 3 pins
    QCOMPARE(h.connectors[0].pins.size(), 5u);
    // +5V: three pins -> splice and 3 wires; CLT, TPS and VR+: one wire each. 3 + 3 = 6.
    QCOMPARE(h.splices.size(), 1u);
    QCOMPARE(h.wires.size(), 6u);

    const auto &ecu = h.connectors[0].pins;
    QCOMPARE(ecu[0].circuitText, QStringLiteral("TPS"));
    QCOMPARE(ecu[2].circuitText, QStringLiteral("+5V")); // the net name, not the pin name 5V_OUT
    QCOMPARE(ecu[4].circuitText, QStringLiteral("SPARE")); // unconnected: the pin name
    QCOMPARE(h.connectors[1].pins[1].circuitText, QStringLiteral("TPS"));
    QVERIFY(h.connectors[1].pins[2].circuitText.isEmpty()); // "Pin_3" says nothing

    for (const Wire &w : h.wires) {
        if (w.name == QLatin1String("TPS")) {
            QCOMPARE(w.baseColor, QStringLiteral("BLK"));
            QVERIFY((w.gauge == Gauge{0.75, GaugeSystem::Mm2}));
        } else if (w.name == QLatin1String("CLT")) {
            QCOMPARE(w.stripeColor, QStringLiteral("YEL"));
            QVERIFY((w.gauge == Gauge{20, GaugeSystem::Awg}));
        } else {
            QVERIFY((w.gauge == Gauge{0.5, GaugeSystem::Mm2})); // the default
        }
    }
    QCOMPARE(result.notes.size(), 2); // the splice, and R1 on the J4:2 net

    // The result is a loadable harness: no dangling references.
    options.usedSpliceLabels = {QStringLiteral("S1")};
    QCOMPARE(io::buildFromKicadNetlist(sample(), options).fragment.splices.front().label, QStringLiteral("S2"));
    QString error;
    QVERIFY2(io::deserializeHarness(io::serializeHarness(h), &error).has_value(), qPrintable(error));
}

void TestKicadNetlist::leavesUnchosenPartsOut()
{
    io::KicadImportOptions options;
    options.connectorReferences = {QStringLiteral("J1"), QStringLiteral("J2")};
    const io::KicadImport result = io::buildFromKicadNetlist(sample(), options);
    // +5V (J1, J2) and TPS (J1, J2) are wires; J3, J4 are named in notes for +5V, CLT, VR+.
    QCOMPARE(result.fragment.connectors.size(), 2u);
    QCOMPARE(result.fragment.wires.size(), 2u);
    QVERIFY(result.fragment.splices.empty());
    QCOMPARE(result.notes.size(), 3);
    QCOMPARE(result.fragment.connectors[0].pins[3].circuitText, QStringLiteral("VR+"));
}

void TestKicadNetlist::rejectsOtherFiles()
{
    for (const char *data : {"", "hello", "(export (version \"E\"", "(kicad_sch (version 1))", "(export)"}) {
        QString error;
        QVERIFY(!io::parseKicadNetlist(data, &error));
        QVERIFY(!error.isEmpty());
    }
    QVERIFY(!io::parseKicadNetlist(QByteArray(100000, '(')));
}

QTEST_GUILESS_MAIN(TestKicadNetlist)
#include "tst_kicadnetlist.moc"
