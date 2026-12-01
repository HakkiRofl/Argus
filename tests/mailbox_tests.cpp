#include <chrono>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "sentinel/frame.hpp"
#include "util/mailbox.hpp"

using namespace argus;

TEST_CASE("mailbox: latest-wins — вторая перезапись видна как одна новая") {
    Mailbox<int> box;
    CHECK_FALSE(box.consumeNewest().has_value());
    box.push(1);
    box.push(2);  // перезаписала не прочитанное
    auto v = box.consumeNewest();
    REQUIRE(v.has_value());
    CHECK(*v == 2);
    CHECK_FALSE(box.consumeNewest().has_value());
}

TEST_CASE("mailbox: peek не сбрасывает флаг новизны") {
    Mailbox<int> box;
    box.push(7);
    CHECK(box.peekCopyOr(0) == 7);
    CHECK(box.hasNew());
    auto v = box.consumeNewest();
    REQUIRE(v.has_value());
    CHECK(*v == 7);
}

TEST_CASE("mailbox: close будит ждущего") {
    Mailbox<int> box;
    std::atomic<bool> woke{false};
    std::thread waiter([&] {
        auto v = box.waitNewest();
        woke = !v.has_value();  // проснулись из-за close, а не значения
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_FALSE(woke.load());
    box.close();
    waiter.join();
    CHECK(woke.load());
}

TEST_CASE("mailbox: reopen оживляет закрытый mailbox (рестарт детектора)") {
    Mailbox<int> box;
    box.push(1);
    REQUIRE(box.consumeNewest().has_value());  // вычитали кадр
    box.close();
    CHECK_FALSE(box.waitNewest().has_value());  // закрыт: ждущий выходит пустым
    box.reopen();
    box.push(42);
    auto v = box.waitNewest();
    REQUIRE(v.has_value());
    CHECK(*v == 42);  // после рестарта кадры снова доходят до воркера
}

TEST_CASE("mailbox: waitNewest отдаёт значение") {
    Mailbox<int> box;
    std::thread waiter([&] {
        auto v = box.waitNewest();
        REQUIRE(v.has_value());
        CHECK(*v == 42);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    box.push(42);
    waiter.join();
}

TEST_CASE("frame: value-семантика перемещения") {
    Frame f;
    f.camera = "usb:0";
    f.seq = 5;
    f.jpeg = {1, 2, 3};
    Frame g = std::move(f);
    CHECK(g.camera == "usb:0");
    CHECK(g.seq == 5);
    CHECK(g.jpeg.size() == 3);
    CHECK(f.jpeg.empty());  // содержимое переместилось
}