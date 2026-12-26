# Build through packaging/scripts/container-check.sh, which passes both versions.
%{!?faristol_version:%{error:faristol_version (the release version) is required}}
%{!?faristol_rpm_version:%{error:faristol_rpm_version (the release version in RPM form) is required}}
%global app_id com.canpicasoft.faristol

Name:           faristol
Version:        %{faristol_rpm_version}
Release:        1%{?dist}
Summary:        Browse and edit local Joplin notebooks
License:        GPL-3.0-or-later
URL:            https://canpicasoft.com/
Source0:        %{name}-%{version}.tar.gz
ExclusiveArch:  x86_64

# The CMake, ECM, Qt, Kirigami, KSyntaxHighlighting and KDBusAddons floors of CMakeLists.txt, QtKeychain, and the QML modules that
# ecm_find_qmlmodule requires at configure time.
BuildRequires:  cmake >= 3.25
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  extra-cmake-modules >= 6.0
BuildRequires:  openssl-devel >= 3.0
BuildRequires:  cmake(Qt6Core) >= 6.10
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6HttpServer) >= 6.10
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6QuickTest)
BuildRequires:  cmake(Qt6Sql)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(KF6Kirigami) >= 6.0
BuildRequires:  cmake(KF6SyntaxHighlighting) >= 6.0
BuildRequires:  cmake(KF6DBusAddons) >= 6.0
BuildRequires:  cmake(Qt6Keychain)
BuildRequires:  qt6qml(org.kde.kirigamiaddons.formcard)
BuildRequires:  qt6qml(QtMultimedia)
# %%check: the full ctest needs the desktop style, a session bus, the validators, fonts, the
# en_US.UTF-8 locale and Python, as packaging/ci/kubuntu.Dockerfile does for CI.
BuildRequires:  appstream
BuildRequires:  breeze-icon-theme
BuildRequires:  dbus-daemon
BuildRequires:  dejavu-sans-mono-fonts
BuildRequires:  desktop-file-utils
BuildRequires:  glibc-langpack-en
BuildRequires:  google-noto-sans-fonts
BuildRequires:  hicolor-icon-theme
BuildRequires:  plasma-breeze-qt6
BuildRequires:  plasma-integration
BuildRequires:  python3
BuildRequires:  qt6-qtimageformats
BuildRequires:  qt6-qtsvg
BuildRequires:  qt6qml(org.kde.desktop)
BuildRequires:  qt6qml(org.kde.kirigami)
BuildRequires:  qt6qml(QtTest)

# RPM finds the linked libraries. The QML modules, the style, the SQLite driver, the media
# backend and the SVG icon engine load at run time, so packaging/runtime-modules.txt lists them
# and packaging/scripts/check-package.sh checks them.
Requires:       breeze-icon-theme
Requires:       hicolor-icon-theme
Requires:       plasma-breeze-qt6
Requires:       openssl-libs%{?_isa}
Requires:       qt6-qtbase%{?_isa} >= 6.10
Requires:       qt6-qthttpserver%{?_isa} >= 6.10
Requires:       qt6-qtmultimedia%{?_isa} >= 6.10
Requires:       qt6-qtsvg%{?_isa} >= 6.10
Requires:       qt6-qtwayland%{?_isa} >= 6.10
Requires:       qt6qml(org.kde.desktop)
Requires:       qt6qml(org.kde.kirigami)
Requires:       qt6qml(org.kde.kirigamiaddons.formcard)
Requires:       qt6qml(QtCore)
Requires:       qt6qml(QtMultimedia)
Requires:       qt6qml(QtQml)
Requires:       qt6qml(QtQml.Models)
Requires:       qt6qml(QtQml.WorkerScript)
Requires:       qt6qml(QtQuick)
Requires:       qt6qml(QtQuick.Controls)
Requires:       qt6qml(QtQuick.Dialogs)
Requires:       qt6qml(QtQuick.Layouts)
Requires:       qt6qml(QtQuick.Templates)
Requires:       qt6qml(QtQuick.Window)
Recommends:     plasma-integration

%description
Faristol presents nested Joplin notebooks as illustrated covers. Open a
notebook to read its notes or edit their Markdown source. Connect to Joplin
Desktop on the same computer to use your library. Built for Fedora 44 x86_64
with its Qt 6 and KDE Frameworks 6 libraries.

%prep
%autosetup

%build
%cmake -DFARISTOL_VERSION=%{faristol_version} -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="${FARISTOL_CACHE_CMAKE_INCLUDE:-}"
%cmake_build

%install
%cmake_install

# The same test suite as ctest --preset dev, without the benchmark.
%check
LANG=en_US.UTF-8 ctest --test-dir %{__cmake_builddir} --output-on-failure --label-exclude benchmark

# The license and the application files listed in packaging/installed-files.txt.
%files
%license LICENSE
%{_bindir}/faristol
%{_datadir}/applications/%{app_id}.desktop
%{_datadir}/icons/hicolor/scalable/apps/%{app_id}.svg
%{_datadir}/metainfo/%{app_id}.metainfo.xml
