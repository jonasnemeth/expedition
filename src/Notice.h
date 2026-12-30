// Pages of the browser's own in place of a website's: why it couldn't be opened,
// or why it had better not be.
#pragma once

#include <QList>
#include <QPair>
#include <QString>

namespace Notice
{
// Links on such a page: "expedition:TOKEN/ACTION". The token is made up anew for
// each notice, so that a website can't press its buttons.
QString address(const QString& token, const QString& action);

struct Page
{
    QString title;
    QString text;                           // paragraphs, separated by empty lines
    QString details;                        // shown on request, together with the risky action
    QList<QPair<QString, QString>> buttons; // label and action
    QPair<QString, QString> risky;          // label and action
    bool alarm = false;                     // red all over
};
QString html(const Page& page, const QString& token);
} // namespace Notice
