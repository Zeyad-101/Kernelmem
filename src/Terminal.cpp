#include "Terminal.h"
#include "Theme.h"

#include <QAbstractItemModel>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QTextCharFormat>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>

const QColor Terminal::cText  {"#CFE3D8"};
const QColor Terminal::cOk    {"#5FD39A"};
const QColor Terminal::cErr   {"#FF7A6E"};
const QColor Terminal::cInfo  {"#E8BE5A"};
const QColor Terminal::cDim   {"#6F9384"};
const QColor Terminal::cPrompt{"#D2A441"};

bool termInt(const QString& text, int& out, bool allowPPrefix)
{
    QString t = text.trimmed();
    if (allowPPrefix && (t.startsWith('P') || t.startsWith('p'))) t = t.mid(1);
    bool ok = false;
    out = t.toInt(&ok);
    return ok;
}

Terminal::Terminal(const QString& name, QWidget* parent) : QFrame(parent), m_name(name)
{
    setObjectName("terminal");
    setStyleSheet(
        "QFrame#terminal { background:#0B241B; border:1px solid #1A4D3C; border-radius:10px; }"
        "QTextEdit#termOut { background:transparent; border:none; color:#CFE3D8; padding:0; }"
        "QLineEdit#termIn { background:transparent; border:none; color:#F1F7F3; padding:0; "
        "  selection-background-color:#1F7A5A; }"
        "QLabel#termPrompt { color:#D2A441; background:transparent; }"
        "QLabel#termTitle { color:#6F9384; background:transparent; }"
        "QScrollBar:vertical { background:transparent; width:8px; margin:0; }"
        "QScrollBar::handle:vertical { background:#1F4A3A; border-radius:4px; min-height:20px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:none; }");

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 6, 10, 6);
    lay->setSpacing(2);

    auto* titleRow = new QHBoxLayout;
    titleRow->setSpacing(6);
    auto* dots = new QLabel("<span style='color:#C8463D'>●</span> <span style='color:#D2A441'>●</span> "
                            "<span style='color:#2E8B57'>●</span>");
    dots->setFont(Theme::mono(10));
    dots->setStyleSheet("background:transparent;");
    auto* title = new QLabel(QString("kernelmem · %1 terminal").arg(name));
    title->setObjectName("termTitle");
    title->setFont(Theme::mono(11, true));
    auto* keys = new QLabel("help · ↑↓ history · Tab completes");
    keys->setObjectName("termTitle");
    keys->setFont(Theme::mono(10));
    titleRow->addWidget(dots);
    titleRow->addWidget(title);
    titleRow->addStretch();
    titleRow->addWidget(keys);
    lay->addLayout(titleRow);

    m_out = new QTextEdit;
    m_out->setObjectName("termOut");
    m_out->setReadOnly(true);
    m_out->setFont(Theme::mono(12));
    m_out->setLineWrapMode(QTextEdit::WidgetWidth);
    m_out->setFocusPolicy(Qt::ClickFocus);
    // Up to ~6 lines; shrinks (down to ~2) only on tabs that run short of room.
    m_out->setMinimumHeight(36);
    m_out->setMaximumHeight(100);
    m_out->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    lay->addWidget(m_out);

    auto* inRow = new QHBoxLayout;
    inRow->setSpacing(6);
    m_prompt = new QLabel(QString("kernelmem:%1 $").arg(name));
    m_prompt->setObjectName("termPrompt");
    m_prompt->setFont(Theme::mono(12, true));
    m_in = new QLineEdit;
    m_in->setObjectName("termIn");
    m_in->setFont(Theme::mono(12));
    m_in->setPlaceholderText("type a command, e.g. help");
    m_in->installEventFilter(this);
    inRow->addWidget(m_prompt);
    inRow->addWidget(m_in, 1);
    lay->addLayout(inRow);

    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    connect(m_in, &QLineEdit::returnPressed, this, [this] {
        const QString line = m_in->text();
        m_in->clear();
        execute(line);
    });

    // Clicking the output gives focus back to the input line.
    m_out->viewport()->installEventFilter(this);

    banner();
}

