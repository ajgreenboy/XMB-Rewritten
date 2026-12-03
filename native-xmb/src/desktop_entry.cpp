#include "desktop_entry.h"
#include <QFile>
#include <QFileInfo>
#include <QObject>

namespace xmb::desktopentry {
namespace {
// The string-value escapes of the Desktop Entry Specification ("Possible value types"). Anything else after a
// backslash is left for the Exec= quoting rules, which have their own escapes.
QString unescapeValue(const QString& value) {
    QString out;out.reserve(value.size());
    for(int i=0;i<value.size();++i) {
        const QChar c=value[i];
        if(c!=QLatin1Char('\\') || i+1>=value.size()){out+=c;continue;}
        const QChar n=value[i+1];
        if(n==QLatin1Char('s')){out+=QLatin1Char(' ');++i;}
        else if(n==QLatin1Char('n')){out+=QLatin1Char('\n');++i;}
        else if(n==QLatin1Char('t')){out+=QLatin1Char('\t');++i;}
        else if(n==QLatin1Char('r')){out+=QLatin1Char('\r');++i;}
        else if(n==QLatin1Char('\\')){out+=QLatin1Char('\\');++i;}
        else out+=c;
    }
    return out;
}
bool isFieldCode(QChar c) {
    // %f %F %u %U %i %c %k, and the deprecated %d %D %n %N %v %m, which are all expanded to nothing here: the XMB
    // starts the program without a file or URL, and the icon, name and location arguments are optional.
    return QStringLiteral("fFuUickdDnNvm").contains(c);
}
}

bool splitExec(const QString& exec,QStringList& words) {
    words.clear();
    QString word;
    bool started=false;      // a word is open (it may still be empty: "" is an empty argument)
    bool quotedPart=false;   // the open word had a quoted part, so it stays even when empty
    bool onlyCodes=true;     // the open word so far is nothing but field codes
    const auto finish=[&]{
        if(started && (quotedPart || !word.isEmpty() || !onlyCodes))words<<word;
        word.clear();started=false;quotedPart=false;onlyCodes=true;
    };
    bool inQuote=false;
    for(int i=0;i<exec.size();++i) {
        const QChar c=exec[i];
        if(inQuote) {
            if(c==QLatin1Char('"')){inQuote=false;continue;}
            if(c==QLatin1Char('\\') && i+1<exec.size() && QStringLiteral("\"`$\\").contains(exec[i+1])){word+=exec[++i];continue;}
            word+=c;
            continue;
        }
        if(c==QLatin1Char(' ') || c==QLatin1Char('\t') || c==QLatin1Char('\n')){finish();continue;}
        started=true;
        if(c==QLatin1Char('"')){inQuote=true;quotedPart=true;onlyCodes=false;continue;}
        if(c==QLatin1Char('%') && i+1<exec.size()) {
            const QChar n=exec[i+1];
            if(n==QLatin1Char('%')){word+=QLatin1Char('%');onlyCodes=false;++i;continue;}
            if(isFieldCode(n)){++i;continue;}
        }
        word+=c;onlyCodes=false;
    }
    if(inQuote){words.clear();return false;}
    finish();
    return true;
}

Entry parse(const QString& text) {
    Entry entry;
    bool inGroup=false,sawGroup=false;
    QString exec,type;
    for(QString line:text.split(QLatin1Char('\n'))) {
        line=line.trimmed();
        if(line.isEmpty() || line.startsWith(QLatin1Char('#')))continue;
        if(line.startsWith(QLatin1Char('['))) {
            inGroup=line==QLatin1String("[Desktop Entry]");
            sawGroup=sawGroup||inGroup;
            continue;
        }
        if(!inGroup)continue;
        const int eq=line.indexOf(QLatin1Char('='));
        if(eq<=0)continue;
        const QString key=line.left(eq).trimmed();
        const QString value=unescapeValue(line.mid(eq+1).trimmed());
        // The first value of a key wins; localised keys (Name[de]) are not the same key.
        if(key==QLatin1String("Name") && entry.name.isEmpty())entry.name=value;
        else if(key==QLatin1String("Exec") && exec.isEmpty())exec=value;
        else if(key==QLatin1String("Path") && entry.workingDirectory.isEmpty())entry.workingDirectory=value;
        else if(key==QLatin1String("Type") && type.isEmpty())type=value;
    }
    const auto fail=[&entry](const QString& why){const QString name=entry.name;entry=Entry{};entry.name=name;entry.error=why;return entry;};
    if(!sawGroup)return fail(QObject::tr("This is not a desktop entry file (it has no [Desktop Entry] section)."));
    if(!type.isEmpty() && type!=QLatin1String("Application"))return fail(QObject::tr("This desktop entry is a %1, not an application.").arg(type));
    if(exec.isEmpty())return fail(QObject::tr("This desktop entry has no Exec= command to start."));
    QStringList words;
    if(!splitExec(exec,words))return fail(QObject::tr("This desktop entry's Exec= command has an unclosed quote."));
    if(words.isEmpty())return fail(QObject::tr("This desktop entry's Exec= command is empty."));
    entry.program=words.takeFirst();
    entry.arguments=words;
    return entry;
}

bool isDesktopFile(const QString& path) {
    return QFileInfo(path).suffix().compare(QLatin1String("desktop"),Qt::CaseInsensitive)==0;
}
bool isAppImage(const QString& path) {
    return QFileInfo(path).suffix().compare(QLatin1String("appimage"),Qt::CaseInsensitive)==0;
}

Target resolve(const QString& program,const QStringList& arguments,const QString& workingDirectory) {
    Target target{program,arguments,workingDirectory,{}};
    if(isDesktopFile(program)) {
        QFile file(program);
        if(!file.open(QIODevice::ReadOnly)){target.error=QObject::tr("The desktop entry could not be read (%1).").arg(file.errorString());return target;}
        const Entry entry=parse(QString::fromUtf8(file.readAll()));
        if(!entry.error.isEmpty()){target.error=entry.error;return target;}
        target.program=entry.program;
        target.arguments=entry.arguments+arguments;
        if(!entry.workingDirectory.isEmpty())target.workingDirectory=entry.workingDirectory;
        return target;
    }
    if(isAppImage(program)) {
        // A downloaded AppImage usually arrives without its execute bit; QProcess would then fail with
        // "Permission denied". Setting it is what the AppImage documentation asks the user to do by hand.
        const QFileInfo info(program);
        if(info.isFile() && !info.isExecutable())
            QFile::setPermissions(program,QFile::permissions(program)|QFileDevice::ExeOwner|QFileDevice::ExeUser);
    }
    return target;
}

} // namespace xmb::desktopentry
