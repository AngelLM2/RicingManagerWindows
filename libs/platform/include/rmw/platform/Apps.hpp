#pragma once

#include "rmw/base/Error.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// The apps the user can open, as the Start menu's "All apps" lists them (shell:AppsFolder): the
// launch.app action of hotkeys, rules and plugins (docs/12 §5). An app is opened by its id from
// that list, never by a path or with arguments: nothing can be run that is not installed.
namespace rmw::platform
{

struct InstalledApp
{
    std::string id;   // AppUserModelID, or the shell's id for a desktop shortcut
    std::string name; // as the Start menu shows it
};

// Sorted by name.
[[nodiscard]] Result<std::vector<InstalledApp>> installedApps();

// Opens the app `id` names, when installedApps() lists it.
[[nodiscard]] Result<void> launchApp(std::string_view id);

// launchApp() on a thread of its own, for a UI thread: it lists every app first, and an app that asks for
// administrator holds ShellExecuteEx until the person answers the UAC (a bar waiting that long is taken
// for hung). A failure goes to the log, after `who`.
void launchAppInBackground(std::string id, std::string who);

// What a middle click on a running app does: opens it once more. `identity`: providers::appIdentity's (an
// AppUserModelID, or its program's path); found among installedApps(), or its program run as it is. On a
// thread of its own, like launchAppInBackground().
void launchAnotherInBackground(std::wstring identity, std::string who);

// The same, as administrator: Windows asks first, in front of everything, and a "no" is nobody's failure.
// `id`: installedApps()'s, or "" for what runs without being in Start, by its `identity`.
void launchAsAdminInBackground(std::string id, std::wstring identity, std::string who);
// Whether Windows would open it so (most Store apps it would not), for a menu that cannot wait for the answer:
// what is known, or a good guess the first time. askAdmin() finds out meanwhile, once for each.
void askAdmin(std::string id, std::wstring identity);
[[nodiscard]] bool opensAsAdmin(std::string_view id, std::wstring_view identity);

// The id installedApps() has for the app `identity` names, or "": told to `found` on a thread of its own.
void findAppInBackground(std::wstring identity, std::function<void(std::string id)> found);

// Opens one of Windows' own pages, folders or programs ("ms-settings:", "taskmgr.exe") on a thread of its
// own: ShellExecute may take seconds, and a UI thread that waits is taken for hung.
void openInBackground(std::wstring target, std::string who, std::wstring arguments = {});

// An app's id made to compare: lower case, and "{known folder}\\path\\app.exe" (a desktop app's id) as the
// path it is. COM need not be initialized.
[[nodiscard]] std::wstring comparableAppId(std::wstring_view id);

} // namespace rmw::platform
