// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/KicadNetlist.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace tbh::io {

namespace {

// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::KicadNetlist)
};

// One s-expression: an atom, or a list whose first atom is its tag.
struct Node
{
    QString atom;
    std::vector<Node> items;
    bool isList = false;

    QString tag() const { return isList && !items.empty() && !items.front().isList ? items.front().atom : QString(); }
    const Node *child(QLatin1StringView name) const
    {
        for (const Node &n : items)
            if (n.tag() == name)
                return &n;
        return nullptr;
    }
    // The first value of child `name`: "J1" in (comp (ref "J1")).
    QString value(QLatin1StringView name) const
    {
        const Node *n = child(name);
        return n && n->items.size() > 1 ? n->items[1].atom : QString();
    }
};

class Reader
{
public:
    explicit Reader(const QString &text) : m_text(text) {}

    // nullopt on unbalanced parentheses, an open string or nesting too deep to be a netlist.
    std::optional<Node> read()
    {
        skipSpace();
        if (!take(u'('))
            return std::nullopt;
        return list(0);
    }

private:
    static constexpr int kMaxDepth = 64;

    void skipSpace()
    {
        while (m_pos < m_text.size() && m_text[m_pos].isSpace())
            ++m_pos;
    }
    bool take(QChar c)
    {
        if (m_pos >= m_text.size() || m_text[m_pos] != c)
            return false;
        ++m_pos;
        return true;
    }

    // Reads up to the ')' of a list whose '(' is already taken.
    std::optional<Node> list(int depth)
    {
        Node node;
        node.isList = true;
        while (true) {
            skipSpace();
            if (m_pos >= m_text.size())
                return std::nullopt;
            if (take(u')'))
                return node;
            if (take(u'(')) {
                if (depth >= kMaxDepth)
                    return std::nullopt;
                std::optional<Node> child = list(depth + 1);
                if (!child)
                    return std::nullopt;
                node.items.push_back(std::move(*child));
            } else {
                Node atom;
                if (take(u'"')) {
                    while (m_pos < m_text.size() && m_text[m_pos] != u'"') {
                        if (m_text[m_pos] == u'\\' && m_pos + 1 < m_text.size()) {
                            ++m_pos;
                            atom.atom += m_text[m_pos] == u'n' ? QChar(u'\n') : m_text[m_pos];
                        } else {
                            atom.atom += m_text[m_pos];
                        }
                        ++m_pos;
                    }
                    if (!take(u'"'))
                        return std::nullopt;
                } else {
                    while (m_pos < m_text.size() && !m_text[m_pos].isSpace() && m_text[m_pos] != u'('
                           && m_text[m_pos] != u')')
                        atom.atom += m_text[m_pos++];
                }
                node.items.push_back(std::move(atom));
            }
        }
    }

    const QString &m_text;
    qsizetype m_pos = 0;
};

// KiCad writes "/" typed in a name as "{slash}".
QString unescaped(QString text)
{
    return text.replace(QLatin1String("{slash}"), QLatin1String("/"));
}

// Digit runs compare as numbers ("2" before "10", "A2" before "A10"). Not QCollator: its
// numeric mode does nothing in the C locale on some platforms.
bool naturalLess(const QString &a, const QString &b)
{
    qsizetype i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            qsizetype x = i, y = j;
            while (x < a.size() && a[x].isDigit())
                ++x;
            while (y < b.size() && b[y].isDigit())
                ++y;
            while (i < x - 1 && a[i] == u'0')
                ++i;
            while (j < y - 1 && b[j] == u'0')
                ++j;
            if (x - i != y - j)
                return x - i < y - j;
            for (; i < x; ++i, ++j)
                if (a[i] != b[j])
                    return a[i] < b[j];
        } else {
            if (a[i] != b[j])
                return a[i] < b[j];
            ++i;
            ++j;
        }
    }
    return a.size() - i < b.size() - j;
}

// "~" is KiCad's "no name"; generic connector symbols name their pins "Pin_1".
QString meaningfulPinName(const QString &name)
{
    static const QRegularExpression generic(QStringLiteral("^(~|Pin_?\\d+)?$"));
    return generic.match(name).hasMatch() ? QString() : unescaped(name);
}

