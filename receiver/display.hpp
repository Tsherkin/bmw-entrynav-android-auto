// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "h264_stream.h"
#include <SDL2/SDL.h>
#include <libavutil/pixfmt.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

class Display {
    [[noreturn]] static void fail(const char* operation) {
        throw std::runtime_error(std::string(operation) + " failed: " + SDL_GetError());
    }

    // Keep SDL alive until the texture, renderer and window have been released,
    // including when construction fails.
    struct Video {
        explicit Video(bool headless) {
            if (headless && !SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE))
                fail("Selecting the dummy video driver");
            const int result = SDL_InitSubSystem(SDL_INIT_VIDEO);
            if (headless) SDL_ResetHint(SDL_HINT_VIDEODRIVER);
            if (result < 0) fail("SDL_InitSubSystem");
        }
        ~Video() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
    } video_;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer_{nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{nullptr, SDL_DestroyTexture};
    int width_ = 0, height_ = 0;
    bool selected_ = false;

    void present() {
        if (SDL_RenderClear(renderer_.get()) < 0) fail("SDL_RenderClear");
        if (SDL_RenderCopy(renderer_.get(), texture_.get(), nullptr, nullptr) < 0)
            fail("SDL_RenderCopy");
        SDL_RenderPresent(renderer_.get());
    }

public:
    explicit Display(bool headless) : video_(headless) {
        window_.reset(SDL_CreateWindow(
            "EntryNav • Offline projection | ← → rotate • Enter select • Esc exit",
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800, 480,
            headless ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE));
        if (!window_) fail("SDL_CreateWindow");
        const Uint32 flags = headless ? Uint32(SDL_RENDERER_SOFTWARE) : 0u;
        renderer_.reset(SDL_CreateRenderer(window_.get(), -1, flags));
        if (!renderer_) fail("SDL_CreateRenderer");
    }

    void clear() {
        texture_.reset();
        width_ = height_ = 0;
        selected_ = false;
        if (SDL_RenderClear(renderer_.get()) < 0) fail("Clearing display");
        SDL_RenderPresent(renderer_.get());
    }

    void draw(const h264_picture& picture) {
        const int w = picture.width, h = picture.height;
        if (!picture.pixels || picture.pixel_format != AV_PIX_FMT_YUV420P ||
            w <= 0 || h <= 0 || w % 2 || h % 2 || w > (1920 * 1080) / h)
            throw std::invalid_argument("Expected even-sized I420 within the decoder's pixel limit");
        const std::size_t luma = std::size_t(w) * h;
        if (picture.size != luma + luma / 2)
            throw std::invalid_argument("Incorrect packed I420 frame size");

        if (w != width_ || h != height_) {
            texture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_IYUV,
                                             SDL_TEXTUREACCESS_STREAMING, w, h));
            if (!texture_) fail("SDL_CreateTexture");
            if (SDL_RenderSetLogicalSize(renderer_.get(), w, h) < 0)
                fail("SDL_RenderSetLogicalSize");
            width_ = w;
            height_ = h;
        }
        // The decoder lends packed Y, U and V planes only for this callback.
        const auto* u = picture.pixels + luma;
        const auto* v = u + luma / 4;
        if (SDL_UpdateYUVTexture(texture_.get(), nullptr, picture.pixels, w,
                                 u, w / 2, v, w / 2) < 0)
            fail("SDL_UpdateYUVTexture");
        present();
    }

    void poll(std::function<void(int)> rotate, std::function<void(bool)> select,
              std::function<void()> quit) {
        auto setSelected = [&](bool down) {
            if (selected_ != down) {
                selected_ = down;
                select(down);
            }
        };
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            const bool window = event.type == SDL_WINDOWEVENT;
            const bool down = event.type == SDL_KEYDOWN;
            if (event.type == SDL_QUIT || (window && event.window.event == SDL_WINDOWEVENT_CLOSE) ||
                (down && event.key.keysym.sym == SDLK_ESCAPE)) {
                setSelected(false);
                quit();
                return;
            }
            if (window) {
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) setSelected(false);
                if (texture_ && (event.window.event == SDL_WINDOWEVENT_EXPOSED ||
                                 event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
                    present();
            } else if (event.type == SDL_MOUSEWHEEL && event.wheel.y) {
                const int direction = event.wheel.y > 0 ? 1 : -1;
                rotate(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -direction : direction);
            } else if (down || event.type == SDL_KEYUP) {
                const auto key = event.key.keysym.sym;
                if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                    if (!event.key.repeat) setSelected(down);
                } else if (down && (key == SDLK_RIGHT || key == SDLK_UP)) {
                    rotate(1);
                } else if (down && (key == SDLK_LEFT || key == SDLK_DOWN)) {
                    rotate(-1);
                }
            }
        }
    }

    void simulateInput() {
        for (auto key : {SDLK_RIGHT, SDLK_RETURN}) {
            for (bool down : {true, false}) {
                SDL_Event event{};
                event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
                event.key.windowID = SDL_GetWindowID(window_.get());
                event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
                event.key.keysym.sym = key;
                event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
                if (SDL_PushEvent(&event) != 1) fail("SDL_PushEvent");
            }
        }
    }
};
