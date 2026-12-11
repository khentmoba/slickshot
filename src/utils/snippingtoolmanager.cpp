// SPDX-License-Identifier: GPL-3.0-or-later
#include "snippingtoolmanager.h"
#include "confighandler.h"

#include <QDir>

bool SnippingToolManager::commandMatchesAppPath(const QString& command,
                                                const QString& expectedAppPath)
{
    if (command.isEmpty() || expectedAppPath.isEmpty()) {
        return false;
    }
    const auto toSlashes = [](QString path) {
        return path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    };
    const QString normExpected = QDir::cleanPath(toSlashes(expectedAppPath));
    const QString normCmd = toSlashes(command.trimmed());
    const QString quoted = QLatin1Char('"') + normExpected + QLatin1Char('"');
    if (normCmd.startsWith(quoted, Qt::CaseInsensitive)) {
        return true;
    }
    if (normCmd.compare(normExpected, Qt::CaseInsensitive) == 0) {
        return true;
    }
    return normCmd.startsWith(normExpected + QLatin1Char(' '),
                              Qt::CaseInsensitive);
}

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <string>
#include <vector>

namespace {

struct ScopedHKey
{
    HKEY key = nullptr;
    ScopedHKey() = default;
    explicit ScopedHKey(HKEY k)
      : key(k)
    {}
    ~ScopedHKey()
    {
        if (key) {
            RegCloseKey(key);
        }
    }
    ScopedHKey(const ScopedHKey&) = delete;
    ScopedHKey& operator=(const ScopedHKey&) = delete;
    ScopedHKey(ScopedHKey&& other) noexcept
      : key(other.key)
    {
        other.key = nullptr;
    }
    ScopedHKey& operator=(ScopedHKey&& other) noexcept
    {
        if (this != &other) {
            if (key) {
                RegCloseKey(key);
            }
            key = other.key;
            other.key = nullptr;
        }
        return *this;
    }
    operator HKEY() const { return key; }
    HKEY* get() { return &key; }
};

bool setRegString(HKEY root,
                  const std::wstring& subKey,
                  const std::wstring& valueName,
                  const std::wstring& data)
{
    ScopedHKey hKey;
    LSTATUS status = RegCreateKeyExW(root,
                                     subKey.c_str(),
                                     0,
                                     nullptr,
                                     REG_OPTION_NON_VOLATILE,
                                     KEY_SET_VALUE,
                                     nullptr,
                                     hKey.get(),
                                     nullptr);
    if (status != ERROR_SUCCESS) {
        return false;
    }

    const wchar_t* valName = valueName.empty() ? nullptr : valueName.c_str();
    status =
      RegSetValueExW(hKey,
                     valName,
                     0,
                     REG_SZ,
                     reinterpret_cast<const BYTE*>(data.c_str()),
                     static_cast<DWORD>((data.length() + 1) * sizeof(wchar_t)));
    return status == ERROR_SUCCESS;
}

bool setRegDword(HKEY root,
                 const std::wstring& subKey,
                 const std::wstring& valueName,
                 DWORD data)
{
    ScopedHKey hKey;
    LSTATUS status = RegCreateKeyExW(root,
                                     subKey.c_str(),
                                     0,
                                     nullptr,
                                     REG_OPTION_NON_VOLATILE,
                                     KEY_SET_VALUE,
                                     nullptr,
                                     hKey.get(),
                                     nullptr);
    if (status != ERROR_SUCCESS) {
        return false;
    }

    const wchar_t* valName = valueName.empty() ? nullptr : valueName.c_str();
    status = RegSetValueExW(hKey,
                            valName,
                            0,
                            REG_DWORD,
                            reinterpret_cast<const BYTE*>(&data),
                            sizeof(DWORD));
    return status == ERROR_SUCCESS;
}

bool getRegString(HKEY root,
                  const std::wstring& subKey,
                  const std::wstring& valueName,
                  std::wstring& out)
{
    ScopedHKey hKey;
    LSTATUS status =
      RegOpenKeyExW(root, subKey.c_str(), 0, KEY_QUERY_VALUE, hKey.get());
    if (status != ERROR_SUCCESS) {
        return false;
    }

    const wchar_t* valName = valueName.empty() ? nullptr : valueName.c_str();
    // Size the buffer from the value's actual length (with one retry at
    // the reported required size) instead of a fixed 1024-wchar cap, so a
    // longer command is not misread as "not registered".
    DWORD size = 0;
    status = RegGetValueW(hKey,
                          nullptr,
                          valName,
                          RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                          nullptr,
                          nullptr,
                          &size);
    if (status != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::vector<wchar_t> buffer(size / sizeof(wchar_t));
    status = RegGetValueW(hKey,
                          nullptr,
                          valName,
                          RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                          nullptr,
                          buffer.data(),
                          &size);
    if (status == ERROR_SUCCESS) {
        out = buffer.data();
        return true;
    }
    // The comment above promises "one retry at the reported required
    // size": if the value grew between the size query and the fetch,
    // RegGetValueW fails with ERROR_MORE_DATA and updates `size` to the
    // required byte count. Retry once at that size instead of returning
    // a false negative (which made startup auto-configure rewrite a
    // valid registration).
    if (status == ERROR_MORE_DATA && size > 0) {
        buffer.assign(size / sizeof(wchar_t), L'\0');
        status =
          RegGetValueW(hKey,
                       nullptr,
                       valName,
                       RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                       nullptr,
                       buffer.data(),
                       &size);
        if (status == ERROR_SUCCESS) {
            out = buffer.data();
            return true;
        }
    }
    return false;
}

bool getRegDword(HKEY root,
                 const std::wstring& subKey,
                 const std::wstring& valueName,
                 DWORD& out)
{
    ScopedHKey hKey;
    LSTATUS status =
      RegOpenKeyExW(root, subKey.c_str(), 0, KEY_QUERY_VALUE, hKey.get());
    if (status != ERROR_SUCCESS) {
        return false;
    }

    const wchar_t* valName = valueName.empty() ? nullptr : valueName.c_str();
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    status = RegQueryValueExW(
      hKey, valName, nullptr, &type, reinterpret_cast<BYTE*>(&val), &size);
    if (status == ERROR_SUCCESS && type == REG_DWORD) {
        out = val;
        return true;
    }
    return false;
}

// Both delete helpers report success, treating ERROR_FILE_NOT_FOUND as
// success (the value/key being gone is the desired end state).
bool deleteRegTree(HKEY root, const std::wstring& subKey)
{
    const LSTATUS status = RegDeleteTreeW(root, subKey.c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

bool deleteRegValue(HKEY root,
                    const std::wstring& subKey,
                    const std::wstring& valueName)
{
    ScopedHKey hKey;
    const LSTATUS openStatus =
      RegOpenKeyExW(root, subKey.c_str(), 0, KEY_SET_VALUE, hKey.get());
    if (openStatus == ERROR_FILE_NOT_FOUND) {
        // The key (and therefore the value) is already gone: the desired
        // end state, not a failure.
        return true;
    }
    if (openStatus != ERROR_SUCCESS) {
        return false;
    }
    const LSTATUS status = RegDeleteValueW(hKey, valueName.c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

std::wstring currentAppPath()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath())
      .toStdWString();
}

std::wstring currentAppDir()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationDirPath())
      .toStdWString();
}

} // namespace

bool SnippingToolManager::isPrintScreenHijackDisabled()
{
    DWORD val = 1;
    if (getRegDword(HKEY_CURRENT_USER,
                    L"Control Panel\\Keyboard",
                    L"PrintScreenKeyForSnippingEnabled",
                    val)) {
        return val == 0;
    }
    // If not set, Windows 11 defaults to enabling Snipping Tool on PrintScreen
    return false;
}

bool SnippingToolManager::disablePrintScreenHijack(bool disable)
{
    if (disable) {
        return setRegDword(HKEY_CURRENT_USER,
                           L"Control Panel\\Keyboard",
                           L"PrintScreenKeyForSnippingEnabled",
                           0);
    } else {
        return deleteRegValue(HKEY_CURRENT_USER,
                              L"Control Panel\\Keyboard",
                              L"PrintScreenKeyForSnippingEnabled");
    }
}

bool SnippingToolManager::isMsScreenclipRegistered()
{
    std::wstring cmd;
    if (!getRegString(HKEY_CURRENT_USER,
                      L"Software\\Classes\\ms-screenclip\\shell\\open\\command",
                      L"",
                      cmd)) {
        return false;
    }

    return commandMatchesAppPath(QString::fromStdWString(cmd),
                                 QString::fromStdWString(currentAppPath()));
}

bool SnippingToolManager::registerMsScreenclip(bool reg)
{
    if (reg) {
        std::wstring appPath = currentAppPath();
        std::wstring openCmd = L"\"" + appPath + L"\" gui \"%1\"";

        bool ok = true;
        // 1. Direct ms-screenclip protocol handler
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Classes\\ms-screenclip",
                           L"",
                           L"URL:ms-screenclip");
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Classes\\ms-screenclip",
                           L"URL Protocol",
                           L"");
        ok &= setRegString(
          HKEY_CURRENT_USER,
          L"Software\\Classes\\ms-screenclip\\shell\\open\\command",
          L"",
          openCmd);

