#include "AllocationTab.h"
#include "MemoryBar.h"
#include "Theme.h"
#include "Terminal.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

AllocationTab::AllocationTab(QWidget* parent) : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 16, 0, 0);
    root->setSpacing(14);

    // --- Controls -----------------------------------------------------------------
    auto* controls = Theme::card();
    auto* cl = new QHBoxLayout(controls);
    cl->setContentsMargins(18, 14, 18, 14);
    cl->setSpacing(10);

    m_size = new QSpinBox;
    m_size->setRange(1, 999);
    m_size->setValue(20);
    m_size->setSuffix(" KB");
    m_size->setMinimumWidth(100);

    m_algo = new QComboBox;
    m_algo->addItems({"First Fit", "Best Fit", "Worst Fit"});
    m_algo->setMinimumWidth(120);

    auto* allocBtn   = Theme::button("Allocate", "primary");
    auto* compactBtn = Theme::button("Compact memory");
    auto* resetBtn   = Theme::button("Reset");

    auto* sizeLbl = Theme::caption("Request");
    auto* algoLbl = Theme::caption("Algorithm");
    cl->addWidget(sizeLbl);
    cl->addWidget(m_size);
    cl->addSpacing(6);
    cl->addWidget(algoLbl);
    cl->addWidget(m_algo);
    cl->addWidget(allocBtn);
    cl->addStretch();
    cl->addWidget(compactBtn);
    cl->addWidget(resetBtn);
    root->addWidget(controls);

    // --- Memory map -------------------------------------------------------------
    auto* mapCard = Theme::card();
    auto* ml = new QVBoxLayout(mapCard);
    ml->setContentsMargins(18, 14, 18, 14);
    ml->setSpacing(8);
    auto* head = new QHBoxLayout;
    head->addWidget(Theme::heading("Physical memory"));
    head->addStretch();
    head->addWidget(Theme::caption("Click a process to free it. Neighbouring holes merge on release."));
    ml->addLayout(head);

    m_bar = new MemoryBar;
    m_bar->setTopSpace(36);
    m_bar->setClickable([this](int i) { return i < int(m_mm.getBlocks().size()) && m_mm.getBlocks()[i].pid != -1; });
    ml->addWidget(m_bar);

    m_hint = Theme::caption("");
    ml->addWidget(m_hint);

    auto* stats = new QHBoxLayout;
    stats->setSpacing(28);
    m_free    = new StatTile("Free");
    m_largest = new StatTile("Largest hole");
    m_frag    = new StatTile("Fragmentation");
    stats->addWidget(m_free);
    stats->addWidget(m_largest);
    stats->addWidget(m_frag);
    stats->addStretch();
    ml->addLayout(stats);
    root->addWidget(mapCard);

    // --- Log --------------------------------------------------------------------
    auto* logCard = Theme::card();
    auto* ll = new QVBoxLayout(logCard);
    ll->setContentsMargins(18, 14, 18, 14);
    ll->addWidget(Theme::heading("Activity"));
    m_log = new LogView;
    ll->addWidget(m_log);
    root->addWidget(logCard, 1);

    // --- Wiring -----------------------------------------------------------------
    connect(allocBtn, &QPushButton::clicked, this, [this] { allocate(); });
    connect(m_size, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { refresh(false); });
    connect(m_algo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { refresh(false); });
    connect(m_bar, &MemoryBar::segmentClicked, this, [this](int i) { release(i); });
    connect(compactBtn, &QPushButton::clicked, this, [this] {
        m_mm.compact();
        m_log->add("Compaction: processes moved to the start, free space merged into one hole.", Theme::gold);
        refresh();
    });
    connect(resetBtn, &QPushButton::clicked, this, [this] {
        m_mm.loadDefaultPreset();
        m_log->add("Memory reset to the default fragmented layout.", Theme::muted);
        refresh();
    });

    m_btn = {{"compact", compactBtn}, {"reset", resetBtn}};
    setupTerminal(root);

    m_log->add("Loaded default layout: P1–P4 with 4 holes.", Theme::muted);
    refresh(false);
}