void Terminal::banner()
{
    printSpans({{"▌KernelMem ", cOk}, {m_name, cInfo}, {" console ready. ", cText},
                {"Type ", cDim}, {"help", cPrompt}, {" to list commands.", cDim}});
}

void Terminal::addCommand(const QString& name, const QString& usage, const QString& help, Handler handler)
{
    m_cmds.insert(name.toLower(), Command{usage, help, std::move(handler)});
}

void Terminal::mirror(LogView* log)
{
    connect(log->model(), &QAbstractItemModel::rowsInserted, this, [this, log](const QModelIndex&, int first, int last) {
        if (!m_running) return;
        for (int r = last; r >= first; --r) {          // log inserts newest at the top
            QListWidgetItem* item = log->item(r);
            if (!item) continue;
            QString text = item->text();
            text.remove(QRegularExpression("^\\d\\d:\\d\\d:\\d\\d\\s+"));
            // the coloured dot of the log entry decides the line colour
            const QColor tone = item->icon().pixmap(10, 10).toImage().pixelColor(5, 5);
            QColor c = cText;
            if (tone == Theme::hit || tone == Theme::accent) c = cOk;
            else if (tone == Theme::fault) c = cErr;
            else if (tone == Theme::gold) c = cInfo;
            else if (tone == Theme::muted) c = cDim;
            printSpans({{"  ↳ ", cDim}, {text, c}});
        }
    });
}

void Terminal::print(const QString& text, const QColor& color) { printSpans({{text, color}}); }
void Terminal::ok(const QString& text)   { printSpans({{"  ✔ ", cOk}, {text, cOk}}); }
void Terminal::err(const QString& text)  { printSpans({{"  ✖ ", cErr}, {text, cErr}}); }
void Terminal::info(const QString& text) { printSpans({{"  ", cInfo}, {text, cInfo}}); }
void Terminal::dim(const QString& text)  { printSpans({{"  ", cDim}, {text, cDim}}); }

void Terminal::printSpans(const QVector<QPair<QString, QColor>>& spans)
{
    QTextCursor cur(m_out->document());
    cur.movePosition(QTextCursor::End);
    if (!m_out->document()->isEmpty()) cur.insertBlock();
    for (const auto& s : spans) {
        QTextCharFormat f;
        f.setForeground(s.second);
        cur.insertText(s.first, f);
    }
    m_out->verticalScrollBar()->setValue(m_out->verticalScrollBar()->maximum());
}

void Terminal::printMap(const QVector<MapBlock>& blocks)
{
    int total = 0;
    for (const auto& b : blocks) total += b.size;
    if (total <= 0) { dim("(memory is empty)"); return; }

    const int width = 72;
    QVector<QPair<QString, QColor>> bar{{"  ", cDim}};
    int addr = 0;
    QString addrLine = "  ";
    for (const auto& b : blocks) {
        const QString tag = b.label.isEmpty() ? QString("%1").arg(b.size) : QString("%1:%2").arg(b.label).arg(b.size);
        const int w = std::max(int(tag.size()) + 2, int(std::lround(double(b.size) / total * width)));
        const int padL = (w - int(tag.size())) / 2, padR = w - int(tag.size()) - padL;
        if (b.label.isEmpty()) {
            bar.push_back({QString("░").repeated(padL) + tag + QString("░").repeated(padR), cDim});
        } else {
            bar.push_back({QString("█").repeated(std::max(0, padL - 1)) + " " + tag + " " +
                               QString("█").repeated(std::max(0, padR - 1)),
                           b.color.isValid() ? b.color.lighter(135) : cInfo});
        }
        const QString a = QString::number(addr);
        addrLine += a.leftJustified(w, ' ');
        addr += b.size;
    }
    printSpans(bar);
    print(addrLine + QString::number(addr) + " KB", cDim);
}