        // 2. SlickShot.ms-screenclip ProgID
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Classes\\SlickShot.ms-screenclip",
                           L"",
                           L"SlickShot Screen Clip");
        ok &= setRegString(
          HKEY_CURRENT_USER,
          L"Software\\Classes\\SlickShot.ms-screenclip\\shell\\open\\command",
          L"",
          openCmd);

        // 3. Capabilities & URLAssociations
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\SlickShot\\Capabilities",
                           L"ApplicationName",
                           L"SlickShot");
        ok &=
          setRegString(HKEY_CURRENT_USER,
                       L"Software\\SlickShot\\Capabilities",
                       L"ApplicationDescription",
                       L"Fast modern replacement for Windows Snipping Tool");
        ok &=
          setRegString(HKEY_CURRENT_USER,
                       L"Software\\SlickShot\\Capabilities\\URLAssociations",
                       L"ms-screenclip",
                       L"SlickShot.ms-screenclip");

        // 4. RegisteredApplications
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\RegisteredApplications",
                           L"SlickShot",
                           L"Software\\SlickShot\\Capabilities");

        return ok;
    } else {
        bool ok = true;
        ok &=
          deleteRegTree(HKEY_CURRENT_USER, L"Software\\Classes\\ms-screenclip");
        ok &= deleteRegTree(HKEY_CURRENT_USER,
                            L"Software\\Classes\\SlickShot.ms-screenclip");
        ok &= deleteRegTree(HKEY_CURRENT_USER, L"Software\\SlickShot");
        ok &= deleteRegValue(
          HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"SlickShot");
        return ok;
    }
}

