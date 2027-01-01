#include "ip_config_helper.h"

#include "qnaturalsorting.h"

#include <QNetworkInterface>
#include <QRegularExpression>

#include <algorithm>

// 192.168 (most comon local subnet for ips are always put first)
// IPs are sorted using natoral sorting

QList<QString> getIpAddresses()
{
    auto ipComparator = [](const QString &ip1, const QString &ip2) {
        if (ip1.startsWith("192.168") && ip2.startsWith("192.168"))
            return naturalSortLessThanCI(ip1, ip2);

        if (ip1.startsWith("192.168"))
            return true;

        if (ip2.startsWith("192.168"))
            return false;

        return naturalSortLessThanCI(ip1, ip2);
    };

    QList<QString> addresses;
    const auto allAddresses = QNetworkInterface::allAddresses();
    for (const auto &add : allAddresses) {
        // Exclude loopback, local, multicast
        if (add.isGlobal()) {
            addresses.push_back(add.toString());
        }
    }

    std::sort(addresses.begin(), addresses.end(), ipComparator);
    return addresses;
}

QString mdnsHostName(const QString &hostName)
{
    static const QRegularExpression validLabel(QStringLiteral("^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$"), QRegularExpression::CaseInsensitiveOption);

    const QString shortName = hostName.trimmed().section(QLatin1Char('.'), 0, 0);
    if (shortName.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0 || !validLabel.match(shortName).hasMatch())
        return { };

    return shortName + QStringLiteral(".local");
}

bool resolvesToLocalAddress(const QList<QHostAddress> &resolved, const QList<QHostAddress> &localAddresses)
{
    return std::any_of(resolved.cbegin(), resolved.cend(), [&localAddresses](const QHostAddress &address) {
        // Linux maps the host name to 127.0.1.1 in /etc/hosts, other devices can't use that
        return !address.isLoopback() && localAddresses.contains(address);
    });
}
