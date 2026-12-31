// Renders the live preview on its own thread, because starting a capture can take seconds and scaling a large window
// takes longer than a click should wait.
#pragma once
#include "capture/scene.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

struct PreviewRequest {
    SceneOptions scene;
    std::wstring key;  // equal keys describe the same scene
    SIZE size{};       // of the pane
};
struct PreviewPicture {
    std::wstring key;
    Image image;       // empty: the window gives no picture
    SIZE video{};      // size of the recording
};

class PreviewWorker {
public:
    // Posts message to window with a PreviewPicture* in lParam that the receiver deletes.
    PreviewWorker(HWND window, UINT message) : window_(window), message_(message), thread_([this] { Run(); }) {}
    ~PreviewWorker();
    void Show(std::optional<PreviewRequest> request);

private:
    void Run();
    void Send(PreviewPicture picture) const;

    HWND window_;
    UINT message_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<PreviewRequest> request_;
    bool quit_ = false, changed_ = false;
    std::thread thread_;
};