std::optional<Gauge> gaugeFrom(const QString &token)
{
    static const QRegularExpression awg(QStringLiteral("^(?:AWG(\\d{1,2})|(\\d{1,2})AWG)$"));
    static const QRegularExpression metric(QStringLiteral("^(\\d+(?:\\.\\d+)?)mm(?:2|²)$"));
    static const QRegularExpression decimal(QStringLiteral("^\\d+\\.\\d+$"));
    if (const auto m = awg.match(token); m.hasMatch())
        return Gauge{m.captured(m.captured(1).isEmpty() ? 2 : 1).toDouble(), GaugeSystem::Awg};
    if (const auto m = metric.match(token); m.hasMatch() && m.captured(1).toDouble() > 0)
        return Gauge{m.captured(1).toDouble(), GaugeSystem::Mm2};
    // Without a unit only standard wire sizes, so "V_3.3" stays a voltage.
    static constexpr double kSizes[] = {0.13, 0.22, 0.25, 0.35, 0.5, 0.75, 1.0, 1.5, 2.5, 4.0, 6.0};
    if (decimal.match(token).hasMatch()) {
        const double value = token.toDouble();
        if (std::find(std::begin(kSizes), std::end(kSizes), value) != std::end(kSizes))
            return Gauge{value, GaugeSystem::Mm2};
    }
    return std::nullopt;
}

bool isColorCode(const QString &code)
{
    static const QStringList codes = {
        QStringLiteral("BLK"), QStringLiteral("BRN"), QStringLiteral("RED"), QStringLiteral("ORN"),
        QStringLiteral("YEL"), QStringLiteral("GRN"), QStringLiteral("BLU"), QStringLiteral("VIO"),
        QStringLiteral("GRY"), QStringLiteral("WHT"), QStringLiteral("PNK"), QStringLiteral("TAN"),
        QStringLiteral("LT GRN"), QStringLiteral("DK GRN"), QStringLiteral("LT BLU"), QStringLiteral("DK BLU")};
    return codes.contains(code);
}

} // namespace

std::optional<KicadNetlist> parseKicadNetlist(const QByteArray &data, QString *error)
{
    auto fail = [&](const QString &message) -> std::optional<KicadNetlist> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    const QString text = QString::fromUtf8(data);
    const std::optional<Node> root = Reader(text).read();
    if (root && root->tag() == QLatin1String("kicad_sch"))
        return fail(Tr::tr("This is a KiCad schematic. In KiCad's schematic editor use File > Export > Netlist "
                           "(KiCad format) and open the .net file."));
    if (!root || root->tag() != QLatin1String("export"))
        return fail(Tr::tr("Not a KiCad netlist, or the file is damaged."));

    KicadNetlist netlist;
    // Pins of each library symbol, keyed "lib:part".
    QHash<QString, std::vector<KicadPin>> libPins;
    if (const Node *parts = root->child(QLatin1String("libparts"))) {
        for (const Node &part : parts->items) {
            const Node *pins = part.child(QLatin1String("pins"));
            if (part.tag() != QLatin1String("libpart") || !pins)
                continue;
            std::vector<KicadPin> &list = libPins[part.value(QLatin1String("lib")) + u':' + part.value(QLatin1String("part"))];
            for (const Node &pin : pins->items)
                if (pin.tag() == QLatin1String("pin"))
                    list.push_back({pin.value(QLatin1String("num")), pin.value(QLatin1String("name"))});
        }
    }
    if (const Node *components = root->child(QLatin1String("components"))) {
        for (const Node &comp : components->items) {
            if (comp.tag() != QLatin1String("comp"))
                continue;
            KicadComponent c;
            c.reference = comp.value(QLatin1String("ref"));
            c.value = unescaped(comp.value(QLatin1String("value")));
            if (const Node *source = comp.child(QLatin1String("libsource")))
                c.pins = libPins.value(source->value(QLatin1String("lib")) + u':' + source->value(QLatin1String("part")));
            // (fields (field (name "MPN") "x")), and in newer files (property (name "MPN") (value "x")).
            auto field = [&](const QString &name, const QString &value) {
                if (name.compare(QLatin1String("Manufacturer"), Qt::CaseInsensitive) == 0)
                    c.manufacturer = value;
                else if (name.compare(QLatin1String("MPN"), Qt::CaseInsensitive) == 0
                         || name.compare(QLatin1String("PartNumber"), Qt::CaseInsensitive) == 0
                         || name.compare(QLatin1String("Part Number"), Qt::CaseInsensitive) == 0)
                    c.partNumber = value;
            };
            if (const Node *fields = comp.child(QLatin1String("fields")))
                for (const Node &f : fields->items)
                    if (f.tag() == QLatin1String("field") && f.items.size() > 2)
                        field(f.value(QLatin1String("name")), f.items[2].atom);
            for (const Node &p : comp.items)
                if (p.tag() == QLatin1String("property") && p.child(QLatin1String("value")))
                    field(p.value(QLatin1String("name")), p.value(QLatin1String("value")));
            if (!c.reference.isEmpty())
                netlist.components.push_back(std::move(c));
        }
    }
    if (netlist.components.empty())
        return fail(Tr::tr("The netlist has no components."));
    if (const Node *nets = root->child(QLatin1String("nets"))) {
        for (const Node &net : nets->items) {
            if (net.tag() != QLatin1String("net"))
                continue;
            KicadNet n;
            n.name = net.value(QLatin1String("name"));
            for (const Node &node : net.items)
                if (node.tag() == QLatin1String("node"))
                    n.nodes.push_back({node.value(QLatin1String("ref")), node.value(QLatin1String("pin"))});
            netlist.nets.push_back(std::move(n));
        }
    }

    // A pin that is on a net but missing from its library symbol is still a pin.
    for (KicadComponent &c : netlist.components) {
        QSet<QString> known;
        for (const KicadPin &p : c.pins)
            known.insert(p.number);
        for (const KicadNet &net : netlist.nets)
            for (const KicadNode &node : net.nodes)
                if (node.reference == c.reference && !known.contains(node.pin)) {
                    known.insert(node.pin);
                    c.pins.push_back({node.pin, {}});
                }
        std::stable_sort(c.pins.begin(), c.pins.end(),
                         [](const KicadPin &a, const KicadPin &b) { return naturalLess(a.number, b.number); });
    }
    std::stable_sort(netlist.components.begin(), netlist.components.end(),
                     [](const KicadComponent &a, const KicadComponent &b) {
                         return naturalLess(a.reference, b.reference);
                     });
    return netlist;
}

