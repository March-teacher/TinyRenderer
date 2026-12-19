#include "CameraInput.h"
#include <iostream>
#include <stdexcept>

namespace {
    using namespace std::chrono_literals;
    using Key = CameraInput::Key;
    constexpr CameraInput::Time start{};

    void check(bool ok, const char* what) {
        if (!ok) throw std::runtime_error(what);
    }

    void check_keys() {
        CameraInput input;
        OrbitCamera camera({0, 0, 4}, {}, 40);
        const auto tap = [&](Key key) {
            input.down(key, start, camera, 640);
            input.up(key);
        };
        tap(Key::W);
        check(camera.eye().z < 4 && !input.active(), "tap W");
        tap(Key::S);
        check(std::abs(camera.eye().z - 4) < 1e-9, "tap S");
        tap(Key::Plus);
        check(camera.eye().z < 4, "tap +");
        tap(Key::Minus);
        check(std::abs(camera.eye().z - 4) < 1e-9, "tap -");
        tap(Key::Down);
        check(camera.eye().y < 0, "tilt down");
        tap(Key::Up);
        check(std::abs(camera.eye().y) < 1e-9, "tilt inverse");
        tap(Key::D);
        check(camera.center().x > 0 && camera.eye().x == camera.center().x, "strafe right");
        tap(Key::A);
        tap(Key::E);
        check(camera.center().y > 0, "lift");
        tap(Key::Q);
        check(norm(camera.center()) < 1e-9, "pan inverse");
        camera.reset();
        input.down(Key::Right, start, camera, 640);
        const vec3 eye = camera.eye();
        input.down(Key::Right, start + 10ms, camera, 640);
        check(norm(eye - camera.eye()) == 0, "repeat changed orbit");
        input.down(Key::Left, start + 20ms, camera, 640);
        input.tick(start + 75ms, camera, 640);
        check(norm(eye - camera.eye()) == 0, "opposite keys did not cancel");
        input.up(Key::Left);
        input.tick(start + 90ms, camera, 640);
        check(camera.eye().x > eye.x, "held key lost");
        input.stop();
        camera.reset();
        input.tick(start + 200ms, camera, 640);
        check(!input.active() && camera.eye().z == 4, "motion after cancel");
    }

    void check_time() {
        CameraInput a, b;
        OrbitCamera x({0, 0, 4}, {}, 40), y({0, 0, 4}, {}, 40);
        a.down(Key::Right, start, x, 400);
        b.down(Key::Right, start, y, 900);
        for (int i = 1; i <= 5; ++i) a.tick(start + 20ms * i, x, 400);
        b.tick(start + 100ms, y, 900);
        check(norm(x.eye() - y.eye()) < 1e-9, "orbit depends on tick rate or client height");
        a.stop();
        b.stop();
        x.reset();
        y.reset();
        a.down(Key::D, start, x, 400);
        b.shift(true);
        b.down(Key::D, start, y, 900);
        check(std::abs(x.eye().x * 2 - y.eye().x) < 1e-9 && b.accelerated(), "shift speed");
        a.toggle_auto(start);
        b.toggle_auto(start);
        x.reset();
        y.reset();
        a.tick(start + 100ms, x, 400);
        b.tick(start + 5s, y, 900);
        check(x.eye().x > 0 && norm(x.eye() - y.eye()) < 1e-9, "automatic orbit or stall clamp");
        a.down(Key::Up, start + 110ms, x, 400);
        check(!a.automatic() && x.eye().y > 0, "manual override");
        b.toggle_auto(start + 6s);
        check(!b.active(), "pause");
    }
}

int main() try {
    check_keys();
    check_time();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
