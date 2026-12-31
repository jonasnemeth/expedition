#include "Notice.h"

#include "Address.h"
#include "AquaTheme.h"
#include "Layout.h"
#include "Pictures.h"

#include <QApplication>

static constexpr char look[] = R"(
html{height:100%} body{margin:0;min-height:100%;display:flex;justify-content:center;align-items:flex-start;background:#ececec;color:#4a4a4a;
font:13px/1.45 "Helvetica Neue","Lucida Grande","Liberation Sans",sans-serif}
main{width:520px;margin:15vh 24px 40px;text-align:left} h1{font-size:22px;font-weight:500;color:#333;margin:0 0 14px}
p{margin:0 0 12px;overflow-wrap:anywhere} .plain{text-align:center} .plain h1{color:#8a8a8a} .plain p{color:#8a8a8a}
nav{display:flex;justify-content:flex-end;gap:10px;margin-top:20px} .plain nav{justify-content:center}
a.b{color:#222;text-decoration:none;background:linear-gradient(#fff,#f3f3f3);border:1px solid #bdbdbd;border-radius:4px;padding:3px 14px;cursor:default}
a.b:active{background:#ddd} .card{background:#fff;border:1px solid #cfcfcf;border-radius:6px;padding:24px 28px}
details{margin-top:18px;border-top:1px solid #0002;padding-top:12px} summary{cursor:default} details a{color:inherit}
.night{background:#2b2b2d;color:#c9c9cc} .night h1{color:#ececee} .night .card{background:#3a3a3d;border-color:#18181a}
.night .plain h1,.night .plain p{color:#a2a2a6} .night details{border-color:#fff2}
.night a.b{color:#eee;background:linear-gradient(#5c5c60,#4c4c50);border-color:#1c1c1e} .night a.b:active{background:#3a3a3d}
.classic{margin-top:19vh;font-family:Helvetica,"Helvetica Neue","Liberation Sans",sans-serif} .classic img{margin-bottom:22px}
.plain.classic h1{font-size:17px;font-weight:bold;color:#66686b;margin-bottom:26px} .plain.classic p{font-size:14px;line-height:1.25;color:#7c7e81}
.night .plain.classic h1,.night .plain.classic p{color:#a2a2a6} .alarm{background:#b01116;color:#fff} .alarm h1{color:#fff} .alarm .card{background:none;border:0}
.alarm details{border-color:#fff5}
)";

QString Notice::address(const QString& token, const QString& action)
{
    return QStringLiteral("expedition:%1/%2").arg(token, action);
}

QString Notice::html(const Page& page, const QString& token)
{
    const bool plain = !page.alarm && page.risky.first.isEmpty();
    const bool classic = Layout::current().classicErrors;
    QString out =
        QStringLiteral("<!doctype html><meta charset=utf-8><title>%5</title><style>%2</style><body class='%3'><main "
                       "class='%4'><h1>%1</h1>")
            .arg(page.title.toHtmlEscaped(), QLatin1String(look),
                page.alarm            ? QStringLiteral("alarm")
                : Aqua::Theme::dark() ? QStringLiteral("night")
                                      : QString(),
                plain ? classic ? QStringLiteral("plain classic") : QStringLiteral("plain") : QStringLiteral("card"),
                (classic && plain ? QCoreApplication::translate("Notice", "Failed to open page") : page.title)
                    .toHtmlEscaped());
    if (const QString compass = plain ? Pictures::dataUrl(QStringLiteral("ErrorPageCompass")) : QString();
        !compass.isEmpty())
    {
        const QString tile =
            Aqua::Theme::dark()
                ? QString()
                : QStringLiteral(
                      "<style>html{background:#ececec url(%1);background-size:100px}body{background:none}</style>")
                      .arg(Pictures::dataUrl(QStringLiteral("ErrorPageBackgroundTile")));
        out.replace(QStringLiteral("<h1>"),
            tile + QStringLiteral("<img src='%1' width=113 height=120 alt=''><h1>").arg(compass));
    }
    const auto paragraphs = [&out](const QString& text) {
        for (const QString& p : text.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts))
            out += QStringLiteral("<p>%1</p>").arg(p.toHtmlEscaped());
    };
    paragraphs(page.text);
    // Safari 6 and 7 leave trying again to the field's own button.
    if (!page.buttons.isEmpty() && !(classic && plain))
    {
        out += QStringLiteral("<nav>");
        for (const auto& [label, action] : page.buttons)
            out += QStringLiteral("<a class=b href='%1'>%2</a>").arg(address(token, action), label.toHtmlEscaped());
        out += QStringLiteral("</nav>");
    }
    if (!page.risky.first.isEmpty())
    {
        out += QStringLiteral("<details><summary>%1</summary><br>")
                   .arg(QCoreApplication::translate("Notice", "Show Details").toHtmlEscaped());
        paragraphs(page.details);
        out += QStringLiteral("<p><a href='%1'>%2</a></p></details>")
                   .arg(address(token, page.risky.second), page.risky.first.toHtmlEscaped());
    }
    return out + QStringLiteral("</main>");
}

static QString tr(const char* text)
{
    return QCoreApplication::translate("Notice", text);
}

static Notice::Page explained(const QString& title, const QString& text)
{
    Notice::Page page;
    page.title = title;
    page.text = text;
    page.buttons = {{tr("Try Again"), QStringLiteral("again")}};
    return page;
}

Notice::Page Notice::failure(Failure what, const QUrl& url, const QString& error)
{
    const QString app = QApplication::applicationDisplayName();
    const QString site = Address::site(url), address = url.toDisplayString();
    if (Layout::current().classicErrors)
    {
        // As Safari 7 puts it.
        if (what == NoServer)
            return explained(tr("%1 can’t find the server").arg(app),
                tr("%1 can’t open the page “%2” because %1 can’t find the server “%3”.").arg(app, address, site));
        if (what == NotConnected)
            return explained(tr("%1 can’t connect to the server").arg(app),
                tr("%1 can’t open the page “%2” because %1 can’t connect to the server “%3”.").arg(app, address, site));
        if (what == NoAnswer)
            return explained(tr("%1 can’t open the page").arg(app),
                tr("%1 can’t open the page “%2” because the server where this page is located isn’t responding.")
                    .arg(app, address));
    }
    switch (what)
    {
    case NoServer:
        return explained(tr("%1 Can’t Find the Server").arg(app),
            tr("The page can’t be opened because the server “%1” can’t be found.").arg(site));
    case NotConnected:
        return explained(tr("%1 Can’t Connect to the Server").arg(app),
            tr("The page can’t be opened because the server “%1” doesn’t accept the connection.").arg(site));
    case NoAnswer:
        return explained(tr("%1 Can’t Open the Page").arg(app),
            tr("The page can’t be opened because the server “%1” is not responding.").arg(site));
    case Offline:
        return explained(tr("You Are Not Connected to the Internet"),
            tr("This page can’t be displayed because your computer is currently offline."));
    case OtherFailure:
        break;
    }
    return explained(tr("%1 Can’t Open the Page").arg(app),
        tr("The page “%1” can’t be opened. The error is: “%2”").arg(address, error));
}

Notice::Page Notice::crash(bool tooLarge)
{
    return explained(tooLarge ? tr("This Page Was Closed") : tr("This Page Crashed"),
        tooLarge ? tr("It used too much memory.") : tr("A problem occurred with this webpage."));
}

Notice::Page Notice::fraud(const QUrl& url)
{
    Page page;
    page.alarm = true;
    page.title = tr("Deceptive Website Warning");
    page.text =
        tr("This website may try to trick you into doing something dangerous, like installing software or disclosing "
           "personal or financial information, like passwords, phone numbers, or credit cards.");
    page.details =
        tr("“%1” is on a list of websites that were reported for fraud or malware. The lists come from openphish.com, "
           "phishtank.org and urlhaus.abuse.ch, and can be wrong.")
            .arg(Address::site(url));
    page.buttons = {{tr("Go Back"), QStringLiteral("back")}};
    page.risky = {tr("Visit this unsafe website"), QStringLiteral("trust")};
    return page;
}

Notice::Page Notice::certificate(const QUrl& url, QStringList why, bool revoked)
{
    Page page;
    page.title = tr("This Connection Is Not Private");
    page.text = tr("This website may be impersonating “%1” to steal your personal or financial information. You should "
                   "go back to the previous page.")
                    .arg(Address::site(url));
    if (why.isEmpty())
        why << tr("The website’s certificate isn’t valid.");
    page.details = why.join(QStringLiteral("\n\n")) + QStringLiteral("\n\n") +
                   tr("If you go on, others may be able to read what you enter there.");
    page.buttons = {{tr("Go Back"), QStringLiteral("back")}};
    if (!revoked)
        page.risky = {tr("Visit this website"), QStringLiteral("accept")};
    else
        page.text += QStringLiteral("\n\n") + why.join(QLatin1Char(' '));
    return page;
}
