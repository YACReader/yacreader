#include "ip_config_helper.h"

#include <QHostAddress>
#include <QObject>
#include <QTest>

class IpConfigHelperTest : public QObject
{
    Q_OBJECT

private slots:
    void mdnsNameUsesTheShortHostName();
    void unusableNamesAreRejected();
    void resolvedNameMustBelongToThisComputer();
};

void IpConfigHelperTest::mdnsNameUsesTheShortHostName()
{
    QCOMPARE(mdnsHostName("my-pc"), QString("my-pc.local"));
    QCOMPARE(mdnsHostName("  my-pc "), QString("my-pc.local"));
    QCOMPARE(mdnsHostName("My-Mac.local"), QString("My-Mac.local"));
    QCOMPARE(mdnsHostName("nas.lan"), QString("nas.local"));
}

void IpConfigHelperTest::unusableNamesAreRejected()
{
    QVERIFY(mdnsHostName("").isEmpty());
    QVERIFY(mdnsHostName("localhost").isEmpty());
    QVERIFY(mdnsHostName("LOCALHOST.localdomain").isEmpty());
    QVERIFY(mdnsHostName("Zander's Mac").isEmpty());
    QVERIFY(mdnsHostName("-pc").isEmpty());
    QVERIFY(mdnsHostName(QString(64, 'a')).isEmpty());
}

void IpConfigHelperTest::resolvedNameMustBelongToThisComputer()
{
    const QList<QHostAddress> local { QHostAddress("192.168.1.100"), QHostAddress("::1"), QHostAddress("127.0.0.1") };
    QVERIFY(resolvesToLocalAddress({ QHostAddress("192.168.1.100") }, local));
    // Another machine answered (stale DNS record, name collision)
    QVERIFY(!resolvesToLocalAddress({ QHostAddress("192.168.1.77") }, local));
    // "127.0.1.1 myhost" in /etc/hosts says nothing about the network
    QVERIFY(!resolvesToLocalAddress({ QHostAddress("127.0.1.1") }, local));
    QVERIFY(!resolvesToLocalAddress({ QHostAddress("127.0.0.1") }, local));
    QVERIFY(!resolvesToLocalAddress({ }, local));
}

QTEST_GUILESS_MAIN(IpConfigHelperTest)

#include "main.moc"