int AllocationTab::algo() const { return m_algo->currentIndex() + 1; }

void AllocationTab::allocate()
{
    std::string status;
    const bool ok = m_mm.allocate(m_size->value(), algo(), &status);
    m_log->add(QString("%1 · %2").arg(m_algo->currentText(), QString::fromStdString(status)),
               ok ? Theme::hit : Theme::fault);
    refresh();
}

void AllocationTab::release(int index)
{
    const auto& blocks = m_mm.getBlocks();
    if (index < 0 || index >= int(blocks.size()) || blocks[index].pid == -1) return;
    std::string status;
    m_mm.release(blocks[index].pid, &status);
    m_log->add(QString::fromStdString(status) + " Holes coalesced.", Theme::fault);
    refresh();
}

void AllocationTab::refresh(bool animate)
{
    const auto& blocks = m_mm.getBlocks();
    const int pick = m_mm.findHole(m_size->value(), algo());

    QVector<Segment> segs;
    int addr = 0;
    for (int i = 0; i < int(blocks.size()); ++i) {
        const Block& b = blocks[i];
        Segment s;
        s.size = b.size;
        s.free = (b.pid == -1);
        if (s.free) {
            s.key = QString("free@%1/%2").arg(addr).arg(b.size);
        } else {
            s.key = QString("p%1").arg(b.pid);
            s.label = QString("P%1").arg(b.pid);
            s.color = Theme::procColor(b.pid - 1);
        }
        if (i == pick) {
            s.highlight = true;
            s.badge = QString("%1 → here").arg(m_algo->currentText());
        }
        segs.push_back(s);
        addr += b.size;
    }
    m_bar->setSegments(segs, animate);

    int freeMem = 0, largest = 0, frag = 0;
    m_mm.getMetrics(freeMem, largest, frag);
    m_free->setValue(QString("%1 KB").arg(freeMem));
    m_largest->setValue(QString("%1 KB").arg(largest));
    m_frag->setValue(QString("%1%").arg(frag), frag >= 50 ? Theme::fault : (frag > 0 ? QColor("#B7791F") : Theme::hit));

    const int req = m_size->value();
    if (pick >= 0)
        m_hint->setText(QString("%1 places %2 KB in the hole of %3 KB (leftover %4).")
                            .arg(m_algo->currentText()).arg(req).arg(blocks[pick].size).arg(blocks[pick].size - req));
    else if (freeMem >= req)
        m_hint->setText(QString("No single hole fits %1 KB, but %2 KB is free in total. Compact memory, then allocate.")
                            .arg(req).arg(freeMem));
    else
        m_hint->setText(QString("Not enough free memory for %1 KB (%2 KB free).").arg(req).arg(freeMem));
}

// ---------------------------------------------------------------------------
// Terminal: every command sets the same controls / calls the same functions the
// buttons use, so the memory bar, stats and activity log update exactly as on a click.
// ---------------------------------------------------------------------------
namespace {
// "first|ff|1" -> 0, "best|bf|2" -> 1, "worst|wf|3" -> 2, otherwise -1
int parseFit(const QString& s)
{
    const QString t = s.toLower();
    if (t == "first" || t == "ff" || t == "1") return 0;
    if (t == "best" || t == "bf" || t == "2") return 1;
    if (t == "worst" || t == "wf" || t == "3") return 2;
    return -1;
}
} // namespace

