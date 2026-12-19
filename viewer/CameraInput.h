#pragma once

#include "OrbitCamera.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

// 按键只描述运动意图。时间由调用者传入，便于在无窗口测试中重放同一段输入。
class CameraInput {
public:
    enum class Key { Left, Right, Up, Down, A, D, Q, E, W, S, Plus, Minus, Count };
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;

    bool automatic() const { return automatic_; }
    bool active() const {
        return automatic_ || std::ranges::any_of(held_, [](bool pressed) { return pressed; });
    }
    bool pressed(Key key) const { return key != Key::Count && held_[static_cast<unsigned>(key)]; }
    bool accelerated() const { return shift_ && active() && !automatic_; }

    void shift(bool down) { shift_ = down; }

    void stop() {
        held_.fill(false);
        automatic_ = false;
    }

    void toggle_auto(Time now) {
        const bool start = !automatic_;
        stop();
        automatic_ = start;
        last_ = now;
    }

    // 一次点按也应产生可见位移，哪怕按下与松开在同一批消息中处理。
    // 只对新按下的轴补一步，长按位移随后由 tick 按时间推进。
    void down(Key key, Time now, OrbitCamera& camera, int height) {
        if (key == Key::Count || pressed(key)) return;
        if (!active() || automatic_) last_ = now;
        automatic_ = false;
        held_[static_cast<unsigned>(key)] = true;
        move(camera, height, 1.0 / 30.0, key);
    }

    void up(Key key) {
        if (key != Key::Count) held_[static_cast<unsigned>(key)] = false;
    }

    void tick(Time now, OrbitCamera& camera, int height) {
        if (!active() || now <= last_) return;
        // 窗口切换、调试断点或长帧后丢弃过长的间隔，避免相机突然跨过模型。
        const double seconds = std::min(0.1, std::chrono::duration<double>(now - last_).count());
        last_ = now;
        if (automatic_) {
            // rotate 将客户区高度映射为 180 度。自动展示每 15 秒约一圈。
            camera.rotate(height * (24.0 / 180.0) * seconds, 0, height);
        } else {
            move(camera, height, seconds, Key::Count);
        }
    }

private:
    std::array<bool, static_cast<unsigned>(Key::Count)> held_{};
    bool shift_ = false;
    bool automatic_ = false;
    Time last_{};

    void move(OrbitCamera& camera, int height, double seconds, Key single) const {
        if (height <= 0) return;
        const auto axis = [this, single](Key positive, Key negative) {
            if (single != Key::Count && single != positive && single != negative) return 0;
            return pressed(positive) - pressed(negative);
        };
        const int yaw = axis(Key::Right, Key::Left), pitch = axis(Key::Down, Key::Up);
        const int right = axis(Key::D, Key::A), up = axis(Key::E, Key::Q);
        const bool zoom = single == Key::Count || single == Key::W || single == Key::S ||
                          single == Key::Plus || single == Key::Minus;
        const int dolly = zoom ? (pressed(Key::W) || pressed(Key::Plus)) -
                                 (pressed(Key::S) || pressed(Key::Minus)) : 0;
        if (shift_) seconds *= 2;
        // 使用客户区高度，不受交互降分辨率影响。对角线方向归一化。
        const double turn = height * seconds * 0.5 / (yaw && pitch ? std::sqrt(2.0) : 1.0);
        const double pan = height * seconds * 0.45 / (right && up ? std::sqrt(2.0) : 1.0);
        camera.rotate(yaw * turn, pitch * turn, height);
        // 键盘描述相机运动，鼠标 pan 描述画面运动，两者水平符号相反。
        camera.pan(-right * pan, up * pan, height);
        camera.zoom(dolly * seconds * 8.0);
    }
};
