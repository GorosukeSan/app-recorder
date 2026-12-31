#include "core/text.h"
#include "gui/main_window.h"
#include "session/record_options.h"

#include <commctrl.h>
#include <shellapi.h>

namespace {
constexpr OptionSpec kGuiTable[] = {
    {L"filter", OptionKind::Value, nullptr, "TEXT", "start with this text in the filter field"},
    {L"dialogs", OptionKind::Toggle, nullptr, "", "show problems in message boxes (default on)"},
};
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);

    int count = 0;
    wchar_t** values = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> arguments(values + 1, values + count);
    LocalFree(values);
    const OptionTable tables[] = {kTargetOptions, kGuiTable};
    Options options;
    std::string error;
    if (!ParseOptions(arguments, tables, 0, options, error)) {
        MessageBoxW(nullptr, Wide(error).c_str(), L"AppRecorder", MB_ICONWARNING);
        return 1;
    }
    MainWindow window({ReadTargetQuery(options), options.Text(L"filter"), options.IsOn(L"dialogs", true)});
    return window.Create() ? window.Run() : 1;
}
