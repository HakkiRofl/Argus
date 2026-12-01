#pragma once
// Mailbox — основной примитив обмена между потоками Argus.
//
//  * `consumeNewest()` забирает САМОЕ СВЕЖЕЕ значение и сбрасывает флаг
//    «новое» (вместе с очередью накопленных — их теряем осознанно:
//    видео должно показывать «сейчас», а не догонять; ТЗ: «не тормозить»).
//  * `waitNewest()` — блокирующая версия для рабочих потоков (захват,
//    детекция): уснём, пока не придёт новый кадр/не остановимся.
//  * `peek()` — читаем не забирая (для HUD-статусов).
//
// Политики drop-oldest достаточно для всех наших точек обмена: кадры
// приходят непрерывно, порядок важен только «новее/старее».

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <utility>

namespace argus {

template <typename T>
class Mailbox {
public:
    Mailbox() = default;
    ~Mailbox() = default;
    Mailbox(const Mailbox&) = delete;
    Mailbox& operator=(const Mailbox&) = delete;

    /// Положить значение; ждущие потоки будятся. Счётчик версий растёт
    /// даже при перезаписи не прочитанного значения — это осознанно.
    void push(const T& value) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_value = value;
            m_version++;
        }
        m_cv.notify_all();
    }

    void push(T&& value) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_value = std::move(value);
            m_version++;
        }
        m_cv.notify_all();
    }

    /// Забрать самое свежее значение, если оно ещё не было прочитано.
    std::optional<T> consumeNewest() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_version == m_consumedVersion) return std::nullopt;
        m_consumedVersion = m_version;
        T out = std::move(m_value);
        return out;
    }

    /// Забрать самое свежее значение; ждём нового, пока не вызван close()
    /// (или не пришло значение после lastVersion).
    std::optional<T> waitNewest() {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this] { return m_closed || m_version != m_consumedVersion; });
        if (m_version == m_consumedVersion) return std::nullopt; // закрыт
        m_consumedVersion = m_version;
        T out = std::move(m_value);
        return out;
    }

    /// Мелкая копия свежей версии (для HUD/статусов), не сбрасывает флаг.
    T peekCopyOr(const T& fallback) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_version == 0 ? fallback : m_value;
    }

    /// Признак «есть непрочитанное».
    bool hasNew() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_version != m_consumedVersion;
    }

    /// Разбудить всех ждущих (например, при остановке приложения).
    void close() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_closed = true;
        }
        m_cv.notify_all();
    }

    /// Отменить close(): mailbox снова принимает/отдаёт значения.
    /// Нужен DetectorService'у: detect-mailbox'и принадлежат CameraManager и
    /// переживают сервис — после рестарта детектора (кнопка «Применить»)
    /// новый воркер должен ждать кадры, а не выйти из-за «закрытости».
    void reopen() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_closed = false;
        }
        m_cv.notify_all();
    }

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    T m_value{};
    uint64_t m_version = 0;
    uint64_t m_consumedVersion = 0;
    bool m_closed = false;
};

} // namespace argus