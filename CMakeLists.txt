cmake_minimum_required(VERSION 3.24)

project(Vesper
    VERSION 1.0.1
    DESCRIPTION "Cross-platform Qt Quick media center"
    LANGUAGES CXX
)
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 23)
endif()

include(cmake/SemVer.cmake)
if(WIN32)
    # Windows user-scoped DPAPI protects saved media-server session tokens.
    link_libraries(crypt32)
endif()
set(VIBEPLAYER_PACKAGE_VERSION "${PROJECT_VERSION}-stable" CACHE STRING
    "Application version in Semantic Versioning 2.0.0 format"
)
vibeplayer_parse_semver("${VIBEPLAYER_PACKAGE_VERSION}" VIBEPLAYER_SEMVER)
if(NOT VIBEPLAYER_SEMVER_VALID)
    message(FATAL_ERROR
        "Invalid VIBEPLAYER_PACKAGE_VERSION '${VIBEPLAYER_PACKAGE_VERSION}': "
        "${VIBEPLAYER_SEMVER_ERROR}"
    )
endif()
if(NOT VIBEPLAYER_SEMVER_PRERELEASE MATCHES "^(stable|alpha|beta)(\\.[0-9]+)?$")
    message(FATAL_ERROR
        "VIBEPLAYER_PACKAGE_VERSION '${VIBEPLAYER_PACKAGE_VERSION}' must end with "
        "-stable, -alpha, or -beta (with an optional numeric alpha/beta suffix)"
    )
endif()
if(VIBEPLAYER_SEMVER_PRERELEASE MATCHES "^stable\\.")
    message(FATAL_ERROR "Stable versions cannot have a numeric prerelease suffix")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Pinned, static ZIP/Deflate implementation; no extra runtime DLL or system archiver.
set(VIBE_MINIZ_SOURCES
    third_party/miniz/miniz.c third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c third_party/miniz/miniz_zip.c)
