#include "gui/preview_worker.h"

#include <chrono>

using namespace std::chrono_literals;

PreviewWorker::~PreviewWorker() {
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void PreviewWorker::Show(std::optional<PreviewRequest> request) {
    {
        std::lock_guard lock(mutex_);
        request_ = std::move(request);
        changed_ = true;
    }
    wake_.notify_one();
}

void PreviewWorker::Send(PreviewPicture picture) const {
    auto owned = std::make_unique<PreviewPicture>(std::move(picture));
    if (PostMessageW(window_, message_, 0, (LPARAM)owned.get())) (void)owned.release();
}

void PreviewWorker::Run() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    std::unique_ptr<Scene> scene;
    std::wstring key;
    SIZE shownSize{};
    ULONGLONG retryAt = 0;
    for (;;) {
        std::optional<PreviewRequest> request;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, 200ms, [this] { return quit_ || changed_; });
            if (quit_) return;
            changed_ = false;
            request = request_;
        }
        if (!request) {
            scene.reset();
            key.clear();
            continue;
        }
        try {
            if (request->key != key || (!scene && GetTickCount64() >= retryAt)) {
                scene = std::make_unique<Scene>();
                key = request->key;
                shownSize = {};
                std::string error;
                if (!scene->Start(request->scene, error)) {
                    scene.reset();
                    retryAt = GetTickCount64() + 2000;
                    Send({key, {}, {}});
                }
            }
            if (!scene || request->size.cx < 8 || request->size.cy < 8) continue;
            bool resized = shownSize.cx != request->size.cx || shownSize.cy != request->size.cy;
            if (!scene->Update() && !resized) continue;
            shownSize = request->size;
            if (!scene->HasMainFrame()) continue;
            Image full;
            scene->Render(full);
            Send({key, FitInside(full, shownSize.cx, shownSize.cy), scene->Size()});
        } catch (...) {
            scene.reset();  // for example no memory for a very large picture: try again later
            retryAt = GetTickCount64() + 2000;
        }
    }
}
