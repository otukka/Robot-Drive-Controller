// The lockout (lockout_id rules, RESET matching, clearing) and the command
// watchdog (active only while driving, expiry at exactly the timeout, clock
// wrap). The rules are docs/protocol.md, "Lockout and reset" and "Command
// timeout".

#include "safety/command_watchdog.h"
#include "safety/lockout.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>

using drive::protocol::StatusFlag;
using drive::safety::CommandWatchdog;
using Mode = drive::safety::CommandWatchdog::Mode;
using drive::safety::Lockout;
using drive::safety::reason_names;

TEST_CASE("Lockout: starts not locked out at lockout_id 0; STARTUP makes it 1") {
    Lockout lockout;
    CHECK_FALSE(lockout.locked_out());
    CHECK(lockout.lockout_id() == 0);
    CHECK(lockout.raise(StatusFlag::Startup));
    CHECK(lockout.locked_out());
    CHECK(lockout.lockout_id() == 1);
    CHECK(lockout.reasons() == 0x0020);
}

TEST_CASE("Lockout: lockout events") {
    Lockout lockout;
    lockout.raise(StatusFlag::Startup);

    SECTION("a new reason while locked out is an event") {
        CHECK(lockout.raise(StatusFlag::MotorDriverError));
        CHECK(lockout.lockout_id() == 2);
        CHECK(lockout.reasons() == 0x0024);
    }
    SECTION("a reason already set is not") {
        CHECK_FALSE(lockout.raise(StatusFlag::Startup));
        CHECK(lockout.lockout_id() == 1);
    }
    SECTION("every ESTOP is, even with ESTOP set") {
        CHECK(lockout.raise(StatusFlag::Estop));
        CHECK(lockout.raise(StatusFlag::Estop));
        CHECK(lockout.lockout_id() == 3);
    }
    SECTION("locking out again after a clear is") {
        lockout.clear(StatusFlag::Startup);
        CHECK_FALSE(lockout.locked_out());
        CHECK(lockout.lockout_id() == 1); // a clear doesn't change it
        CHECK(lockout.raise(StatusFlag::Timeout));
        CHECK(lockout.lockout_id() == 2);
    }
    SECTION("state flags aren't reasons") {
        lockout.clear(StatusFlag::Startup);
        lockout.raise(StatusFlag::SafeState);
        CHECK_FALSE(lockout.locked_out());
        CHECK(lockout.reasons() == 0);
    }
}

TEST_CASE("Lockout: lockout_id wraps") {
    Lockout lockout;
    for (int i = 0; i < 65536; ++i) {
        lockout.raise(StatusFlag::Estop);
    }
    CHECK(lockout.lockout_id() == 0);
    lockout.raise(StatusFlag::Estop);
    CHECK(lockout.lockout_id() == 1);
}

TEST_CASE("Lockout: a RESET matches only the current lockout_id while locked out") {
    Lockout lockout;
    CHECK_FALSE(lockout.reset_matches(0)); // not locked out
    lockout.raise(StatusFlag::Startup);
    CHECK(lockout.reset_matches(1));
    CHECK_FALSE(lockout.reset_matches(0));
    CHECK_FALSE(lockout.reset_matches(2));
    lockout.clear(StatusFlag::Startup);
    CHECK_FALSE(lockout.reset_matches(1)); // not locked out any more
}

TEST_CASE("Lockout: reason names") {
    char text[96];
    CHECK(std::strcmp(reason_names(0, text, sizeof text), "-") == 0);
    CHECK(std::strcmp(reason_names(0x0011, text, sizeof text), "TIMEOUT,ESTOP") == 0);
    CHECK(std::strcmp(reason_names(0x0320, text, sizeof text), "STARTUP") == 0); // state ignored
    CHECK(std::strcmp(reason_names(0x003F, text, sizeof text),
                      "TIMEOUT,NO_MOTOR_POWER,MOTOR_DRIVER_ERROR,SERVO_ERROR,ESTOP,STARTUP") == 0);
    char small[12];
    reason_names(0x0011, small, sizeof small);
    CHECK(std::strcmp(small, "TIMEOUT") == 0); // cut at a whole name
}

TEST_CASE("CommandWatchdog: active only while driving") {
    CommandWatchdog dog(300);
    CHECK_FALSE(dog.active());
    CHECK_FALSE(dog.expired(100000));
    dog.feed(1000, Mode::Stopped); // STOP
    CHECK_FALSE(dog.expired(5000));
    dog.feed(1000, Mode::Driving); // DRIVE
    CHECK(dog.active());
    dog.deactivate();
    CHECK_FALSE(dog.expired(5000));
}

TEST_CASE("CommandWatchdog: expires at exactly the timeout") {
    CommandWatchdog dog(300);
    dog.feed(1000, Mode::Driving);
    CHECK_FALSE(dog.expired(1000));
    CHECK_FALSE(dog.expired(1299));
    CHECK(dog.expired(1300));
    dog.feed(1250, Mode::Driving);
    CHECK_FALSE(dog.expired(1300));
    CHECK(dog.expired(1550));
}

TEST_CASE("CommandWatchdog: the clock may wrap") {
    CommandWatchdog dog(300);
    dog.feed(0xFFFFFF00u, Mode::Driving);
    CHECK_FALSE(dog.expired(0x00000010u)); // 272 ms later
    CHECK(dog.expired(0x0000002Cu));       // 300 ms later
}
