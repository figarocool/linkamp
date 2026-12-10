// Minimum Microsoft Visual C++ 2015-2022 runtime (x64) required by Linkamp,
// filled in at packaging time from the bundled vc_redist.x64.exe version.
var requiredVcRuntimeVersion = "@LINKAMP_VCREDIST_VERSION@";

function parseVersion(text)
{
    var parts = String(text).split(".");
    var result = [];
    for (var i = 0; i < 3; ++i)
        result.push(parseInt(parts[i], 10) || 0);
    return result;
}

function compareVersions(a, b)
{
    for (var i = 0; i < 3; ++i) {
        if (a[i] !== b[i])
            return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

function readRegistryDword(key, name)
{
    var result = installer.execute("reg", ["query", key, "/v", name]);
    if (!result || result.length < 2 || result[1] != 0)
        return -1;
    var match = /REG_DWORD\s+0x([0-9a-fA-F]+)/.exec(result[0]);
    return match ? parseInt(match[1], 16) : -1;
}

function installedVcRuntimeVersion()
{
    var keys = [
        "HKLM\\SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x64",
        "HKLM\\SOFTWARE\\WOW6432Node\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x64"
    ];
    for (var i = 0; i < keys.length; ++i) {
        if (readRegistryDword(keys[i], "Installed") !== 1)
            continue;
        return [readRegistryDword(keys[i], "Major"),
                readRegistryDword(keys[i], "Minor"),
                readRegistryDword(keys[i], "Bld")];
    }
    return null;
}

function vcRuntimeNeeded()
{
    var installed = installedVcRuntimeVersion();
    if (!installed)
        return true;
    if (requiredVcRuntimeVersion.indexOf("@") === 0)
        return false;
    return compareVersions(installed, parseVersion(requiredVcRuntimeVersion)) < 0;
}

function Component()
{
}

Component.prototype.createOperations = function()
{
    component.createOperations();
    if (installer.value("os") === "win") {
        if (vcRuntimeNeeded()) {
            // 0 = ok, 1638 = newer version already installed,
            // 3010 = ok but reboot required, 5100 = system requirements not met
            // (the app-local runtime DLLs in bin/ still let Linkamp start).
            component.addElevatedOperation(
                "Execute",
                "{0,1638,3010,5100}",
                "@TargetDir@/redist/vc_redist.x64.exe",
                "/install", "/quiet", "/norestart");
        }
        component.addOperation(
            "CreateShortcut",
            "@TargetDir@/bin/player.exe",
            "@StartMenuDir@/Linkamp.lnk",
            "workingDirectory=@TargetDir@/bin",
            "iconPath=@TargetDir@/bin/player.exe", "iconId=0",
            "description=Linkamp music player");
        component.addOperation(
            "CreateShortcut",
            "@TargetDir@/bin/player.exe",
            "@DesktopDir@/Linkamp.lnk",
            "workingDirectory=@TargetDir@/bin",
            "iconPath=@TargetDir@/bin/player.exe", "iconId=0",
            "description=Linkamp music player");
        component.addOperation(
            "CreateShortcut",
            "@TargetDir@/linkamp-maintenance.exe",
            "@StartMenuDir@/Linkamp Maintenance.lnk");
    }
}
