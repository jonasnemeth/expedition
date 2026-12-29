#include "Prompt.h"

#include "AquaWidgets.h"

#include <QAction>
#include <QCoreApplication>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

std::optional<QStringList> prompt(
    QWidget* window, const QString& message, const QList<PromptField>& fields, const QString& accept)
{
    QPointer<Aqua::Sheet> sheet = new Aqua::Sheet(window);
    auto* text = new QLabel(message);
    text->setWordWrap(true);
    text->setMinimumWidth(320);
    sheet->contentLayout()->addWidget(text);
    auto* form = new QFormLayout;
    QList<QLineEdit*> edits;
    for (const PromptField& f : fields)
    {
        auto* edit = new QLineEdit(f.value);
        edit->setMinimumWidth(240);
        if (f.secret)
            edit->setEchoMode(QLineEdit::Password);
        QObject::connect(edit, &QLineEdit::returnPressed, sheet, [sheet] { sheet->done(1); });
        form->addRow(f.label, edit);
        edits << edit;
    }
    sheet->contentLayout()->addLayout(form);
    auto* row = new QHBoxLayout;
    auto* cancel = new QPushButton(QCoreApplication::translate("Prompt", "Cancel"));
    auto* ok = new QPushButton(accept);
    ok->setDefault(true);
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(ok);
    sheet->contentLayout()->addLayout(row);
    QObject::connect(cancel, &QPushButton::clicked, sheet, [sheet] { sheet->done(0); });
    QObject::connect(ok, &QPushButton::clicked, sheet, [sheet] { sheet->done(1); });
    auto* escape = new QAction(sheet);
    escape->setShortcut(QKeySequence(Qt::Key_Escape));
    escape->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(escape, &QAction::triggered, sheet, [sheet] { sheet->done(0); });
    sheet->addAction(escape);
    if (!edits.isEmpty())
    {
        // The sheet gives the focus to its default button as it opens.
        QTimer::singleShot(0, edits.first(), [edit = edits.first()] {
            edit->setFocus();
            edit->selectAll();
        });
    }
    const int result = sheet->exec();
    if (!sheet) // its window was closed meanwhile
        return std::nullopt;
    QStringList values;
    for (const QLineEdit* edit : edits)
        values << edit->text();
    sheet->deleteLater();
    return result == 1 ? std::optional(values) : std::nullopt;
}