void Terminal::execute(const QString& rawLine)
{
    const QString line = rawLine.trimmed();
    printSpans({{QString("kernelmem:%1 $ ").arg(m_name), cPrompt}, {line, QColor("#F1F7F3")}});
    if (line.isEmpty()) return;
    if (m_history.isEmpty() || m_history.last() != line) m_history << line;
    m_histPos = int(m_history.size());

    QStringList parts = line.split(QRegularExpression("[\\s,]+"), Qt::SkipEmptyParts);
    const QString cmd = parts.takeFirst().toLower();

    if (cmd == "help" || cmd == "?") { showHelp(parts.value(0).toLower()); return; }
    if (cmd == "clear" || cmd == "cls") { m_out->clear(); return; }
    if (cmd == "history") {
        for (int i = 0; i < int(m_history.size()); ++i)
            printSpans({{QString("  %1  ").arg(i + 1, 3), cDim}, {m_history[i], cText}});
        return;
    }

    auto it = m_cmds.find(cmd);
    if (it == m_cmds.end()) {
        err(QString("command not found: %1. Type 'help' to list commands.").arg(cmd));
        return;
    }
    m_running = true;
    it->handler(parts);
    m_running = false;
}

void Terminal::showHelp(const QString& topic)
{
    if (!topic.isEmpty()) {
        auto it = m_cmds.find(topic);
        if (it == m_cmds.end()) { err(QString("no help for '%1'.").arg(topic)); return; }
        printSpans({{"  " + it->usage, cPrompt}});
        dim(it->help);
        return;
    }
    print(QString("  %1 commands").arg(m_name), cOk);
    int w = 0;
    for (const auto& c : m_cmds) w = std::max(w, int(c.usage.size()));
    for (const auto& c : m_cmds)
        printSpans({{"  " + c.usage.leftJustified(w + 2, ' '), cPrompt}, {c.help, cText}});
    printSpans({{"  " + QString("help [cmd]").leftJustified(w + 2, ' '), cPrompt}, {"Show this list or one command", cText}});
    printSpans({{"  " + QString("clear").leftJustified(w + 2, ' '), cPrompt}, {"Clear the terminal (Ctrl+L)", cText}});
    printSpans({{"  " + QString("history").leftJustified(w + 2, ' '), cPrompt}, {"Show commands typed so far", cText}});
}

void Terminal::complete()
{
    const QString text = m_in->text();
    const int lastSpace = int(text.lastIndexOf(' '));
    const QString prefix = text.mid(lastSpace + 1);
    const bool first = text.trimmed().indexOf(' ') < 0 && lastSpace < 0;

    QStringList pool;
    if (first) {
        pool = m_cmds.keys();
        pool << "help" << "clear" << "history";
    } else {
        if (text.trimmed().startsWith("help", Qt::CaseInsensitive)) pool = m_cmds.keys();
        if (m_words) pool << m_words();
    }
    QStringList hits;
    for (const QString& w : pool)
        if (w.startsWith(prefix, Qt::CaseInsensitive) && !hits.contains(w)) hits << w;
    if (hits.isEmpty()) return;

    if (hits.size() == 1) {
        m_in->setText(text.left(lastSpace + 1) + hits.first() + " ");
        return;
    }
    // common prefix, then show the options
    QString common = hits.first();
    for (const QString& h : hits)
        while (!h.startsWith(common, Qt::CaseInsensitive)) common.chop(1);
    if (common.size() > prefix.size()) m_in->setText(text.left(lastSpace + 1) + common);
    else dim(hits.join("   "));
}

bool Terminal::eventFilter(QObject* obj, QEvent* ev)
{
    if (obj == m_out->viewport() && ev->type() == QEvent::MouseButtonRelease) {
        if (!m_out->textCursor().hasSelection()) m_in->setFocus();
        return false;
    }
    if (obj == m_in && ev->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(ev);
        switch (k->key()) {
        case Qt::Key_Tab:
            complete();
            return true;
        case Qt::Key_Up:
            if (m_histPos > 0) m_in->setText(m_history[--m_histPos]);
            return true;
        case Qt::Key_Down:
            if (m_histPos < int(m_history.size()) - 1) m_in->setText(m_history[++m_histPos]);
            else { m_histPos = int(m_history.size()); m_in->clear(); }
            return true;
        case Qt::Key_Escape:
            m_in->clear();
            return true;
        case Qt::Key_L:
            if (k->modifiers() & Qt::ControlModifier) { m_out->clear(); return true; }
            break;
        default:
            break;
        }
    }
    return QFrame::eventFilter(obj, ev);
}