bool SnippingToolManager::isAppPathsRegistered()
{
    const QString expected = QString::fromStdWString(currentAppPath());
    std::wstring snippingCmd;
    if (!getRegString(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                      L"Paths\\SnippingTool.exe",
                      L"",
                      snippingCmd) ||
        !commandMatchesAppPath(QString::fromStdWString(snippingCmd),
                               expected)) {
        return false;
    }

    std::wstring hostCmd;
    if (!getRegString(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                      L"Paths\\ScreenClippingHost.exe",
                      L"",
                      hostCmd) ||
        !commandMatchesAppPath(QString::fromStdWString(hostCmd), expected)) {
        return false;
    }

    return true;
}

bool SnippingToolManager::registerAppPaths(bool reg)
{
    if (reg) {
        std::wstring appPath = currentAppPath();
        std::wstring appDir = currentAppDir();
        std::wstring quotedAppPath = L"\"" + appPath + L"\"";

        bool ok = true;
        // SnippingTool.exe redirection
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                           L"Paths\\SnippingTool.exe",
                           L"",
                           quotedAppPath);
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                           L"Paths\\SnippingTool.exe",
                           L"Path",
                           appDir);

        // ScreenClippingHost.exe redirection
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                           L"Paths\\ScreenClippingHost.exe",
                           L"",
                           quotedAppPath);
        ok &= setRegString(HKEY_CURRENT_USER,
                           L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                           L"Paths\\ScreenClippingHost.exe",
                           L"Path",
                           appDir);

        return ok;
    } else {
        bool ok = true;
        ok &=
          deleteRegTree(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                        L"Paths\\SnippingTool.exe");
        ok &=
          deleteRegTree(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                        L"Paths\\ScreenClippingHost.exe");
        return ok;
    }
}

bool SnippingToolManager::isSnippingToolReplaced()
{
    return isPrintScreenHijackDisabled() && isMsScreenclipRegistered() &&
           isAppPathsRegistered();
}

bool SnippingToolManager::replaceSnippingTool()
{
    bool ok = true;
    ok &= disablePrintScreenHijack(true);
    ok &= registerMsScreenclip(true);
    ok &= registerAppPaths(true);
    return ok;
}

bool SnippingToolManager::restoreSnippingTool()
{
    bool ok = true;
    ok &= disablePrintScreenHijack(false);
    ok &= registerMsScreenclip(false);
    ok &= registerAppPaths(false);
    return ok;
}

void SnippingToolManager::autoConfigureOnStartup()
{
    ConfigHandler config;
    // Audit F10: reconcile the startup entry unconditionally at startup
    // (not only when replaceSnippingTool is on), since the getter is pure.
    config.ensureStartupLaunchFromConfig();
    if (config.replaceSnippingTool()) {
        if (!isSnippingToolReplaced()) {
            replaceSnippingTool();
        }
    } else if (isPrintScreenHijackDisabled() || isMsScreenclipRegistered() ||
               isAppPathsRegistered()) {
        // Symmetric registry writes: if the feature is off but ANY part
        // of the hijack is still installed (config edited externally, an
        // interrupted toggle, another tool), restore Snipping Tool so
        // the state can never stay stuck half-on with the Settings
        // checkbox showing off. The individual checks already verify
        // our own app path, so a partial (1-2 component) hijack is
        // caught here even though isSnippingToolReplaced() ANDs all
        // three. restoreSnippingTool() is idempotent, so cleaning up
        // absent components is harmless.
        restoreSnippingTool();
    }
}

#endif // Q_OS_WIN