void AllocationTab::setupTerminal(QLayout* root)
{
    m_term = new Terminal("alloc");
    m_term->mirror(m_log);
    m_term->setWordSource([this] {
        QStringList w{"first", "best", "worst"};
        for (const Block& b : m_mm.getBlocks())
            if (b.pid != -1) w << QString("P%1").arg(b.pid);
        return w;
    });
    root->addWidget(m_term);
    Terminal* t = m_term;

    // size + optional algorithm -> puts them in the controls; false on bad input
    auto applyArgs = [this, t](const QStringList& a, const QString& usage) {
        int size = 0;
        if (a.isEmpty() || !termInt(a[0], size) || size < m_size->minimum() || size > m_size->maximum()) {
            t->err(QString("usage: %1   (size %2–%3 KB)").arg(usage).arg(m_size->minimum()).arg(m_size->maximum()));
            return false;
        }
        if (a.size() > 1) {
            const int fit = parseFit(a[1]);
            if (fit < 0) { t->err("algorithm must be first, best or worst."); return false; }
            m_algo->setCurrentIndex(fit);
        }
        m_size->setValue(size);
        return true;
    };

    t->addCommand("alloc", "alloc <size> [first|best|worst]", "Allocate a process with the chosen fit",
        [this, t, applyArgs](const QStringList& a) {
            if (!applyArgs(a, "alloc <size> [first|best|worst]")) return;
            int before = 0;
            for (const Block& b : m_mm.getBlocks()) before = std::max(before, b.pid);
            allocate();
            int after = 0, addr = 0, at = -1;
            for (const Block& b : m_mm.getBlocks()) { if (b.pid > after) { after = b.pid; at = addr; } addr += b.size; }
            if (after > before) t->ok(QString("P%1 placed at address %2 KB.").arg(after).arg(at));
            else t->err("nothing allocated. Try 'compact' or a smaller size.");
        });

    t->addCommand("free", "free <pid>", "Release a process (e.g. free P2); neighbouring holes merge",
        [this, t](const QStringList& a) {
            int pid = 0;
            if (a.isEmpty() || !termInt(a[0], pid, true)) { t->err("usage: free <pid>   e.g. free P2"); return; }
            const auto& blocks = m_mm.getBlocks();
            for (int i = 0; i < int(blocks.size()); ++i)
                if (blocks[i].pid == pid) { release(i); return; }
            t->err(QString("P%1 is not in memory.").arg(pid));
        });

    t->addCommand("peek", "peek <size> [first|best|worst]", "Highlight the hole an allocation would use",
        [this, t, applyArgs](const QStringList& a) {
            if (!applyArgs(a, "peek <size> [first|best|worst]")) return;
            refresh(false);
            t->info(m_hint->text());
        });

    t->addCommand("algo", "algo <first|best|worst>", "Select the placement algorithm",
        [this, t](const QStringList& a) {
            const int fit = a.isEmpty() ? -1 : parseFit(a[0]);
            if (fit < 0) { t->info(QString("current algorithm: %1").arg(m_algo->currentText())); return; }
            m_algo->setCurrentIndex(fit);
            t->ok(QString("algorithm set to %1.").arg(m_algo->currentText()));
        });

    t->addCommand("compact", "compact", "Move processes to the start, merge all free space",
        [this](const QStringList&) { m_btn["compact"]->click(); });

    t->addCommand("reset", "reset", "Restore the default layout (P1–P4, four holes)",
        [this](const QStringList&) { m_btn["reset"]->click(); });

    t->addCommand("mem", "mem", "Draw the memory map in the terminal",
        [this, t](const QStringList&) {
            QVector<Terminal::MapBlock> map;
            for (const Block& b : m_mm.getBlocks())
                map.push_back({b.pid == -1 ? QString() : QString("P%1").arg(b.pid), b.size,
                               b.pid == -1 ? QColor() : Theme::procColor(b.pid - 1)});
            t->printMap(map);
        });

    t->addCommand("stats", "stats", "Free memory, largest hole, fragmentation",
        [this, t](const QStringList&) {
            int freeMem = 0, largest = 0, frag = 0;
            m_mm.getMetrics(freeMem, largest, frag);
            int used = 0, procs = 0;
            for (const Block& b : m_mm.getBlocks()) if (b.pid != -1) { used += b.size; ++procs; }
            t->info(QString("processes %1   used %2 KB   free %3 KB   largest hole %4 KB   fragmentation %5%")
                        .arg(procs).arg(used).arg(freeMem).arg(largest).arg(frag));
        });
}
