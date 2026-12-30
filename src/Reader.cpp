#include "Reader.h"

#include "AquaTheme.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

static constexpr char look[] = R"(
html{background:#8a8b8f} body{margin:0} main{box-sizing:border-box;max-width:820px;margin:0 auto;min-height:100vh;
padding:56px 76px 90px;background:#fcfcfa;color:#1b1b1b;font:19px/1.6 Georgia,"Liberation Serif",serif;
box-shadow:0 0 14px #0009;overflow-wrap:break-word}
h1{font-size:32px;line-height:1.25;margin:0 0 10px} h2{font-size:24px} h3{font-size:20px} .by{color:#777;font-size:15px;margin:0 0 34px}
img,video,svg{max-width:100%;height:auto} figure{margin:26px 0} figcaption{color:#777;font-size:15px}
pre{overflow:auto;background:#0001;padding:12px} pre,code{font:15px/1.5 Menlo,monospace} a{color:#1f5fbf}
blockquote{margin:22px 0;padding-left:20px;border-left:3px solid #0002;color:#444} table{border-collapse:collapse;max-width:100%}
td,th{border:1px solid #0003;padding:4px 8px} .night{background:#1d1d1f} .night main{background:#2a2a2c;color:#dcdcdc}
.night a{color:#7db4ff} .night blockquote{color:#bbb;border-color:#fff3} .night pre{background:#fff1}
@media (max-width:700px){main{padding:30px 24px}}
)";

static QByteArray file(const QString& name)
{
    QFile f(QStringLiteral(":/reader/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Both files offer what's in them to "module", if there is one.
static QByteArray wrapped(const QString& name, const char* then)
{
    return "(()=>{var module;" + file(name) + "\n;" + then + "})()";
}

QByteArray Reader::findsScript()
{
    // A front page has much text as well, but no article.
    return wrapped(QStringLiteral("Readability-readerable.js"),
        "return location.pathname.length>1&&isProbablyReaderable(document)");
}

QByteArray Reader::takeScript()
{
    return wrapped(QStringLiteral("Readability.js"),
        "const a=new Readability(document.cloneNode(true)).parse();return a&&a.content?JSON.stringify("
        "{title:a.title,byline:a.byline||a.siteName||'',dir:a.dir||'',lang:a.lang||'',content:a.content}):''");
}

QString Reader::html(const QString& article)
{
    const QJsonObject a = QJsonDocument::fromJson(article.toUtf8()).object();
    const QString content = a.value(QLatin1String("content")).toString();
    if (content.isEmpty())
        return {};
    const auto plain = [&a](const char* key) { return a.value(QLatin1String(key)).toString().toHtmlEscaped(); };
    // The article is the website's own words still: pictures may load, nothing may run.
    return QStringLiteral(
               "<!doctype html><html lang='%1' dir='%2'><meta charset=utf-8>"
               "<meta http-equiv=Content-Security-Policy content=\"default-src 'none'; img-src * data: blob:; "
               "media-src * data: blob:; style-src 'unsafe-inline'\">") // no scripts, frames or forms
               .arg(plain("lang"), plain("dir")) +
           QStringLiteral("<title>") + plain("title") + QStringLiteral("</title><style>") + QLatin1String(look) +
           QStringLiteral("</style><body class='") + (Aqua::Theme::dark() ? QStringLiteral("night") : QString()) +
           QStringLiteral("'><main><h1>") + plain("title") + QStringLiteral("</h1><p class=by>") + plain("byline") +
           QStringLiteral("</p>") + content + QStringLiteral("</main>");
}
