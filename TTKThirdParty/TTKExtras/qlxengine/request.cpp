#include "request.h"
#include "ttkabstractnetwork.h"

namespace lx {
namespace {
static QByteArray toByteArray(const TTKUInt8Vector &data)
{
    return QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()));
}

static TTKUInt8Vector fromByteArray(const QByteArray &data)
{
    return TTKUInt8Vector(data.constData(), data.constData() + data.size());
}
} // namespace


TTKString httpGet(const TTKString &url)
{
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    TTK::setUserAgentHeader(&request, TTK_STR_CAT(_A, _B, _C, _D));
    TTK::setContentTypeHeader(&request, "application/json");
    return TTK::syncNetworkQueryForGet(&request).toStdString();
}

TTKString httpPost(const TTKString &url, const TTKString &body, const TTKString &contentType)
{
    QNetworkRequest request(QUrl(QString::fromStdString(url)));
    TTK::setUserAgentHeader(&request, TTK_STR_CAT(_A, _B, _C, _D));
    TTK::setContentTypeHeader(&request, QByteArray::fromStdString(contentType));
    return TTK::syncNetworkQueryForPost(&request, QByteArray::fromStdString(body)).toStdString();
}

TTKString toHex(const TTKUInt8Vector& data)
{
    return toByteArray(data).toHex().toStdString();
}

TTKUInt8Vector md5(const TTKUInt8Vector& data)
{
    return fromByteArray(QCryptographicHash::hash(toByteArray(data), QCryptographicHash::Md5));
}
} // namespace lx