bool looksLikeConnector(const QString &reference)
{
    static const QRegularExpression pattern(QStringLiteral("^[RCLD]\\d+$"));
    return !pattern.match(reference).hasMatch();
}

NetNameInfo parseNetName(const QString &name)
{
    NetNameInfo info;
    if (name.startsWith(QLatin1String("Net-(")) || name.startsWith(QLatin1String("unconnected-(")))
        return info;
    // "/Engine/TPS": the sheet path is not part of the signal's name.
    QStringList parts = name.mid(name.lastIndexOf(u'/') + 1).split(u'_');
    // Endings in either order; the first part is always the name.
    while (parts.size() > 1) {
        const QString last = unescaped(parts.last());
        if (!info.gauge) {
            if (const std::optional<Gauge> gauge = gaugeFrom(last)) {
                info.gauge = gauge;
                parts.removeLast();
                continue;
            }
        }
        if (info.baseColor.isEmpty()) {
            // Base color, or base and stripe as "GRN-YEL" or "GRN/YEL".
            static const QRegularExpression separator(QStringLiteral("[-/]"));
            const QStringList colors = last.split(separator);
            if (colors.size() <= 2 && std::all_of(colors.begin(), colors.end(), isColorCode)) {
                info.baseColor = colors.first();
                info.stripeColor = colors.size() > 1 ? colors.last() : QString();
                parts.removeLast();
                continue;
            }
        }
        break;
    }
    info.text = unescaped(parts.join(u'_'));
    return info;
}

