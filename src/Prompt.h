// A sheet with a few text fields.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

class QWidget;

struct PromptField
{
    QString label;
    QString value;
    bool secret = false;
};

// What was entered, in the order of the fields; nothing if it was cancelled.
std::optional<QStringList> prompt(
    QWidget* window, const QString& message, const QList<PromptField>& fields, const QString& accept);
