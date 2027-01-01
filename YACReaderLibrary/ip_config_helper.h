#ifndef YR_IP_CONFIG_HELPER
#define YR_IP_CONFIG_HELPER

#include <QHostAddress>
#include <QList>
#include <QString>

QList<QString> getIpAddresses();
QString mdnsHostName(const QString &hostName);
bool resolvesToLocalAddress(const QList<QHostAddress> &resolved, const QList<QHostAddress> &localAddresses);
#endif
