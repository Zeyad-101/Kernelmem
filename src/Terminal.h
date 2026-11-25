// Terminal.h — small command console embedded at the bottom of each tab.
// Each tab registers its own commands; the terminal handles input, history,
// Tab completion, colored output and the built-ins (help, clear, history).
#pragma once

#include <QColor>
#include <QFrame>
#include <QMap>
#include <QPair>
#include <QStringList>
#include <QVector>
#include <functional>

class QLabel;
class QLineEdit;
class QTextEdit;
class LogView;

class Terminal : public QFrame {
public:
    using Handler = std::function<void(const QStringList& args)>;

    // One piece of an ASCII memory map.
    struct MapBlock {
        QString label;   // empty for a hole
        int size = 0;
        QColor color;    // block colour (ignored for holes)
    };

    Terminal(const QString& name, QWidget* parent = nullptr);

    void addCommand(const QString& name, const QString& usage, const QString& help, Handler handler);
    // Extra words offered by Tab completion (e.g. live process names, algorithm names).
    void setWordSource(std::function<QStringList()> source) { m_words = std::move(source); }
    // While a command runs, lines the tab writes to this log are echoed in the terminal too.
    void mirror(LogView* log);

    void print(const QString& text, const QColor& color);
    void printSpans(const QVector<QPair<QString, QColor>>& spans);
    void ok(const QString& text);
    void err(const QString& text);
    void info(const QString& text);
    void dim(const QString& text);
    void printMap(const QVector<MapBlock>& blocks);

    static const QColor cText, cOk, cErr, cInfo, cDim, cPrompt;

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;

private:
    struct Command { QString usage; QString help; Handler handler; };

    void execute(const QString& line);
    void complete();
    void showHelp(const QString& topic);
    void banner();

    QString m_name;
    QTextEdit* m_out;
    QLineEdit* m_in;
    QLabel* m_prompt;
    QMap<QString, Command> m_cmds;
    QStringList m_history;
    int m_histPos = 0;
    bool m_running = false;
    std::function<QStringList()> m_words;
};

// Parses "12", "P5", "p5" style integers. Returns false when the text is not a number.
bool termInt(const QString& text, int& out, bool allowPPrefix = false);
