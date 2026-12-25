// SPDX-License-Identifier: GPL-3.0-or-later
#include "Document.h"
#include "SelectionModel.h"
#include "io/KicadNetlist.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicView.h"
#include "ui/KicadImportDialog.h"

#include <QDialogButtonBox>
#include <QFile>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

class TestKicadImport : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_kicadimport"_s);
        QSettings().clear();
    }

    // The dialog leaves R1 out, the import goes onto the sheet, and one undo removes it all.
    void dialogAndInsert()
    {
        QFile file(QStringLiteral(TBH_DATA_DIR "/kicad_harness.net"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto netlist = io::parseKicadNetlist(file.readAll());
        QVERIFY(netlist);

        KicadImportDialog dialog(*netlist, Gauge{0.5, GaugeSystem::Mm2});
        QCOMPARE(dialog.options().connectorReferences,
                 QSet<QString>({u"J1"_s, u"J2"_s, u"J3"_s, u"J4"_s}));
        QVERIFY((dialog.options().defaultGauge == Gauge{0.5, GaugeSystem::Mm2}));
        auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        for (const QString &ref : {u"J1"_s, u"J2"_s, u"J3"_s, u"J4"_s})
            dialog.setChecked(ref, false);
        QVERIFY(!ok->isEnabled());
        for (const QString &ref : {u"J1"_s, u"J2"_s, u"J3"_s, u"J4"_s})
            dialog.setChecked(ref, true);
        QVERIFY(ok->isEnabled());

        Document document;
        SelectionModel selection{document.model()};
        SchematicView view(&document, &selection);
        view.resize(1200, 800);
        view.insertAssembly(io::buildFromKicadNetlist(*netlist, dialog.options()).fragment);
        const Harness &h = document.model()->harness();
        QCOMPARE(h.connectors.size(), size_t(4));
        QCOMPARE(h.splices.size(), size_t(1));
        QCOMPARE(h.wires.size(), size_t(6));
        QCOMPARE(h.wires[0].circuitId, u"C001"_s);

        if (const QString shots = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !shots.isEmpty()) {
            dialog.grab().save(shots + u"/kicad-dialog.png"_s);
            view.show();
            view.zoomToFit();
            view.grab().save(shots + u"/kicad-schematic.png"_s);
        }

        document.undoStack()->undo();
        QVERIFY(document.model()->harness().connectors.empty());
        QVERIFY(document.model()->harness().wires.empty());
        QVERIFY(!document.undoStack()->canUndo());
    }
};

QTEST_MAIN(TestKicadImport)
#include "tst_kicadimport.moc"