set_source_files_properties(${VIBE_MINIZ_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(vibeMiniz STATIC ${VIBE_MINIZ_SOURCES})
set_target_properties(vibeMiniz PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC OFF)
target_include_directories(vibeMiniz PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz)
target_compile_definitions(vibeMiniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_TIME
    MINIZ_NO_ZLIB_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Concurrent
    Qml
    Quick
    QuickControls2
    QuickDialogs2
    ShaderTools
    Network
    Sql
    Widgets
    Xml
)

if(WIN32)
    # The pinned libmpv dev package is described by deps/libmpv.lock.json, the
    # same source of truth used by CI and scripts/fetch-mpv-dev.ps1.
    set(VIBEPLAYER_MPV_LOCK "${CMAKE_CURRENT_SOURCE_DIR}/deps/libmpv.lock.json")
    if(NOT EXISTS "${VIBEPLAYER_MPV_LOCK}")
        message(FATAL_ERROR "Missing ${VIBEPLAYER_MPV_LOCK}: the libmpv dependency lock is required on Windows.")
    endif()
    file(READ "${VIBEPLAYER_MPV_LOCK}" VIBEPLAYER_MPV_LOCK_JSON)
    string(JSON MPV_LOCK_TAG ERROR_VARIABLE _mpv_lock_err GET "${VIBEPLAYER_MPV_LOCK_JSON}" windows tag)
    string(JSON MPV_LOCK_DLLA ERROR_VARIABLE _mpv_lock_err GET "${VIBEPLAYER_MPV_LOCK_JSON}" windows extracted "libmpv.dll.a")

    set(MPV_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv/dev" CACHE PATH "libmpv development package root")
    set(MPV_INCLUDE_DIR "${MPV_ROOT}/include")
    set(MPV_LIBRARY "${MPV_ROOT}/libmpv.dll.a")
    set(MPV_RUNTIME_DLL "${MPV_ROOT}/libmpv-2.dll")

    # The pinned libmpv DLL imports vulkan-1.dll even for headless playback.
    # CI supplies the official runtime; developer machines can use their driver
    # installation. Copy the loader beside each consumer instead of relying on
    # a GPU driver being installed on the runner or the user's computer.
    set(VIBEPLAYER_VULKAN_RUNTIME_DIR "" CACHE PATH "Directory containing the x64 Vulkan runtime loader")
    if(VIBEPLAYER_VULKAN_RUNTIME_DIR)
        set(MPV_VULKAN_RUNTIME_DLL "${VIBEPLAYER_VULKAN_RUNTIME_DIR}/vulkan-1.dll")
    else()
        find_file(MPV_VULKAN_RUNTIME_DLL NAMES vulkan-1.dll
            HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{WINDIR}/System32"
            NO_CACHE
        )
    endif()
    if(NOT EXISTS "${MPV_VULKAN_RUNTIME_DLL}")
        message(FATAL_ERROR
            "libmpv requires vulkan-1.dll. Install the official Vulkan runtime or set "
            "VIBEPLAYER_VULKAN_RUNTIME_DIR to the runtime components' x64 directory.")
    endif()

    if(NOT EXISTS "${MPV_INCLUDE_DIR}/mpv/client.h")
        message(FATAL_ERROR
            "libmpv headers not found at ${MPV_INCLUDE_DIR}. "
            "Run scripts/fetch-mpv-dev.ps1 to install the package pinned by deps/libmpv.lock.json.")
    endif()
    if(NOT EXISTS "${MPV_LIBRARY}")
        message(FATAL_ERROR
            "libmpv import library not found at ${MPV_LIBRARY}. "
            "Run scripts/fetch-mpv-dev.ps1 to install the package pinned by deps/libmpv.lock.json.")
    endif()

    # Enforce the lock for the in-tree package; a custom MPV_ROOT is allowed
    # but explicitly reported as outside the pinned contract.
    get_filename_component(MPV_LOCKED_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv/dev" ABSOLUTE)
    get_filename_component(MPV_ROOT_ABSOLUTE "${MPV_ROOT}" ABSOLUTE)
    if(MPV_ROOT_ABSOLUTE STREQUAL MPV_LOCKED_ROOT)
        file(SHA256 "${MPV_LIBRARY}" MPV_DLLA_ACTUAL)
        string(TOLOWER "${MPV_DLLA_ACTUAL}" MPV_DLLA_ACTUAL)
        if(NOT MPV_DLLA_ACTUAL STREQUAL "${MPV_LOCK_DLLA}")
            message(FATAL_ERROR
                "third_party/mpv/dev does not match deps/libmpv.lock.json (tag ${MPV_LOCK_TAG}): "
                "libmpv.dll.a hash mismatch. Run scripts/fetch-mpv-dev.ps1 to restore the pinned package.")
        endif()
        set(VIBEPLAYER_MPV_BUILD_INFO "libmpv pinned ${MPV_LOCK_TAG}")
    else()
        message(WARNING
            "MPV_ROOT overrides the libmpv pinned by deps/libmpv.lock.json (${MPV_LOCK_TAG}); "
            "this build is outside the pinned dependency contract.")
        set(VIBEPLAYER_MPV_BUILD_INFO "libmpv custom MPV_ROOT (lock tag ${MPV_LOCK_TAG})")
    endif()

elseif(APPLE AND MPV_ROOT)
    # Homebrew's pkg-config can omit the prefix from the compiler flags.
    find_path(MPV_INCLUDE_DIR mpv/client.h PATHS "${MPV_ROOT}/include" NO_DEFAULT_PATH NO_CACHE REQUIRED)
    find_library(MPV_LIBRARY mpv PATHS "${MPV_ROOT}/lib" NO_DEFAULT_PATH NO_CACHE REQUIRED)
    set(VIBEPLAYER_MPV_BUILD_INFO "libmpv from ${MPV_ROOT}")
endif()

if(WIN32 OR (APPLE AND MPV_ROOT))
    add_library(MPV::MPV UNKNOWN IMPORTED)
    set_target_properties(MPV::MPV PROPERTIES
        IMPORTED_LOCATION "${MPV_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MPV_INCLUDE_DIR}"
    )
    set(MPV_LINK_TARGET MPV::MPV)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
    set(MPV_LINK_TARGET PkgConfig::MPV)
    # Homebrew/apt libmpv cannot be byte-pinned; PlayerController logs the
    # actual runtime version at startup so every report is traceable.
    set(VIBEPLAYER_MPV_BUILD_INFO "libmpv from system pkg-config")
endif()

set(VIBE_CRYPTO_LIBRARIES)
if(APPLE)
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
    list(APPEND VIBE_CRYPTO_LIBRARIES OpenSSL::Crypto)
endif()

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(vibePlayerQT
    src/app/main.cpp
    src/app/FileDialogController.cpp
    src/app/FileDialogController.h
    src/app/NowPlayingMetadata.h
    src/app/TrayController.cpp
    src/app/TrayController.h
    src/app/ThemeSnapshotController.cpp
    src/app/ThemeSnapshotController.h
    src/app/WindowAppearanceController.cpp
    src/app/WindowAppearanceController.h
    src/services/emby/EmbyRecommendationCache.cpp
    src/services/emby/EmbyRecommendationCache.h
    src/database/SessionRepository.cpp
    src/database/SessionRepository.h
    src/models/IptvChannel.h
    src/models/IptvPlaylist.h
    src/models/LocalMediaItem.h
    src/models/LocalMediaRoot.h
    src/models/LinkPlaybackHistoryItem.h
    src/models/DailyUsageStat.h
    src/models/MediaItem.h
    src/models/MediaLibrary.h
    src/models/MediaPerson.h
    src/models/PlaybackHistoryItem.h
    src/models/ScheduledPlaybackTask.h
    src/models/ServiceCard.h
    src/models/ServerConfig.h
    src/models/ServiceType.h
    src/models/TransferTask.h
    src/models/UserSession.h
    src/models/WebDavItem.h
    src/network/NetworkClient.cpp
    src/network/NetworkClient.h
    src/network/NetworkError.h
    src/network/TlsCertificateStore.cpp
    src/network/TlsCertificateStore.h
    src/player/MpvWidget.cpp
    src/player/MpvWidget.h
    src/player/MpvVideoItem.cpp
    src/player/MpvVideoItem.h
    src/player/PlayerController.cpp
    src/player/PlayerController.h
    src/services/emby/EmbyClient.cpp
    src/services/emby/EmbyClient.h
    src/services/encryptedhls/EncryptedHlsBatchPackager.cpp
    src/services/encryptedhls/EncryptedHlsBatchPackager.h
    src/services/ffmpeg/FfmpegCapability.cpp
    src/services/ffmpeg/FfmpegCapability.h
    src/services/encryptedhls/EncryptedHlsPackager.cpp
    src/services/encryptedhls/EncryptedHlsRestorer.cpp
    src/services/encryptedhls/EncryptedHlsRestorer.h
    src/services/encryptedhls/EncryptedHlsPackager.h
    src/services/encryptedhls/EncryptedHlsTarContainer.cpp
    src/services/encryptedhls/EncryptedHlsTarContainer.h
    src/services/encryptedhls/EncryptedHlsSourcePlanner.cpp
    src/services/encryptedhls/EncryptedHlsSourcePlanner.h
    src/services/backup/TsslBackupService.cpp
    src/services/backup/TsslBackupService.h
    src/services/credentials/CredentialStore.cpp
    src/services/credentials/CredentialStore.h
    src/services/iptv/IptvParser.cpp
    src/services/iptv/IptvParser.h
    src/services/iptv/IptvProbe.cpp
    src/services/iptv/IptvProbe.h
    src/services/iptv/IptvStreamSelector.cpp
    src/services/iptv/IptvStreamSelector.h
    src/services/iptv/IptvPlaylistStore.cpp
    src/services/iptv/IptvPlaylistStore.h
    src/services/jellyfin/JellyfinClient.cpp
    src/services/jellyfin/JellyfinClient.h
    src/services/link/LinkPlaybackService.cpp
    src/services/link/LinkPlaybackService.h
    src/services/local/LocalMediaService.cpp
    src/services/local/LocalMediaService.h
    src/services/media/MediaServiceClient.h
    src/services/media/MediaServerClientBase.cpp
    src/services/media/MediaServerClientBase.h
    src/services/scheduler/ScheduledPlaybackManager.cpp
    src/services/scheduler/ScheduledPlaybackManager.h
    src/services/scheduler/ScheduledPlaybackSchedule.cpp
    src/services/scheduler/ScheduledPlaybackSchedule.h
    src/services/update/UpdateService.cpp
    src/services/update/UpdateService.h
    src/services/webdav/WebDavDownloadPlanner.cpp
    src/services/webdav/WebDavDownloadPlanner.h
    src/services/webdav/TransferManager.cpp
    src/services/webdav/TransferManager.h
    src/services/webdav/WebDavClient.cpp
    src/services/webdav/WebDavClient.h
    src/services/webdav/WebDavMediaProbe.cpp
    src/services/webdav/WebDavMediaProbe.h
    src/services/webdav/WebDavCoverCache.cpp
    src/services/webdav/WebDavCoverCache.h
    src/services/webdav/WebDavLocalStore.cpp
    src/services/webdav/WebDavLocalStore.h
    src/services/webdav/WebDavPlaybackProxy.cpp
    src/services/webdav/WebDavPlaybackProxy.h
    src/services/webdav/AesGcmDecryptor.cpp
    src/services/webdav/AesGcmDecryptor.h
    src/services/webdav/EncryptedHlsPlaybackProxy.cpp
    src/services/webdav/EncryptedHlsPlaybackProxy.h
    src/services/webdav/HlsManifestValidator.cpp
    src/services/webdav/HlsManifestValidator.h
    src/services/webdav/TsslStore.cpp
    src/services/webdav/TsslStore.h
    src/settings/AppSettings.h
    src/utils/AppLogger.cpp
    src/utils/AppLogger.h
    src/utils/NetworkTrafficCoalescer.cpp
    src/utils/NetworkTrafficCoalescer.h
    src/utils/SystemPerformanceMonitor.cpp
    src/utils/SystemPerformanceMonitor.h
    src/utils/ErrorPresentation.cpp
    src/utils/ErrorPresentation.h
    src/utils/JsonUtils.cpp
    src/utils/JsonUtils.h
    src/viewmodels/AppViewModel.cpp
    src/services/navidrome/NavidromeClient.cpp
    src/services/navidrome/NavidromeClient.h
    src/services/navidrome/NavidromeLyrics.cpp
    src/services/navidrome/NavidromeLyrics.h
    src/viewmodels/NavidromeViewModel.cpp
    src/viewmodels/NavidromeViewModel.h
    src/viewmodels/EncryptedHlsRestoreViewModel.cpp
    src/viewmodels/EncryptedHlsRestoreViewModel.h
    src/viewmodels/AppViewModel.h
    src/viewmodels/DailyUsageStatsListModel.cpp
    src/viewmodels/DailyUsageStatsListModel.h
    src/viewmodels/IptvChannelListModel.cpp
    src/viewmodels/IptvChannelListModel.h
    src/viewmodels/LocalMediaItemListModel.cpp
    src/viewmodels/LocalMediaItemListModel.h
    src/viewmodels/LocalMediaRootListModel.cpp
    src/viewmodels/LocalMediaRootListModel.h
    src/viewmodels/LinkPlaybackHistoryListModel.cpp
    src/viewmodels/LinkPlaybackHistoryListModel.h
    src/viewmodels/MediaItemListModel.cpp
    src/viewmodels/MediaItemListModel.h
    src/viewmodels/MediaLibraryListModel.cpp
    src/viewmodels/MediaLibraryListModel.h
    src/viewmodels/PersonListModel.cpp
    src/viewmodels/PersonListModel.h
    src/viewmodels/PlaybackHistoryListModel.cpp
    src/viewmodels/PlaybackHistoryListModel.h
    src/viewmodels/ServiceCardListModel.cpp
    src/viewmodels/ServiceCardListModel.h
    src/viewmodels/ScheduledPlaybackTaskListModel.cpp
    src/viewmodels/ScheduledPlaybackTaskListModel.h
    src/viewmodels/TransferTaskListModel.cpp
    src/viewmodels/TransferTaskListModel.h
    src/viewmodels/TsslPackageListModel.cpp
    src/viewmodels/TsslPackageListModel.h
    src/viewmodels/WebDavAudioQueueModel.cpp
    src/viewmodels/WebDavAudioQueueModel.h
    src/viewmodels/WebDavItemListModel.cpp
    src/viewmodels/WebDavItemListModel.h
    src/viewmodels/WebDavViewModel.cpp
    src/viewmodels/WebDavViewModel.h
)

include(cmake/Cli.cmake)

set_target_properties(vibePlayerQT PROPERTIES OUTPUT_NAME Vesper)

qt_add_qml_module(vibePlayerQT
    URI VibePlayer
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/PictureInPicture.qml
        qml/PlayerGlassPanel.qml
        qml/PlayerVectorIcon.qml
        qml/SplitFlapText.qml
        qml/WebDavPage.qml
        qml/WebDavTransferPanel.qml
        qml/ImageCacheManager.qml
        qml/ImagePreloader.qml
        qml/DataProcessManager.qml
        qml/BindingOptimizer.qml
        qml/ServiceCardSheen.qml
    RESOURCES
        qml/DataWorker.mjs
)

function(vibe_add_ui_shaders target)
    qt_add_shaders(${target} "ui_shaders"
        PREFIX "/app/shaders"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}/qml"
        FILES qml/service-card-sheen.frag qml/poster-fade.frag
    )
endfunction()

vibe_add_ui_shaders(vibePlayerQT)

function(vibe_add_interface_fonts target)
    qt_add_resources(${target} "interface_fonts"
        PREFIX "/app/fonts"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/inter"
        FILES
            third_party/inter/Inter-Regular.ttf
            third_party/inter/Inter-Light.ttf
            third_party/inter/Inter-SemiBold.ttf
            third_party/inter/Inter-Bold.ttf
    )
endfunction()

vibe_add_interface_fonts(vibePlayerQT)

set(VIBEPLAYER_APP_ICON_FILES
        icon/vesper/vesper.png
        icon/glyphs/chart.svg
        icon/glyphs/check.svg
        icon/glyphs/clock.svg
        icon/glyphs/copy.svg
        icon/glyphs/ellipsis.svg
        icon/glyphs/lock.svg
        icon/glyphs/lock-open.svg
        icon/glyphs/minus.svg
        icon/glyphs/pencil.svg
        icon/glyphs/plus.svg
        icon/glyphs/refresh.svg
        icon/glyphs/shield-dots.svg
        icon/glyphs/sliders.svg
        icon/glyphs/square.svg
        icon/glyphs/x.svg
        icon/glyphs/webdav-audio.svg
        icon/glyphs/webdav-download.svg
        icon/glyphs/webdav-encrypted.svg
        icon/glyphs/webdav-file.svg
        icon/glyphs/webdav-folder.svg
        icon/glyphs/webdav-grid.svg
        icon/glyphs/webdav-image.svg
        icon/glyphs/webdav-info.svg
        icon/glyphs/webdav-list.svg
        icon/glyphs/webdav-recent.svg
        icon/glyphs/webdav-search.svg
        icon/glyphs/webdav-star.svg
        icon/glyphs/webdav-subtitle.svg
        icon/glyphs/webdav-transfer.svg
        icon/glyphs/webdav-upload.svg
        icon/glyphs/webdav-video.svg
)
if(APPLE)
    list(APPEND VIBEPLAYER_APP_ICON_FILES icon/vesper/menu-bar.svg)
endif()
qt_add_resources(vibePlayerQT "app_icons"
    PREFIX "/app/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/icon"
    FILES ${VIBEPLAYER_APP_ICON_FILES}
)
qt_add_resources(vibePlayerPlayback "playback_icon"
    PREFIX "/app/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/icon"
    FILES icon/vesper/vesper.png
)

if(WIN32)
    foreach(target IN ITEMS vibePlayerQT vibePlayerPlayback)
        target_sources(${target} PRIVATE icon/app_icon.rc)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/icon")
    endforeach()
endif()

if(APPLE)
    set_source_files_properties(src/app/MacMediaControls.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties(icon/vesper/app_icon.icns PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources
    )
    target_sources(vibePlayerQT PRIVATE
        icon/vesper/app_icon.icns
        src/app/MacMediaControls.h
        src/app/MacMediaControls.mm
        src/app/TrayControllerMac.mm
        src/app/WindowAppearanceControllerMac.h
        src/app/WindowAppearanceControllerMac.mm
    )
    set_target_properties(vibePlayerQT PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME Vesper
        MACOSX_BUNDLE_ICON_FILE app_icon.icns
    )
    set_property(TARGET vibePlayerQT APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/icon/vesper/app_icon.icns")
    if(DEFINED ENV{VESPER_NIX_QT_ROOT})
        set(vesper_qt_conf "${CMAKE_CURRENT_BINARY_DIR}/vesper-nix-qt.conf")
        file(CONFIGURE OUTPUT "${vesper_qt_conf}"
            CONTENT "[Paths]\nPlugins = $ENV{VESPER_NIX_QT_ROOT}/plugins\nQmlImports = $ENV{VESPER_NIX_QT_ROOT}/qml\n"
        )
        set_property(TARGET vibePlayerQT APPEND PROPERTY LINK_DEPENDS "${vesper_qt_conf}")
        add_custom_command(TARGET vibePlayerQT POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${vesper_qt_conf}"
                "$<TARGET_BUNDLE_CONTENT_DIR:vibePlayerQT>/Resources/qt.conf"
            COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:vibePlayerQT>"
            VERBATIM
        )
    endif()
    add_custom_command(TARGET vibePlayerQT POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E touch_nocreate "$<TARGET_BUNDLE_DIR:vibePlayerQT>"
        VERBATIM
    )
endif()

target_include_directories(vibePlayerQT PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/player
)

target_compile_definitions(vibePlayerQT PRIVATE
    VIBEPLAYER_VERSION="${VIBEPLAYER_SEMVER_FULL}"
    VIBEPLAYER_MPV_BUILD_INFO="${VIBEPLAYER_MPV_BUILD_INFO}"
)

target_link_libraries(vibePlayerQT PRIVATE
    Qt6::Concurrent
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickDialogs2
    Qt6::Network
    Qt6::Sql
    Qt6::Widgets
    Qt6::Xml
    ${MPV_LINK_TARGET}
    ${VIBE_CRYPTO_LIBRARIES}
)

if(WIN32)
    target_link_libraries(vibePlayerQT PRIVATE dwmapi Advapi32)
elseif(APPLE)
    target_link_libraries(vibePlayerQT PRIVATE "-framework AppKit" "-framework MediaPlayer")
endif()

if(WIN32)
    add_custom_command(TARGET vibePlayerQT POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:vibePlayerQT>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
            "$<TARGET_FILE_DIR:vibePlayerQT>/platforms/$<TARGET_FILE_NAME:Qt6::QWindowsIntegrationPlugin>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MPV_RUNTIME_DLL}"
            "$<TARGET_FILE_DIR:vibePlayerQT>/libmpv-2.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MPV_VULKAN_RUNTIME_DLL}"
            "$<TARGET_FILE_DIR:vibePlayerQT>/vulkan-1.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::Xml>"
            "$<TARGET_FILE_DIR:vibePlayerQT>/$<TARGET_FILE_NAME:Qt6::Xml>"
        VERBATIM
    )
endif()

if(WIN32)
    set_target_properties(vibePlayerQT PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(APPLE)
    set_target_properties(vibePlayerQT PROPERTIES MACOSX_BUNDLE TRUE)
endif()

include(GNUInstallDirs)
if(APPLE)
    set(VIBEPLAYER_LICENSE_DIR Vesper.app/Contents/Resources/licenses)
else()
    set(VIBEPLAYER_LICENSE_DIR licenses)
endif()
install(FILES third_party/miniz/LICENSE DESTINATION "${VIBEPLAYER_LICENSE_DIR}" RENAME miniz-LICENSE.txt)
install(FILES third_party/inter/LICENSE.txt DESTINATION "${VIBEPLAYER_LICENSE_DIR}" RENAME Inter-LICENSE.txt)

if(UNIX AND NOT APPLE)
    set_target_properties(vibePlayerQT PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
    )
endif()

install(TARGETS vibePlayerQT
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(WIN32)
    install(FILES "${MPV_RUNTIME_DLL}" "${MPV_VULKAN_RUNTIME_DLL}" DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES "packaging/licenses/VulkanRT-License.txt" DESTINATION "licenses")
endif()

if(UNIX AND NOT APPLE)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/Vesper.desktop.in"
        "${CMAKE_CURRENT_BINARY_DIR}/Vesper.desktop"
        @ONLY
    )
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Vesper.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
    )
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/icon/vesper/vesper.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/1024x1024/apps"
        RENAME Vesper.png
    )
endif()

set(VIBEPLAYER_DEPLOY_OPTIONS NO_TRANSLATIONS)
if(APPLE)
    # macdeployqt runs from the install prefix and resolves @rpath imports for
    # every executable using the main bundle's LC_RPATH entries.
    set_property(TARGET vibePlayerQT APPEND PROPERTY INSTALL_RPATH "@executable_path/../Frameworks")
    if(MPV_ROOT AND IS_DIRECTORY "${MPV_ROOT}/conda-meta")
        # Qt replaces the staging search path after copying the conda dylibs.
        set_property(TARGET vibePlayerQT APPEND PROPERTY INSTALL_RPATH "${MPV_ROOT}/lib")
    endif()
    list(APPEND VIBEPLAYER_DEPLOY_OPTIONS DEPLOY_TOOL_OPTIONS
        "-executable=Vesper.app/Contents/MacOS/$<TARGET_FILE_NAME:vibePlayerCLI>"
        "-executable=Vesper.app/Contents/MacOS/$<TARGET_FILE_NAME:vibePlayerPlayback>")
    if(MPV_ROOT)
        list(APPEND VIBEPLAYER_DEPLOY_OPTIONS "-libpath=${MPV_ROOT}/lib")
    endif()
endif()
if(UNIX AND NOT APPLE)
    list(APPEND VIBEPLAYER_DEPLOY_OPTIONS
        POST_EXCLUDE_REGEXES
            [[^/lib.*/ld-linux.*]]
            [[^/lib.*/libc\.so.*]]
            [[^/lib.*/libm\.so.*]]
            [[^/lib.*/libpthread\.so.*]]
            [[^/lib.*/libdl\.so.*]]
            [[^/lib.*/librt\.so.*]]
            [[^/lib.*/libresolv\.so.*]]
            [[^/lib.*/libutil\.so.*]]
            [[^/usr/lib.*/libc\.so.*]]
            [[^/usr/lib.*/libm\.so.*]]
            [[^/usr/lib.*/libpthread\.so.*]]
            [[^/usr/lib.*/libdl\.so.*]]
            [[^/usr/lib.*/librt\.so.*]]
            [[^/usr/lib.*/libresolv\.so.*]]
            [[^/usr/lib.*/libutil\.so.*]]
    )
endif()

qt_generate_deploy_qml_app_script(
    TARGET vibePlayerQT
    OUTPUT_SCRIPT VIBEPLAYER_DEPLOY_SCRIPT
    ${VIBEPLAYER_DEPLOY_OPTIONS}
)
install(SCRIPT ${VIBEPLAYER_DEPLOY_SCRIPT})
if(APPLE)
    install(CODE "
        execute_process(
            COMMAND bash \"${CMAKE_CURRENT_SOURCE_DIR}/scripts/sign-macos-bundle.sh\" \"\${CMAKE_INSTALL_PREFIX}/Vesper.app\"
            RESULT_VARIABLE _vesper_codesign_result
        )
        if(NOT _vesper_codesign_result EQUAL 0)
            message(FATAL_ERROR \"Ad-hoc signing of Vesper.app failed with exit code \${_vesper_codesign_result}\")
        endif()
    ")
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    add_executable(session_credentials_test tests/SessionCredentialsTest.cpp)
    target_link_libraries(session_credentials_test PRIVATE vibeCore Qt6::Test)
    add_test(NAME session_credentials COMMAND session_credentials_test
        -o "${CMAKE_CURRENT_BINARY_DIR}/session-credentials-results.txt,txt")
    set_tests_properties(session_credentials PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME session_credentials_unavailable COMMAND session_credentials_test --probe-unavailable)
        set_tests_properties(session_credentials_unavailable PROPERTIES TIMEOUT 25
            ENVIRONMENT "DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent-vibeplayer-test-bus")
    endif()
    set(_viewmodel_test_sources ${_desktop_sources})
    list(FILTER _viewmodel_test_sources INCLUDE REGEX "\\.(cpp|h)$")
    list(FILTER _viewmodel_test_sources EXCLUDE REGEX "src/app/(main|TrayController|ThemeSnapshotController|WindowAppearanceController)\\.(cpp|h)$|src/player/(MpvWidget|MpvVideoItem)\\.(cpp|h)$")
    add_executable(app_viewmodel_state_test tests/AppViewModelStateTest.cpp ${_viewmodel_test_sources}
        src/player/MpvVideoItem.cpp src/app/TrayController.cpp src/app/ThemeSnapshotController.cpp
        src/app/WindowAppearanceController.cpp)
    target_link_libraries(app_viewmodel_state_test PRIVATE vibeCore Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Test ${MPV_LINK_TARGET})
    target_compile_definitions(app_viewmodel_state_test PRIVATE VIBEPLAYER_VERSION="${VIBEPLAYER_SEMVER_FULL}"
        VIBEPLAYER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    qt_add_resources(app_viewmodel_state_test "test_desktop_qml"
        PREFIX "/qt/qml/VibePlayer"
        FILES qml/ImageCacheManager.qml qml/ImagePreloader.qml qml/DataProcessManager.qml
            qml/BindingOptimizer.qml qml/ServiceCardSheen.qml qml/PictureInPicture.qml
            qml/PlayerGlassPanel.qml qml/PlayerVectorIcon.qml qml/SplitFlapText.qml qml/WebDavPage.qml qml/WebDavTransferPanel.qml qml/DataWorker.mjs)
    set_target_properties(app_viewmodel_state_test PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
    qt_add_qml_module(app_viewmodel_state_test
        URI VibePlayerTest
        RESOURCE_PREFIX "/qt/qml"
        NO_GENERATE_QMLTYPES
        QML_FILES qml/Main.qml)
    qt_add_resources(app_viewmodel_state_test "test_desktop_icons"
        PREFIX "/app/icons" BASE "${CMAKE_CURRENT_SOURCE_DIR}/icon"
        FILES ${VIBEPLAYER_APP_ICON_FILES})
    vibe_add_ui_shaders(app_viewmodel_state_test)
    vibe_add_interface_fonts(app_viewmodel_state_test)
    if(WIN32)
        target_link_libraries(app_viewmodel_state_test PRIVATE dwmapi)
    elseif(APPLE)
        target_sources(app_viewmodel_state_test PRIVATE
            src/app/MacMediaControls.mm
            src/app/TrayControllerMac.mm
            tests/MacMediaControlsProbe.mm
            src/app/WindowAppearanceControllerMac.h
            src/app/WindowAppearanceControllerMac.mm)
        target_link_libraries(app_viewmodel_state_test PRIVATE "-framework AppKit" "-framework CoreGraphics" "-framework MediaPlayer")
    endif()
    add_test(NAME app_viewmodel_state COMMAND app_viewmodel_state_test -o "${CMAKE_CURRENT_BINARY_DIR}/app-viewmodel-state-results.txt,txt")
    # The full suite includes delayed PlaybackInfo cases and software-rendered UI tests.
    set_tests_properties(app_viewmodel_state PROPERTIES TIMEOUT 180
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>;QT_QUICK_BACKEND=software"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(qml_utility_test tests/QmlUtilityTest.cpp src/app/ThemeSnapshotController.cpp src/app/FileDialogController.cpp
        src/player/PlayerController.cpp src/player/MpvVideoItem.cpp)
    target_link_libraries(qml_utility_test PRIVATE vibeCore Qt6::Quick Qt6::Widgets Qt6::Test ${MPV_LINK_TARGET})
    target_compile_definitions(qml_utility_test PRIVATE VIBEPLAYER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    vibe_add_ui_shaders(qml_utility_test)
    add_test(NAME qml_utility COMMAND qml_utility_test -o "${CMAKE_CURRENT_BINARY_DIR}/qml-utility-results.txt,txt")
    set_tests_properties(qml_utility PROPERTIES TIMEOUT 30
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>;QT_QUICK_BACKEND=software"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    if(WIN32)
        add_custom_command(TARGET qml_utility_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:Qt6::Test>" "$<TARGET_FILE_DIR:qml_utility_test>"
            VERBATIM)
        add_test(NAME native_service_card_sheen COMMAND qml_utility_test serviceCardSheenKeepsGradientAndRoundedClip
            -o "${CMAKE_CURRENT_BINARY_DIR}/native-service-card-sheen-results.txt,txt")
        set_tests_properties(native_service_card_sheen PROPERTIES TIMEOUT 30
            ENVIRONMENT "QT_QPA_PLATFORM=windows;QSG_RHI_BACKEND=d3d11;QSG_RHI_PREFER_SOFTWARE_RENDERER=1"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        add_test(NAME native_player_host COMMAND qml_utility_test nativeHostMovesToTheNewWindow nativeHostPaintsOpaqueWhileLoading
            -o "${CMAKE_CURRENT_BINARY_DIR}/native-player-host-results.txt,txt")
        set_tests_properties(native_player_host PROPERTIES TIMEOUT 30
            ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QUICK_BACKEND=software"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        add_test(NAME native_video_file_picker COMMAND qml_utility_test nativePickerSurvivesVideoPlayback
            -o "${CMAKE_CURRENT_BINARY_DIR}/native-video-file-picker-results.txt,txt")
        set_tests_properties(native_video_file_picker PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE
            ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QUICK_BACKEND=software"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        add_test(NAME native_iptv_import_playback COMMAND app_viewmodel_state_test nativeIptvPlaybackThenImport
            -o "${CMAKE_CURRENT_BINARY_DIR}/native-iptv-import-playback-results.txt,txt")
        add_test(NAME native_picture_in_picture COMMAND app_viewmodel_state_test nativePictureInPicture
            -o "${CMAKE_CURRENT_BINARY_DIR}/native-picture-in-picture-results.txt,txt")
        set_tests_properties(native_iptv_import_playback native_picture_in_picture PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
            ENVIRONMENT "QT_QPA_PLATFORM=windows;QSG_RHI_BACKEND=d3d11;QSG_RHI_PREFER_SOFTWARE_RENDERER=1"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    add_executable(audit_regression_test tests/AuditRegressionTest.cpp
        src/services/scheduler/ScheduledPlaybackManager.cpp
        src/services/scheduler/ScheduledPlaybackSchedule.cpp
        src/services/emby/EmbyRecommendationCache.cpp
        src/player/PlayerController.cpp)
    target_link_libraries(audit_regression_test PRIVATE vibeCli Qt6::Test Qt6::Gui ${MPV_LINK_TARGET})
    add_test(NAME audit_regression COMMAND audit_regression_test -v1
        -o "${CMAKE_CURRENT_BINARY_DIR}/audit-regression-results.txt,txt")
    set_tests_properties(audit_regression PROPERTIES TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    if(APPLE)
        # Budget for the full suite of network fixtures on hosted Mac runners.
        set_tests_properties(audit_regression PROPERTIES TIMEOUT 240)
        # Exposing the entire conda lib directory to dyld overrides Apple's
        # libiconv and crashes libcups. Qt only needs the two OpenSSL dylibs.
        get_filename_component(openssl_lib_dir "${OPENSSL_CRYPTO_LIBRARY}" DIRECTORY)
        set(test_tls_dir "${CMAKE_CURRENT_BINARY_DIR}/test-openssl")
        file(MAKE_DIRECTORY "${test_tls_dir}")
        foreach(dylib IN ITEMS libcrypto.3.dylib libssl.3.dylib)
            if(NOT EXISTS "${openssl_lib_dir}/${dylib}")
                message(FATAL_ERROR "macOS TLS tests require ${openssl_lib_dir}/${dylib}")
            endif()
            file(CREATE_LINK "${openssl_lib_dir}/${dylib}" "${test_tls_dir}/${dylib}" SYMBOLIC)
        endforeach()
        set_property(TEST audit_regression app_viewmodel_state APPEND PROPERTY
            ENVIRONMENT_MODIFICATION "DYLD_LIBRARY_PATH=path_list_prepend:${test_tls_dir}")
    endif()
    add_executable(iptv_multi_source_test tests/IptvMultiSourceTest.cpp)
    target_link_libraries(iptv_multi_source_test PRIVATE vibeCore Qt6::Test)
    add_test(NAME iptv_multi_source COMMAND iptv_multi_source_test)
    set_tests_properties(iptv_multi_source PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(cli_test tests/CliTest.cpp)
    target_link_libraries(cli_test PRIVATE vibeCli Qt6::Test)
    add_executable(cli_integration_test tests/CliIntegrationTest.cpp)
    target_link_libraries(cli_integration_test PRIVATE vibeCli Qt6::Test)
    target_compile_definitions(cli_integration_test PRIVATE CLI_EXECUTABLE="$<TARGET_FILE:vibePlayerCLI>")
    add_dependencies(cli_integration_test vibePlayerCLI vibePlayerPlayback)
    add_test(NAME cli COMMAND cli_test)
    add_test(NAME cli_integration COMMAND cli_integration_test
        -o "${CMAKE_CURRENT_BINARY_DIR}/cli-integration-results.txt,txt")
    set_tests_properties(cli cli_integration PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_tests_properties(cli_integration PROPERTIES TIMEOUT 240)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # The schedule and playback hosts both construct QGuiApplication.
        set_tests_properties(cli_integration PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>")
    endif()

    add_executable(file_dialog_controller_test
        tests/FileDialogControllerTest.cpp
        src/app/FileDialogController.cpp
        src/app/FileDialogController.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
    )
    target_include_directories(file_dialog_controller_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(file_dialog_controller_test PRIVATE Qt6::Widgets Qt6::Test)
    add_test(NAME file_dialog_controller COMMAND file_dialog_controller_test)
    set_tests_properties(file_dialog_controller PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_test(
        NAME semantic_version
        COMMAND ${CMAKE_COMMAND} -P
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/tests/SemVerTest.cmake"
    )

    add_executable(error_presentation_test
        tests/ErrorPresentationTest.cpp
        src/utils/ErrorPresentation.cpp
        src/utils/ErrorPresentation.h
    )
    target_include_directories(error_presentation_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(error_presentation_test PRIVATE
        Qt6::Core
        Qt6::Test
    )
    add_test(NAME error_presentation COMMAND error_presentation_test)
    set_tests_properties(error_presentation PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(local_media_service_test
        tests/LocalMediaServiceTest.cpp
        src/services/local/LocalMediaService.cpp
        src/services/local/LocalMediaService.h
        src/models/LocalMediaItem.h
    )
    target_include_directories(local_media_service_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(local_media_service_test PRIVATE
        Qt6::Test
    )

    add_test(NAME local_media_service COMMAND local_media_service_test)
    set_tests_properties(local_media_service PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(iptv_playlist_store_test
        tests/IptvPlaylistStoreTest.cpp
        src/services/iptv/IptvPlaylistStore.cpp
        src/services/iptv/IptvPlaylistStore.h
    )
    target_include_directories(iptv_playlist_store_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(iptv_playlist_store_test PRIVATE
        Qt6::Test
    )

    add_test(NAME iptv_playlist_store COMMAND iptv_playlist_store_test)
    set_tests_properties(iptv_playlist_store PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(link_playback_service_test
        tests/LinkPlaybackServiceTest.cpp
        src/services/link/LinkPlaybackService.cpp
        src/services/link/LinkPlaybackService.h
    )
    target_include_directories(link_playback_service_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(link_playback_service_test PRIVATE
        Qt6::Test
    )

    add_test(NAME link_playback_service COMMAND link_playback_service_test)
    set_tests_properties(link_playback_service PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(link_playback_history_test
        tests/LinkPlaybackHistoryTest.cpp
        src/database/SessionRepository.h
        src/models/LinkPlaybackHistoryItem.h
        src/viewmodels/LinkPlaybackHistoryListModel.cpp
        src/viewmodels/LinkPlaybackHistoryListModel.h
        tests/TimeFixtures.h
    )
    target_include_directories(link_playback_history_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(link_playback_history_test PRIVATE
        vibeCore
        Qt6::Sql
        Qt6::Test
    )

    add_test(NAME link_playback_history COMMAND link_playback_history_test)
    set_tests_properties(link_playback_history PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(playback_history_test
        tests/PlaybackHistoryTest.cpp
        src/database/SessionRepository.h
        src/models/DailyUsageStat.h
        src/models/IptvChannel.h
        src/models/IptvPlaylist.h
        src/models/LinkPlaybackHistoryItem.h
        src/models/LocalMediaRoot.h
        src/models/PlaybackHistoryItem.h
        src/models/ScheduledPlaybackTask.h
        src/models/ServiceCard.h
        src/models/ServerConfig.h
        src/models/ServiceType.h
        src/models/UserSession.h
        src/viewmodels/PlaybackHistoryListModel.cpp
        src/viewmodels/PlaybackHistoryListModel.h
        tests/TimeFixtures.h
    )
    target_include_directories(playback_history_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(playback_history_test PRIVATE
        vibeCore
        Qt6::Sql
        Qt6::Test
    )

    add_test(NAME playback_history COMMAND playback_history_test)
    set_tests_properties(playback_history PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(webdav_client_test
        tests/WebDavClientTest.cpp
        src/services/webdav/WebDavClient.cpp
        src/services/webdav/WebDavClient.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
    )
    target_include_directories(webdav_client_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(webdav_client_test PRIVATE Qt6::Concurrent Qt6::Network Qt6::Test Qt6::Xml)
    add_test(NAME webdav_client COMMAND webdav_client_test)
    set_tests_properties(webdav_client PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(webdav_download_planner_test
        tests/WebDavDownloadPlannerTest.cpp
        src/services/webdav/WebDavDownloadPlanner.cpp
        src/services/webdav/WebDavDownloadPlanner.h
        src/services/webdav/WebDavClient.cpp
        src/services/webdav/WebDavClient.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
    )
    target_include_directories(webdav_download_planner_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(webdav_download_planner_test PRIVATE
        Qt6::Concurrent
        Qt6::Network
        Qt6::Test
        Qt6::Xml
    )

    add_test(NAME webdav_download_planner COMMAND webdav_download_planner_test)
    set_tests_properties(webdav_download_planner PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(webdav_item_list_model_test
        tests/WebDavItemListModelTest.cpp
        src/viewmodels/WebDavItemListModel.cpp
        src/viewmodels/WebDavItemListModel.h
        src/models/WebDavItem.h
    )
    target_include_directories(webdav_item_list_model_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(webdav_item_list_model_test PRIVATE
        Qt6::Test
    )

    add_test(NAME webdav_item_list_model COMMAND webdav_item_list_model_test)
    set_tests_properties(webdav_item_list_model PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(encrypted_hls_format_test
        tests/EncryptedHlsFormatTest.cpp
        src/services/webdav/AesGcmDecryptor.cpp
        src/services/webdav/AesGcmDecryptor.h
        src/services/webdav/HlsManifestValidator.cpp
        src/services/webdav/HlsManifestValidator.h
        src/services/webdav/TsslStore.cpp
        src/services/webdav/TsslStore.h
        src/viewmodels/TsslPackageListModel.cpp
        src/viewmodels/TsslPackageListModel.h
    )
    target_include_directories(encrypted_hls_format_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(encrypted_hls_format_test PRIVATE
        Qt6::Test
        ${VIBE_CRYPTO_LIBRARIES}
    )

    add_test(NAME encrypted_hls_format COMMAND encrypted_hls_format_test)
    set_tests_properties(encrypted_hls_format PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(encrypted_hls_playback_proxy_test
        tests/EncryptedHlsPlaybackProxyTest.cpp
        src/player/PlayerController.cpp
        src/player/PlayerController.h
        src/network/TlsCertificateStore.cpp
        src/network/TlsCertificateStore.h
        src/services/webdav/AesGcmDecryptor.cpp
        src/services/webdav/AesGcmDecryptor.h
        src/services/webdav/EncryptedHlsPlaybackProxy.cpp
        src/services/webdav/EncryptedHlsPlaybackProxy.h
        src/services/encryptedhls/EncryptedHlsTarContainer.cpp
        src/services/encryptedhls/EncryptedHlsTarContainer.h
        src/services/webdav/HlsManifestValidator.cpp
        src/services/webdav/HlsManifestValidator.h
        src/services/webdav/TsslStore.cpp
        src/services/webdav/TsslStore.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
        src/utils/NetworkTrafficCoalescer.cpp
        src/utils/NetworkTrafficCoalescer.h
    )
    target_include_directories(encrypted_hls_playback_proxy_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(encrypted_hls_playback_proxy_test PRIVATE
        Qt6::Concurrent
        Qt6::Gui
        Qt6::Network
        Qt6::Test
        ${MPV_LINK_TARGET}
        ${VIBE_CRYPTO_LIBRARIES}
    )
    if(WIN32)
        add_custom_command(TARGET encrypted_hls_playback_proxy_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${MPV_RUNTIME_DLL}" "$<TARGET_FILE_DIR:encrypted_hls_playback_proxy_test>/libmpv-2.dll"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${MPV_VULKAN_RUNTIME_DLL}" "$<TARGET_FILE_DIR:encrypted_hls_playback_proxy_test>/vulkan-1.dll"
            VERBATIM
        )
    endif()

    add_executable(encrypted_hls_tar_container_test
        tests/EncryptedHlsTarContainerTest.cpp
        src/services/encryptedhls/EncryptedHlsTarContainer.cpp
        src/services/encryptedhls/EncryptedHlsTarContainer.h
    )
    target_include_directories(encrypted_hls_tar_container_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(encrypted_hls_tar_container_test PRIVATE
        Qt6::Test
    )
    add_test(NAME encrypted_hls_tar_container COMMAND encrypted_hls_tar_container_test)
    set_tests_properties(encrypted_hls_tar_container PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_test(NAME encrypted_hls_playback_proxy COMMAND encrypted_hls_playback_proxy_test)
    set_tests_properties(encrypted_hls_playback_proxy PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # mpv falls back to SDL on runners without an audio device. Keep cover decoding active.
        set_tests_properties(encrypted_hls_playback_proxy PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
    endif()

    add_executable(tssl_backup_service_test
        tests/TsslBackupServiceTest.cpp
        src/services/backup/TsslBackupService.cpp
        src/services/backup/TsslBackupService.h
        src/services/backup/TsslBackupArchive.cpp
        src/services/backup/TsslImportWorkflow.cpp
        src/services/webdav/TsslStore.cpp
        src/services/webdav/TsslStore.h
        src/services/webdav/AesGcmDecryptor.cpp
        src/services/webdav/AesGcmDecryptor.h
    )
    target_include_directories(tssl_backup_service_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(tssl_backup_service_test PRIVATE
        Qt6::Concurrent Qt6::Network Qt6::Test Qt6::Xml vibeMiniz ${VIBE_CRYPTO_LIBRARIES}
    )
    add_test(NAME tssl_backup_service COMMAND tssl_backup_service_test
        -o "${CMAKE_CURRENT_BINARY_DIR}/tssl-backup-service-results.txt,txt"
    )
    set_tests_properties(tssl_backup_service PROPERTIES
        TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(tssl_backup_archive_test tests/TsslBackupArchiveTest.cpp)
    target_link_libraries(tssl_backup_archive_test PRIVATE vibeCore Qt6::Test)
    add_test(NAME tssl_backup_archive COMMAND tssl_backup_archive_test
        -o "${CMAKE_CURRENT_BINARY_DIR}/tssl-backup-archive-results.txt,txt")
    set_tests_properties(tssl_backup_archive PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(encrypted_hls_packager_test
        tests/EncryptedHlsPackagerTest.cpp
        src/services/encryptedhls/EncryptedHlsBatchPackager.cpp
        src/services/encryptedhls/EncryptedHlsBatchPackager.h
        src/services/encryptedhls/EncryptedHlsPackager.cpp
        src/services/encryptedhls/EncryptedHlsPackager.h
        src/services/encryptedhls/EncryptedHlsTarContainer.cpp
        src/services/encryptedhls/EncryptedHlsTarContainer.h
        src/services/encryptedhls/EncryptedHlsSourcePlanner.cpp
        src/services/encryptedhls/EncryptedHlsSourcePlanner.h
        src/services/backup/TsslBackupService.cpp
        src/services/backup/TsslBackupService.h
        src/services/backup/TsslBackupArchive.cpp
        src/services/webdav/AesGcmDecryptor.cpp
        src/services/webdav/AesGcmDecryptor.h
        src/services/webdav/HlsManifestValidator.cpp
        src/services/webdav/HlsManifestValidator.h
        src/services/webdav/TsslStore.cpp
        src/services/webdav/TsslStore.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
    )
    target_include_directories(encrypted_hls_packager_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(encrypted_hls_packager_test PRIVATE
        Qt6::Concurrent
        Qt6::Network
        Qt6::Test
        Qt6::Xml
        vibeMiniz
        ${VIBE_CRYPTO_LIBRARIES}
    )

    add_test(NAME encrypted_hls_packager COMMAND encrypted_hls_packager_test)
    set_tests_properties(encrypted_hls_packager PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(encrypted_hls_restorer_test
        tests/EncryptedHlsRestorerTest.cpp
        src/services/encryptedhls/EncryptedHlsRestorer.cpp
        src/services/encryptedhls/EncryptedHlsRestorer.h
        src/services/encryptedhls/EncryptedHlsPackager.cpp
        src/services/encryptedhls/EncryptedHlsPackager.h
        src/services/encryptedhls/EncryptedHlsTarContainer.cpp
        src/services/encryptedhls/EncryptedHlsTarContainer.h
        src/services/webdav/EncryptedHlsPlaybackProxy.cpp
        src/services/webdav/EncryptedHlsPlaybackProxy.h
        src/services/webdav/AesGcmDecryptor.cpp
        src/services/webdav/AesGcmDecryptor.h
        src/services/webdav/HlsManifestValidator.cpp
        src/services/webdav/HlsManifestValidator.h
        src/services/webdav/TsslStore.cpp
        src/services/webdav/TsslStore.h
        src/network/TlsCertificateStore.cpp
        src/network/TlsCertificateStore.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
        src/utils/NetworkTrafficCoalescer.cpp
        src/utils/NetworkTrafficCoalescer.h
    )
    target_include_directories(encrypted_hls_restorer_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(encrypted_hls_restorer_test PRIVATE
        Qt6::Concurrent Qt6::Network Qt6::Test ${VIBE_CRYPTO_LIBRARIES}
    )
    add_test(NAME encrypted_hls_restorer COMMAND encrypted_hls_restorer_test
        -o "${CMAKE_CURRENT_BINARY_DIR}/encrypted-hls-restorer-results.txt,txt"
    )
    set_tests_properties(encrypted_hls_restorer PROPERTIES
        TIMEOUT 120
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(transfer_manager_test
        tests/TransferManagerTest.cpp
        src/services/webdav/TransferManager.cpp
        src/services/webdav/TransferManager.h
        src/viewmodels/TransferTaskListModel.cpp
        src/viewmodels/TransferTaskListModel.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
        src/utils/NetworkTrafficCoalescer.cpp
        src/utils/NetworkTrafficCoalescer.h
    )
    target_include_directories(transfer_manager_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(transfer_manager_test PRIVATE
        Qt6::Network
        Qt6::Test
    )

    add_test(NAME transfer_manager COMMAND transfer_manager_test)
    set_tests_properties(transfer_manager PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(media_server_search_test
        tests/MediaServerSearchTest.cpp
        src/network/NetworkClient.cpp
        src/network/NetworkClient.h
        src/services/emby/EmbyClient.cpp
        src/services/emby/EmbyClient.h
        src/services/jellyfin/JellyfinClient.cpp
        src/services/jellyfin/JellyfinClient.h
        src/services/media/MediaServerClientBase.cpp
        src/services/media/MediaServerClientBase.h
        src/services/media/MediaServiceClient.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
        src/utils/JsonUtils.cpp
        src/utils/JsonUtils.h
    )
    target_include_directories(media_server_search_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(media_server_search_test PRIVATE
        Qt6::Concurrent
        Qt6::Network
        Qt6::Test
    )

    add_test(NAME media_server_search COMMAND media_server_search_test)
    set_tests_properties(media_server_search PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(emby_recommendation_cache_test
        tests/EmbyRecommendationCacheTest.cpp
        src/services/emby/EmbyRecommendationCache.cpp
        src/services/emby/EmbyRecommendationCache.h
        src/models/MediaItem.h
        src/models/MediaPerson.h
    )
    target_include_directories(emby_recommendation_cache_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(emby_recommendation_cache_test PRIVATE
        Qt6::Test
    )

    add_test(NAME emby_recommendation_cache COMMAND emby_recommendation_cache_test)
    set_tests_properties(emby_recommendation_cache PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(scheduled_playback_schedule_test
        tests/ScheduledPlaybackScheduleTest.cpp
        src/services/scheduler/ScheduledPlaybackSchedule.cpp
        src/services/scheduler/ScheduledPlaybackSchedule.h
    )
    target_include_directories(scheduled_playback_schedule_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(scheduled_playback_schedule_test PRIVATE
        Qt6::Test
    )

    add_test(NAME scheduled_playback_schedule COMMAND scheduled_playback_schedule_test)
    set_tests_properties(scheduled_playback_schedule PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(ffmpeg_capability_test
        tests/FfmpegCapabilityTest.cpp
        src/services/ffmpeg/FfmpegCapability.cpp
        src/services/ffmpeg/FfmpegCapability.h
        src/utils/AppLogger.cpp
        src/utils/AppLogger.h
    )
    target_include_directories(ffmpeg_capability_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(ffmpeg_capability_test PRIVATE
        Qt6::Test
    )
    add_test(NAME ffmpeg_capability COMMAND ffmpeg_capability_test)
    set_tests_properties(ffmpeg_capability PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )

    add_executable(update_service_test
        tests/UpdateServiceTest.cpp
        src/services/update/UpdateService.cpp
        src/services/update/UpdateService.h
    )
    target_include_directories(update_service_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(update_service_test PRIVATE
        Qt6::Network
        Qt6::Test
    )
    add_test(NAME update_service COMMAND update_service_test)
    set_tests_properties(update_service PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endif()

include(cmake/Packaging.cmake)
