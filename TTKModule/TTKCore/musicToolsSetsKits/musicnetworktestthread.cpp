#include "musicnetworktestthread.h"
#include "ttktime.h"
#include "musiccoreutils.h"

#include <QHostInfo>

MusicNetworkTestThread::MusicNetworkTestThread(QObject *parent)
    : TTKAbstractThread(parent)
{
    TTK::Random::init();
}

void MusicNetworkTestThread::setUrl(const QString &url) noexcept
{
    m_currentUrl = url;
}

void MusicNetworkTestThread::run()
{
    const QHostInfo &info = QHostInfo::fromName(m_currentUrl);
    const int rand = TTK::Random::bounded(5) + 1;

    TTK::Core::sleep(rand * TTK_DN_S2MS);

    Q_EMIT networkConnectionTestChanged(!info.addresses().isEmpty());
}