KicadImport buildFromKicadNetlist(const KicadNetlist &netlist, const KicadImportOptions &options)
{
    KicadImport result;
    Harness &fragment = result.fragment;

    // "ref\npin" -> the pin made for it.
    QHash<QString, std::pair<std::size_t, std::size_t>> pinAt;
    auto key = [](const QString &ref, const QString &pin) { return QString(ref + u'\n' + pin); };
    for (const KicadComponent &comp : netlist.components) {
        if (!options.connectorReferences.contains(comp.reference))
            continue;
        if (comp.pins.empty()) {
            result.notes << Tr::tr("%1 has no pins and was left out.").arg(comp.reference);
            continue;
        }
        if (comp.pins.size() > std::size_t(kMaxPins)) {
            result.notes << Tr::tr("%1 has more than %2 pins and was left out.").arg(comp.reference).arg(kMaxPins);
            continue;
        }
        Connector c;
        c.id = newId();
        c.label = comp.reference;
        c.description = comp.value;
        c.manufacturer = comp.manufacturer;
        c.partNumber = comp.partNumber;
        for (const KicadPin &p : comp.pins) {
            Pin pin;
            pin.id = newId();
            pin.label = p.number;
            pin.circuitText = meaningfulPinName(p.name);
            pinAt.insert(key(comp.reference, p.number), {fragment.connectors.size(), c.pins.size()});
            c.pins.push_back(std::move(pin));
        }
        fragment.connectors.push_back(std::move(c));
    }

    int spliceNumber = 0;
    for (const KicadNet &net : netlist.nets) {
        const NetNameInfo info = parseNetName(net.name);
        std::vector<PinRef> ends;
        QStringList left;   // pins of parts not imported
        QString pinText;    // the first meaningful pin name on the net
        QSet<QString> seen; // a node listed twice is one pin
        for (const KicadNode &node : net.nodes) {
            const QString k = key(node.reference, node.pin);
            if (seen.contains(k))
                continue;
            seen.insert(k);
            const auto it = pinAt.constFind(k);
            if (it == pinAt.constEnd()) {
                left << node.reference + u':' + node.pin;
                continue;
            }
            Connector &c = fragment.connectors[it->first];
            Pin &pin = c.pins[it->second];
            if (pinText.isEmpty())
                pinText = pin.circuitText;
            ends.push_back({c.id, pin.id});
        }
        if (ends.empty())
            continue;
        const QString text = info.text.isEmpty() ? pinText : info.text;
        // A named net names its pins; otherwise each keeps its own pin name.
        for (const PinRef &end : ends) {
            const auto c = std::find_if(fragment.connectors.begin(), fragment.connectors.end(),
                                        [&](const Connector &x) { return x.id == end.connectorId; });
            for (Pin &pin : c->pins)
                if (pin.id == end.pinId && (!info.text.isEmpty() || pin.circuitText.isEmpty()))
                    pin.circuitText = text;
        }
        const QString shown = text.isEmpty() ? net.name : text;
        if (!left.isEmpty())
            result.notes << Tr::tr("Net %1 also connects to %2, which is not imported.")
                                .arg(shown, left.join(QLatin1String(", ")));
        if (ends.size() < 2)
            continue;

        auto wire = [&](const WireEnd &a, const WireEnd &b) {
            Wire w;
            w.id = newId();
            w.name = text;
            w.endA = a;
            w.endB = b;
            w.baseColor = info.baseColor;
            w.stripeColor = info.stripeColor;
            w.gauge = info.gauge.value_or(options.defaultGauge);
            fragment.wires.push_back(std::move(w));
        };
        if (ends.size() == 2) {
            wire(ends[0], ends[1]);
            continue;
        }
        Splice splice;
        splice.id = newId();
        do {
            splice.label = QStringLiteral("S%1").arg(++spliceNumber);
        } while (options.usedSpliceLabels.contains(splice.label));
        for (const PinRef &end : ends)
            wire(end, SpliceRef{splice.id});
        result.notes << Tr::tr("Net %1 joins %2 pins at splice %3. Check that a splice is how you want it built.")
                            .arg(shown)
                            .arg(ends.size())
                            .arg(splice.label);
        fragment.splices.push_back(std::move(splice));
    }

    // Schematic: the connector with the most wires (an ECU) at the top of the left column, the
    // others on whichever of the two columns is shorter, splices spread down between them.
    // Positions are on the 20-unit grid.
    QHash<QString, int> wired;
    for (const Wire &w : fragment.wires)
        for (const WireEnd *end : {&w.endA, &w.endB})
            if (const auto *pin = std::get_if<PinRef>(end))
                ++wired[pin->connectorId];
    const Connector *main = nullptr;
    for (const Connector &c : fragment.connectors)
        if (!main || wired.value(c.id) > wired.value(main->id))
            main = &c;
    double leftY = 0, rightY = 0;
    auto place = [&](const Connector &c, bool left) {
        double &y = left ? leftY : rightY;
        SchematicPlacement placement;
        placement.position = QPointF(left ? 0 : 800, y);
        fragment.schematic.placements[c.id] = placement;
        y += 120 + 20.0 * double(c.pins.size()); // header, rows and a gap
    };
    if (main)
        place(*main, true);
    for (const Connector &c : fragment.connectors)
        if (&c != main)
            place(c, leftY < rightY);
    const double height = std::max(leftY, rightY);
    const double step = std::max(60.0, 20.0 * std::floor(height / double(fragment.splices.size() + 1) / 20.0));
    double spliceY = 60;
    for (const Splice &s : fragment.splices) {
        SchematicPlacement placement;
        placement.position = QPointF(540, spliceY);
        fragment.schematic.placements[s.id] = placement;
        spliceY += step;
    }
    return result;
}

} // namespace tbh::io
