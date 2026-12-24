#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

#include "core/gpu_vulkan.hpp"
#include "core/hardware.hpp"

using namespace forgestudio;

namespace {

VkPhysicalDeviceProperties device(VkPhysicalDeviceType type) {
    VkPhysicalDeviceProperties p{};
    p.deviceType = type;
    std::strcpy(p.deviceName, "Test GPU");
    return p;
}

VkPhysicalDeviceMemoryProperties heaps() {
    VkPhysicalDeviceMemoryProperties m{};
    m.memoryHeapCount = 2;
    m.memoryHeaps[0] = {8ULL << 30, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
    m.memoryHeaps[1] = {16ULL << 30, 0};  // host memory: not counted
    return m;
}

}  // namespace

class HardwareTest : public QObject {
    Q_OBJECT
private slots:
    void memInfo() {
        const auto m = parseMemInfo("MemTotal:  16000 kB\nMemFree:  10 kB\nMemAvailable:  8000 kB\n");
        QCOMPARE(m.totalBytes, quint64(16000) * 1024);
        QCOMPARE(m.availableBytes, quint64(8000) * 1024);
        QCOMPARE(parseMemInfo("garbage").totalBytes, quint64(0));
    }
    void cpuModel() {
        QCOMPARE(parseCpuModel("processor\t: 0\nmodel name\t: Example CPU @ 2.6GHz\n"),
                 QString("Example CPU @ 2.6GHz"));
        QVERIFY(parseCpuModel("processor : 0\n").isEmpty());
    }
    void discreteGpu() {
        const auto g = describeGpu(device(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU), heaps());
        QVERIFY(g.has_value());
        QCOMPARE(g->name, QString("Test GPU"));
        QVERIFY(!g->integrated);
        QCOMPARE(g->memoryBytes, quint64(8ULL << 30));
    }
    void integratedAndSoftware() {
        QVERIFY(describeGpu(device(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU), heaps())->integrated);
        QVERIFY(!describeGpu(device(VK_PHYSICAL_DEVICE_TYPE_CPU), heaps()).has_value());
    }
    void savesIntoNewFolder() {
        QTemporaryDir dir;
        HardwareProfile p;
        p.ramTotalBytes = 64ULL << 30;
        p.gpus.append({"Test GPU", false, 24ULL << 30});
        const QString path = dir.filePath("a/b/hardware_baseline.json");
        QString error;
        QVERIFY2(saveProfile(p, path, &error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto json = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(json["ram_total_bytes"].toDouble(), double(64ULL << 30));
        QCOMPARE(json["gpus"].toArray().size(), 1);
    }
    void reportsSaveFailure() {
        QTemporaryDir dir;
        QString error;
        QVERIFY(!saveProfile({}, dir.path(), &error));  // the path is a folder
        QVERIFY(!error.isEmpty());
    }
    void realScan() {
        QTemporaryDir dir;
        const auto p = scanHardware(dir.filePath("not/yet/there"));
        QVERIFY(p.logicalCores > 0);
        QVERIFY(p.ramTotalBytes > 0);
        QVERIFY(p.diskFreeBytes > 0);
    }
};

QTEST_GUILESS_MAIN(HardwareTest)
#include "test_hardware.moc"
