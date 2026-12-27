#include "sessionsettings.h"
#include <QMetaProperty>
import reliquary.settings;

QVariant SessionSettings::value(const QString &key,const QVariant &fallback) const
{
    return reliquary::Settings{}.value(category+"/"+key,fallback);
}

void SessionSettings::setValue(const QString &key,const QVariant &input)
{
    reliquary::Settings{}.setValue(category+"/"+key,input);
}

void SessionSettings::componentComplete()
{
    const auto *meta=metaObject();
    const auto notify=staticMetaObject.method(staticMetaObject.indexOfSlot("changed()"));
    for (int i=staticMetaObject.propertyCount(); i<meta->propertyCount(); ++i) {
        auto p=meta->property(i);
        if (p.hasNotifySignal()) connect(this,p.notifySignal(),this,notify);
    }
    reliquary::settingsReady(this,[this] {
        loading=true;
        const auto *meta=metaObject();
        for (int i=staticMetaObject.propertyCount();i<meta->propertyCount();++i) {
            auto p=meta->property(i);
            auto saved=value(p.name());
            if (saved.isValid() && saved.convert(p.metaType())) p.write(this,saved);
        }
        loading=false;
    });
}

void SessionSettings::changed()
{
    if (loading) return;
    const auto *meta=metaObject();
    for (int i=staticMetaObject.propertyCount(); i<meta->propertyCount(); ++i) {
        auto p=meta->property(i);
        if (p.notifySignalIndex()==senderSignalIndex()) {
            setValue(p.name(),p.read(this));
            return;
        }
    }
}
