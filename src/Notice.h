// Pages of the browser's own in place of a website's: why it couldn't be opened,
// or why it had better not be.
#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>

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

// What there is to tell, in the words of the version of macOS.
enum Failure
{
    NoServer,
    NotConnected,
    NoAnswer,
    Offline,
    OtherFailure
};
Page failure(Failure what, const QUrl& url, const QString& error);
Page crash(bool tooLarge);
Page fraud(const QUrl& url);
// WHY in whole sentences. A revoked certificate is in the wrong hands: there's no
// going on with that.
Page certificate(const QUrl& url, QStringList why, bool revoked);
} // namespace Notice
