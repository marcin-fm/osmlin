#include "AntHeartRateSensor.h"

#include <QElapsedTimer>
#include <QtConcurrentRun>
#include <algorithm>
#include <array>

#ifdef OSMLIN_HAS_ANT_USB
#include <libusb.h>

namespace {
constexpr quint16 dynastream = 0x0fcf;
constexpr std::array<quint16, 2> products{0x1008, 0x1009};
constexpr quint8 sync = 0xa4;

struct UsbContext {
    libusb_context *handle = nullptr;
    ~UsbContext() { if (handle) libusb_exit(handle); }
};

struct UsbStick {
    libusb_device_handle *handle = nullptr;
    bool claimed = false;
    ~UsbStick()
    {
        if (claimed)
            libusb_release_interface(handle, 0);
        if (handle)
            libusb_close(handle);
    }
};

class AntUsbSession
{
public:
    explicit AntUsbSession(const std::atomic_bool &stop) : m_stop(stop) {}

    QString run(int deviceNumber, const std::function<void(int)> &sample)
    {
        if (libusb_init(&m_context.handle) != LIBUSB_SUCCESS)
            return AntHeartRateSensor::tr("USB could not be initialized.");

        libusb_device **devices = nullptr;
        const auto count = libusb_get_device_list(m_context.handle, &devices);
        if (count < 0)
            return AntHeartRateSensor::tr("USB devices could not be listed.");
        bool adapterFound = false;
        for (ssize_t i = 0; i < count; ++i) {
            libusb_device_descriptor descriptor{};
            if (libusb_get_device_descriptor(devices[i], &descriptor) != LIBUSB_SUCCESS
                || descriptor.idVendor != dynastream
                || std::find(products.begin(), products.end(), descriptor.idProduct) == products.end())
                continue;
            adapterFound = true;
            if (libusb_open(devices[i], &m_stick.handle) == LIBUSB_SUCCESS)
                break;
        }
        libusb_free_device_list(devices, 1);
        if (!m_stick.handle)
            return adapterFound ? AntHeartRateSensor::tr("The ANT+ USB adapter could not be opened.")
                                : AntHeartRateSensor::tr("No supported ANT+ USB adapter was found.");
        libusb_set_auto_detach_kernel_driver(m_stick.handle, 1);
        if (libusb_claim_interface(m_stick.handle, 0) != LIBUSB_SUCCESS)
            return AntHeartRateSensor::tr("The ANT+ USB adapter is in use or permission was denied.");
        m_stick.claimed = true;
        if (!findEndpoints())
            return AntHeartRateSensor::tr("The ANT+ adapter has no compatible USB endpoints.");

        // Reset before assigning a receive-only channel. A wildcard device number
        // lets the radio acquire the first heart-rate sensor it can hear.
        if (!send(0x4a, QByteArray(1, '\0')) || !waitFor(0x6f))
            return AntHeartRateSensor::tr("The ANT+ USB adapter did not start.");
        QByteArray channelId = QByteArray::fromHex("0000007800");
        channelId[1] = static_cast<char>(deviceNumber & 0xff);
        channelId[2] = static_cast<char>(deviceNumber >> 8);
        if (!configure(0x46, QByteArray::fromHex("00b9a521fbbd72c345"))
            || !configure(0x42, QByteArray::fromHex("000000"))
            || !configure(0x51, channelId)
            || !configure(0x43, QByteArray::fromHex("00861f"))
            || !configure(0x44, QByteArray::fromHex("00ff"))
            || !configure(0x45, QByteArray::fromHex("0039"))
            || !configure(0x4b, QByteArray(1, '\0')))
            return AntHeartRateSensor::tr("The ANT+ heart-rate channel could not be configured.");

        while (!m_stop.load()) {
            QList<AntHeartRateSensor::Frame> frames;
            if (!receive(frames))
                return AntHeartRateSensor::tr("The ANT+ USB adapter was disconnected.");
            for (const auto &frame : frames) {
                if (const auto bpm = AntHeartRateSensor::decodeMeasurement(frame))
                    sample(*bpm);
                else if (frame.id == 0x40 && frame.payload == QByteArray::fromHex("000107"))
                    return AntHeartRateSensor::tr("The ANT+ heart-rate channel closed.");
            }
        }
        send(0x4c, QByteArray(1, '\0'));
        return {};
    }

private:
    bool findEndpoints()
    {
        libusb_config_descriptor *config = nullptr;
        if (libusb_get_active_config_descriptor(libusb_get_device(m_stick.handle), &config)
            != LIBUSB_SUCCESS)
            return false;
        for (int i = 0; i < config->bNumInterfaces; ++i) {
            const auto &interface = config->interface[i];
            for (int j = 0; j < interface.num_altsetting; ++j) {
                const auto &alt = interface.altsetting[j];
                if (alt.bInterfaceNumber != 0 || alt.bAlternateSetting != 0)
                    continue;
                for (int k = 0; k < alt.bNumEndpoints; ++k) {
                    const auto &endpoint = alt.endpoint[k];
                    if ((endpoint.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) != LIBUSB_TRANSFER_TYPE_BULK)
                        continue;
                    if (endpoint.bEndpointAddress & LIBUSB_ENDPOINT_IN)
                        m_input = endpoint.bEndpointAddress;
                    else
                        m_output = endpoint.bEndpointAddress;
                }
            }
        }
        libusb_free_config_descriptor(config);
        return m_input && m_output;
    }

