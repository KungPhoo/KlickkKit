#include "kk_win32.h"
#include "klickkit_extra.h"
#include "unicode.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <shobjidl.h>
#include <commdlg.h>
#include <filesystem>
#include <memory>
#include <array>

namespace {
struct ComApartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ComApartment() {
        if (FAILED(result)) throw std::runtime_error("Native file dialog requires a COM STA UI thread");
    }
    ~ComApartment() { CoUninitialize(); }
};
struct ReleaseCom {
    template<class T> void operator()(T* ptr) const { if (ptr) ptr->Release(); }
};
template<class T> using ComPtr = std::unique_ptr<T, ReleaseCom>;
void check(HRESULT value, const char* message) {
    if (FAILED(value)) throw std::runtime_error(message);
}
HWND ownerWindow(KK::Node* owner) {
    return owner && owner->nativeWnd ? GetAncestor(static_cast<HWND>(owner->nativeWnd), GA_ROOT)
                                     : GetActiveWindow();
}
template<class T> ComPtr<T> createDialog(REFCLSID clsid) {
    T* ptr = nullptr;
    check(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ptr)), "Cannot create native file dialog");
    return ComPtr<T>(ptr);
}
void setInitialFolder(IFileDialog* dialog, const std::wstring& folder) {
    if (folder.empty()) return;
    IShellItem* raw = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&raw)))) {
        ComPtr<IShellItem> item(raw);
        dialog->SetFolder(item.get());
    }
}
std::optional<std::string> show(IFileDialog* dialog, KK::Node* owner) {
    auto result = dialog->Show(ownerWindow(owner));
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return std::nullopt;
    check(result, "Native file dialog failed");
    IShellItem* raw = nullptr;
    check(dialog->GetResult(&raw), "Cannot obtain selected path");
    ComPtr<IShellItem> item(raw);
    PWSTR path = nullptr;
    check(item->GetDisplayName(SIGDN_FILESYSPATH, &path), "Cannot obtain filesystem path");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> guard(path, &CoTaskMemFree);
    return KK::Unicode::toUtf8String(path);
}
void configure(IFileDialog* dialog, const std::string& title, FILEOPENDIALOGOPTIONS add) {
    FILEOPENDIALOGOPTIONS flags {};
    check(dialog->GetOptions(&flags), "Cannot read file dialog options");
    check(dialog->SetOptions(static_cast<FILEOPENDIALOGOPTIONS>(flags | add | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST)),
          "Cannot configure file dialog options");
    if (!title.empty()) check(dialog->SetTitle(KK::Unicode::toU16String(title).c_str()), "Cannot set file dialog title");
}
}

std::optional<std::string> KKWin32::chooseFile(const KK::FileDialog& request, KK::Node* owner) {
    ComApartment apartment;
    ComPtr<IFileDialog> dialog;
    if (request.mode == KK::FileDialog::Mode::Save) {
        auto save = createDialog<IFileSaveDialog>(CLSID_FileSaveDialog);
        dialog.reset(save.release());
        configure(dialog.get(), request.title, FOS_OVERWRITEPROMPT);
    } else {
        auto open = createDialog<IFileOpenDialog>(CLSID_FileOpenDialog);
        dialog.reset(open.release());
        configure(dialog.get(), request.title, FOS_FILEMUSTEXIST);
    }
    // Keep all UTF-16 strings alive for the lifetime of the COM call.
    std::vector<std::wstring> labels, patterns;
    labels.reserve(request.filters.size());
    patterns.reserve(request.filters.size());
    for (const auto& filter : request.filters) {
        labels.push_back(KK::Unicode::toU16String(filter.label));
        patterns.push_back(KK::Unicode::toU16String(filter.pattern));
    }
    std::vector<COMDLG_FILTERSPEC> types;
    for (std::size_t i = 0; i < labels.size(); ++i)
        types.push_back({labels[i].c_str(), patterns[i].c_str()});
    if (!types.empty()) check(dialog->SetFileTypes(static_cast<UINT>(types.size()), types.data()), "Cannot set file types");
    if (!request.defaultExtension.empty()) {
        auto ext = KK::Unicode::toU16String(request.defaultExtension);
        if (!ext.empty() && ext.front() == L'.') ext.erase(ext.begin());
        check(dialog->SetDefaultExtension(ext.c_str()), "Cannot set default extension");
    }
    if (!request.initialPath.empty()) {
        std::filesystem::path path(KK::Unicode::toU16String(request.initialPath));
        std::error_code ec;
        if (std::filesystem::is_directory(path, ec) || path.filename().empty()) {
            setInitialFolder(dialog.get(), path.wstring());
        } else {
            setInitialFolder(dialog.get(), path.parent_path().wstring());
            dialog->SetFileName(path.filename().c_str());
        }
    }
    return show(dialog.get(), owner);
}

std::optional<std::string> KKWin32::chooseFolder(const KK::FolderDialog& request, KK::Node* owner) {
    ComApartment apartment;
    auto dialog = createDialog<IFileOpenDialog>(CLSID_FileOpenDialog);
    configure(dialog.get(), request.title, FOS_PICKFOLDERS);
    setInitialFolder(dialog.get(), KK::Unicode::toU16String(request.initialPath));
    return show(dialog.get(), owner);
}

std::optional<uint32_t> KKWin32::chooseColor(const KK::ColorDialog& request, KK::Node* owner) {
    static thread_local std::array<COLORREF, 16> customColors {};
    CHOOSECOLORW info {};
    info.lStructSize = sizeof(info);
    info.hwndOwner = ownerWindow(owner);
    info.rgbResult = RGB(KK::Image::red(request.color), KK::Image::green(request.color), KK::Image::blue(request.color));
    info.lpCustColors = customColors.data();
    info.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&info)) {
        if (CommDlgExtendedError()) throw std::runtime_error("Native color dialog failed");
        return std::nullopt;
    }
    return KK::Image::rgba(GetRValue(info.rgbResult), GetGValue(info.rgbResult),
                           GetBValue(info.rgbResult), KK::Image::alpha(request.color));
}
