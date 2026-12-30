#include "Notice.h"

#include <QCoreApplication>

static constexpr char look[] = R"(
html{height:100%} body{margin:0;min-height:100%;display:flex;justify-content:center;align-items:flex-start;background:#ececec;color:#4a4a4a;
font:13px/1.45 "Helvetica Neue","Lucida Grande","Liberation Sans",sans-serif}
main{width:520px;margin:15vh 24px 40px;text-align:left} h1{font-size:22px;font-weight:500;color:#333;margin:0 0 14px}
p{margin:0 0 12px;overflow-wrap:anywhere} .plain{text-align:center} .plain h1{color:#8a8a8a} .plain p{color:#8a8a8a}
nav{display:flex;justify-content:flex-end;gap:10px;margin-top:20px} .plain nav{justify-content:center}
a.b{color:#222;text-decoration:none;background:linear-gradient(#fff,#f3f3f3);border:1px solid #bdbdbd;border-radius:4px;padding:3px 14px;cursor:default}
a.b:active{background:#ddd} .card{background:#fff;border:1px solid #cfcfcf;border-radius:6px;padding:24px 28px}
details{margin-top:18px;border-top:1px solid #0002;padding-top:12px} summary{cursor:default} details a{color:inherit}
.alarm{background:#b01116;color:#fff} .alarm h1{color:#fff} .alarm .card{background:none;border:0}
.alarm details{border-color:#fff5}
)";

QString Notice::address(const QString& token, const QString& action)
{
    return QStringLiteral("expedition:%1/%2").arg(token, action);
}

QString Notice::html(const Page& page, const QString& token)
{
    const bool plain = !page.alarm && page.risky.first.isEmpty();
    QString out =
        QStringLiteral("<!doctype html><meta charset=utf-8><title>%1</title><style>%2</style><body class='%3'><main "
                       "class='%4'><h1>%1</h1>")
            .arg(page.title.toHtmlEscaped(), QLatin1String(look), page.alarm ? QStringLiteral("alarm") : QString(),
                plain ? QStringLiteral("plain") : QStringLiteral("card"));
    const auto paragraphs = [&out](const QString& text) {
        for (const QString& p : text.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts))
            out += QStringLiteral("<p>%1</p>").arg(p.toHtmlEscaped());
    };
    paragraphs(page.text);
    if (!page.buttons.isEmpty())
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