    bool send(quint8 id, const QByteArray &payload)
    {
        QByteArray packet;
        packet.append(static_cast<char>(sync)).append(static_cast<char>(payload.size()))
            .append(static_cast<char>(id)).append(payload);
        char checksum = 0;
        for (const char byte : packet)
            checksum ^= byte;
        packet.append(checksum);
        int written = 0;
        return libusb_bulk_transfer(m_stick.handle, m_output,
                                   reinterpret_cast<unsigned char *>(packet.data()),
                                   static_cast<int>(packet.size()), &written, 250) == LIBUSB_SUCCESS
            && written == packet.size();
    }

    bool receive(QList<AntHeartRateSensor::Frame> &frames)
    {
        std::array<unsigned char, 512> bytes{};
        int received = 0;
        const int result = libusb_bulk_transfer(m_stick.handle, m_input, bytes.data(), bytes.size(),
                                                &received, 200);
        if (result != LIBUSB_SUCCESS && result != LIBUSB_ERROR_TIMEOUT)
            return false;
        frames = AntHeartRateSensor::readFrames(
            m_buffer, QByteArrayView(reinterpret_cast<const char *>(bytes.data()), received));
        return true;
    }

    bool waitFor(quint8 reply, quint8 command = 0)
    {
        QElapsedTimer timer;
        timer.start();
        while (!m_stop.load() && timer.elapsed() < 1500) {
            QList<AntHeartRateSensor::Frame> frames;
            if (!receive(frames))
                return false;
            for (const auto &frame : frames) {
                if (frame.id != reply)
                    continue;
                if (!command)
                    return true;
                if (frame.payload.size() >= 3 && quint8(frame.payload.at(1)) == command)
                    return frame.payload.at(2) == 0;
            }
        }
        return false;
    }

    bool configure(quint8 command, const QByteArray &payload)
    {
        return !m_stop.load() && send(command, payload) && waitFor(0x40, command);
    }

    const std::atomic_bool &m_stop;
    UsbContext m_context;
    UsbStick m_stick;
    quint8 m_input = 0;
    quint8 m_output = 0;
    QByteArray m_buffer;
};
}
#endif

AntHeartRateSensor::AntHeartRateSensor(QObject *parent)
#ifdef OSMLIN_HAS_ANT_USB
    : AntHeartRateSensor([](const std::atomic_bool &stop, int device, const Sample &sample) {
          return AntUsbSession(stop).run(device, sample);
      }, parent)
#else
    : AntHeartRateSensor(Session{}, parent)
#endif
{
}

AntHeartRateSensor::AntHeartRateSensor(Session session, QObject *parent)
    : QObject(parent), m_runSession(std::move(session))
{
    m_expiry.setInterval(5000);
    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, [this] { setReading(0); });
    connect(&m_session, &QFutureWatcher<QString>::finished, this, [this] {
        m_error = m_stop->load() ? QString{} : m_session.result();
        m_stop.reset();
        m_running = false;
        m_connected = false;
        setReading(0);
        emit stateChanged();
    });
}

AntHeartRateSensor::~AntHeartRateSensor()
{
    stop();
    m_session.waitForFinished();
}

bool AntHeartRateSensor::supported() const
{
    return bool(m_runSession);
}

void AntHeartRateSensor::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (!enabled)
        stop();
    emit enabledChanged();
}

std::optional<int> AntHeartRateSensor::recordingHeartRate() const
{
    if (m_enabled && m_beatsPerMinute > 0)
        return m_beatsPerMinute;
    return {};
}

void AntHeartRateSensor::start(int deviceNumber)
{
    if (!supported() || !m_enabled || m_running || deviceNumber < 0 || deviceNumber > 65535)
        return;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_running = true;
    m_error.clear();
    m_session.setFuture(QtConcurrent::run([this, stop = m_stop, deviceNumber] {
        return m_runSession(*stop, deviceNumber, [this, stop](int bpm) {
            QMetaObject::invokeMethod(this, [this, stop, bpm] {
                if (m_stop != stop || stop->load())
                    return;
                if (!m_connected) {
                    m_connected = true;
                    emit stateChanged();
                }
                setReading(bpm);
                m_expiry.start();
            }, Qt::QueuedConnection);
        });
    }));
    emit stateChanged();
}

void AntHeartRateSensor::stop()
{
    if (m_stop)
        m_stop->store(true);
    m_expiry.stop();
    setReading(0);
}

void AntHeartRateSensor::setReading(int beatsPerMinute)
{
    if (m_beatsPerMinute == beatsPerMinute)
        return;
    m_beatsPerMinute = beatsPerMinute;
    emit readingChanged();
}

QList<AntHeartRateSensor::Frame> AntHeartRateSensor::readFrames(QByteArray &buffer, QByteArrayView data)
{
    constexpr char marker = static_cast<char>(0xa4);
    buffer.append(data.data(), data.size());
    QList<Frame> frames;
    while (!buffer.isEmpty()) {
        const auto start = buffer.indexOf(marker);
        if (start < 0) {
            buffer.clear();
            break;
        }
        if (start)
            buffer.remove(0, start);
        if (buffer.size() < 4)
            break;

        const auto length = 4 + quint8(buffer.at(1));
        if (buffer.size() < length)
            break;
        char checksum = 0;
        for (const char byte : QByteArrayView(buffer).first(length))
            checksum ^= byte;
        if (checksum) {
            buffer.remove(0, 1);
            continue;
        }
        frames.append({quint8(buffer.at(2)), buffer.mid(3, length - 4)});
        buffer.remove(0, length);
    }
    return frames;
}

std::optional<int> AntHeartRateSensor::decodeMeasurement(const Frame &frame)
{
    if (frame.id != 0x4e || frame.payload.size() < 9 || frame.payload.at(0) != 0)
        return {};
    const int bpm = quint8(frame.payload.at(8));
    if (bpm < 1 || bpm == 255)
        return {};
    return bpm;
}
